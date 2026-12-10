#include <Arduino.h>
#include <SPI.h>
#include <stdio.h>

// For watchdog based reboot
#include "hardware/watchdog.h"

#include "data/temperature_sample.h"
#include "data/ring_buffer.h"
#include "filters/sliding_window.h"
#include "config.h"
#include "protocol/commands.h"
#include "protocol/line_reader.h"
#include "bluetooth/bluetooth.h"

#define MAX6675_MAX_CONVERSION_DELAY_MS (220U)

#define BT_APP_RX_BUFFER_SIZE (128U)

#define LOG_BUF_SIZE (64U)

// Regular log sizes, used for USB logging and general monitoring
#define MAX_LOG_LENGTH (64U)
#define LOG_DATA 1

// ---------------------------------------------------------------------------
// Pinout
// ---------------------------------------------------------------------------
// MAX6675 on the hardware SPI0 peripheral (MbedSPI): SCK=GP2, MISO(SO)=GP4,
// CS=GP5 driven manually. MOSI is unused (the MAX6675 is read-only) but the
// driver still needs a valid pin for it.
static const int8_t PIN_MAX_SCK  = 2;  // GP2, physical pin 4  -> MAX6675 SCK (SPI0 SCK)
static const int8_t TEMP_PROBE_1_CS_PIN   = 5;  // GP5, physical pin 7  -> MAX6675 CS (manual)
static const int8_t TEMP_PROBE_2_CS_PIN   = 17;  // GP17, physical pin 22 -> MAX6675 CS (manual)
static const int8_t PIN_MAX_MISO = 4;  // GP4, physical pin 6  -> MAX6675 SO  (SPI0 RX)
static const int8_t PIN_MAX_MOSI = 19; // GP19, unused (MAX6675 has no data input)

// Bluetooth SPP control-pad wiring — HC-05 ONLY. A stock HC-06 ships with a 4-pin header
// (VCC/GND/TXD/RXD): its EN/KEY and STATE pads are not wired on the module, so in HC-06 mode
// these pins are NOT forwarded to the driver (it probes in pure software instead).
static const int8_t HC_O5_EN_PIN = 7;     // GP7, physical pin 10 -> HC-05 EN, regulator enable (HIGH = module on, never LOW)
static const int8_t HC_O5_BL_STATE_PIN = 6;   // GP6, physical pin 9  -> HC-05 STATE (HIGH = client connected)

static const int8_t STATUS_LED = 25; // GP25 -> onboard LED (power-on indicator)
static const int8_t POWER_ON_LED = 14; // GP14, physical pin 19

// HC-06 on UART0 = Serial1 (default pins: TX=GP0/pin1 -> module RX, RX=GP1/pin2 <- module TX)
// VCC on VSYS (5V)

// Push button: low-side switch to GND, external 2.2k pull-up + 33uF debounce cap
static const uint8_t PIN_BUTTON = 22;  // GP22, physical pin 29 -> button -> GND

// ---------------------------------------------------------------------------
// Configuration
// ---------------------------------------------------------------------------
static const char*    BT_NAME          = "PICO-TEMP-01"; // advertised Bluetooth name
static const char*    BT_PIN           = "1234";         // pairing PIN
static const BluetoothSppBaudRates BT_BAUD = BLE_SPP_BAUD_9600; // HC-06 standard channel, kept for data mode
static const uint32_t USB_BAUD         = 115200;
static const uint32_t READ_INTERVAL_MS = 250;            // 4 Hz = max rate of the MAX6675 (~0.22 s per conversion)
static const uint32_t SPI_CLOCK_HZ     = 100000;         // 100 kHz: gentle on long Dupont cables (MAX6675 allows up to 4.3 MHz)
static const bool     DEBUG_RAW        = true;           // append the raw MAX6675 frame to TEMP lines (debug)


// Ring buffer configuration
static const uint32_t RING_BUFFER_SIZE = 7200; // 30 minutes of samples at 4 Hz (7200 samples) -> 86400 bytes in RAM (12 bytes per sample)
// Ring buffer allocation: static storage in RAM, no dynamic allocation (no malloc/free).
// The buffer is initialized at boot and never freed.
static RingBufferSample ring_buffer_storage[RING_BUFFER_SIZE];
// Note: qualified with :: because Arduino.h pulls in arduino::RingBuffer, which would be ambiguous.
static ::RingBuffer ring_buffer(ring_buffer_storage, RING_BUFFER_SIZE);
static uint16_t ring_buffer_index = 0; // local sample index in the context of the ring buffer (wraps around at 65535)

// Sliding windows
static SlidingWindow sliding_window_probe_1; // sliding window for probe 1
static SlidingWindow sliding_window_probe_2; // sliding window for probe 2

// Line reader handles
static line_reader_handle_t bluetooth_reader;
static line_reader_handle_t usb_reader;

// Firmware configuration (smoothing window size, sensor refresh rate, logging rate,
// working mode) lives in the config module: use config_get() to access it.

// Hardware SPI driver for the two temperature probes using MAX6675 chip (MbedSPI ctor takes Arduino pin numbers).
arduino::MbedSPI spi_bus(PIN_MAX_MISO, PIN_MAX_MOSI, PIN_MAX_SCK);

static void log_usb(String message)
{
    Serial.println(message); // one record per line on the USB console
}

static void init_usb_serial_logging()
{
    Serial.begin(USB_BAUD);
    uint32_t t0 = millis();
    while (!Serial && millis() - t0 < 2000)
    {
        // wait for the USB host, but never block forever
    }
}

// ---------------------------------------------------------------------------
// Logging: every line goes to the USB serial port AND to the HC-06
// ---------------------------------------------------------------------------
static void log_both(const String& line, BluetoothSppDevice& ble_device)
{
    log_usb(line); // USB CDC (Serial monitor), line-terminated by log_usb

    // Same line discipline on the Bluetooth channel: one record per line.
    String bt_line = line + "\n";
    // Note: send() owns the status policy (it accepts READY and NEW_DATA_AVAILABLE alike);
    // checking the status here would silently skip logs whenever incoming data is pending.
    BluetoothError ble_error = ble_device.send(bt_line.c_str(), bt_line.length());
    if(ble_error != BluetoothError::BLE_ERROR_OK)
    {
        char log_msg[LOG_BUF_SIZE] = {0};
        const char* error_string = nullptr;
        (void) bluetooth_error_to_string(ble_error, &error_string);

        snprintf(log_msg, LOG_BUF_SIZE, "Cannot send BT TX Message : %s", error_string);
        log_usb(log_msg);
    }
}


// ---------------------------------------------------------------------------
// MAX6675 raw read via the hardware SPI peripheral (mode 0, MSB first,
// SPI_CLOCK_HZ). Returns the raw 16-bit frame.
// ---------------------------------------------------------------------------

/**
* @brief Reads temperature from the MAX6675 thermocouple-to-digital converter via SPI.
*
* @param chip_select_pin selected chip select pin for the MAX6675 (active low)
* @return uint16_t raw decoded value (0xFFFF when no device answers on the bus: with the MISO
* pull-up a floating line reads all-ones — see get_temp_sensor_status() for the classification)
* Note: if the targeted thermocouple is not connected, the pico SPI controller will send the clock signal and "simply" read the MISO register values.
*
* MAX6675 encodes its data like so:
* D15: always 0 (dummy bit)
* D14..D3: 12-bit UNSIGNED temperature in 0.25°C increments (0 to +1023.75°C — the two's complement
*         signed encoding is the MAX31855, not the MAX6675)
* D2: thermocouple open (1 = open, 0 = connected)
* D1: low to provide a device ID (always 0)
* D0: three-state pin (ignored by the presence detection, which uses D15/D1)
*/
uint16_t read_temperature_hex(uint8_t chip_select_pin)
{
    spi_bus.beginTransaction(SPISettings(SPI_CLOCK_HZ, MSBFIRST, SPI_MODE0));
    digitalWrite(chip_select_pin, LOW);

    delayMicroseconds(1);
    uint16_t raw_data = spi_bus.transfer16(0x0000);
    digitalWrite(chip_select_pin, HIGH);
    spi_bus.endTransaction();

    // Presence check on the dummy bit (D15) and the device ID bit (D1): a present MAX6675
    // drives both LOW. If either is wrong, return 0xFFFF so get_temp_sensor_status()
    // classifies the frame as SENSOR_DISCONNECTED (a clean 0x0000 is a legitimate 0.00°C
    // reading and must NOT be used as the "absent" marker).
    uint8_t d15 = (raw_data >> 15) & 0x01; // dummy bit, should be 0
    uint8_t d1 = (raw_data >> 1) & 0x01;  // device ID, should be 0
    if(d15 != 0 || d1 != 0)
    {
        // Probably not wired, we might be missing one device at the end of the line
        raw_data = 0xFFFF; // known value: D15/D1 set => detected as sensor disconnected
    }

    return raw_data;
}

/**
 * @brief This is used to detect connection issues or missing sensors.
 */
typedef enum
{
    TSENSOR_STATUS_ALIVE,               // All good and responding well
    TSENSOR_STATUS_PROBE_DISCONNECTED,  // Thermocouple probe is not connected
    TSENSOR_STATUS_SENSOR_DISCONNECTED, // MAX6675 sensor is disconnected
} TemperatureSensorStatus;

/**
* @brief Classifies a raw MAX6675 frame: sensor present or not, thermocouple open or not.
*
* @param raw_temp_data input raw data from the MAX6675 (16-bit)
* @return TSENSOR_STATUS_ALIVE, TSENSOR_STATUS_PROBE_DISCONNECTED or TSENSOR_STATUS_SENSOR_DISCONNECTED
*/
TemperatureSensorStatus get_temp_sensor_status(uint16_t raw_temp_data)
{
    // Presence detection uses D15 (dummy bit) and D1 (device ID): a present MAX6675 actively
    // drives both LOW, while with the MISO pull-up they float HIGH when no chip answers on
    // the bus. D0 is a three-state bit and must NOT be used for presence detection.
    if((raw_temp_data & 0x8002U) != 0U)
    {
        return TemperatureSensorStatus::TSENSOR_STATUS_SENSOR_DISCONNECTED;
    }

    // From datasheet: "[...] it D2 is normally low and goes high when the thermocouple input is open."
    uint8_t d2 = (raw_temp_data >> 2) & 0x01;  // Thermocouple open
    if(d2 == 0)
    {
        // if D2 is 0, the thermocouple is connected; if D2 is 1, the thermocouple is open
        return TemperatureSensorStatus::TSENSOR_STATUS_ALIVE;
    }

    return TemperatureSensorStatus::TSENSOR_STATUS_PROBE_DISCONNECTED;
}

// ---------------------------------------------------------------------------
// HC-06 SPP endpoint on Serial1 (UART0): configuration at boot
// ---------------------------------------------------------------------------

static BluetoothSppDevice bt_spp; // HC-06 wired on Serial1


/**
* @brief Configures the HC-06 module on Serial1 (name, pin code) at boot.
* AT config is attempted at every boot; the module only answers while unpaired,
* otherwise we stay in data mode at the regular baud rate.
*/
static bool init_bluetooth()
{
    bt_spp.device_kind = BleDeviceKind::BLE_SPP_HC_05;
    bt_spp.uart_config.baud_rate = BluetoothSppBaudRates::BLE_SPP_BAUD_921600;

    // HC-06: EN and STATE pads are not wired on the module -> en_pin/state_pin stay at their
    // default -1 ("not wired"): the driver probes in pure software and assumes paired when the
    // module stays silent. The pads above are only forwarded for an HC-05 (EN = regulator
    // enable: driven HIGH at init, never LOW; STATE = live connection level).
    if(bt_spp.device_kind == BleDeviceKind::BLE_SPP_HC_05)
    {
        bt_spp.en_pin = HC_O5_EN_PIN;
        bt_spp.state_pin = HC_O5_BL_STATE_PIN;
    }
    snprintf(bt_spp.host_name, sizeof(bt_spp.host_name), "%s", BT_NAME);
    snprintf(bt_spp.pin_code, sizeof(bt_spp.pin_code), "%s", BT_PIN);

    BluetoothError error = bt_spp.init();
    if (error != BluetoothError::BLE_ERROR_OK)
    {
        char message[MAX_LOG_LENGTH] = {0};
        const char* error_string = nullptr;

        bool convert = bluetooth_error_to_string(error, &error_string);
        if(!convert)
        {
            snprintf(message, MAX_LOG_LENGTH, "[BT] unsupported error: %d", static_cast<int>(error));
            log_usb(message);
        }
        else
        {
            snprintf(message, MAX_LOG_LENGTH, "[BT] init error: %s", error_string);
            log_usb(message);
        }

        return false;
    }

    return true;
}

// ---------------------------------------------------------------------------
// setup / loop
// ---------------------------------------------------------------------------
void setup() {

    pinMode(PIN_BUTTON, INPUT); // external pull-up + RC debounce, no internal pull-up needed
    pinMode(POWER_ON_LED, OUTPUT);
    pinMode(STATUS_LED, OUTPUT);

    // HC-06 control pads (EN/KEY, STATE) are not wired on the module: nothing to configure here
    // in HC-06 mode (the HC-05 wiring constants above are only used if device_kind is HC-05).

    // Pull-up on MISO: with no MAX6675 driving the bus the line floats high (all bits read 1),
    // so D15/D1 read 1 and get_temp_sensor_status() flags the sensor as disconnected — a clean
    // 0x0000 would be indistinguishable from a genuine 0.00°C reading.
    pinMode(PIN_MAX_MISO, INPUT_PULLUP);
    digitalWrite(POWER_ON_LED, HIGH);
    digitalWrite(STATUS_LED, LOW);

    // MAX6675: CS driven manually, SCK/MISO are configured by the SPI driver.
    pinMode(TEMP_PROBE_1_CS_PIN, OUTPUT);
    pinMode(TEMP_PROBE_2_CS_PIN, OUTPUT);
    digitalWrite(TEMP_PROBE_1_CS_PIN, HIGH);
    digitalWrite(TEMP_PROBE_2_CS_PIN, HIGH);

    init_usb_serial_logging();

    spi_bus.begin();

    // HC-06 on Serial1 at its standard baud. AT config is attempted at every boot;
    // the module only answers while unpaired, otherwise we stay in data mode.
    bool bt_init_success = init_bluetooth();
    if(bt_spp.device_kind == BleDeviceKind::BLE_SPP_HC_06)
    {
        log_both("[BOOT] HC-06: EN/STATE pads not wired on module, software probing", bt_spp);
    }

    // Bluetooth health check ?
    if(!bt_init_success)
    {
        log_both("[BOOT] Pico thermocouple ready (degraded mode: bluetooth failed to boot)", bt_spp);
    }
    else
    {
        log_both("[BOOT] Pico thermocouple + Bluetooth logger ready", bt_spp);
    }

    // Line reader handles
    bool line_reader_ok = line_reader_register_handle(&bluetooth_reader);
    line_reader_ok = line_reader_register_handle(&usb_reader);
    (void) line_reader_ok;
}

uint16_t temp_sample_read_raw_data(uint16_t temp_probe_full_payload)
{
    // Extract the whole data part
    uint16_t raw_data = (int16_t)((temp_probe_full_payload)  >> 3) & TEMP_SAMPLE_MAX6675_DATA_MASK;
    return raw_data;
}

bool read_temperature_sample_from_sensor(uint16_t sensor_payload, TemperatureSample& sample, SlidingWindow& window)
{
    bool read_successful = true;
    if( TemperatureSensorStatus::TSENSOR_STATUS_ALIVE == get_temp_sensor_status(sensor_payload))
    {
        uint16_t raw_data = temp_sample_read_raw_data(sensor_payload);
        // Uses only 12 bits, the MSB is 0 and will indicate a valid record.
        sample.unfiltered = raw_data;

        // Data is formatted to 1/10 degree resolution : 2^12 max (4096 * 25 = 102 400  ( > 2^16 and < 2^32 )
        uint16_t tenth_degree_data = (uint32_t)((raw_data * 25U) / 10U);

        // Smoothing enabled ?
        if(config_get()->smoothing_enabled)
        {
            sample.corrected = window.smooth(tenth_degree_data);
        }
        else
        {
            sample.corrected = tenth_degree_data;
        }
    }
    else
    {
        // Sample is invalid and should not be interpreted.
        sample.corrected = 0;
        sample.unfiltered = TEMP_SAMPLE_INVALID_BIT;
        read_successful = false;
    }

    return read_successful;
}

void log_sensor_status(uint16_t sensor_payload, uint8_t index)
{
    char msg[MAX_LOG_LENGTH] = {0};
    TemperatureSensorStatus status = get_temp_sensor_status(sensor_payload);
    switch(status)
    {
        case TemperatureSensorStatus::TSENSOR_STATUS_PROBE_DISCONNECTED:
            snprintf(msg, MAX_LOG_LENGTH, "[LOG] TEMP%d: probe is disconnected", index);
            log_usb(msg);
            break;
        case TemperatureSensorStatus::TSENSOR_STATUS_SENSOR_DISCONNECTED:
            snprintf(msg, MAX_LOG_LENGTH, "[LOG] TEMP%d: cannot reach sensor board", index);
            log_usb(msg);
            break;

        default:
            break;
    }
}

// ---------------------------------------------------------------------------
// Bluetooth RX: reassemble incoming SPP payloads until a line terminator
// ---------------------------------------------------------------------------

/**
* @brief Drains the SPP RX buffer and reassembles full messages (terminated by '\n' or "\r\n").
*
* Each complete message is echoed on the USB console. Partial data is kept in the static
* reassembly buffer across calls until the terminator arrives or the buffer fills up.
*
* @param bt_spp the SPP device to read from (its update() must have been called beforehand)
*/
static void handle_bluetooth_rx_message(BluetoothSppDevice& bt_spp)
{
    static char full_bt_received_message[BT_APP_RX_BUFFER_SIZE] = {0};
    static uint8_t read_bytes = 0;
    static uint16_t total_bt_received_bytes = 0;
    static bool bt_is_reading = false;

    BluetoothStatus current_bt_status = bt_spp.get_status();
    if (current_bt_status != BluetoothStatus::BLE_STATUS_NEW_DATA_AVAILABLE)
    {
        return;
    }

    // Switch the reading mode
    if (bt_is_reading == false)
    {
        total_bt_received_bytes = 0;
        read_bytes = 0;
        Serial.println("[BT RX] new message received !");
        bt_is_reading = true;
    }

    char bt_rx_buffer[BT_APP_RX_BUFFER_SIZE];
    uint16_t written = 0;

    // Drain the RX buffer and reassemble the full payload until a terminator is found.
    // Note: read() clears NEW_DATA_AVAILABLE once all pending bytes are consumed, so this
    // loop typically runs one iteration per call; remaining bytes stay in the SPP driver
    // and are picked up on the next loop() pass.
    while (bt_spp.get_status() == BluetoothStatus::BLE_STATUS_NEW_DATA_AVAILABLE)
    {
        BluetoothError read_error = bt_spp.read(bt_rx_buffer, sizeof(bt_rx_buffer) - 1, &written);

        uint32_t line_reader_bytes_consumed = 0;
        line_reader_error_t line_read_error = line_reader_read_buffer(bluetooth_reader, bt_rx_buffer, written, &line_reader_bytes_consumed);
        if(line_read_error != LINE_READER_ERROR_OK && line_read_error != LINE_READER_ERROR_READ_OK_NO_EOL)
        {
            log_usb("[LOG] LineReader error! Whoops. " + static_cast<int>(line_read_error));
        }
        else
        {
            // Log the message back !
            if(line_read_error == LINE_READER_ERROR_OK)
            {
                char * line = nullptr;
                uint32_t line_length = 0;
                line_reader_get_full_line(bluetooth_reader, &line, &line_length);
                String message = "[LOG] LineReader received a full line : \"";
                message += line;
                message += "\"";
                log_usb( message);
                line_reader_clear(bluetooth_reader);
            }
        }

        if ((read_error != BluetoothError::BLE_ERROR_OK) || (written == 0))
        {
            break;
        }

        total_bt_received_bytes += written;

        // Look for a line terminator within the `written` bytes.
        // Accept '\n' alone (most phone terminals send just LF) or "\r\n".
        // Manual scan: safe with embedded \0.
        char* found_line_termination = NULL;
        for (uint16_t i = 0; i < written; i++)
        {
            if (bt_rx_buffer[i] == '\n')
            {
                found_line_termination = &bt_rx_buffer[i];
                // If preceded by '\r', exclude it from the payload
                if (i > 0 && bt_rx_buffer[i - 1] == '\r')
                {
                    found_line_termination = &bt_rx_buffer[i - 1];
                }
                break;
            }
        }

        // Copy up to the terminator (or the whole chunk if none found)
        uint16_t to_copy = found_line_termination ? (uint16_t)(found_line_termination - bt_rx_buffer) : written;
        uint16_t remaining_capacity = BT_APP_RX_BUFFER_SIZE - read_bytes - 1; // leave room for the terminating \0
        if (to_copy > remaining_capacity)
        {
            to_copy = remaining_capacity;
        }

        memcpy(full_bt_received_message + read_bytes, bt_rx_buffer, to_copy);
        read_bytes += to_copy;
        full_bt_received_message[read_bytes] = '\0';

        // End of message: log it and reset cursors. Remaining bytes (if any) stay in the
        // SPP RX buffer and will be picked up on the next loop iteration.
        if (found_line_termination)
        {
            bt_is_reading = false;
            Serial.print(full_bt_received_message);
            Serial.println("");
            memset(full_bt_received_message, 0, BT_APP_RX_BUFFER_SIZE);
            read_bytes = 0;
            break;
        }

        // Buffer full without a terminator: log what we have and reset.
        if (read_bytes >= BT_APP_RX_BUFFER_SIZE - 1)
        {
            Serial.print(full_bt_received_message);
            memset(full_bt_received_message, 0, BT_APP_RX_BUFFER_SIZE);
            read_bytes = 0;
            break;
        }
    }
}

// ---------------------------------------------------------------------------
// Temperature sampling: 4 Hz (max rate of the MAX6675, ~220 ms per conversion)
// ---------------------------------------------------------------------------

/**
* @brief Reads both MAX6675 probes, decodes the samples and pushes them into the ring buffer.
*
* Self-paced: does nothing until READ_INTERVAL_MS has elapsed since the last read. The raw
* 16-bit frames are kept in static storage between calls.
*/
static void read_temperature_sensors()
{
    static uint32_t lastRead = 0;
    static uint16_t temp_sensor_1_payload = 0;
    static uint16_t temp_sensor_2_payload = 0;

    uint32_t now = millis();
    if (now - lastRead < READ_INTERVAL_MS)
    {
        return;
    }
    lastRead = now;

    // Note: the MAX6675 starts conversions as soon as the CS pin is set to HIGH with a maximum
    // conversion time of 220 milliseconds. Hence why we cannot poll faster than 4 Hz.
    // => Issue 2 synchronous reads to get the temperatures
    temp_sensor_1_payload = read_temperature_hex(TEMP_PROBE_1_CS_PIN);
    temp_sensor_2_payload = read_temperature_hex(TEMP_PROBE_2_CS_PIN);

    RingBufferSample ring_sample;
    bool read_ok = read_temperature_sample_from_sensor(temp_sensor_1_payload, ring_sample.probe_1, sliding_window_probe_1);
    #if LOG_DATA
    if(false == read_ok)
    {
        log_sensor_status(temp_sensor_1_payload, 1);
    }
    else
    {
        // Log temperature, for debugging purposes
        char msg[MAX_LOG_LENGTH] = {0};
        uint16_t whole_part = ring_sample.probe_1.corrected / 10U;
        uint16_t tenth_part = ring_sample.probe_1.corrected % 10U;
        snprintf(msg, MAX_LOG_LENGTH, "[LOG] TEMP%d: %d.%d°C", 1, whole_part, tenth_part);
        log_both(msg, bt_spp);
    }
    #endif

    read_ok = read_temperature_sample_from_sensor(temp_sensor_2_payload, ring_sample.probe_2, sliding_window_probe_2);
    #if LOG_DATA
    if(false == read_ok)
    {
        log_sensor_status(temp_sensor_2_payload, 2);
    }
    else
    {
        // Log temperature, for debugging purposes
        char msg[MAX_LOG_LENGTH] = {0};
        uint16_t whole_part = ring_sample.probe_2.corrected / 10U;
        uint16_t tenth_part = ring_sample.probe_2.corrected % 10U;
        snprintf(msg, MAX_LOG_LENGTH, "[LOG] TEMP%d: %d.%d°C", 2, whole_part, tenth_part);
        log_both(msg, bt_spp);
    }
    #endif

    ring_sample.index = ring_buffer_index; // increment the local sample index (wraps around at 65535)
    ring_sample.timestamp = (uint16_t)(now / 250); // store the timestamp in 1/4 second increments (4 Hz)

    if (ring_buffer.push(ring_sample) != RING_BUFFER_OK)
    {
        // log_both(String("ERROR,RING_BUFFER_FULL,") + String(now / 1000.0, 2));
    }
    else
    {
        ring_buffer_index++; // increment the local sample index for the next sample
    }
}

// ---------------------------------------------------------------------------
// Push button: short press = event log, long press (2 s) = software reboot
// ---------------------------------------------------------------------------

#define BUTTON_LONG_PRESS_MS (2000U)

/**
* @brief Handles the push button (low-side switch, active LOW).
*
* Falling edge logs EVENT,BUTTON; rising edge logs EVENT,BUTTON_RELEASE. Holding the button
* down for BUTTON_LONG_PRESS_MS triggers a software reboot of the Pico (rp2040.restart()).
*/
static void handle_button()
{
    static bool last_button_state = HIGH;
    static uint32_t press_start = 0;
    static bool long_press_fired = false;

    bool state = digitalRead(PIN_BUTTON);
    uint32_t now = millis();

    if (last_button_state == HIGH && state == LOW)
    {
        press_start = now;
        long_press_fired = false;
        digitalWrite(STATUS_LED, HIGH); // toggle the onboard LED
        log_both(String("EVENT,BUTTON,") + String(now / 1000.0, 2), bt_spp);
    }
    else if (last_button_state == LOW && state == HIGH)
    {
        digitalWrite(STATUS_LED, LOW); // toggle the onboard LED
        log_both(String("EVENT,BUTTON_RELEASE,") + String(now / 1000.0, 2), bt_spp);
    }

    // Long press: held for 2 s -> log it, give the BT TX line a moment to drain, then reboot.
    if (state == LOW && !long_press_fired && (now - press_start >= BUTTON_LONG_PRESS_MS))
    {
        long_press_fired = true;
        log_both("[BOOT] Long press detected, rebooting...", bt_spp);
        delay(200); // let the UART ISR flush the pending TX bytes before resetting
        watchdog_reboot(0, 0, 1);
        while(true);
    }

    last_button_state = state;
}

void loop()
{

    BluetoothError bt_error = bt_spp.update();
    (void) bt_error;

    // --- incoming SPP data: drain it and echo it on the USB console ---
    handle_bluetooth_rx_message(bt_spp);

    // --- temperature sampling at 4 Hz (max rate of the MAX6675) ---
    read_temperature_sensors();


    // --- push button: short press = event, long press (2 s) = reboot ---
    handle_button();
}
