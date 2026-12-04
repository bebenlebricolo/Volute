#include "bluetooth.h"

// Specific to PlatformIO - Arduino implementation for now
#include <Arduino.h>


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
 *
 * Note: this is an internal method and should only be called after initialization is successful.
 *
 * @param src_cmd source command text buffer
 * @param src_length source buffer length
 * @param timeout_ms busy wait timeout in milliseconds
 * @param response_buffer pointer to the output buffer (must be preallocated with sufficient size)
 * @param response_lenght This is a two-mode data
 *      => [in] : sets the max length of the output buffer
 *      => [out] : gives the number of bytes copied to the buffer when reading back incoming data
 */
static bool at_cmd(const char* src_cmd,
                   const uint8_t src_length,
                   uint32_t timeout_ms = 800,
                   /* out */ char * const response_buffer,
                   /* out */ uint8_t * const response_length)
{
    static_assert(spp_status.status == )
    while (Serial1.available())
    {
        (void)Serial1.read(); // flush pending bytes
    }

    Serial1.print(cmd);
    Serial1.print("\r\n");

    uint32_t start = millis();
    uint32_t lastByte = start;

    while (millis() - start < timeout_ms)
    {
        if (Serial1.available())
        {
            resp += (char)Serial1.read();
            lastByte = millis();
        }
        else if (resp.length() > 0 && millis() - lastByte > 150)
        {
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

static bool atCmdOK(const String& cmd)
{
  return atCmd(cmd).indexOf("OK") >= 0;
}

// HC-06 only: AT commands are accepted while the module is unpaired, at its
// standard 9600 bauds. If it does not answer AT, it is most likely already
// paired/connected — in that case we just stay in data mode at 9600.
static bool configureHC06()
{
    Serial1.begin(BT_BAUD);
    delay(800); // let the module boot

    if (!atCmdOK("AT"))
    {
        Serial.println("[BT] no AT answer at 9600 — module probably paired/connected, staying in data mode");
        return false;
    }

    atCmd("AT+NAME");                   // query current name (logged; not all HC-06 firmwares answer it)
    atCmd(String("AT+NAME") + BT_NAME); // set name -> OKsetname
    atCmd(String("AT+PIN") + BT_PIN);   // set pairing PIN -> OKsetPIN
    Serial.println("[BT] HC-06 configured");
    return true;
}


BluetoothError BluetoothSppDevice::init()
{
    // Proceed with initialization
    if(spp_status.status == BluetoothStatus::NotInitialized)
    {





    }
    return BluetoothError::OK;
}
