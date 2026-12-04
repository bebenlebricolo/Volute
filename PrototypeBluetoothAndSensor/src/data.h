#ifndef DATA_HEADER
#define DATA_HEADER

#include <stdint.h>

/**
 * @brief Temperature sample structure,
 *  holds both the corrected and uncorrected temperature readings for a single probe.
 */
struct TemperatureSample
{
  /**
   * @brief Corrected temperature in its final unit (Celsius/Fahrenheit) after calibration
   * correction and smoothing (if enabled)
   *
   * @note the MAX6675 chip reads from 0°C to 1024°C,
   *  (0°C being the 12-bit 0x0000 ; 1024/1023.75°C when all 12 bits are set to 1)
   *  so a 16-bit unsigned integer is more than enough to hold the corrected value.
   * We could compress the values to 9 bits and still measure from 0°C to 511°C with a resolution of 1°C,
   * but this is not enough to pack both corrected and raw measurements together neatly in a 16 bit word..
   */
  uint16_t corrected;
  uint16_t unfiltered; // Raw data - no smoothing or calibration applied
};

/**
 * @brief Ring buffer sample structure, holds a single sample of temperature readings
 *  for both probes, along with a timestamp and index.
 *
 * @note This structure can pack to a 12-byte structure (3 x 16-bit integers + 2 x TempSample (4 bytes each) = 12 bytes total).
 * This allows us to store 30 minutes worth of samples (7200 * 12 bytes = 86400 bytes) in RAM before offloading to flash storage.
 * We can also double the storage (1hour of free running samples) in 172800 bytes, which on the Pi Pico (RP2040) is worth
 * roughly 65% of the available RAM (264kB).
 * The remaining 35% can be used for other data structures and program code.
 */
struct RingBufferSample
{
  /**
   * @brief Ranges from 0 to 65535 (16-bit unsigned integer), wraps around when the buffer is full.
   *  This allows us to prevent the counter from wrapping around until reaching 4,5 hours worth of
   *  continuous sampling (highest refresh rate is 4 Hz, so 65536 / 4 = 16384 seconds = 4.55 hours).
   */
  uint16_t index;     // local sample index in the context of the ring buffer

  /**
   * @brief Encodes the timestamp of the sample in seconds since acquisition started (defaults to device boot).
   * 14-bits are enough to hold 16384 seconds = 4.55 hours, which is more than enough for the ring buffer size.
   * The next 2 bits are used to encode 1/4 second increments, allowing us to have a resolution of 0.25 seconds (4 Hz) for the timestamp.
   */
  uint16_t timestamp;
  TemperatureSample probe_1; // Corrected and uncorrected temperature readings for probe 1
  TemperatureSample probe_2; // Corrected and uncorrected temperature readings for probe 2
};


#endif // DATA_HEADER