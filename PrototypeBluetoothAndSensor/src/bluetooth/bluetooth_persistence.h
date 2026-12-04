#ifndef BLUETOOTH_PERSISTENCE_HEADER
#define BLUETOOTH_PERSISTENCE_HEADER

#include <cstdint>

/**
 * Prototype-grade one-slot persistent store, backed by the LAST 4KB sector of the RP2040 flash.
 *
 * Rationale: the HC-0x modules persist their own configuration in their internal EEPROM, but
 * the HC-06 has no query command (no AT+NAME? / AT+PIN? / AT+BAUD?): the only ways to know its
 * current baud rate are to probe it — or to remember it. The SPP driver caches through this
 * store "the last baud rate the module answered AT at", so a reboot finds it back without a
 * full scan.
 *
 * The record holds a single uint16 value guarded by a magic, a version and a CRC. The value is
 * opaque: callers give it their own meaning (the SPP driver stores a BluetoothSppBaudRates code
 * and validates it on load). Writes are deduplicated — a save with identical content is a no-op,
 * flash erase cycles are finite (~100k per sector).
 *
 * Note: this module is intentionally C-compatible in shape for the upcoming Volute port, where
 * the backend will be swapped for the final firmware's own persistent config storage. The
 * payload semantic and its validation stay in the caller.
 *
 * @note concurrency contract: cooperative use only, from a single execution context (no ISRs).
 */

/**
 * @brief Reads the persisted value.
 * @param[out] out_value persisted value (only meaningful when the function returns true)
 * @return true when the record is present, coherent and holds a known value
 */
bool ble_persist_load_u16(uint16_t * const out_value);

/**
 * @brief Persists the given value.
 * A save with identical content is a no-op (erase cycles are finite). Interrupts are disabled
 * for the erase+program window (a few tens of milliseconds).
 * @return true on success (or no-op), false when the bootrom lookup failed
 */
bool ble_persist_save_u16(uint16_t value);

#endif
