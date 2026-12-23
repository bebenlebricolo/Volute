#include <Arduino.h>
#include <SPI.h>
#include <stdio.h>

// For watchdog based reboot
#include "hardware/watchdog.h"

#include "app_context.h"
#include "bluetooth/bluetooth.h"
#include "config.h"

#include "data/ring_buffer.h"
#include "data/temperature_sample.h"
#include "filters/sliding_window.h"
#include "protocol/commands.h"
#include "protocol/line_reader.h"

#include "handlers/command_handlers.h"
#include "protocol/command_dispatcher.h"
#include "protocol/command_encoder.h"
#include "protocol/command_parser.h"

#include "tools/debug_line_reader.h"

#define MAX6675_MAX_CONVERSION_DELAY_MS (220U)

#define BT_APP_RX_BUFFER_SIZE (128U)

// Regular log sizes, used for USB logging and general monitoring
#define LOG_BUF_SIZE (64U)

// Used to dump command received by the any of the transport layers, targeting the communication protocol
#define LOG_PROTOCOL_CMD_BUF (256U)
#define LOG_DATA 1

// ---------------------------------------------------------------------------
// Pinout
// ---------------------------------------------------------------------------
// MAX6675 on the hardware SPI0 peripheral (MbedSPI): SCK=GP2, MISO(SO)=GP4,
// CS=GP5 driven manually. MOSI is unused (the MAX6675 is read-only) but the
// driver still needs a valid pin for it.
static const int8_t PIN_MAX_SCK = 2;          // GP2, physical pin 4  -> MAX6675 SCK (SPI0 SCK)
static const int8_t TEMP_PROBE_1_CS_PIN = 5;  // GP5, physical pin 7  -> MAX6675 CS (manual)
static const int8_t TEMP_PROBE_2_CS_PIN = 17; // GP17, physical pin 22 -> MAX6675 CS (manual)
static const int8_t PIN_MAX_MISO = 4;         // GP4, physical pin 6  -> MAX6675 SO  (SPI0 RX)
static const int8_t PIN_MAX_MOSI = 19;        // GP19, unused (MAX6675 has no data input)

// Bluetooth SPP control-pad wiring — HC-05 ONLY. A stock HC-06 ships with a 4-pin header
// (VCC/GND/TXD/RXD): its EN/KEY and STATE pads are not wired on the module, so in HC-06 mode
// these pins are NOT forwarded to the driver (it probes in pure software instead).
static const int8_t HC_O5_EN_PIN = 7;       // GP7, physical pin 10 -> HC-05 EN, regulator enable (HIGH = module on, never LOW)
static const int8_t HC_O5_BL_STATE_PIN = 6; // GP6, physical pin 9  -> HC-05 STATE (HIGH = client connected)

static const int8_t STATUS_LED = 25;   // GP25 -> onboard LED (power-on indicator)
static const int8_t POWER_ON_LED = 14; // GP14, physical pin 19

// HC-06 on UART0 = Serial1 (default pins: TX=GP0/pin1 -> module RX, RX=GP1/pin2 <- module TX)
// VCC on VSYS (5V)

// Push button: low-side switch to GND, external 2.2k pull-up + 33uF debounce cap
static const uint8_t PIN_BUTTON = 22; // GP22, physical pin 29 -> button -> GND

// ---------------------------------------------------------------------------
// Configuration
// ---------------------------------------------------------------------------
static const char* BT_NAME = "PICO-TEMP-01";                    // advertised Bluetooth name
static const char* BT_PIN = "1234";                             // pairing PIN
static const BluetoothSppBaudRates BT_BAUD = BLE_SPP_BAUD_9600; // HC-06 standard channel, kept for data mode
static const uint32_t USB_BAUD = 115200;
static const uint32_t READ_INTERVAL_MS = 250; // 4 Hz = max rate of the MAX6675 (~0.22 s per conversion)
static const uint32_t SPI_CLOCK_HZ = 100000;  // 100 kHz: gentle on long Dupont cables (MAX6675 allows up to 4.3 MHz)
static const bool DEBUG_RAW = true;           // append the raw MAX6675 frame to TEMP lines (debug)

// Ring buffer configuration
static const uint32_t RING_BUFFER_SIZE = 7200; // 30 minutes of samples at 4 Hz (7200 samples) -> 86400 bytes in RAM (12 bytes per sample)
// Ring buffer allocation: static storage in RAM, no dynamic allocation (no malloc/free).
// The buffer is initialized at boot and never freed.
static ring_buffer_sample_t ring_buffer_storage[RING_BUFFER_SIZE];
static uint16_t ring_buffer_index = 0; // local sample index in the context of the ring buffer (wraps around at 65535)
static app_context_t application_context;

// Line reader handles
static line_reader_handle_t bluetooth_reader;
static line_reader_handle_t usb_reader;

// Firmware configuration (smoothing window size, sensor refresh rate, logging rate,
// working mode) lives in the application context: use application_context.config to access it.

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
    while(!Serial && millis() - t0 < 2000)
    {
        // wait for the USB host, but never block forever
    }
}

// ---------------------------------------------------------------------------
// Logging: debug lines are USB-only (log_usb) so the Bluetooth channel stays a clean
// protocol stream. log_both() is reserved for protocol frames (EVT telemetry) that must
// reach the BT client while remaining visible on the USB console.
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
        (void)bluetooth_error_to_string(ble_error, &error_string);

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
    uint8_t d1 = (raw_data >> 1) & 0x01;   // device ID, should be 0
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
    uint8_t d2 = (raw_temp_data >> 2) & 0x01; // Thermocouple open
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
    if(error != BluetoothError::BLE_ERROR_OK)
    {
        char message[LOG_BUF_SIZE] = {0};
        const char* error_string = nullptr;

        bool convert = bluetooth_error_to_string(error, &error_string);
        if(!convert)
        {
            snprintf(message, LOG_BUF_SIZE, "[BT] unsupported error: %d", static_cast<int>(error));
            log_usb(message);
        }
        else
        {
            snprintf(message, LOG_BUF_SIZE, "[BT] init error: %s", error_string);
            log_usb(message);
        }

        return false;
    }

    return true;
}

// ---------------------------------------------------------------------------
// setup / loop
// ---------------------------------------------------------------------------
void setup()
{

    // Init context (blank)
    app_context_init(&application_context);
    ring_buffer_init(&application_context.ring_buffer, ring_buffer_storage, RING_BUFFER_SIZE);

    command_handlers_init(&application_context);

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

    // We have to offload the print method through a custom lambda to avoid the "Error: a pointer to a bound function may only be used to call the
    // function"
    debug_reader_config_t debug_reader_config;
    debug_reader_config.print = [](const char* s) -> size_t { return Serial.print(s); };
    debug_reader_config.println = [](const char* s) -> size_t { return Serial.println(s); };
    debug_reader_config.write = [](const char* s, size_t length) -> size_t { return Serial.write(s, length); };
    debug_line_reader_init(&debug_reader_config);

    spi_bus.begin();

    // HC-06 on Serial1 at its standard baud. AT config is attempted at every boot;
    // the module only answers while unpaired, otherwise we stay in data mode.
    bool bt_init_success = init_bluetooth();
    if(bt_spp.device_kind == BleDeviceKind::BLE_SPP_HC_06)
    {
        log_usb("[BOOT] HC-06: EN/STATE pads not wired on module, software probing");
    }

    // Bluetooth health check ?
    if(!bt_init_success)
    {
        log_usb("[BOOT] Pico thermocouple ready (degraded mode: bluetooth failed to boot)");
    }
    else
    {
        log_usb("[BOOT] Pico thermocouple + Bluetooth logger ready");
    }

    // Line reader handles
    bool line_reader_ok = line_reader_register_handle(&bluetooth_reader);
    line_reader_ok = line_reader_register_handle(&usb_reader);
    (void)line_reader_ok;
}

uint16_t temp_sample_read_raw_data(uint16_t temp_probe_full_payload)
{
    // Extract the whole data part
    uint16_t raw_data = (int16_t)((temp_probe_full_payload) >> 3) & TEMP_SAMPLE_MAX6675_DATA_MASK;
    return raw_data;
}

bool read_temperature_sample_from_sensor(uint16_t sensor_payload, temperature_sample_t& sample, sliding_window_t& window)
{
    bool read_successful = true;
    if(TemperatureSensorStatus::TSENSOR_STATUS_ALIVE == get_temp_sensor_status(sensor_payload))
    {
        uint16_t raw_data = temp_sample_read_raw_data(sensor_payload);
        // Uses only 12 bits, the MSB is 0 and will indicate a valid record.
        sample.unfiltered = raw_data;

        // Data is formatted to 1/10 degree resolution : 2^12 max (4096 * 25 = 102 400  ( > 2^16 and < 2^32 )
        uint16_t tenth_degree_data = (uint32_t)((raw_data * 25U) / 10U);

        // Smoothing enabled ?
        if(application_context.config.smoothing_enabled)
        {
            sample.corrected = sliding_window_smooth(&window, tenth_degree_data);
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
    char msg[LOG_BUF_SIZE] = {0};
    TemperatureSensorStatus status = get_temp_sensor_status(sensor_payload);
    switch(status)
    {
        case TemperatureSensorStatus::TSENSOR_STATUS_PROBE_DISCONNECTED:
            snprintf(msg, LOG_BUF_SIZE, "[LOG] TEMP%d: probe is disconnected", index);
            log_usb(msg);
            break;
        case TemperatureSensorStatus::TSENSOR_STATUS_SENSOR_DISCONNECTED:
            snprintf(msg, LOG_BUF_SIZE, "[LOG] TEMP%d: cannot reach sensor board", index);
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
    static bool bt_is_reading = false;

    BluetoothStatus current_bt_status = bt_spp.get_status();
    if(current_bt_status != BluetoothStatus::BLE_STATUS_NEW_DATA_AVAILABLE)
    {
        return;
    }

    // Switch the reading mode
    if(bt_is_reading == false)
    {
        Serial.println("[BT RX] new message received !");
        bt_is_reading = true;
    }

    char bt_rx_buffer[BT_APP_RX_BUFFER_SIZE];
    uint16_t written = 0;

    // Drain the RX buffer and reassemble the full payload until a terminator is found.
    // Note: read() clears NEW_DATA_AVAILABLE once all pending bytes are consumed, so this
    // loop typically runs one iteration per call; remaining bytes stay in the SPP driver
    // and are picked up on the next loop() pass.
    if(bt_spp.get_status() == BluetoothStatus::BLE_STATUS_NEW_DATA_AVAILABLE)
    {
        BluetoothError read_error = bt_spp.read(bt_rx_buffer, BT_APP_RX_BUFFER_SIZE - 1, &written);

        if((read_error == BluetoothError::BLE_ERROR_OK) && (written > 0))
        {
            // Debug reader consumes everything you give it and automatically
            // spits out data to Serial.write().
            // End of messages are detected with '\0' or 0x03 (EndOfText) and replaced by '\n' characters (will write a new line anyway.)
            debug_reader_error_t dbg_status = debug_line_reader_read_buffer(bt_rx_buffer, written);
            (void)dbg_status;

            // Protocol reader: feed the chunk once. At most one command comes out per call
            // (one command at a time, HTTP-like); bytes chained after its '\n' are dropped.
            line_reader_error_t line_status = line_reader_read_buffer(bluetooth_reader, bt_rx_buffer, written);
            if(line_status == LINE_READER_ERROR_OK)
            {
                char* line = nullptr;
                uint32_t line_length = 0;
                // get_full_line siphons the command and resets the reader (no separate clear).
                line_reader_get_full_line(bluetooth_reader, &line, &line_length);
                char msg[LOG_PROTOCOL_CMD_BUF] = {0};
                snprintf(msg, sizeof(msg), "[LOG] LineReader received a full line : \"%s\"", line);
                log_usb(msg);

                // Note: the line buffer is "split-in-place" so we can't log it natively after the parse.
                command_message_t command;
                bool message_parsed = command_parser_parse_message(line, line_length, &command);
                if(false == message_parsed)
                {
                    snprintf(msg, sizeof(msg), "[LOG] Cannot parse command\n");
                    log_usb(msg);
                }
                else
                {
                    // Note that for big requests, they should be chunked and paginated to better fit into the transport layer.
                    // BLE GATT protocol family defaults to 20 bytes of default payload (can be extended to 247/249 bytes with the negociated Data
                    // Length Extension)
                    char response[COMMAND_DISPATCHER_RESPONSE_PAYLOAD_SIZE] = {0};
                    uint32_t response_length = command_dispatcher_dispatch(&command, response, COMMAND_DISPATCHER_RESPONSE_PAYLOAD_SIZE);
                    // Nothing to reply
                    if(response_length == 0)
                    {
                        snprintf(msg, sizeof(msg), "[LOG] Command dispatcher returned an error\n");
                        log_usb(msg);
                    }
                    else
                    {
                        // Log the response
                        // TODO: wire this on the bluetooth tx as well
                        BluetoothError ble_error = bt_spp.send(response, response_length);
                        log_usb(response);
                    }
                }
            }
            else if(line_status != LINE_READER_ERROR_READ_OK_NO_EOL)
            {
                char msg[LOG_BUF_SIZE] = {0};
                snprintf(msg, sizeof(msg), "[LOG] LineReader error! %d", static_cast<int>(line_status));
                log_usb(msg);
            }
        }
    }
}

// ---------------------------------------------------------------------------
// Temperature sampling and auto-logging: periods driven by the application context config
// (SET_SENSOR_RATE / SET_LOG_RATE), re-read on every call so rate changes apply immediately.
// ---------------------------------------------------------------------------

/**
 * @brief Maps a configured sensor refresh rate to its sampling period in milliseconds.
 * @return the period in ms, 0 when the rate is STOPPED (sampling paused), READ_INTERVAL_MS
 * for UNKNOWN (keeps the firmware default).
 */
static uint32_t refresh_rate_period_ms(const refresh_rates_t rate)
{
    switch(rate)
    {
        case REFRESH_RATE_STOPPED:
            return 0U;
        case REFRESH_RATE_60S:
            return 60000U;
        case REFRESH_RATE_30S:
            return 30000U;
        case REFRESH_RATE_20S:
            return 20000U;
        case REFRESH_RATE_10S:
            return 10000U;
        case REFRESH_RATE_5S:
            return 5000U;
        case REFRESH_RATE_1HZ:
            return 1000U;
        case REFRESH_RATE_2HZ:
            return 500U;
        case REFRESH_RATE_4HZ:
            return 250U;
        default:
            return READ_INTERVAL_MS;
    }
}

/**
 * @brief Maps a configured auto-logging rate to its telemetry period in milliseconds.
 * @return the period in ms, 0 when the rate is STOPPED (logging paused), READ_INTERVAL_MS
 * for UNKNOWN (keeps the firmware default).
 */
static uint32_t logging_rate_period_ms(const auto_logging_rates_t rate)
{
    switch(rate)
    {
        case LOGGING_RATE_STOPPED:
            return 0U;
        case LOGGING_RATE_60S:
            return 60000U;
        case LOGGING_RATE_30S:
            return 30000U;
        case LOGGING_RATE_20S:
            return 20000U;
        case LOGGING_RATE_10S:
            return 10000U;
        case LOGGING_RATE_5S:
            return 5000U;
        case LOGGING_RATE_1HZ:
            return 1000U;
        case LOGGING_RATE_2HZ:
            return 500U;
        case LOGGING_RATE_4HZ:
            return 250U;
        default:
            return READ_INTERVAL_MS;
    }
}

/**
 * @brief Formats a probe sample as Celsius with two decimals (e.g. "23.50"), or "NA" when
 * the probe sample is invalid. `corrected` holds tenths of a degree.
 */
static void format_sample_celsius(char* const out, const uint16_t capacity, const temperature_sample_t& sample)
{
    if(false == temperature_sample_is_valid(&sample))
    {
        snprintf(out, capacity, "%s", "NA");
        return;
    }
    snprintf(out, capacity, "%u.%02u", sample.corrected / 10U, (sample.corrected % 10U) * 10U);
}

/**
 * @brief Emits the periodic EVT|TEMP telemetry frame (protocol doc) in MODE_AUTO_LOGGING, at
 * the configured logging rate. Reads the latest ring buffer sample; does nothing in
 * MODE_SERVER, when the rate is STOPPED, or while no sample has been captured yet.
 */
static void log_temperatures()
{
    static uint32_t lastLog = 0;

    const config_t* config = &application_context.config;
    if(config->working_mode != MODE_AUTO_LOGGING)
    {
        return; // server mode: log nothing, wait for client requests
    }

    const uint32_t period_ms = logging_rate_period_ms(config->auto_logging_rate);
    if(period_ms == 0U)
    {
        return; // STOPPED: logging paused
    }

    const uint32_t now = millis();
    if(now - lastLog < period_ms)
    {
        return;
    }
    lastLog = now;

    ring_buffer_sample_t sample;
    if(ring_buffer_get_current_copy(&application_context.ring_buffer, &sample) != RING_BUFFER_OK)
    {
        return; // no sample captured yet
    }

    // Payload: <timestamp (1/4 s units)>,<p1>,<p2> — temperatures in °C with two decimals.
    char probe_1_str[16] = {0};
    char probe_2_str[16] = {0};
    format_sample_celsius(probe_1_str, sizeof(probe_1_str), sample.probe_1);
    format_sample_celsius(probe_2_str, sizeof(probe_2_str), sample.probe_2);

    char payload[64] = {0};
    const int payload_length = snprintf(payload, sizeof(payload), "%u,%s,%s", sample.timestamp, probe_1_str, probe_2_str);
    if((payload_length <= 0) || ((uint32_t)payload_length >= sizeof(payload)))
    {
        return; // defensive: the payload is short, this cannot happen
    }

    event_message_t event{};
    event.type = MESSAGE_TYPE_EVENT;
    event.event_name = "TEMP";
    event.payload = payload;
    event.payload_length = (uint32_t)payload_length;

    char line[COMMAND_DISPATCHER_RESPONSE_PAYLOAD_SIZE] = {0};
    uint32_t line_length = 0U;
    if(false == command_encoder_write_event(&event, line, sizeof(line), &line_length))
    {
        return; // defensive: the payload is short, encoding cannot fail here
    }

    // The encoded frame carries its own '\n': strip it, log_both() re-appends exactly one
    // terminator per transport (BT send + USB println).
    if((line_length > 0U) && (line[line_length - 1U] == '\n'))
    {
        line[line_length - 1U] = '\0';
    }
    log_both(String(line), bt_spp);
}

// ---------------------------------------------------------------------------
// Temperature sampling: max rate of the MAX6675 is 4 Hz (~220 ms per conversion)
// ---------------------------------------------------------------------------

/**
 * @brief Reads both MAX6675 probes, decodes the samples and pushes them into the ring buffer.
 *
 * Self-paced: does nothing until the configured sensor refresh rate period has elapsed since
 * the last read (STOPPED pauses sampling). The raw 16-bit frames are kept in static storage
 * between calls.
 */
static void read_temperature_sensors()
{
    static uint32_t lastRead = 0;
    static uint16_t temp_sensor_1_payload = 0;
    static uint16_t temp_sensor_2_payload = 0;

    uint32_t now = millis();
    const uint32_t period_ms = refresh_rate_period_ms(application_context.config.sensor_refresh_rate);
    if((period_ms == 0U) || (now - lastRead < period_ms))
    {
        return;
    }
    lastRead = now;

    // Note: the MAX6675 starts conversions as soon as the CS pin is set to HIGH with a maximum
    // conversion time of 220 milliseconds. Hence why we cannot poll faster than 4 Hz.
    // => Issue 2 synchronous reads to get the temperatures
    temp_sensor_1_payload = read_temperature_hex(TEMP_PROBE_1_CS_PIN);
    temp_sensor_2_payload = read_temperature_hex(TEMP_PROBE_2_CS_PIN);

    ring_buffer_sample_t ring_sample;
    bool read_ok = read_temperature_sample_from_sensor(temp_sensor_1_payload, ring_sample.probe_1, application_context.s1);
#if LOG_DATA
    if(false == read_ok)
    {
        log_sensor_status(temp_sensor_1_payload, 1);
    }
    else
    {
        // Log temperature, for debugging purposes
        char msg[LOG_BUF_SIZE] = {0};
        uint16_t whole_part = ring_sample.probe_1.corrected / 10U;
        uint16_t tenth_part = ring_sample.probe_1.corrected % 10U;
        snprintf(msg, LOG_BUF_SIZE, "[LOG] TEMP%d: %d.%d°C", 1, whole_part, tenth_part);
        log_usb(msg);
    }
#endif

    read_ok = read_temperature_sample_from_sensor(temp_sensor_2_payload, ring_sample.probe_2, application_context.s2);
#if LOG_DATA
    if(false == read_ok)
    {
        log_sensor_status(temp_sensor_2_payload, 2);
    }
    else
    {
        // Log temperature, for debugging purposes
        char msg[LOG_BUF_SIZE] = {0};
        uint16_t whole_part = ring_sample.probe_2.corrected / 10U;
        uint16_t tenth_part = ring_sample.probe_2.corrected % 10U;
        snprintf(msg, LOG_BUF_SIZE, "[LOG] TEMP%d: %d.%d°C", 2, whole_part, tenth_part);
        log_usb(msg);
    }
#endif

    ring_sample.index = ring_buffer_index;         // local sample index (wraps around at 65535)
    ring_sample.timestamp = (uint16_t)(now / 250); // store the timestamp in 1/4 second increments (4 Hz)

    if(ring_buffer_push(&application_context.ring_buffer, &ring_sample) != RING_BUFFER_OK)
    {
        // log_both(String("ERROR,RING_BUFFER,") + String(now / 1000.0, 2));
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

    if(last_button_state == HIGH && state == LOW)
    {
        press_start = now;
        long_press_fired = false;
        digitalWrite(STATUS_LED, HIGH); // toggle the onboard LED
        log_usb(String("EVENT,BUTTON,") + String(now / 1000.0, 2));
    }
    else if(last_button_state == LOW && state == HIGH)
    {
        digitalWrite(STATUS_LED, LOW); // toggle the onboard LED
        log_usb(String("EVENT,BUTTON_RELEASE,") + String(now / 1000.0, 2));
    }

    // Long press: held for 2 s -> log it, give the BT TX line a moment to drain, then reboot.
    if(state == LOW && !long_press_fired && (now - press_start >= BUTTON_LONG_PRESS_MS))
    {
        long_press_fired = true;
        log_usb("[BOOT] Long press detected, rebooting...");
        delay(200); // let the USB console flush the pending TX bytes before resetting
        watchdog_reboot(0, 0, 1);
        while(true)
            ;
    }

    last_button_state = state;
}

void loop()
{

    BluetoothError bt_error = bt_spp.update();
    (void)bt_error;

    // --- incoming SPP data: drain it and echo it on the USB console ---
    handle_bluetooth_rx_message(bt_spp);

    // --- temperature sampling at the configured refresh rate ---
    read_temperature_sensors();

    // --- periodic EVT|TEMP telemetry in auto-logging mode, at the configured logging rate ---
    log_temperatures();

    // --- push button: short press = event, long press (2 s) = reboot ---
    handle_button();
}
