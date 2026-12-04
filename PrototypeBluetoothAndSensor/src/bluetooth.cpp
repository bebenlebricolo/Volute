#include "bluetooth.h"

// Specific to PlatformIO - Arduino implementation for now
#include <Arduino.h>

#include <string.h>
#include <stdio.h>

#define UART_EOL ("\r\n")
#define UART_TX_TIMEOUT_MS (800U)
#define HC_OX_BOOT_TIME_MS (800U)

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
    BluetoothStatus status = BluetoothStatus::NotInitialized;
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
 * @param[in]       src_cmd source command text buffer
 * @param[in]       src_length source buffer length
 * @param[in]       timeout_ms busy wait timeout in milliseconds
 * @param[out]      response_buffer pointer to the output buffer (must be preallocated with sufficient size)
 * @param[in,out]   out_buf_length This is a two-mode data
 *      => [in] : sets the max length of the output buffer
 *      => [out] : gives the number of bytes copied to the buffer when reading back incoming data
 * @param[out]      total_bytes_received gives the total amount of bytes received.
 *      If this amount is bigger than the output buffer capacity, it means we only have a partial response (truncated).
 */
static BluetoothError at_cmd(const char* src_cmd,
                             const uint8_t src_length,
                             uint32_t timeout_ms = 800,
                             /* out */ char * const response_buffer,
                             /* out */ uint8_t * const out_buf_length,
                             /* out */ uint8_t * const total_bytes_received)
{
    if(spp_status.status != BluetoothStatus::Ready
    || spp_status.status == BluetoothStatus::NotInitialized)
    {
        return BluetoothError::NOT_INITIALIZED;
    }

    // Discard RX buffer
    while (Serial1.available())
    {
        (void)Serial1.read();
    }

    // Serial1 will probably stop at first null-terminated byte;
    // we have no control over what Arduino does here.
    Serial1.print(src_cmd);
    Serial1.print(UART_EOL);

    uint32_t start = millis();
    uint32_t lastByte = start;

    uint8_t received_bytes = 0;

    // May break before the end of the response if the response_buffer is too short
    while (millis() - start < timeout_ms)
    {
        if (Serial1.available())
        {
            char received_char = (char)Serial1.read();
            received_bytes++;

            // Only take the received byte if buffer still has capacity
            // Note: this could be "improved" by storing the leftover data in a small local buffer and
            // reading from it right after the data has been transferred
            if(received_bytes < *out_buf_length)
            {
                *(response_buffer + received_bytes) = received_char;
            }
            lastByte = millis();
        }
        else if (received_bytes > 0 && millis() - lastByte > 150)
        {
            break; // response complete: silence after the last byte
        }
    }

    // Check if there were a buffer overrun (we discarded some received bytes)
    BluetoothError status = BluetoothError::OK;
    if(received_bytes > *out_buf_length)
    {
        status = BluetoothError::OVERFLOW;
        // Do not update out_buf_length : total length means the buffer is full.
    }
    else
    {
        *out_buf_length = received_bytes;
    }

    *total_bytes_received = received_bytes;
    return status;
}

// Used for quick confirmation AT commands that don't need further interpretation
static BluetoothError at_cmd_ok(const char* cmd, const uint8_t cmd_length)
{
    const uint8_t BUF_SIZE = 32U;
    char buffer[BUF_SIZE] = {0};

    uint8_t buf_size = BUF_SIZE;
    uint8_t total_bytes = 0;
    BluetoothError error = at_cmd(cmd, cmd_length, UART_TX_TIMEOUT_MS, buffer, &buf_size, &total_bytes);

    if(error != BluetoothError::OK)
    {
        if(error == BluetoothError::CMD_TIMEOUT && total_bytes == 0)
        {
            return BluetoothError::CMD_TIMEOUT;
        }
        return error;
    }

    char* start = strnstr(buffer, "OK", buf_size);
    if(start != NULL)
    {
        return BluetoothError::OK;
    }

    return error;
}

// HC-06 only: AT commands are accepted while the module is unpaired, at its
// standard 9600 bauds. If it does not answer AT, it is most likely already
// paired/connected — in that case we just stay in data mode at 9600.
static BluetoothError init_hc_06(uint32_t baud)
{
    Serial1.begin(baud);
    delay(HC_OX_BOOT_TIME_MS); // let the module(s) boot

    const uint8_t CMD_SIZE = 32U;
    char cmd[CMD_SIZE] = {0};
    uint8_t cmd_length = 0; // Real command length when something is sent.

    // Take the amount of bytes copied
    cmd_length = snprintf(cmd, CMD_SIZE, "AT") + 1;

    // Try the "AT" mode
    BluetoothError error = at_cmd_ok(cmd, CMD_SIZE);
    if (error != BluetoothError::OK)
    {
        // No AT answer at 9600 — module probably paired/connected, staying in data mode");
        return error;
    }

    const uint8_t RES_BUF_SIZE = 64U;
    char response_buffer[RES_BUF_SIZE] = {0};
    uint8_t res_buf_length = RES_BUF_SIZE;
    uint8_t total_bytes = 0;

    // Reuse the same buffer
    cmd_length = snprintf(cmd, CMD_SIZE, "AT+NAME") + 1;
    error = at_cmd(cmd, cmd_length, UART_TX_TIMEOUT_MS, response_buffer, &res_buf_length, &total_bytes);

    // Maybe some overrun ? Or no-one at the other end ?
    if(error != BluetoothError::OK)
    {
        // TBD
        return error;
    }


    atCmd("AT+NAME");                   // query current name (logged; not all HC-06 firmwares answer it)
    atCmd(String("AT+NAME") + BT_NAME); // set name -> OKsetname
    atCmd(String("AT+PIN") + BT_PIN);   // set pairing PIN -> OKsetPIN
    Serial.println("[BT] HC-06 configured");
    return error;
}


BluetoothError BluetoothSppDevice::init()
{
    // Proceed with initialization
    if(spp_status.status == BluetoothStatus::NotInitialized)
    {





    }
    return BluetoothError::OK;
}
