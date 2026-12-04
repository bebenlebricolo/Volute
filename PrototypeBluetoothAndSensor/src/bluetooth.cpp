#include "bluetooth.h"

// Specific to PlatformIO - Arduino implementation for now
#include <Arduino.h>

#include <string.h>
#include <stdio.h>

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

struct SppInternalState
{
    BluetoothStatus status = BluetoothStatus::BLE_STATUS_NOT_INITIALIZED;
} spp_status;


BluetoothSppDevice::BluetoothSppDevice()
{
}

BluetoothSppDevice::BluetoothSppDevice(uint32_t p_uart_baud, uint32_t p_at_command_baud)
{
    uart_config.baud_rate = p_uart_baud;
    at_command_baud = p_at_command_baud;
}


// ---------------------------------------------------------------------------
// HC-06 AT configuration (standard channel: 9600 bauds, "\r\n" terminated)
// ---------------------------------------------------------------------------

// Send one AT command and collect the answer (stops on a short silence after
// the last received byte — the HC-06 answers e.g. "OKsetname", not a fixed suffix).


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
                             /* out */ uint8_t * const total_bytes_received)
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

    uint8_t received_bytes = 0;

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

    // Check if we're in a timeout situation
    uint32_t total_duration = millis() - start;
    if(total_duration >= timeout_ms)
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
static BluetoothError hc_0x_check_ready(bool needs_termination)
{
    const uint8_t CMD_SIZE = 10U;
    char cmd_buffer[CMD_SIZE] = {0};
    uint8_t cmd_buffer_length = CMD_SIZE;

    // Depends on the variant (HC-05/HC-06)
    // HC-06 does not need line termination.
    if(true == needs_termination)
    {
        cmd_buffer_length = snprintf(cmd_buffer, CMD_SIZE, "AT%s", BLE_HC_06_UART_EOL);
    }
    else
    {
        cmd_buffer_length = snprintf(cmd_buffer, CMD_SIZE, "AT");
    }

    const uint8_t RESP_BUF_SIZE = 32U;
    char resp_buffer[RESP_BUF_SIZE] = {0};

    uint8_t resp_buf_size = RESP_BUF_SIZE;
    uint8_t total_bytes = 0;
    BluetoothError error = hc_0x_send_at_cmd(cmd_buffer,
                                  cmd_buffer_length,
                                  BLE_UART_TX_TIMEOUT_MS,
                                  resp_buffer,
                                  &resp_buf_size,
                                  &total_bytes);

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
        return BluetoothError::BLE_ERROR_FAILED;
    }

    return error;
}

/**
 * @brief HC-06 only: AT commands are accepted while the module is unpaired, at its
 * standard 9600 bauds. If it does not answer AT, it is most likely already
 * paired/connected — in that case we just stay in data mode at 9600.
 *
 * @param[in] baud : UART baud rate used for configuration (usually 9600)
 * @param[in] ble_name : bluetooth device endpoint name after configuration
 * @param[in] ble_pin : bluetooth classic pin code (usually 4 digits)
 * @return BluetoothError
 *  - BLE_ERROR_OK : initialisation is successful
 *  - TBD (error modes)
 */
static BluetoothError init_hc_06(uint32_t baud, const char* ble_name, const char* ble_pin)
{
    Serial1.begin(baud);
    delay(BLE_HC_OX_BOOT_TIME_MS); // let the module(s) boot

    // Try the "AT" mode
    BluetoothError error = hc_0x_check_ready(false);
    if (error != BluetoothError::BLE_ERROR_OK)
    {
        // Probably an already paired device (or absent ?) there is no mean to test it here...
        // If a device is already paired and listening to it; it'll receive the AT command... on the Bluetooth SPP terminal !
        // It may indicate to the listener that the Pico might have rebooted and tries to init the Bluetooth device anyway...
        if(error == BluetoothError::BLE_ERROR_CMD_TIMEOUT)
        {
            // Discard the error, assuming the device *is* already paired.
            return BluetoothError::BLE_ERROR_OK;
        }
        return error;
    }

    const uint8_t CMD_SIZE = 32U + 8U; // 8U is AT+NAME length, so that the BLE name still holds in 32 chars
    char cmd[CMD_SIZE] = {0};
    uint8_t cmd_length = 0; // Real command length when something is sent.

    // Reuse the same command buffer and add a response buffer.
    const uint8_t RES_BUF_SIZE = 64U;
    char response_buffer[RES_BUF_SIZE] = {0};
    uint8_t res_buf_length = RES_BUF_SIZE;
    uint8_t total_bytes = 0;

    // ##################################################
    // AT COMMANDS -> configuration of the device
    // ##################################################

    // Set new name of the device after its boot.
    // AT+NAME + <Name>
    cmd_length = snprintf(cmd, CMD_SIZE, "AT+NAME%s", ble_name); // no +1 -> no null character sent.
    error = hc_0x_send_at_cmd(cmd, cmd_length, BLE_UART_TX_TIMEOUT_MS, response_buffer, &res_buf_length, &total_bytes);

    // Maybe some overrun ? Or no-one at the other end ?
    if(error != BluetoothError::BLE_ERROR_OK)
    {
        // TBD
        return error;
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

    // Serial.println("[BT] HC-06 configured");
    return error;
}

/**
 * @brief HC-05 initialisation procedure.
 * Note that both HC-05 and HC-06 behave quite differently and require different initialisation procedures.
 *
 * @param[in] baud : UART baud rate used for configuration (usually 9600)
 * @param[in] ble_name : bluetooth device endpoint name after configuration
 * @param[in] ble_pin : bluetooth classic pin code (usually 4 digits)
 * @return BluetoothError
 *  - BLE_ERROR_OK : initialisation is successful
 *  - TBD (error modes)
 */
static BluetoothError init_hc_05(uint32_t baud, const char* ble_name, const char* ble_pin)
{
    Serial1.begin(baud);
    delay(BLE_HC_OX_BOOT_TIME_MS); // let the module(s) boot

    const uint8_t CMD_SIZE = 32U;
    char cmd[CMD_SIZE] = {0};
    uint8_t cmd_length = 0; // Real command length when something is sent.

    // Take the amount of bytes copied
    cmd_length = snprintf(cmd, CMD_SIZE, "AT") + 1;

    // Try the "AT" mode
    BluetoothError error = hc_0x_check_ready(cmd, CMD_SIZE);
    if (error != BluetoothError::BLE_ERROR_OK)
    {
        // No AT answer at 9600 — module probably paired/connected, staying in data mode");
        return error;
    }

    // Reuse the same command buffer and add a response buffer.
    const uint8_t RES_BUF_SIZE = 64U;
    char response_buffer[RES_BUF_SIZE] = {0};
    uint8_t res_buf_length = RES_BUF_SIZE;
    uint8_t total_bytes = 0;

    // ##################################################
    // AT COMMANDS configuration
    // ##################################################

    // Get device current Name
    // AT+NAME returns the current HC-05 name
    cmd_length = snprintf(cmd, CMD_SIZE, "AT+NAME") + 1;
    error = hc_0x_send_at_cmd(cmd, cmd_length, UART_TX_TIMEOUT_MS, response_buffer, &res_buf_length, &total_bytes);

    // Maybe some overrun ? Or no-one at the other end ?
    if(error != BluetoothError::BLE_ERROR_OK)
    {
        // TBD
        return error;
    }

    // Check name
    bool update_name = true;
    if(total_bytes > 0)
    {
        // Reset buffer length (indicates full capacity)
        res_buf_length = RES_BUF_SIZE;
        memset(response_buffer, 0, RES_BUF_SIZE);
        uint8_t max_length = (res_buf_length < BLE_MAX_NAME_LENGTH) ? res_buf_length : BLE_MAX_NAME_LENGTH;
        int8_t comp_result = strncmp(response_buffer, ble_name, max_length);

        // Same name, HC device is already configured
        if(comp_result == 0)
        {
            update_name = false;
        }
    }

    // Set device Name
    if(update_name == true)
    {
        // Reset buffer length (indicates full capacity)
        res_buf_length = RES_BUF_SIZE;
        memset(response_buffer, 0, RES_BUF_SIZE);

        // AT+NAME + <Name>
        cmd_length = snprintf(cmd, CMD_SIZE, "AT+NAME%s", ble_name) + 1;
        error = hc_0x_send_at_cmd(cmd, cmd_length, UART_TX_TIMEOUT_MS, response_buffer, &res_buf_length, &total_bytes);

        // Maybe some overrun ? Or no-one at the other end ?
        if(error != BluetoothError::BLE_ERROR_OK)
        {
            // TBD
            return error;
        }
    }

    // Set device PIN CODE
    // Reset buffer length (indicates full capacity)
    res_buf_length = RES_BUF_SIZE;
    memset(response_buffer, 0, RES_BUF_SIZE);

    // AT+PIN + <Pincode>
    cmd_length = snprintf(cmd, CMD_SIZE, "AT+PIN%s", ble_pin) + 1;
    error = hc_0x_send_at_cmd(cmd, cmd_length, UART_TX_TIMEOUT_MS, response_buffer, &res_buf_length, &total_bytes);

    // Maybe some overrun ? Or no-one at the other end ?
    if(error != BluetoothError::BLE_ERROR_OK)
    {
        // TBD
        return error;
    }

    // Serial.println("[BT] HC-06 configured");
    return error;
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
                init_status = init_hc_06(uart_config.baud_rate, host_name, pin_code);
                break;

            case BleDeviceKind::BLE_SPP_HC_05:
                init_status = init_hc_05(uart_config.baud_rate, host_name, pin_code);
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
            spp_status.status = BluetoothStatus::BLE_STATUS_READY;
        }

    }
    return init_status;
}
