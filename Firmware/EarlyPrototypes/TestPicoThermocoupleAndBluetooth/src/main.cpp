#include <Arduino.h>
#include <SPI.h>

#include "data.h"
#include "ring_buffer.h"
#include "sliding_window.h"
#include "config.h"
#include "commands.h"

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
static const uint32_t BT_BAUD          = 9600;           // HC-06 standard channel, kept for data mode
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


// Firmware configuration (smoothing window size, sensor refresh rate, logging rate, working mode)
static Config firmware_config;

// Hardware SPI driver for the two temperature probes using MAX6675 chip (MbedSPI ctor takes Arduino pin numbers).
arduino::MbedSPI spi_bus(PIN_MAX_MISO, PIN_MAX_MOSI, PIN_MAX_SCK);

// ---------------------------------------------------------------------------
// Logging: every line goes to the USB serial port AND to the HC-06
// ---------------------------------------------------------------------------
static void logBoth(const String& line)
{
  Serial.println(line);   // USB CDC (Serial monitor)
  Serial1.println(line);  // HC-06 in data mode -> paired Bluetooth device
}

// ---------------------------------------------------------------------------
// HC-06 AT configuration (standard channel: 9600 bauds, "\r\n" terminated)
// ---------------------------------------------------------------------------

// Send one AT command and collect the answer (stops on a short silence after
// the last received byte — the HC-06 answers e.g. "OKsetname", not a fixed suffix).
static String atCmd(const String& cmd, uint32_t timeout_ms = 800) {
  while (Serial1.available()) {
    (void)Serial1.read(); // flush pending bytes
  }
  Serial1.print(cmd);
  Serial1.print("\r\n");

  String resp;
  uint32_t start = millis();
  uint32_t lastByte = start;
  while (millis() - start < timeout_ms) {
    if (Serial1.available()) {
      resp += (char)Serial1.read();
      lastByte = millis();
    } else if (resp.length() > 0 && millis() - lastByte > 150) {
      break; // response complete: silence after the last byte
    }
  }
  resp.trim();
  Serial.print("[AT] ");
  Serial.print(cmd);
  Serial.print(" -> ");
  Serial.println(resp);
  return resp;
}

static bool atCmdOK(const String& cmd) {
  return atCmd(cmd).indexOf("OK") >= 0;
}

// HC-06 only: AT commands are accepted while the module is unpaired, at its
// standard 9600 bauds. If it does not answer AT, it is most likely already
// paired/connected — in that case we just stay in data mode at 9600.
static bool configureHC06() {
  Serial1.begin(BT_BAUD);
  delay(800); // let the module boot

  if (!atCmdOK("AT")) {
    Serial.println("[BT] no AT answer at 9600 — module probably paired/connected, staying in data mode");
    return false;
  }

  atCmd("AT+NAME");                   // query current name (logged; not all HC-06 firmwares answer it)
  atCmd(String("AT+NAME") + BT_NAME); // set name -> OKsetname
  atCmd(String("AT+PIN") + BT_PIN);   // set pairing PIN -> OKsetPIN
  Serial.println("[BT] HC-06 configured");
  return true;
}

// ---------------------------------------------------------------------------
// MAX6675 raw read via the hardware SPI peripheral (mode 0, MSB first,
// SPI_CLOCK_HZ). Returns the raw 16-bit frame.
// ---------------------------------------------------------------------------

/**
 * @brief Reads temperature from the MAX6675 thermocouple-to-digital converter via SPI.
 *
 * @param chip_select_pin selected chip select pin for the MAX6675 (active low)
 * @return uint16_t raw decoded value (0x0000 or 0xFFFF if device is not connected )
 * Note: if the targeted thermocouple is not connected, the pico SPI controller will send the clock signal and "simply" read the MISO register values.
 * If no chips are talking on the spi bus, the MISO line should be a floating input and the SPI controller may read 0xFFFF (all bits high) as the raw value.
 *
 * MAX6675 encodes its data like so:
 * D15: always 0 (dummy bit)
 * D14..D3: 12-bit signed temperature in 0.25°C increments (two's complement)
 * D2: thermocouple open (1 = open, 0 = connected)
 * D1: low to provide a device ID (always 0)
 * D0: three-state pin (high impedance, should be ignored - but would probably read 0 as the previous bit was 0)
 */
uint16_t read_temperature_hex(uint8_t chip_select_pin)
{
  spi_bus.beginTransaction(SPISettings(SPI_CLOCK_HZ, MSBFIRST, SPI_MODE0));
  digitalWrite(chip_select_pin, LOW);

  delayMicroseconds(1);
  uint16_t raw_data = spi_bus.transfer16(0x0000);
  digitalWrite(chip_select_pin, HIGH);
  spi_bus.endTransaction();

  // Check if device is connected by verifying the dummy bit and device ID bit. If either is incorrect, we assume the device is not connected and return 0x0000.
  uint8_t d15 = (raw_data >> 15) & 0x01; // dummy bit, should be 0
  uint8_t d1 = (raw_data >> 1) & 0x01;  // device ID, should be 0
  if(d15 != 0 || d1 != 0)
  {
    // Probably not wired, we might be missing one device at the end of the line
    raw_data = 0x0000; // return a known value to indicate the device is not connected
  }

  return raw_data;
}

float read_temperature_celsius(uint16_t temp_raw_data)
{
  int16_t t12 = (int16_t)(temp_raw_data >> 3);        // D14..D3, 12-bit two's complement
  if (t12 & 0x0800)
  {
    t12 |= (int16_t)0xF000;  // sign extension
  }

  float celsius_temp = t12 * 0.25f;
  return celsius_temp;
}

/**
 * @brief Checks in the raw data of the MAX6675 if the thermocouple is connected or not.
 *
 * @param raw_temp_data input raw data from the MAX6675 (16-bit)
 * @return true if the thermocouple is connected, false if it is open (not connected)
 */
bool temp_probe_connected(uint16_t raw_temp_data)
{
  uint8_t d2 = (raw_temp_data >> 2) & 0x01;  // Thermocouple open

  // From datasheet: "[...] it D2 is normally low and goes high when the thermocouple input is open."
  return d2 == 0; // if D2 is 0, the thermocouple is connected; if D2 is 1, the thermocouple is open
}

// ---------------------------------------------------------------------------
// setup / loop
// ---------------------------------------------------------------------------
void setup() {

  pinMode(PIN_BUTTON, INPUT); // external pull-up + RC debounce, no internal pull-up needed
  pinMode(POWER_ON_LED, OUTPUT);
  pinMode(STATUS_LED, OUTPUT);
  digitalWrite(POWER_ON_LED, HIGH);
  digitalWrite(STATUS_LED, LOW);

  // MAX6675: CS driven manually, SCK/MISO are configured by the SPI driver.
  pinMode(TEMP_PROBE_1_CS_PIN, OUTPUT);
  pinMode(TEMP_PROBE_2_CS_PIN, OUTPUT);
  digitalWrite(TEMP_PROBE_1_CS_PIN, HIGH);
  digitalWrite(TEMP_PROBE_2_CS_PIN, HIGH);

  Serial.begin(USB_BAUD);
  uint32_t t0 = millis();
  while (!Serial && millis() - t0 < 2000)
  {
    // wait for the USB host, but never block forever
  }

  spi_bus.begin();

  // HC-06 on Serial1 at its standard baud. AT config is attempted at every boot;
  // the module only answers while unpaired, otherwise we stay in data mode.
  configureHC06();

  Serial.println("[BOOT] Pico thermocouple + HC-06 logger ready");
  Serial1.println("[BOOT] Pico thermocouple + HC-05 logger ready");
}

void loop()
{
  // --- temperature sampling at 4 Hz (max rate of the MAX6675) ---
  static uint32_t lastRead = 0;
  uint32_t now = millis();

  // Will hold raw 16-bit frames from the MAX6675.
  static uint16_t temp_1_raw = 0;
  static uint16_t temp_2_raw = 0;

  static float temp_1_celsius = 0.0f;
  static float temp_2_celsius = 0.0f;

  // Smoothed out values for the two probes (stored as integer: Celsius * 100)
  uint16_t probe_1_smoothed = 0;
  uint16_t probe_2_smoothed = 0;


  if (now - lastRead >= READ_INTERVAL_MS)
  {
    lastRead = now;

    temp_1_raw = read_temperature_hex(TEMP_PROBE_1_CS_PIN);
    temp_2_raw = read_temperature_hex(TEMP_PROBE_2_CS_PIN);

    delayMicroseconds(200); // CS high briefly between frames (same held conversion)


    if(temp_1_raw != 0x0000 && !temp_probe_connected(temp_1_raw))
    {
      logBoth(String("TEMP1,") + String(now / 1000.0, 2) + ",PROBE_1_NOT_CONNECTED");
    }
    else
    {
      // Note: this will log a clean 0 if the MAX6675 is not connected at all (no one on the SPI bus) (raw=0x0000)
      temp_1_celsius = read_temperature_celsius(temp_1_raw);
      probe_1_smoothed = sliding_window_probe_1.smooth((uint16_t)(temp_1_celsius * 100)); // store as integer (Celsius * 100)
      char buffer[64];
      sprintf(buffer, "TEMP1,%lu,%.2f", now / 1000, probe_1_smoothed / 100.0);
      logBoth(buffer);
    }

    if(temp_2_raw != 0x0000 && !temp_probe_connected(temp_2_raw))
    {
      logBoth(String("TEMP2,") + String(now / 1000.0, 2) + ",PROBE_2_NOT_CONNECTED");
    }
    else
    {
      // Note: this will log a clean 0 if the MAX6675 is not connected at all (no one on the SPI bus) (raw=0x0000)
      temp_2_celsius = read_temperature_celsius(temp_2_raw);
      probe_2_smoothed = sliding_window_probe_2.smooth((uint16_t)(temp_2_celsius * 100)); // store as integer (Celsius * 100)

      char buffer[64];
      sprintf(buffer, "TEMP2,%lu,%.2f", now / 1000, probe_2_smoothed / 100.0);
      logBoth(buffer);
    }

    // Handle temperature samples for both probes and store them in the ring buffer.
    TemperatureSample probe_1_sample;
    probe_1_sample.corrected = probe_1_smoothed; // store the smoothed value for probe 1
    probe_1_sample.unfiltered = (uint16_t)(temp_1_celsius * 100); // store the raw value for probe 1

    TemperatureSample probe_2_sample;
    probe_2_sample.corrected = probe_2_smoothed; // store the smoothed value for probe 2
    probe_2_sample.unfiltered = (uint16_t)(temp_2_celsius * 100); // store the raw value for probe 2

    RingBufferSample ring_sample;
    ring_sample.index = ring_buffer_index; // increment the local sample index (wraps around at 65535)
    ring_sample.timestamp = (uint16_t)(now / 250); // store the timestamp in 1/4 second increments (4 Hz)
    ring_sample.probe_1 = probe_1_sample;
    ring_sample.probe_2 = probe_2_sample;

    if (ring_buffer.push(ring_sample) != RING_BUFFER_OK)
    {
      // logBoth(String("ERROR,RING_BUFFER_FULL,") + String(now / 1000.0, 2));
    }
    else
    {
      ring_buffer_index++; // increment the local sample index for the next sample
    }
  }

  // --- push button: fires once per press (RC hardware debounce + software check) ---
  static bool lastState = HIGH;
  bool state = digitalRead(PIN_BUTTON);
  if (lastState == HIGH && state == LOW)
  {
    delay(20);
    if (digitalRead(PIN_BUTTON) == LOW)
    {
      digitalWrite(STATUS_LED, HIGH); // toggle the onboard LED
      logBoth(String("EVENT,BUTTON,") + String(millis() / 1000.0, 2));
    }
  }
  else if (lastState == LOW && state == HIGH)
  {
    delay(20);
    if (digitalRead(PIN_BUTTON) == HIGH)
    {
      digitalWrite(STATUS_LED, LOW); // toggle the onboard LED
      logBoth(String("EVENT,BUTTON_RELEASE,") + String(millis() / 1000.0, 2));
    }
  }


  lastState = state;
}
