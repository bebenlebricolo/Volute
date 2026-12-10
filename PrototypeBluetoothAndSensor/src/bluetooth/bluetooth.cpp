#include "bluetooth.h"

// Pico-side persistent store (last flash sector) used to remember the last baud rate
// the HC-06 answered AT at — see bluetooth_persistence.h for the rationale.
#include "bluetooth_persistence.h"

// Specific to PlatformIO - Arduino implementation for now
#include <Arduino.h>

#include <string.h>
#include <stdio.h>

#define LOG_DEBUG_MSG (1)

#ifdef LOG_DEBUG_MSG
    #define DEBUG_LOG_BUF_SIZE (64U)
    #define DEBUG_LOG(MSG) Serial.println(MSG)
#else
    #define DEBUG_LOG(MSG) // no op
#endif
// #define DEBUG_SKIP_PERSISTENCE (1)


#define UART_AT_CMD_MAX_SIZE (32U)

// DISCLAIMER/Note: this implementation lives in a mixed world between the Arduino framework and the
// unavailability of the PICO C/C++ SDK within PlatformIO.
// The decision here is to provide an async-oriented bluetooth header (bluetooth.h) while keeping
// hard links in this very implementation (bluetooth.cpp).
//
// When the prototype is mature enough, this can then be ported and partially reimplemented to consume
// the PICO SDK hardware libraries rather than Arduino and move out of PlatformIO completely.
//
// With this approach, the outer surface of the bluetooth driver will remain the same in user land and the logic
// can be ported almost 1:1

// ---------------------------------------------------------------------------
// File-local helpers: forward declarations
// ---------------------------------------------------------------------------
// Prototypes are gathered here, grouped by concern, so the definitions below can be
// read as a narrative (shared plumbing first, then the per-module flows) and reordered
// freely without any "who is declared first" constraint.
// The documentation lives with the definitions, not here.

// ##################################################################################################
// --- HC-0x shared plumbing (AT transport, readiness probe, STATE pin, baud conversion) ---
// ##################################################################################################

static void spp_refresh_status(void);
static BluetoothError hc_0x_send_at_cmd(const char* src_cmd,
                                        const uint8_t src_length,
                                        uint32_t timeout_ms,
                                        /* out */ char * const response_buffer,
                                        /* out */ uint8_t * const out_buf_length,
                                        /* out */ uint16_t * const total_bytes_received);
static BluetoothError hc_0x_check_at_mode_ok(bool needs_termination);
static BluetoothConnectionState hc_0x_probe_state_pin(int8_t state_pin);
static bool hc_0x_baud_to_rate(BluetoothSppBaudRates baud, uint32_t * const out_baud);

// ##################################################################################################
// --- HC-06 (no command termination, no AT queries: write-only configuration) ---
// ##################################################################################################

static BluetoothConnectionState hc_06_probe_connection(void);
static BluetoothError hc_06_apply_config(const char* ble_name, const char* ble_pin);
static BluetoothError hc_06_set_baud(BluetoothSppBaudRates uart_baud);
static BluetoothError hc_06_configure_found(BluetoothSppBaudRates uart_baud,
                                            BluetoothSppBaudRates probe_baud,
                                            const char* ble_name,
                                            const char* ble_pin);
static BluetoothError init_hc_06(BluetoothSppBaudRates init_baud,
                                 BluetoothSppBaudRates uart_baud,
                                 const char* ble_name,
                                 const char* ble_pin,
                                 int8_t state_pin);

// ##################################################################################################
// --- HC-05 ("\r\n" terminated commands, AT queries available, EN power-enable pin) ---
// ##################################################################################################

static bool hc_05_response_has_name(const char* response, uint8_t response_length, const char* name);
static bool hc_05_response_has_uart(const char* response, uint8_t response_length, uint32_t baud_rate);
static void hc_05_power_on(int8_t en_pin);
static void hc_05_power_cycle(int8_t en_pin);
static BluetoothError hc_05_apply_config(const char* ble_name, const char* ble_pin, uint32_t data_baud, bool * const config_changed);
static BluetoothError hc_05_configure_found(BluetoothSppBaudRates data_baud,
                                            BluetoothSppBaudRates probe_baud,
                                            const char* ble_name,
                                            const char* ble_pin,
                                            int8_t en_pin);
static BluetoothError init_hc_05(BluetoothSppBaudRates config_baud,
                                 BluetoothSppBaudRates data_baud,
                                 const char* ble_name,
                                 const char* ble_pin,
                                 int8_t en_pin,
                                 int8_t state_pin);

// ##################################################################################################
// ##################################################################################################
// ##################################################################################################

struct SppInternalState
{
    BluetoothStatus status = BluetoothStatus::BLE_STATUS_NOT_INITIALIZED;
    struct
    {
        uint16_t capacity = 0;  // Amount of data the transfer holds; 0 = no transfer armed
        uint16_t cursor = 0;    // Send position: data before it was already handed over to the core TX buffer
        // Capacity of the core UART TX buffer, captured once at init (availableForWrite() on an
        // empty line). availableForWrite() == tx_core_capacity means the core buffer has fully
        // drained: the last queued byte left the software side (hardware FIFO excepted).
        uint16_t core_capacity = 0;
        uint8_t buffer[BLE_MAX_TX_BUFFER_SIZE] = {0};
    } tx;

    struct
    {
        uint16_t capacity = 0;      // Amount of data currently held in the buffer
        uint16_t cursor = 0;        // Read position: data before it was already handed over to the application
        bool overflowed = false;    // Some bytes were discarded because the buffer was full (see get_new_data_length)
        uint8_t buffer[BLE_MAX_RX_BUFFER_SIZE] = {0};
    } rx;
} spp_status;


BluetoothSppDevice::BluetoothSppDevice()
{
}

BluetoothSppDevice::BluetoothSppDevice(BluetoothSppBaudRates p_uart_baud)
{
    uart_config.baud_rate = p_uart_baud;
}

/**
 * @brief static lookup table for HC_06 available UART baud rates
 * @note BAUD enum values are laid out from 1 to 0xC, this is "quite" handy to convert
 * a standard Baud rate using the indices : LUT[ENUM - 1] => uint32_t baud rate.
 */
static uint32_t HC_06_BAUDS_LUT[] = {
 1200,      // BLE_SPP_BAUD_1200
 2400,      // BLE_SPP_BAUD_2400
 4800,      // BLE_SPP_BAUD_4800
 9600,      // BLE_SPP_BAUD_9600
 19200,     // BLE_SPP_BAUD_19200
 38400,     // BLE_SPP_BAUD_38400
 57600,     // BLE_SPP_BAUD_57600
 115200,    // BLE_SPP_BAUD_115200
 230400,    // BLE_SPP_BAUD_230400
 460800,    // BLE_SPP_BAUD_460800
 921600,    // BLE_SPP_BAUD_921600
 1382400    // BLE_SPP_BAUD_1382400
};

// ---------------------------------------------------------------------------
// HC-06 AT configuration (standard channel: 9600 bauds, "\r\n" terminated)
// ---------------------------------------------------------------------------

// Send one AT command and collect the answer (stops on a short silence after
// the last received byte — the HC-06 answers e.g. "OKsetname", not a fixed suffix).
bool bluetooth_error_to_string(BluetoothError error, const char ** string)
{
    bool success = true;

    switch (error)
    {
    case BluetoothError::BLE_ERROR_OK:
        *string = "BLE_ERROR_OK";
        break;

    case BluetoothError::BLE_ERROR_ARG:
        *string = "BLE_ERROR_ARG";
        break;

    case BluetoothError::BLE_ERROR_INVALID_STATE:
        *string = "BLE_ERROR_INVALID_STATE";
        break;

    case BluetoothError::BLE_ERROR_NOT_INITIALIZED:
        *string = "BLE_ERROR_NOT_INITIALIZED";
        break;

    case BluetoothError::BLE_ERROR_FAILED:
        *string = "BLE_ERROR_FAILED";
        break;

    case BluetoothError::BLE_ERROR_CMD_TIMEOUT:
        *string = "BLE_ERROR_CMD_TIMEOUT";
        break;

    case BluetoothError::BLE_ERROR_OVERFLOW:
        *string = "BLE_ERROR_OVERFLOW";
        break;

    case BluetoothError::BLE_ERROR_BUSY:
        *string = "BLE_ERROR_BUSY";
        break;

    default:
        success = false;
        break;
    }

    return success;
}


/**
 * @brief Sends one "AT" command to the connected HC-O5 or 06 device
 * It'll send a single AT command and listen for the response, synchronously (meaning BLOCKING).
 * If incoming response is longer than the provided output buffer, additional bytes are consumed and discarded.
 * Note: this is an internal method and should only be called after initialization is successful.
 *
 * When this function completes successfully, the BluetoothDevice can be considered configured and ready to
 * read/write data.
 *
 * @param[in]       src_cmd source command text buffer
 * @param[in]       src_length source buffer length
 * @param[in]       timeout_ms busy wait timeout in milliseconds
 * @param[out]      response_buffer pointer to the output buffer (must be preallocated with sufficient size)
 * @param[in,out]   out_buf_length This is a two-mode data
 *      => [in] : sets the max length of the output buffer
 *      => [out] : gives the number of bytes copied to the buffer when reading back incoming data
 * @param[out]      total_bytes_received gives the total amount of bytes received.
 *      If this amount is bigger than the output buffer capacity, it means we only have a partial response (truncated).
 * @note HC-05 and HC-06 implement different variants of the AT mode.
 * HC-06 doesn't handle command termination characters (\r\n).
 * HC-05 expects \r\n to be present at end of a line ; be sure to insert those in the command buffer.
 */
static BluetoothError hc_0x_send_at_cmd(const char* src_cmd,
                             const uint8_t src_length,
                             uint32_t timeout_ms,
                             /* out */ char * const response_buffer,
                             /* out */ uint8_t * const out_buf_length,
                             /* out */ uint16_t * const total_bytes_received)
{
    // Note: because the AT commands are sent during the initialisation, we skip the
    // status check (upon completion, we'll switch to the "READY" state.)

    // Discard RX buffer
    while (Serial1.available())
    {
        (void) Serial1.read();
    }

    // Send the full command in one go.
    size_t sent_bytes = Serial1.write(src_cmd, src_length);
    if(src_length != sent_bytes)
    {
        // Maybe the UART configuration is not right ?
        (void) sent_bytes; // Maybe find a meaningful way to use this sent_bytes ?
    }

    uint32_t start = millis();
    uint32_t lastByte = start;

    uint16_t received_bytes = 0U;

    // May break before the end of the response if the response_buffer is too short
    while (millis() - start < timeout_ms)
    {
        if (Serial1.available())
        {
            char received_char = (char)Serial1.read();

            // Only take the received byte if buffer still has capacity
            // Note: this could be "improved" by storing the leftover data in a small local buffer and
            // reading from it right after the data has been transferred
            if(received_bytes < *out_buf_length)
            {
                *(response_buffer + received_bytes) = received_char;
            }

            received_bytes++;
            lastByte = millis();
        }
        else if (received_bytes > 0 && millis() - lastByte > 150)
        {
            break; // response complete: silence after the last byte
        }
    }

    BluetoothError status = BluetoothError::BLE_ERROR_OK;
    *total_bytes_received = received_bytes;

    // Check if we're in a timeout situation: a timeout only means "nobody answered" when
    // nothing was received — a (possibly late) response that did arrive is kept, the caller
    // validates its content (e.g. the "OK" prefix).
    uint32_t total_duration = millis() - start;
    if((total_duration >= timeout_ms) && (received_bytes == 0U))
    {
        status = BluetoothError::BLE_ERROR_CMD_TIMEOUT;
    }

    // Check if there were a buffer overrun (we discarded some received bytes)
    if(received_bytes > *out_buf_length)
    {
        // This will mask the CMD_TIMEOUT in case we have a partial read AND a timeout
        // => we can still use the available data, even if the timeout occurred later in the read.
        // Note: Do not update out_buf_length : total length means the buffer is full.
        status = BluetoothError::BLE_ERROR_OVERFLOW;
    }
    else
    {
        *out_buf_length = received_bytes;
    }

    return status;
}

/**
 * @brief checks that the HC-0x device is ready to enter AT commands mode.
 * This can serve as a basic communication check (is there someone listening ? Are you ready ?)
 * @note HC-05 and HC-06 implement different variants of the AT mode.
 * HC-06 doesn't handle command termination characters (\r\n).
 * HC-05 expects \r\n to be present at end of a line ; be sure to insert those in the command buffer.
 * @return BluetoothError
 *  - BLE_ERROR_OK : Device is ready and UART communication works.
 *  - BLE_ERROR_CMD_TIMEOUT : device is unreachable on the UART bus. This can be a faulty hardware connection, missing device
 *    or the device is already up and connected/paired to a Bluetooth master. (This is a common behavior for HC-0x devices).
 */
static BluetoothError hc_0x_check_at_mode_ok(bool needs_termination)
{
    const uint8_t CMD_SIZE = UART_AT_CMD_MAX_SIZE;
    char cmd_buffer[CMD_SIZE] = {0};
    uint8_t cmd_buffer_length = CMD_SIZE;

    // Depends on the variant (HC-05/HC-06)
    // HC-06 does not need line termination.
    if(true == needs_termination)
    {
        cmd_buffer_length = snprintf(cmd_buffer, CMD_SIZE, "AT%s", BLE_HC_05_UART_EOL);
    }
    else
    {
        cmd_buffer_length = snprintf(cmd_buffer, CMD_SIZE, "AT");
    }

    #ifdef LOG_DEBUG_MSG
    char log_msg[DEBUG_LOG_BUF_SIZE] = {0};
    snprintf(log_msg, DEBUG_LOG_BUF_SIZE, "[BT] Sending command: %s", cmd_buffer);
    DEBUG_LOG( log_msg );
    #endif

    const uint8_t RESP_BUF_SIZE = UART_AT_CMD_MAX_SIZE;
    char resp_buffer[RESP_BUF_SIZE] = {0};

    uint8_t resp_buf_size = RESP_BUF_SIZE;
    uint16_t total_bytes = 0U;
    BluetoothError error = hc_0x_send_at_cmd(cmd_buffer,
                                             cmd_buffer_length,
                                             BLE_UART_TX_TIMEOUT_MS,
                                             resp_buffer,
                                             &resp_buf_size,
                                             &total_bytes);

    #ifdef LOG_DEBUG_MSG
    snprintf(log_msg, DEBUG_LOG_BUF_SIZE, "[BT] Received: %s", resp_buffer);
    DEBUG_LOG( log_msg );
    #endif

    // Check timeout and received data.
    // A timeout here can either indicate that the BLE device is completely unreachable
    // on the UART, or that it's already paired and won't answer AT commands until bluetooth master cuts the connection.
    if(error != BluetoothError::BLE_ERROR_OK)
    {
        if(error == BluetoothError::BLE_ERROR_CMD_TIMEOUT && total_bytes == 0)
        {
            return BluetoothError::BLE_ERROR_CMD_TIMEOUT;
        }
        return error;
    }

    // The 2 first characters should contain the "OK" response.
    int start = memcmp(resp_buffer, "OK", 2U);
    if(start != 0)
    {
        #ifdef LOG_DEBUG_MSG
        snprintf(log_msg, DEBUG_LOG_BUF_SIZE, "[BT] No OK response found");
        DEBUG_LOG( log_msg );
        #endif

        return BluetoothError::BLE_ERROR_FAILED;
    }

    return error;
}

/**
 * @brief Reads the HC-0x STATE pin (broken out on HC-05 boards, unpopulated pad on some HC-06 boards).
 * @param[in] state_pin GPIO pin wired to the module STATE pin (-1 = not wired)
 * @return BLE_CONNECTED when a client is currently connected, BLE_UNCONNECTED otherwise,
 *  BLE_CONNECTION_UNKNOWN when the pin is not wired
 */
static BluetoothConnectionState hc_0x_probe_state_pin(int8_t state_pin)
{
    if(state_pin < 0)
    {
        return BLE_CONNECTION_UNKNOWN;
    }

    return (HIGH == digitalRead(state_pin)) ? BLE_CONNECTED : BLE_UNCONNECTED;
}

/**
 * @brief Probes the HC-06 connection state in pure software (no STATE pin available).
 * An unpaired HC-06 always answers "OK" to a bare "AT" command, even in data mode;
 * once paired and connected, it forwards the bytes to the Bluetooth peer instead
 * and stays silent. The probe uses the CURRENT Serial1 baud rate.
 * @note while connected, the probe bytes are forwarded to the peer (small noise on the SPP channel);
 * this probe is BLOCKING and may last up to BLE_UART_TX_TIMEOUT_MS when the module is connected.
 * @note cannot distinguish "connected" from "unreachable" (absent/faulty module): both stay silent,
 * reported as connected.
 * @return BLE_CONNECTED when no answer, BLE_UNCONNECTED on "OK", BLE_CONNECTION_UNKNOWN on garbage
 */
static BluetoothConnectionState hc_06_probe_connection(void)
{
    BluetoothError at_mode_switch_error = hc_0x_check_at_mode_ok(false);
    switch(at_mode_switch_error)
    {
        case BluetoothError::BLE_ERROR_OK:
            // "AT" answered with "OK": the module is free to talk AT commands, no peer connected.
            return BLE_UNCONNECTED;

        case BluetoothError::BLE_ERROR_CMD_TIMEOUT:
            // Silence: the probe bytes were most likely forwarded to the Bluetooth peer.
            return BLE_CONNECTED;

        default:
            // Garbage on the line (partial answer, overflow, ...): cannot tell.
            return BLE_CONNECTION_UNKNOWN;
    }
}

/**
 * @brief Converts a BluetoothSppBaudRates enum value into its physical UART baud rate.
 * @note HC_06_BAUDS_LUT indices are aligned with the BluetoothSppBaudRates enum values (1 to 0xC).
 * @param[in] baud enum value to convert
 * @param[out] out_baud converted baud rate (only meaningful when the function returns true)
 * @return true if the enum value is a valid/known baud rate
 */
static bool hc_0x_baud_to_rate(BluetoothSppBaudRates baud, uint32_t * const out_baud)
{
    if((baud < BLE_SPP_BAUD_1200) || (baud > BLE_SPP_BAUD_1382400))
    {
        return false;
    }

    *out_baud = HC_06_BAUDS_LUT[baud - 1U];
    return true;
}

/**
 * @brief Applies the name and pin code configuration to the HC-06 at the CURRENT Serial1 baud rate.
 * Note: this is an internal helper, only to be called once the module answered a probe (AT mode reached).
 * Note: the configuration is idempotent — re-applying the same values on an already configured
 * module is harmless, which lets the recovery flow run it on every boot.
 */
static BluetoothError hc_06_apply_config(const char* ble_name, const char* ble_pin)
{
    const uint8_t CMD_SIZE = 32U + 8U; // 8U is AT+NAME length, so that the BLE name still holds in 32 chars
    char cmd[CMD_SIZE] = {0};
    uint8_t cmd_length = 0; // Real command length when something is sent.

    // Reuse the same command buffer and add a response buffer.
    const uint8_t RES_BUF_SIZE = 64U;
    char response_buffer[RES_BUF_SIZE] = {0};
    uint8_t res_buf_length = RES_BUF_SIZE;
    uint16_t total_bytes = 0U;

    // Set new name of the device after its boot.
    // AT+NAME + <Name>
    cmd_length = snprintf(cmd, CMD_SIZE, "AT+NAME%s", ble_name); // no +1 -> no null character sent.
    BluetoothError error = hc_0x_send_at_cmd(cmd, cmd_length, BLE_UART_TX_TIMEOUT_MS, response_buffer, &res_buf_length, &total_bytes);

    // Maybe some overrun ? Or no-one at the other end ?
    if(error != BluetoothError::BLE_ERROR_OK)
    {
        // TBD
        return error;
    }

    // The module answers "OKsetname" on success, "ERROR" otherwise: validate the content,
    // not only the transport.
    if((res_buf_length < 9U) || (memcmp(response_buffer, "OKsetname", 9U) != 0))
    {
        return BluetoothError::BLE_ERROR_FAILED;
    }

    // Set device PIN CODE
    // Reset buffer length (indicates full capacity)
    res_buf_length = RES_BUF_SIZE;
    memset(response_buffer, 0, RES_BUF_SIZE);

    // AT+PIN + <Pincode>
    // Note: snprintf returns the length of the content excluding the trailing \0
    // (which we don't want to send as part of the AT commands) -> that's why cmd_length is not incremented.
    cmd_length = snprintf(cmd, CMD_SIZE, "AT+PIN%s", ble_pin);
    error = hc_0x_send_at_cmd(cmd, cmd_length, BLE_UART_TX_TIMEOUT_MS, response_buffer, &res_buf_length, &total_bytes);

    // Maybe some overrun ? Or no-one at the other end ?
    if(error != BluetoothError::BLE_ERROR_OK)
    {
        // TBD
        return error;
    }

    // Same: "OKsetPIN" expected.
    if((res_buf_length < 8U) || (memcmp(response_buffer, "OKsetPIN", 8U) != 0))
    {
        return BluetoothError::BLE_ERROR_FAILED;
    }

    // Serial.println("[BT] HC-06 configured");
    return error;
}

/**
 * @brief Changes the HC-06 UART baud rate (persistent in the module) and switches the Pico UART
 * to the very same rate right after. Must be called while the module answers AT commands at the
 * current Serial1 baud rate (the module replies at the current rate, then switches).
 *
 * @param[in] uart_baud target baud rate
 * @return BluetoothError
 */
static BluetoothError hc_06_set_baud(BluetoothSppBaudRates uart_baud)
{
    const uint8_t CMD_SIZE = 16U;
    char cmd[CMD_SIZE] = {0};
    uint8_t cmd_length = 0; // Real command length when something is sent.

    const uint8_t RES_BUF_SIZE = 64U;
    char response_buffer[RES_BUF_SIZE] = {0};
    uint8_t res_buf_length = RES_BUF_SIZE;
    uint16_t total_bytes = 0U;

    // AT+BAUD + <baudrate code (1-C)>
    cmd_length = snprintf(cmd, CMD_SIZE, "AT+BAUD%X", uart_baud); // no +1 -> no null character sent.
    BluetoothError error = hc_0x_send_at_cmd(cmd, cmd_length, BLE_UART_TX_TIMEOUT_MS, response_buffer, &res_buf_length, &total_bytes);

    // Maybe some overrun ? Or no-one at the other end ?
    if(error != BluetoothError::BLE_ERROR_OK)
    {
        // TBD
        return error;
    }

    // Now we need to permanently change the baudrate for the rest of the communication.
    uint32_t new_baud = 0;
    if(false == hc_0x_baud_to_rate(uart_baud, &new_baud))
    {
        return BluetoothError::BLE_ERROR_ARG;
    }
    Serial1.end();
    Serial1.begin(new_baud);

    return error;
}

/**
 * @brief Configures a module that just answered AT at probe_baud, and moves it to the
 * target baud rate. Persists the baud rate the module last talked at, so the next boot
 * finds it without scanning (the HC-06 has no query command to re-discover it).
 * Note: this is an internal helper, only called once the module answered a probe.
 *
 * @param[in] uart_baud target baud rate for normal communication
 * @param[in] probe_baud baud rate kind the module answered AT at
 * @param[in] ble_name bluetooth device endpoint name after configuration
 * @param[in] ble_pin bluetooth classic pin code (usually 4 digits)
 * @return BluetoothError
 */
static BluetoothError hc_06_configure_found(BluetoothSppBaudRates uart_baud,
                                            BluetoothSppBaudRates probe_baud,
                                            const char* ble_name,
                                            const char* ble_pin)
{
    BluetoothError error = hc_06_apply_config(ble_name, ble_pin);
    if((error != BluetoothError::BLE_ERROR_OK)
    && (error != BluetoothError::BLE_ERROR_OVERFLOW))
    {
        // The module still talks at probe_baud: remember that, not the target.
        (void)ble_persist_save_u16((uint16_t)probe_baud);
        return error;
    }

    if(probe_baud != uart_baud)
    {
        error = hc_06_set_baud(uart_baud);
        if((error != BluetoothError::BLE_ERROR_OK)
        && (error != BluetoothError::BLE_ERROR_OVERFLOW))
        {
            // Baud change failed: the module still runs at probe_baud.
            (void)ble_persist_save_u16((uint16_t)probe_baud);
            return error;
        }
    }

    // Module configured (and, when needed, moved): it now runs at the target baud rate.
    (void)ble_persist_save_u16((uint16_t)uart_baud);
    return error;
}

/**
 * @brief HC-06 only: AT commands are accepted while the module is unpaired, at its
 * standard 9600 bauds. If it does not answer AT, it is most likely already
 * paired/connected — in that case we just stay in data mode.
 *
 * Recovery flow: we cannot power-cycle the module and there is no way to know whether it was
 * restarted since the last configuration. The module persists its configuration (name, pin
 * code, baud rate) across reboots, and the driver persists on the Pico side the last baud
 * rate the module answered AT at (see ble_persist_load/save — the HC-06 has no query
 * command to re-discover its baud rate). The flow first reads the STATE pad when wired:
 * a connected module is already paired — bypass the whole AT flow (probing it would only
 * forward "AT" noise to the BT peer's terminal). Otherwise it probes, in order:
 *  1. the target baud rate — module already configured by us (or a fresh module whose
 *     factory baud happens to be the target): re-apply name/pin (idempotent), done.
 *  2. the persisted baud rate — last baud rate the module was known to talk at.
 *  3. the default/factory baud rate — fresh or externally reset module.
 *  4. every supported baud rate (full scan) — module possibly reconfigured by a third party.
 *     Skipped when the STATE pad confirms a connection, or when a baud rate was already
 *     persisted: a paired module stays silent at every baud rate, and a module we configured
 *     ourselves answers at the persisted/target baud — the scan would only burn ~10 s of
 *     boot time. (Recovery from a third-party reconfiguration then needs a module reset.)
 * If nothing answers, the module is most likely already paired: it then ignores AT commands
 * and runs at its configured baud rate — the persisted one when known, the target otherwise
 * — so we stay in data mode there and return OK. (With a *trusted* STATE pad, "silent AND
 * not connected" could be reported as FAILED — a genuinely unreachable module — but the pad
 * is hand-soldered on this prototype and easy to miswire, so the fallback stays permissive:
 * the driver remains READY and logs flow as soon as a client connects. The boot log reports
 * the raw STATE level, see setup() in main.cpp.)
 *
 * @param[in] init_baud : UART baud rate used for configuration (usually 9600)
 * @param[in] uart_baud : UART baud rate used for normal communication (Bluetooth RX/TX)
 * @param[in] ble_name : bluetooth device endpoint name after configuration
 * @param[in] ble_pin : bluetooth classic pin code (usually 4 digits)
 * @param[in] state_pin : GPIO pin wired to the HC-06 STATE pad (-1 = not populated/wired:
 *                  the "assume paired" fallback keeps all its uncertainty)
 * @return BluetoothError
 *  - BLE_ERROR_OK : initialisation is successful
 *  - TBD (error modes)
 */
static BluetoothError init_hc_06(BluetoothSppBaudRates init_baud,
                                 BluetoothSppBaudRates uart_baud,
                                 const char* ble_name,
                                 const char* ble_pin,
                                 int8_t state_pin)
{
    uint32_t init_baud_rate = 0;
    uint32_t uart_baud_rate = 0;

    // Reject invalid baud rate kinds before touching the UART.
    if((false == hc_0x_baud_to_rate(init_baud, &init_baud_rate))
    || (false == hc_0x_baud_to_rate(uart_baud, &uart_baud_rate)))
    {
        return BluetoothError::BLE_ERROR_ARG;
    }

    // Pin setup (application-provided wiring, see the BluetoothSppDevice configuration).
    if(state_pin >= 0)
    {
        // INPUT_PULLDOWN: if the module's STATE pad is not actually wired (stock HC-06), the pin
        // reads LOW ("unconnected") instead of floating.
        pinMode(state_pin, INPUT_PULLDOWN);
    }

    delay(BLE_HC_OX_BOOT_TIME_MS); // let the module(s) boot (only meaningful after an actual power cycle)

    // Load the last baud rate the module answered AT at (Pico-side cache, see
    // bluetooth_persistence). Defaults to the target when nothing valid is stored.
    BluetoothSppBaudRates persisted_baud = uart_baud;
    bool has_persisted = false;
    uint32_t persisted_baud_rate = 0;
    uint16_t persisted_code = 0;
    if(true == ble_persist_load_u16(&persisted_code))
    {
        // Keep the record only when its value decodes to a known baud rate kind
        // (the semantic of the stored value belongs to this driver, not the store).
        has_persisted = hc_0x_baud_to_rate((BluetoothSppBaudRates)persisted_code, &persisted_baud_rate);
        if(true == has_persisted)
        {
            persisted_baud = (BluetoothSppBaudRates)persisted_code;
        }
    }

    // ##################################################
    // 0) STATE pad FIRST: a connected (paired) module forwards UART bytes to its BT peer and
    //    ignores AT commands — probing it would only push "AT" noise onto the peer's terminal.
    //    Bypass the whole AT flow when the pad reads connected.
    // ##################################################
    if((state_pin >= 0) && (BLE_CONNECTED == hc_0x_probe_state_pin(state_pin)))
    {
        Serial1.begin(has_persisted ? persisted_baud_rate : uart_baud_rate);
        return BluetoothError::BLE_ERROR_OK; // already paired: stay in data mode, nothing to configure
    }

    // ##################################################
    // 1) Probe at the target baud rate
    // ##################################################
    Serial1.begin(uart_baud_rate);
    BluetoothError error = hc_0x_check_at_mode_ok(false);
    if (error == BluetoothError::BLE_ERROR_OK)
    {
        return hc_06_configure_found(uart_baud, uart_baud, ble_name, ble_pin);
    }

    // ##################################################
    // 2) Probe at the persisted baud rate (last known working one)
    // ##################################################
    if(has_persisted && (persisted_baud != uart_baud))
    {
        Serial1.end();
        Serial1.begin(persisted_baud_rate);
        error = hc_0x_check_at_mode_ok(false);
        if (error == BluetoothError::BLE_ERROR_OK)
        {
            return hc_06_configure_found(uart_baud, persisted_baud, ble_name, ble_pin);
        }
    }

    // ##################################################
    // 3) Probe at the default/factory baud rate
    // ##################################################
    if((uart_baud != init_baud) && (persisted_baud != init_baud))
    {
        Serial1.end();
        Serial1.begin(init_baud_rate);
        error = hc_0x_check_at_mode_ok(false);
        if (error == BluetoothError::BLE_ERROR_OK)
        {
            return hc_06_configure_found(uart_baud, init_baud, ble_name, ble_pin);
        }
    }

    // ##################################################
    // 4) Full baud rate scan (module possibly reconfigured by a third party).
    //    Skipped when the STATE pad confirms a connection (paired module is silent at every
    //    baud) or when a baud rate was already persisted (module configured by us answers at
    //    the persisted/target baud): the scan would only waste ~10 s of boot time.
    // ##################################################
    bool state_connected = (state_pin >= 0) && (BLE_CONNECTED == hc_0x_probe_state_pin(state_pin));

    if((false == state_connected) && (false == has_persisted))
    {
        for(uint8_t i = 0U; i < (sizeof(HC_06_BAUDS_LUT) / sizeof(HC_06_BAUDS_LUT[0])); i++)
        {
            BluetoothSppBaudRates scan_baud = (BluetoothSppBaudRates)(i + 1U);

            // Baud rates already probed above: do not pay their timeouts twice.
            if((scan_baud == uart_baud) || (scan_baud == init_baud)
            || (has_persisted && (scan_baud == persisted_baud)))
            {
                continue;
            }

            Serial1.end();
            Serial1.begin(HC_06_BAUDS_LUT[i]);
            if (hc_0x_check_at_mode_ok(false) == BluetoothError::BLE_ERROR_OK)
            {
                // Module found at an unexpected baud rate: full configuration, then baud change.
                return hc_06_configure_found(uart_baud, scan_baud, ble_name, ble_pin);
            }
        }
    }

    // Probably an already paired device (or absent ?) there is no mean to test it here...
    // If a device is already paired and listening to it; it'll receive the AT command... on the Bluetooth SPP terminal !
    // It may indicate to the listener that the Pico might have rebooted and tries to init the Bluetooth device anyway...
    //
    // Nobody answered at any probed baud rate.
    // A paired HC-06 ignores AT commands and runs at its configured baud rate: the persisted
    // one when known (best guess), the target otherwise.
    Serial1.end();
    Serial1.begin(has_persisted ? persisted_baud_rate : uart_baud_rate);

    // Nobody answered at any probed baud rate: the module is most likely already paired and
    // simply not answering AT (a paired HC-06 forwards/discards them). Stay in data mode at
    // the persisted baud when known, the target otherwise — permissive fallback: the driver
    // stays READY and logs flow as soon as a BT client connects. (A trusted STATE pad reading
    // LOW here would mean a genuinely unreachable module; on this prototype the hand-soldered
    // pad is not trusted enough to brick the driver over it — the raw level is logged at boot.)
    return BluetoothError::BLE_ERROR_OK;
}

/**
 * @brief Checks whether an AT+NAME? response carries the exact given name.
 * The HC-05 answers +NAME:"<name>"\r\nOK\r\n to the AT+NAME? query.
 *
 * @param[in] response response buffer (NOT null-terminated, only response_length bytes are valid)
 * @param[in] response_length number of valid bytes in the response buffer
 * @param[in] name expected device name (null-terminated)
 * @return true if the response carries the exact same name
 */
static bool hc_05_response_has_name(const char* response, uint8_t response_length, const char* name)
{
    static const char NAME_PREFIX[] = "+NAME:\"";
    const uint16_t prefix_length = (uint16_t)(sizeof(NAME_PREFIX) - 1U);

    for (uint16_t i = 0; (uint16_t)(i + prefix_length) <= response_length; i++)
    {
        if (memcmp(response + i, NAME_PREFIX, prefix_length) != 0)
        {
            continue;
        }

        // Prefix found at offset i: compare the name right after it.
        uint16_t j = 0U;
        while ((name[j] != '\0')
            && ((i + prefix_length + j) < response_length)
            && (response[i + prefix_length + j] == name[j]))
        {
            j++;
        }

        // Full match: name spelled out and terminated by the closing quote.
        if ((name[j] == '\0')
        && ((i + prefix_length + j) < response_length)
        && (response[i + prefix_length + j] == '"'))
        {
            return true;
        }
    }

    return false;
}

/**
 * @brief Checks whether an AT+UART? response carries the given baud rate.
 * The HC-05 answers +UART:<baud>,<stop>,<parity>\r\nOK\r\n (e.g. +UART:9600,0,0).
 *
 * @param[in] response response buffer (NOT null-terminated, only response_length bytes are valid)
 * @param[in] response_length number of valid bytes in the response buffer
 * @param[in] baud_rate expected data baud rate
 * @return true if the response carries the exact same baud rate
 */
static bool hc_05_response_has_uart(const char* response, uint8_t response_length, uint32_t baud_rate)
{
    static const char UART_PREFIX[] = "+UART:";
    const uint16_t prefix_length = (uint16_t)(sizeof(UART_PREFIX) - 1U);

    for (uint16_t i = 0; (uint16_t)(i + prefix_length) <= response_length; i++)
    {
        if (memcmp(response + i, UART_PREFIX, prefix_length) != 0)
        {
            continue;
        }

        // Prefix found at offset i: parse the baud rate digits right after it.
        uint32_t parsed_baud = 0U;
        uint16_t j = 0U;
        while (((i + prefix_length + j) < response_length)
        && (response[i + prefix_length + j] >= '0')
        && (response[i + prefix_length + j] <= '9'))
        {
            parsed_baud = (parsed_baud * 10U) + (uint32_t)(response[i + prefix_length + j] - '0');
            j++;
        }

        // Full match: the parsed baud rate equals the expected one.
        if ((j > 0U) && (parsed_baud == baud_rate))
        {
            return true;
        }
    }

    return false;
}

/**
 * @brief Powers the HC-05 module ON through its EN pin and waits for it to settle.
 * The EN pin is the internal regulator ENABLE (silkscreen "EN", not "KEY"): HIGH = powered,
 * LOW = powered OFF. The pin is driven HIGH here; afterwards it is only ever pulsed LOW by an
 * explicit power cycle (hc_05_power_cycle / force_reboot) — on this module it is not an
 * AT-mode switch (AT mode is entered externally, onboard button held at power-up, at the
 * fixed 38400 bauds).
 * @param[in] en_pin GPIO pin wired to the HC-05 EN pin (-1 = not wired: no-op)
 */
static void hc_05_power_on(int8_t en_pin)
{
    if(en_pin < 0)
    {
        return;
    }

    pinMode(en_pin, OUTPUT);
    digitalWrite(en_pin, HIGH); // EN high = regulator on.
    delay(BLE_HC_05_EN_SETTLE_MS);
}

/**
 * @brief Power-cycles the HC-05 module through its EN pin: LOW for BLE_HC_05_EN_OFF_MS
 * (regulator off, capacitors discharged), then HIGH again + settle time. This is the ONLY
 * place where the EN pin is driven LOW on purpose.
 * @param[in] en_pin GPIO pin wired to the HC-05 EN pin (-1 = not wired: no-op)
 */
static void hc_05_power_cycle(int8_t en_pin)
{
    if(en_pin < 0)
    {
        return;
    }

    digitalWrite(en_pin, LOW); // EN low = regulator off: module powers down completely.
    delay(BLE_HC_05_EN_OFF_MS);
    digitalWrite(en_pin, HIGH); // EN high = regulator back on.
    delay(BLE_HC_05_EN_SETTLE_MS);
}

/**
 * @brief Applies the name, pin code and data baud rate configuration to the HC-05 at the CURRENT
 * Serial1 baud rate (module in AT mode — entered externally via the onboard button at power-up).
 * The name and the data baud rate are queried first and only rewritten when they differ from the
 * requested values (the recovery equivalent of the HC-06 AT+BAUD flow); the pin code is re-applied
 * every time (the HC-05 has no AT+PSWD? query).
 * Note: the new data baud rate only takes effect when the module leaves the AT mode (power cycle).
 *
 * @param[in] ble_name : bluetooth device endpoint name after configuration
 * @param[in] ble_pin : bluetooth classic pin code (usually 4 digits)
 * @param[in] data_baud : UART baud rate used for data transmission to the bluetooth module
 * @param[out] config_changed : set to true when at least one AT write command was actually issued
 * (name, pin code or data baud). Any such change is only applied by the module after a reboot:
 * the caller must power-cycle it (EN pin) afterwards.
 * @return BluetoothError
 */
static BluetoothError hc_05_apply_config(const char* ble_name, const char* ble_pin, uint32_t data_baud, bool * const config_changed)
{
    *config_changed = false;

    // 32 chars for the name + "AT+NAME=\"" + quotes + EOL
    const uint8_t CMD_SIZE = 32U + 16U;
    char cmd[CMD_SIZE] = {0};
    uint8_t cmd_length = 0; // Real command length when something is sent.

    // Reuse the same command buffer and add a response buffer.
    const uint8_t RES_BUF_SIZE = 64U;
    char response_buffer[RES_BUF_SIZE] = {0};
    uint8_t res_buf_length = RES_BUF_SIZE;
    uint16_t total_bytes = 0U;

    // Query the current device name (supported by the HC-05, unlike the HC-06).
    // AT+NAME? answers +NAME:"<name>"\r\nOK\r\n
    cmd_length = snprintf(cmd, CMD_SIZE, "AT+NAME?%s", BLE_HC_05_UART_EOL); // no +1 -> no null character sent.
    BluetoothError error = hc_0x_send_at_cmd(cmd, cmd_length, BLE_UART_TX_TIMEOUT_MS, response_buffer, &res_buf_length, &total_bytes);

    // Maybe some overrun ? Or no-one at the other end ?
    if(error != BluetoothError::BLE_ERROR_OK)
    {
        // TBD
        return error;
    }

    // Only rewrite the name if it differs from the requested one
    bool update_name = true;
    if(total_bytes > 0 && hc_05_response_has_name(response_buffer, res_buf_length, ble_name))
    {
        // Same name, HC device is already configured
        update_name = false;
    }

    // Set device Name
    if(update_name == true)
    {
        // Reset buffer length (indicates full capacity)
        res_buf_length = RES_BUF_SIZE;
        memset(response_buffer, 0, RES_BUF_SIZE);

        // AT+NAME + <Name> ; the quotes are mandatory on the HC-05
        cmd_length = snprintf(cmd, CMD_SIZE, "AT+NAME=\"%s\"%s", ble_name, BLE_HC_05_UART_EOL);
        error = hc_0x_send_at_cmd(cmd, cmd_length, BLE_UART_TX_TIMEOUT_MS, response_buffer, &res_buf_length, &total_bytes);

        // Maybe some overrun ? Or no-one at the other end ?
        if(error != BluetoothError::BLE_ERROR_OK)
        {
            // TBD
            return error;
        }

        *config_changed = true;
    }

    // Set device PIN CODE
    // Reset buffer length (indicates full capacity)
    res_buf_length = RES_BUF_SIZE;
    memset(response_buffer, 0, RES_BUF_SIZE);

    // AT+PSWD + <Pincode> ; AT+PIN is HC-06 only, the HC-05 uses AT+PSWD with quotes
    cmd_length = snprintf(cmd, CMD_SIZE, "AT+PSWD=\"%s\"%s", ble_pin, BLE_HC_05_UART_EOL);
    error = hc_0x_send_at_cmd(cmd, cmd_length, BLE_UART_TX_TIMEOUT_MS, response_buffer, &res_buf_length, &total_bytes);

    // Maybe some overrun ? Or no-one at the other end ?
    if(error != BluetoothError::BLE_ERROR_OK)
    {
        // TBD
        return error;
    }

    *config_changed = true; // the HC-05 has no AT+PSWD? query: the pin is re-applied every time.

    // Query the current data baud rate (the recovery equivalent of the HC-06 AT+BAUD flow).
    // AT+UART? answers +UART:<baud>,<stop>,<parity>\r\nOK\r\n
    res_buf_length = RES_BUF_SIZE;
    memset(response_buffer, 0, RES_BUF_SIZE);
    cmd_length = snprintf(cmd, CMD_SIZE, "AT+UART?%s", BLE_HC_05_UART_EOL);
    error = hc_0x_send_at_cmd(cmd, cmd_length, BLE_UART_TX_TIMEOUT_MS, response_buffer, &res_buf_length, &total_bytes);

    // Maybe some overrun ? Or no-one at the other end ?
    if(error != BluetoothError::BLE_ERROR_OK)
    {
        // TBD
        return error;
    }

    // Only rewrite the data baud rate if it differs from the requested one
    if(total_bytes > 0 && false == hc_05_response_has_uart(response_buffer, res_buf_length, data_baud))
    {
        // Reset buffer length (indicates full capacity)
        res_buf_length = RES_BUF_SIZE;
        memset(response_buffer, 0, RES_BUF_SIZE);

        // AT+UART + <baudrate>,<stop bits>,<parity> ; 1 stop bit (0), no parity (0)
        cmd_length = snprintf(cmd, CMD_SIZE, "AT+UART=%u,0,0%s", (unsigned int)data_baud, BLE_HC_05_UART_EOL);
        error = hc_0x_send_at_cmd(cmd, cmd_length, BLE_UART_TX_TIMEOUT_MS, response_buffer, &res_buf_length, &total_bytes);

        // Maybe some overrun ? Or no-one at the other end ?
        if(error != BluetoothError::BLE_ERROR_OK)
        {
            // TBD
            return error;
        }

        *config_changed = true;
    }

    // Serial.println("[BT] HC-05 configured");
    return error;
}

static BluetoothError hc_0x_check_firmware_version(bool use_line_termination)
{
    char cmd_buffer[UART_AT_CMD_MAX_SIZE] = {0};
    uint8_t cmd_real_length = 0;

    // Check firmware version
    // Checking the Version of the firmware

    if(use_line_termination)
    {
        cmd_real_length = snprintf(cmd_buffer, UART_AT_CMD_MAX_SIZE, "AT+VERSION?%s", BLE_HC_05_UART_EOL);
    }
    else
    {
        // HC-06 variant with no line termination
        cmd_real_length = snprintf(cmd_buffer, UART_AT_CMD_MAX_SIZE, "AT+VERSION");
    }

    #ifdef LOG_DEBUG_MSG
    char log_msg[DEBUG_LOG_BUF_SIZE]= {0};
    snprintf(log_msg, DEBUG_LOG_BUF_SIZE, "[BT] Checking version (cmd): %s", cmd_buffer);
    DEBUG_LOG( log_msg );
    #endif

    // Send command
    char resp_buffer[UART_AT_CMD_MAX_SIZE] = {0};
    uint8_t resp_buf_size = UART_AT_CMD_MAX_SIZE;
    uint16_t total_bytes = 0;
    BluetoothError error = hc_0x_send_at_cmd(cmd_buffer,
                                             cmd_real_length,
                                             BLE_UART_TX_TIMEOUT_MS,
                                             resp_buffer,
                                             &resp_buf_size,
                                             &total_bytes);

    #ifdef LOG_DEBUG_MSG
    snprintf(log_msg, DEBUG_LOG_BUF_SIZE, "[BT] Received response: %s", resp_buffer);
    DEBUG_LOG( log_msg );
    #endif

    // Check timeout and received data.
    // A timeout here can either indicate that the BLE device is completely unreachable
    // on the UART, or that it's already paired and won't answer AT commands until bluetooth master cuts the connection.
    if(error != BluetoothError::BLE_ERROR_OK)
    {
        if(error == BluetoothError::BLE_ERROR_CMD_TIMEOUT && total_bytes == 0)
        {
            return BluetoothError::BLE_ERROR_CMD_TIMEOUT;
        }
    }

    return error;
}

/**
 * @brief HC-05 module answered "AT" at probe_baud: apply the configuration at that baud, then
 * power-cycle the module through EN so it comes back in data mode at the configured data baud
 * (leaving AT mode on an EN-type HC-05, and applying any AT+UART change, both require a
 * reboot). Mirrors hc_06_configure_found, plus the power cycle. Ends with Serial1 at the
 * target data baud rate.
 * @param[in] data_baud : target data baud rate (what the module must run at in data mode)
 * @param[in] probe_baud : baud rate the module answered AT at
 * @param[in] ble_name : bluetooth device endpoint name after configuration
 * @param[in] ble_pin : bluetooth classic pin code (usually 4 digits)
 * @param[in] en_pin : GPIO pin wired to the HC-05 EN pin (-1 = not wired: no power cycle possible)
 * @return BluetoothError
 */
static BluetoothError hc_05_configure_found(BluetoothSppBaudRates data_baud,
                                            BluetoothSppBaudRates probe_baud,
                                            const char* ble_name,
                                            const char* ble_pin,
                                            int8_t en_pin)
{
    uint32_t data_baud_rate = 0;
    if(false == hc_0x_baud_to_rate(data_baud, &data_baud_rate))
    {
        return BluetoothError::BLE_ERROR_ARG;
    }

    bool config_changed = false;
    BluetoothError error = hc_05_apply_config(ble_name, ble_pin, data_baud_rate, &config_changed);
    if((error != BluetoothError::BLE_ERROR_OK)
    && (error != BluetoothError::BLE_ERROR_OVERFLOW))
    {
        DEBUG_LOG("[BT] Caught error while writing configuration to HC-05");
        // The module still talks at probe_baud: remember that, not the target.
        (void)ble_persist_save_u16((uint16_t)probe_baud);
        return error;
    }


    // Checking firmware version
    error = hc_0x_check_firmware_version(true);
    if(error != BluetoothError::BLE_ERROR_OK)
    {
        #ifdef LOG_DEBUG_MSG
        char log_msg[DEBUG_LOG_BUF_SIZE] = {0};
        DEBUG_LOG("[BT] Caught error while checking version");
        const char* error_string = nullptr;
        (void) bluetooth_error_to_string(error, &error_string);
        snprintf(log_msg, DEBUG_LOG_BUF_SIZE, "[BT] Error: %s", error_string);
        DEBUG_LOG(log_msg);
        #endif
    }

    if(en_pin >= 0)
    {
        if(config_changed)
        {
            DEBUG_LOG("[BT] HC-05 config changed, rebooting module to apply it");
        }
        else
        {
            DEBUG_LOG("[BT] Leaving AT mode: rebooting HC-05");
        }

        hc_05_power_cycle(en_pin);
        delay(BLE_HC_OX_BOOT_TIME_MS); // let the module boot in data mode
    }

    #ifndef DEBUG_SKIP_PERSISTENCE
    // Module configured (and, when needed, moved): it now runs at the target data baud rate.
    (void)ble_persist_save_u16((uint16_t)data_baud);
    #endif

    // Back to data mode at the configured data baud rate.
    Serial1.end();
    Serial1.begin(data_baud_rate);

    return error;
}

/**
 * @brief HC-05 initialisation procedure.
 * Note that both HC-05 and HC-06 behave quite differently and require different initialisation procedures.
 * HC-05 commands are "\r\n" terminated, string parameters are quoted (AT+NAME="...") and the pin code
 * command is AT+PSWD (AT+PIN is HC-06 only).
 *
 * The EN pin is the regulator ENABLE (silkscreen "EN", NOT a KEY/AT-mode switch): driven HIGH
 * to power the module; it is pulsed LOW only by an explicit power cycle (after a config change,
 * or via force_reboot()). AT mode cannot be pin-selected on this module — it is entered
 * externally (onboard button held at power-up). Since there is no KEY pin to force AT mode, the
 * module is searched with the SAME baud scan strategy as the HC-06 flow: whatever baud it
 * answers "AT" at (AT mode at 38400, or a data-mode baud for modules answering AT there).
 * Flow:
 *  1. EN high (power on), let the module boot.
 *  2. STATE pin: client connected -> stay in data mode at the configured baud, done.
 *  3. AT probe cascade, same order as the HC-06 flow: target baud, persisted baud, AT baud
 *     (38400), then a full LUT scan (skipped when STATE reads connected or a baud is
 *     persisted). When the module answers at a probe baud: apply the configuration there,
 *     power-cycle through EN (leaving AT mode / applying the config requires a reboot),
 *     persist the resulting baud, and come back in data mode at the target baud.
 *  4. No AT answer anywhere: the module is paired (silent) or absent — stay in data mode at
 *     the persisted/target baud (permissive fallback, same as the HC-06 flow).
 *
 * @param[in] config_baud : UART baud rate used for the AT configuration (default AT mode baud: 38400)
 * @param[in] data_baud   : UART baud rate used for data transmission to the bluetooth module
 * @param[in] ble_name    : bluetooth device endpoint name after configuration
 * @param[in] ble_pin     : bluetooth classic pin code (usually 4 digits)
 * @param[in] en_pin      : GPIO pin wired to the HC-05 EN (regulator enable) pin (-1 = not wired: module power not controlled)
 * @param[in] state_pin   : GPIO pin wired to the HC-05 STATE pin (-1 = not wired, connection state unknown)
 * @return BluetoothError
 *  - BLE_ERROR_OK : initialisation is successful
 *  - TBD (error modes)
 */
static BluetoothError init_hc_05(BluetoothSppBaudRates config_baud,
                                 BluetoothSppBaudRates data_baud,
                                 const char* ble_name,
                                 const char* ble_pin,
                                 int8_t en_pin,
                                 int8_t state_pin)
{
    uint32_t config_baud_rate = 0;
    uint32_t data_baud_rate = 0;

    // Reject invalid baud rate kinds before touching the UART.
    if((false == hc_0x_baud_to_rate(config_baud, &config_baud_rate))
    || (false == hc_0x_baud_to_rate(data_baud, &data_baud_rate)))
    {
        return BluetoothError::BLE_ERROR_ARG;
    }

    // EN pin: power the module ON (regulator enable). On this module the pin is "EN", not a
    // KEY/AT-mode switch: it is driven HIGH here and only ever pulsed LOW by an explicit power
    // cycle (hc_05_configure_found after a config change, force_reboot()). No power cycle here:
    // the module already powers up on its own at every Pico reset (EN falls back to
    // input/pull-down while the firmware is not running), and cycling it would drop an active
    // Bluetooth connection on every reboot of the Pico.
    hc_05_power_on(en_pin);

    // PULLDOWN : this works only for HC_05 ; as HC_06 don't have a wired STATE pin.
    // Here we need this pin to know if the device is actually paired or not ; otherwise we cannot apply the appropriate configuration (device never shows up)
    if(state_pin >= 0)
    {
        pinMode(state_pin, INPUT_PULLDOWN);
    }

    delay(BLE_HC_OX_BOOT_TIME_MS); // let the module(s) boot (only meaningful after an actual power cycle)

    #ifdef LOG_DEBUG_MSG
    char log_msg[DEBUG_LOG_BUF_SIZE] = {0};
    DEBUG_LOG("[BT] STARTING HC-05 config");
    snprintf(log_msg, DEBUG_LOG_BUF_SIZE, "[BT] Using baudrate: %d", config_baud_rate);
    DEBUG_LOG(log_msg);
    #endif


    // Load the last baud rate the module was configured with (Pico-side cache, see
    // bluetooth_persistence). Defaults to the target when nothing valid is stored.
    bool has_persisted = false;
    BluetoothSppBaudRates persisted_baud = data_baud;
    uint32_t persisted_baud_rate = 0;

    #ifndef DEBUG_SKIP_PERSISTENCE
    uint16_t persisted_code = 0;
    if(true == ble_persist_load_u16(&persisted_code))
    {
        // Keep the record only when its value decodes to a known baud rate kind
        // (the semantic of the stored value belongs to this driver, not the store).
        has_persisted = hc_0x_baud_to_rate((BluetoothSppBaudRates)persisted_code, &persisted_baud_rate);
        if(true == has_persisted)
        {
            persisted_baud = (BluetoothSppBaudRates)persisted_code;
            Serial1.begin(persisted_baud_rate);
        }
    }
    #endif

    // ##################################################
    // 1) STATE pin FIRST: a connected (paired) module forwards UART bytes to its BT peer and
    //    ignores AT commands — probing it would only push "AT" noise onto the peer's terminal.
    //    Bypass the whole AT flow when the pad reads connected.
    // ##################################################
    if((state_pin >= 0)
    && (BLE_CONNECTED == hc_0x_probe_state_pin(state_pin)))
    {
        DEBUG_LOG("[BT] HC-05 already connected, switching to log mode");

        // A connected HC-05 forwards UART bytes to the peer and ignores AT commands.
        // Stay in data mode at the configured baud (persisted when known, target otherwise).
        if(false == has_persisted)
        {
            Serial1.begin(data_baud_rate);
        }
        return BluetoothError::BLE_ERROR_OK;
    }

    // ##################################################
    // 2) AT probe at the target data baud rate (a module that answers AT in data mode — or an
    //    already-reconfigured one — runs there)
    // ##################################################
    Serial1.begin(data_baud_rate, SERIAL_8N1);
    BluetoothError error = hc_0x_check_at_mode_ok(true);
    if(error == BluetoothError::BLE_ERROR_OK)
    {
        DEBUG_LOG("[BT] HC-05 answered at target baud");
        return hc_05_configure_found(data_baud, data_baud, ble_name, ble_pin, en_pin);
    }


    // ##################################################
    // 3) AT probe at the persisted baud rate (last known working one)
    // ##################################################
    #ifndef DEBUG_SKIP_PERSISTENCE
    if(has_persisted && (persisted_baud != data_baud))
    {
        Serial1.end();
        Serial1.begin(persisted_baud_rate, SERIAL_8N1);
        error = hc_0x_check_at_mode_ok(true);
        if(error == BluetoothError::BLE_ERROR_OK)
        {
            DEBUG_LOG("[BT] HC-05 answered at persisted baud");
            return hc_05_configure_found(data_baud, persisted_baud, ble_name, ble_pin, en_pin);
        }
    }
    #endif

    // Disabling more, I want to see the firmware versions !
    #ifndef DEBUG_SKIP_PERSISTENCE
    // ##################################################
    // 4) AT probe at the AT-mode baud (38400 8N1): AT mode cannot be pin-selected on an
    //    EN-type HC-05 — it is entered externally (onboard button held at power-up)
    // ##################################################
    if((data_baud != config_baud) && (persisted_baud != config_baud))
    {
        Serial1.end();
        Serial1.begin(config_baud_rate, SERIAL_8N1);
        error = hc_0x_check_at_mode_ok(true);
        if(error == BluetoothError::BLE_ERROR_OK)
        {
            DEBUG_LOG("[BT] HC-05 in AT mode at config baud");
            return hc_05_configure_found(data_baud, config_baud, ble_name, ble_pin, en_pin);
        }
    }
    #endif

    // ##################################################
    // 5) Full baud rate scan (module possibly reconfigured by a third party, or stuck in AT
    //    mode at an unexpected baud). Skipped when the STATE pad confirms a connection (a
    //    paired module is silent at every baud) or when a baud was already persisted: the scan
    //    would only waste ~10 s of boot time. Same strategy as the HC-06 flow.
    // ##################################################
    bool state_connected = (state_pin >= 0) && (BLE_CONNECTED == hc_0x_probe_state_pin(state_pin));


    DEBUG_LOG("[BT] Module has not responded yet; probing at other baudrates ...");
    if((false == state_connected)
    && (false == has_persisted))
    {
        for(uint8_t i = 0U; i < (sizeof(HC_06_BAUDS_LUT) / sizeof(HC_06_BAUDS_LUT[0])); i++)
        {
            BluetoothSppBaudRates scan_baud = (BluetoothSppBaudRates)(i + 1U);
            uint32_t current_baud_rate = HC_06_BAUDS_LUT[i];

            // Baud rates already probed above: do not pay their timeouts twice.
            if((scan_baud == data_baud) || (scan_baud == config_baud)
            || (has_persisted && (scan_baud == persisted_baud)))
            {
                continue;
            }

            Serial1.end();
            Serial1.begin(current_baud_rate, SERIAL_8N1);
            snprintf(log_msg, DEBUG_LOG_BUF_SIZE, "[BT] Probing at baud: %d", current_baud_rate);
            DEBUG_LOG(log_msg);
            if(hc_0x_check_at_mode_ok(true) == BluetoothError::BLE_ERROR_OK)
            {
                DEBUG_LOG("[BT] HC-05 answered during baud scan");
                return hc_05_configure_found(data_baud, scan_baud, ble_name, ble_pin, en_pin);
            }
        }

    }

    // Nobody answered at any probed baud rate: the module is most likely already paired and
    // silent (it forwards/discards AT bytes), or absent. Stay in data mode at the persisted baud
    // when known, the target otherwise — permissive fallback, same as the HC-06 flow.
    // No configuration was applied.
    #ifdef LOG_DEBUG_MSG
    DEBUG_LOG("[BT] No AT answer at any baud: paired / absent / wrong module, no config applied");
    #endif

    Serial1.end();
    Serial1.begin(has_persisted ? persisted_baud_rate : data_baud_rate);

    return BluetoothError::BLE_ERROR_OK;
}


/**
 * @brief Recomputes the global bluetooth status from the current TX/RX tracker states.
 * Priority: unread RX data (NEW_DATA_AVAILABLE) over TX bytes still in the pipes (BUSY) over READY.
 * @note the BUSY status is informational: it says the driver is still draining previous TX bytes,
 * it does NOT make send() reject payloads (send() owns its own arbitration through tx.capacity).
 * @note NOT_INITIALIZED is owned by init(): this function never leaves that state.
 */
static void spp_refresh_status(void)
{
    if(spp_status.status == BluetoothStatus::BLE_STATUS_NOT_INITIALIZED)
    {
        return;
    }

    if(spp_status.rx.capacity > spp_status.rx.cursor)
    {
        // RX signal wins: the application must know data is waiting to be read.
        spp_status.status = BluetoothStatus::BLE_STATUS_NEW_DATA_AVAILABLE;
    }
    else if((spp_status.tx.capacity > 0U)
        || ((spp_status.tx.core_capacity > 0U)
        && (Serial1.availableForWrite() < (int)spp_status.tx.core_capacity)))
    {
        // No RX pending, but TX bytes are still in the pipes: either a transfer is being
        // pumped (tx tracker armed), or the core UART TX buffer has not fully drained yet.
        spp_status.status = BluetoothStatus::BLE_STATUS_BUSY;
    }
    else
    {
        // Nothing pending on either side.
        spp_status.status = BluetoothStatus::BLE_STATUS_READY;
    }
}

BluetoothError BluetoothSppDevice::init()
{
    BluetoothError init_status = BluetoothError::BLE_ERROR_OK;

    // Proceed with initialization
    if(spp_status.status == BluetoothStatus::BLE_STATUS_NOT_INITIALIZED)
    {
        switch(device_kind)
        {
            case BleDeviceKind::BLE_SPP_HC_06:
                DEBUG_LOG("[BT] Initializing HC-06");
                init_status = init_hc_06(BLE_HC_06_INIT_BAUD,
                                         uart_config.baud_rate,
                                         host_name,
                                         pin_code,
                                         state_pin);
                break;

            case BleDeviceKind::BLE_SPP_HC_05:
                DEBUG_LOG("[BT] Initializing HC-05");
                // HC-05: the EN pin powers the module (driven HIGH once, never LOW); AT mode is
                // only probed at the dedicated AT baud (default 38400) in case it was entered
                // externally (onboard button at power-up).
                init_status = init_hc_05(BLE_HC_05_INIT_BAUD, // TMP switch back to HC-05
                                        uart_config.baud_rate,
                                        host_name,
                                        pin_code,
                                        en_pin,
                                        state_pin);
                break;

            default:
                // invalid kind of device (unsupported by this SPP driver)
                init_status = BluetoothError::BLE_ERROR_ARG;
                break;
        }

        // Note: BLE_ERROR_OVERFLOW should not mean "OK" by default, but when we're setting up the device
        // an overflow might just mean "I'm okay, the communication works AND I TALK A LOOOOT"
        // This is a weird use case, though, not normal behavior.
        if(init_status == BluetoothError::BLE_ERROR_OK
        || init_status == BluetoothError::BLE_ERROR_OVERFLOW)
        {
            DEBUG_LOG("[BT] Bluetooth available");

            spp_status.status = BluetoothStatus::BLE_STATUS_READY;

            // Capture the core UART TX buffer capacity once (the line is empty right after
            // init): availableForWrite() == core_capacity later means the last queued byte
            // left the software side (hardware FIFO excepted).
            spp_status.tx.core_capacity = (uint16_t)Serial1.availableForWrite();
        }

    }
    return init_status;
}

BluetoothError BluetoothSppDevice::force_reboot()
{
    if(spp_status.status == BluetoothStatus::BLE_STATUS_NOT_INITIALIZED)
    {
        return BluetoothError::BLE_ERROR_NOT_INITIALIZED;
    }

    if((device_kind != BleDeviceKind::BLE_SPP_HC_05) || (en_pin < 0))
    {
        // Module power is not controlled by the Pico (HC-06, or EN not wired): cannot reboot.
        return BluetoothError::BLE_ERROR_FAILED;
    }

    DEBUG_LOG("[BT] Force reboot of HC-05 (EN power cycle)");

    // The module restart invalidates anything in flight: drop armed transfers and pending RX.
    spp_status.tx.capacity = 0U;
    spp_status.tx.cursor = 0U;
    spp_status.rx.capacity = 0U;
    spp_status.rx.cursor = 0U;
    spp_status.rx.overflowed = false;

    hc_05_power_cycle(en_pin);

    // Re-run the full HC-05 bring-up sequence (its hc_05_power_on() is a harmless re-HIGH on an
    // already-on module): STATE probe, single AT probe at the config baud, data-mode fallback.
    // If the module answers in AT mode (onboard button held at power-up), the configuration is
    // re-applied — this is how a pending AT+UART takes effect after the reboot.
    BluetoothError error = init_hc_05(BLE_HC_05_INIT_BAUD,
                                       uart_config.baud_rate,
                                       host_name,
                                       pin_code,
                                       en_pin,
                                       state_pin);

    if((error == BluetoothError::BLE_ERROR_OK)
    || (error == BluetoothError::BLE_ERROR_OVERFLOW))
    {
        spp_status.status = BluetoothStatus::BLE_STATUS_READY;
        spp_status.tx.core_capacity = (uint16_t)Serial1.availableForWrite();
    }

    return error;
}

BluetoothError BluetoothSppDevice::get_connection_state(BluetoothConnectionState * const connected)
{
    if(connected == nullptr)
    {
        return BluetoothError::BLE_ERROR_ARG;
    }

    if(spp_status.status == BluetoothStatus::BLE_STATUS_NOT_INITIALIZED)
    {
        return BluetoothError::BLE_ERROR_NOT_INITIALIZED;
    }

    switch(device_kind)
    {
        case BleDeviceKind::BLE_SPP_HC_05:
            // The STATE pin gives a live, hardware-level connection status,
            // valid even while a client is connected (transparent data mode).
            *connected = hc_0x_probe_state_pin(state_pin);
            return BluetoothError::BLE_ERROR_OK;

        case BleDeviceKind::BLE_SPP_HC_06:
            // STATE pad wired (some HC-06 boards carry it as an unpopulated pad, ventilating
            // the same signal as the status LED): live hardware read.
            // Otherwise, pure software inference: an unpaired HC-06 answers a bare "AT" with "OK"
            // even in data mode; a connected one forwards the bytes to the peer and stays silent.
            *connected = (state_pin >= 0) ? hc_0x_probe_state_pin(state_pin) : hc_06_probe_connection();
            return BluetoothError::BLE_ERROR_OK;

        default:
            // No connection state mechanism available for this device kind.
            *connected = BLE_CONNECTION_UNKNOWN;
            return BluetoothError::BLE_ERROR_FAILED;
    }
}

BluetoothStatus BluetoothSppDevice::get_status()
{
    return spp_status.status;
}

BluetoothError BluetoothSppDevice::send(const char* message, const uint16_t length)
{
    if(spp_status.status == BluetoothStatus::BLE_STATUS_NOT_INITIALIZED)
    {
        return BluetoothError::BLE_ERROR_NOT_INITIALIZED;
    }

    // Note: the global status (READY / NEW_DATA_AVAILABLE / BUSY) does not arbitrate sends:
    // the BUSY status only says the driver is still draining previous bytes. The actual
    // rejection test is the TX pump state below — accepting a payload while a transfer is
    // armed would overwrite the pending data.

    if((message == nullptr) || (length == 0U) || (length > BLE_MAX_TX_BUFFER_SIZE))
    {
        return BluetoothError::BLE_ERROR_ARG;
    }

    // A transfer is still being pumped by update(): reject rather than overwrite it.
    // This is the application-level flow control: the caller is expected to retry later.
    if(spp_status.tx.capacity > 0U)
    {
        return BluetoothError::BLE_ERROR_BUSY;
    }

    #ifdef LOG_DEBUG_MSG
    char log_msg[DEBUG_LOG_BUF_SIZE*2] = {0};
    snprintf(log_msg, DEBUG_LOG_BUF_SIZE*2, "[BT] Starting TX: %s", message);
    DEBUG_LOG(log_msg);
    #endif

    // Copy data to tx buffer and reset the cursor.
    memcpy(spp_status.tx.buffer, message, length);
    spp_status.tx.capacity = length;
    spp_status.tx.cursor = 0;

    // Fast path: the whole payload fits in the core TX buffer right now.
    // Golden rule of non-blocking TX: never hand write() more bytes than availableForWrite().
    int tx_free = Serial1.availableForWrite();

    #ifdef LOG_DEBUG_MSG
    snprintf(log_msg, DEBUG_LOG_BUF_SIZE*2, "[BT] available bytes to write: %d", tx_free);
    DEBUG_LOG(log_msg);
    #endif

    if(tx_free >= (int)length)
    {
        uint16_t sent_bytes = (uint16_t)Serial1.write(spp_status.tx.buffer, length);
        // Advance by what was actually accepted: on a partial write the transfer stays
        // armed and update() pumps the rest — without this, already-sent bytes would
        // be sent again.
        spp_status.tx.cursor = sent_bytes;
        if(sent_bytes == length)
        {
            // Transfer handed over to the hardware: the driver is free for the next one.
            spp_status.tx.capacity = 0U;
            spp_status.tx.cursor = 0U;
        }
    }
    // else: transfer armed, update() will send it chunk by chunk as the core buffer drains.

    return BluetoothError::BLE_ERROR_OK;
}

BluetoothError BluetoothSppDevice::update(void)
{
    if(spp_status.status == BluetoothStatus::BLE_STATUS_NOT_INITIALIZED)
    {
        return BluetoothError::BLE_ERROR_NOT_INITIALIZED;
    }

    // --- TX pump: refill the core TX buffer as the hardware drains it on the wire ---
    if(spp_status.tx.capacity > 0U)
    {

        // DEBUG_LOG("[BT] Sending TX bytes ...");

        uint16_t remaining = (uint16_t)(spp_status.tx.capacity - spp_status.tx.cursor);
        int tx_free = Serial1.availableForWrite();

        #ifdef LOG_DEBUG_MSG
        char log_msg[DEBUG_LOG_BUF_SIZE] = {0};
        #endif

        if((tx_free > 0) && (remaining > 0U))
        {

            #ifdef LOG_DEBUG_MSG
            snprintf(log_msg, DEBUG_LOG_BUF_SIZE, "[BT] Chunking data: %d bytes available", tx_free);
            DEBUG_LOG(log_msg);
            #endif

            // Top up the core buffer with what fits right now.
            uint16_t chunk = ((uint16_t)tx_free < remaining) ? (uint16_t)tx_free : remaining;
            uint16_t sent_bytes = (uint16_t)Serial1.write(spp_status.tx.buffer + spp_status.tx.cursor, chunk);

            // Advance by what was actually accepted, not by what was requested.
            spp_status.tx.cursor += sent_bytes;
        }

        // All data has been sent
        if(spp_status.tx.cursor >= spp_status.tx.capacity)
        {
            // Transfer fully handed over to the hardware: the driver is free for the next one.
            // Note: the last bytes may still be draining on the wire (flush() would block).
            spp_status.tx.capacity = 0U;
            spp_status.tx.cursor = 0U;
        }
    }

    // --- RX pump: drain the core RX buffer into the internal RX buffer ---
    while(Serial1.available() > 0)
    {
        // Internal buffer is full from a previous request.
        // All new incoming data is discarded as soon as it arrives
        if(spp_status.rx.capacity >= BLE_MAX_RX_BUFFER_SIZE)
        {
            // Internal buffer full: discard what is left in the core buffer
            // (see the BLE_ERROR_OVERFLOW contract in the header) and mark it.
            do
            {
                (void)Serial1.read();
            }
            while(Serial1.available() > 0);

            spp_status.rx.overflowed = true;
            break;
        }

        // Read byte by byte.
        spp_status.rx.buffer[spp_status.rx.capacity] = (uint8_t)Serial1.read();
        spp_status.rx.capacity++;
    }

    // Signal the application through the global status (priority: RX over TX over READY).
    spp_refresh_status();

    return BluetoothError::BLE_ERROR_OK;
}

BluetoothError BluetoothSppDevice::get_new_data_length(uint16_t * const capacity)
{
    if(capacity == nullptr)
    {
        return BluetoothError::BLE_ERROR_ARG;
    }

    if(spp_status.status == BluetoothStatus::BLE_STATUS_NOT_INITIALIZED)
    {
        return BluetoothError::BLE_ERROR_NOT_INITIALIZED;
    }

    // Pending = data received but not handed over to the application yet.
    *capacity = (uint16_t)(spp_status.rx.capacity - spp_status.rx.cursor);

    return (true == spp_status.rx.overflowed)
        ? BluetoothError::BLE_ERROR_OVERFLOW
        : BluetoothError::BLE_ERROR_OK;
}

BluetoothError BluetoothSppDevice::read(char* const buffer, const uint16_t dest_capacity, uint16_t * const written)
{
    if((buffer == nullptr) || (written == nullptr))
    {
        return BluetoothError::BLE_ERROR_ARG;
    }

    if(spp_status.status == BluetoothStatus::BLE_STATUS_NOT_INITIALIZED)
    {
        return BluetoothError::BLE_ERROR_NOT_INITIALIZED;
    }

    uint16_t pending = (uint16_t)(spp_status.rx.capacity - spp_status.rx.cursor);
    uint16_t to_copy = (dest_capacity < pending) ? dest_capacity : pending;

    memcpy(buffer, spp_status.rx.buffer + spp_status.rx.cursor, to_copy);
    spp_status.rx.cursor += to_copy;
    *written = to_copy;

    // The 'NEW DATA AVAILABLE' flag only clears when a read drains all the pending
    // data (see the header doc: a partial read keeps the flag raised).
    if(spp_status.rx.cursor >= spp_status.rx.capacity)
    {
        // All pending data consumed: the internal buffer is free again,
        // and the overflow notice (if any) has been observable until now.
        spp_status.rx.capacity = 0U;
        spp_status.rx.cursor = 0U;
        spp_status.rx.overflowed = false;

        // Back to READY — unless TX bytes are still in the pipes.
        spp_refresh_status();
    }

    return BluetoothError::BLE_ERROR_OK;
}

BluetoothError BluetoothSppDevice::clear_received_data(bool zero_buffer)
{
    if(spp_status.status == BluetoothStatus::BLE_STATUS_NOT_INITIALIZED)
    {
        return BluetoothError::BLE_ERROR_NOT_INITIALIZED;
    }

    spp_status.rx.capacity = 0U;
    spp_status.rx.cursor = 0U;
    spp_status.rx.overflowed = false;

    if(zero_buffer == true)
    {
        memset(spp_status.rx.buffer, 0, BLE_MAX_RX_BUFFER_SIZE);
    }

    // Back to READY — unless TX bytes are still in the pipes.
    spp_refresh_status();

    return BluetoothError::BLE_ERROR_OK;
}
