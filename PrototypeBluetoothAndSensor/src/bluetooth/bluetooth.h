#ifndef BLUETOOTH_HEADER
#define BLUETOOTH_HEADER

#include <cstdint>

#define BLE_MAX_NAME_LENGTH (32U)
#define BLE_MAX_PIN_LENGTH (5U)

#define BLE_UART_TX_TIMEOUT_MS (800U)
#define BLE_HC_OX_BOOT_TIME_MS (800U)

#define BLE_HC_05_UART_EOL ("\r\n")

// TEMP,3469.90,21.00,raw=0x2a0 -> 28 characters
// 2048 is a bit shy of 68 lines
#define BLE_MAX_TX_BUFFER_SIZE (2048U)
#define BLE_MAX_RX_BUFFER_SIZE (1024U)

// Time to wait after driving the HC-05 EN pin HIGH (regulator enable) for the module to power up.
#define BLE_HC_05_EN_SETTLE_MS (100U)

// Time the HC-05 EN pin is held LOW during a force reboot (regulator off, caps discharged).
#define BLE_HC_05_EN_OFF_MS (250U)

/**
 * @brief Used to specify the kind of Bluetooth device we're trying to talk to
 */
enum BleDeviceKind
{
    BLE_SPP_HC_05,          // External HC_05 device (wired on the UART0)
    BLE_SPP_HC_06,          // External HC_06 device (wired on the UART0)
    BLE_PICOW_CYPRESS_CHIP  // Onboard Cypress bluetooth GATT Bluetooth LowEnergy device (only available on Raspberry Pi Pico W (V1))
};


/**
 * @brief Embodies the various Bluetooth modes supported by the Pico thermocouple logger.
 * @note Different bluetooth devices will behave differently and need to be handled using the appropriate mode.
 *  The HC-O5/06 device family needs to be configured and programmed via UART, whereas the embedded Cypress Bluetooth chip in
 *  raspberry pi pico W variants can expose a BLE endpoint.
 *  Furthermore: HC-05/06 uses classic RFCOMM Bluetooth SPP profile which is not supported by iPhones (by design).
 *  -> Using a Pico W is the only "easy" solution to expose a suitable bluetooth endpoint for both Android AND iPhones or other Apple devices.
 */
enum BluetoothMode
{
    BluetoothSerialProfile = 0, // Bluetooth Serial Port Profile (SPP) mode
    BluetoothLowEnergy = 1,     // Bluetooth Low Energy (BLE) mode (only available via Pico W model with onboard BLE chip)
};

/**
 * @brief Common error modes
 */
enum class BluetoothError : uint8_t
{
    BLE_ERROR_OK,                 // Operation succeeded
    BLE_ERROR_ARG,                // Argument error, usually invalid input
    BLE_ERROR_INVALID_STATE,      // A command was issues while the device was in an invalid state
    BLE_ERROR_NOT_INITIALIZED,    // Device is not initialized yet and cannot handle protocol/requests
    BLE_ERROR_FAILED,             // Operation failed

    /**
     * An outgoing command / data send could not be performed (timedout ?)
     * This can happen on HC-0x devices when they are either unreachable on the UART bus
     * or if they are already paired and connected to a device (e.g. smartphone).
     */
    BLE_ERROR_CMD_TIMEOUT,
    BLE_ERROR_OVERFLOW,           // Received data exceeded the internal RX buffer; some bytes were lost
    BLE_ERROR_BUSY,               // Device is already busy, processing send/receive requests
};

/**
 * @brief Retrieves a string version of an error enum.
 * Used for error logging.
 *
 * @param error enum based error
 * @param string converted error string (left untouched if conversion fails)
 * @return true conversion succeeded
 * @return false conversion failed.
 */
bool bluetooth_error_to_string(BluetoothError error, const char ** string);

/**
 * @brief Provides various global bluetooth states
 */
enum BluetoothStatus
{
    BLE_STATUS_READY,              // Device is initialized and ready to accept payloads and commands
    BLE_STATUS_NOT_INITIALIZED,     // Device has not been initialized yet
    BLE_STATUS_BUSY,               // Device is currently busy processing data
    BLE_STATUS_NEW_DATA_AVAILABLE,   // When new data has arrived on the bus; waiting to be decoded
};

/**
 * @brief Describes the device connection state.
 * Note that among SPP devices, only the HC_05 can provide a robust, repeatable and reliable bluetooth connection status
 * For HC_06 devices, a software fallback is (after proper initialization) to ask the "AT" command and checks if something comes back.
 */
enum BluetoothConnectionState
{
    BLE_CONNECTED,          // Device is connected to a known endpoint
    BLE_UNCONNECTED,        // Device is not connected
    BLE_CONNECTION_UNKNOWN  // We cannot tell if the device is connected or not
};

/**
 * @brief Bluetooth HC_0x devices Baud rates
 * @see https://www.martyncurrey.com/arduino-with-hc-05-bluetooth-module-at-mode/
 * @see https://www.martyncurrey.com/the-complete-guide-to-the-hc-06/
 * @note: this drivers was not tested across all available baud rates, the simplest implementations
 * should rely on the default standard values instead.
 */
enum BluetoothSppBaudRates
{
    BLE_SPP_BAUD_1200    = 0x1,
    BLE_SPP_BAUD_2400    = 0x2,
    BLE_SPP_BAUD_4800    = 0x3,
    BLE_SPP_BAUD_9600    = 0x4, // HC_06 default for both AT commands and data transfer ; HC_05 default data mode.
    BLE_SPP_BAUD_19200   = 0x5,
    BLE_SPP_BAUD_38400   = 0x6, // HC_05 full AT command mode (default, fixed 8-N-1)
    BLE_SPP_BAUD_57600   = 0x7,
    BLE_SPP_BAUD_115200  = 0x8,
    BLE_SPP_BAUD_230400  = 0x9,
    BLE_SPP_BAUD_460800  = 0xA,
    BLE_SPP_BAUD_921600  = 0xB,
    BLE_SPP_BAUD_1382400 = 0xC,
};

// Default values to init HC_06 or HC_05
#define BLE_HC_05_INIT_BAUD (BluetoothSppBaudRates::BLE_SPP_BAUD_38400)
#define BLE_HC_06_INIT_BAUD (BluetoothSppBaudRates::BLE_SPP_BAUD_9600)

/**
 * @brief Tight UART configuration structure
 */
struct UartConfig
{
    BluetoothSppBaudRates baud_rate = BluetoothSppBaudRates::BLE_SPP_BAUD_9600;
    uint8_t uart_peripheral_index = 0;
};

/**
 * @brief Hardware abstraction contract for the SPP (HC-05/06) driver.
 * The driver only touches the UART/DMA hardware through this ops table, which makes it
 * testable on host by injecting a stub implementation. Pure C-compatible shape.
 *
 * All ops are called from the cooperative context only (never from an ISR), from within
 * init() / update() / send().
 */
typedef struct SppHalOps
{
    /** @brief Configures the UART peripheral (GPIO pins, baud rate, FIFO). */
    void (*uart_init)(uint8_t uart_peripheral_index, uint32_t baud_rate);

    /** @brief Starts a circular DMA RX transfer into ring_buffer (ring_size bytes). */
    void (*dma_rx_start)(uint8_t * ring_buffer, uint16_t ring_size);

    /** @brief Current write offset (in bytes) of the circular RX DMA within the ring buffer. */
    uint16_t (*dma_rx_write_pos)(void);

    /** @brief Starts a DMA TX transfer of length bytes from buffer (buffer must stay valid while dma_tx_is_busy() is true). */
    void (*dma_tx_start)(const uint8_t * buffer, uint16_t length);

    /** @brief Returns true while the TX DMA transfer is still running. */
    bool (*dma_tx_is_busy)(void);

    /** @brief Uptime in milliseconds, used for AT command timeouts. */
    uint32_t (*millis)(void);
} SppHalOps;

/**
 * @brief Used to configure HC-05/06 modules (via UART)
 *
 * @note Concurrency contract: this structure is only safe under cooperative use — a single execution
 *  context (no ISRs, no RTOS threads) may touch it. Call update() regularly from the main loop to keep
 *  the internal state machine and DMA transfers moving.
 * @note This struct only carries configuration. Runtime state (buffers, DMA handles, status) is kept
 *  file-local (static) in the implementation file; no dynamic allocation is ever used.
 */
struct BluetoothSppDevice
{
    UartConfig uart_config;
    BleDeviceKind device_kind; // Used to pick the correct SPP device (HC_05/HC_06)
    const SppHalOps * hal_ops = nullptr;    ///< Hardware ops table, must be set before init()

    /** HC-0x wiring (Arduino pin numbers, set by the application; -1 = not wired):
     * EN (HC-05): regulator ENABLE — the silkscreen on this module says "EN", not "KEY"; it is
     * NOT an AT-mode switch. Driven HIGH at init to power the module; LOW means module powered
     * off and is only ever used by an explicit power cycle (see force_reboot()). AT mode on such
     * a module is entered externally (onboard button held at power-up) at the fixed 38400 bauds;
     * the driver only probes for it. The HC-06 has no use for this pin.
     * STATE: input, HIGH = a Bluetooth client is currently connected. HC-05 boards break it
     * out by default; a stock HC-06 exposes only a 4-pin header (VCC/GND/TXD/RXD) — STATE is a
     * bare pad on the PCB, not soldered by default (same signal as the status LED: blinking =
     * waiting for a connection, steady = connected). If that pad is not wired, leave state_pin
     * at -1: the Pico pin would otherwise float and read garbage. */
    int8_t en_pin = -1;
    int8_t state_pin = -1;

    char pin_code[BLE_MAX_PIN_LENGTH] = "1234";
    char host_name[BLE_MAX_NAME_LENGTH] = "VOLUTE_PROTO";

    BluetoothSppDevice();
    BluetoothSppDevice(BluetoothSppBaudRates uart_baud);

    /**
     * @brief Initialises UART connection and HC-0x module
     * @note hal_ops must point to a valid SppHalOps table before calling this function.
     * @return BluetoothError
     *  - ARG: hal_ops is null
     *  - FAILED: UART/DMA initialisation failed
     */
    BluetoothError init();

    /**
     * @brief Force a power cycle (reboot) of the HC-05 module through its EN pin, then re-runs
     * the same post-boot sequence as init() (STATE probe, single AT probe at the config baud,
     * permissive data-mode fallback). The UART ends up at the configured data baud rate.
     * Typical use: apply a configuration written in AT mode (e.g. AT+UART), which only takes
     * effect after the module reboots.
     * @note Only available when en_pin is wired (HC-05). Blocking for ~1-2 s.
     * @return BluetoothError
     *  - OK: module rebooted and link re-established
     *  - NOT_INITIALIZED: init() was never called successfully
     *  - FAILED: module power is not controlled (device_kind != HC_05 or en_pin < 0)
     */
    BluetoothError force_reboot();

    /**
     * @brief Change device name
     *
     * @param name new name
     * @param length length of new name null-terminated string
     * @return BluetoothError
     */
    // BluetoothError change_name(const char* name, const uint8_t length);

    /**
     * @brief Change pincode for this Bluetooth device
     *
     * @param pin new pin code
     * @param length length of the new pincode (null-terminated string)
     * @return BluetoothError
     */
    // BluetoothError change_pin(const char* pin, const uint8_t length);

    /**
     * @brief Reads internal bluetooth status.
     * Makes sure the device is ready before attempting operations.
     * Runtime states, by priority:
     *  - NEW_DATA_AVAILABLE: unread RX data is waiting (drain it with read());
     *  - BUSY: no RX pending, but TX bytes are still in the pipes (a transfer is being
     *    pumped by update(), or the core UART TX buffer has not fully drained yet).
     *    Informational only: send() arbitrates on its own, it does not reject on this status;
     *  - READY: nothing pending on either side.
     * @note Reflects the state as of the last update() / read() / clear_received_data() call.
     * @return BluetoothStatus
     */
    BluetoothStatus get_status();

    /**
     * @brief Queries the HC-0x link state.
     * HC-05: reads the STATE pin (live, hardware-level status, valid even while a client is connected).
     * HC-06: reads the STATE pad when wired in the configuration (see en_pin / state_pin), otherwise
     *  pure software inference — an unpaired module answers a bare "AT" with "OK" even in data mode,
     *  a connected one forwards the probe bytes to the peer and stays silent (BLOCKING probe, up to
     *  BLE_UART_TX_TIMEOUT_MS while connected; the probe bytes are visible on the SPP channel).
     * Note: on some HC_06, the STATE pin *exists* on the board but is not soldered to a proper 2.54mm pin.
     * => Maybe connecting 01x06 pin header instead of the default 01x04 one can work...
     * Other device kinds: not supported (BLE_CONNECTION_UNKNOWN is reported).
     * @note the device must be initialized (init()) before calling this function.
     * @param connected connection status of the bluetooth device.
     * @return BluetoothError (OK, ARG on null pointer, NOT_INITIALIZED, FAILED when unsupported)
     */
    BluetoothError get_connection_state(BluetoothConnectionState * const connected);

    /**
     * @brief sends data over the UART TX line to the Bluetooth device and returns as soon as data is loaded.
     * This function loads the data in a temporary buffer before offloading control to hardware peripherals.
     * Use the update() function to keep the pump working.
     *
     * @param message payload (null-terminated string)
     * @param length length of the message (must not exceed SPP_TX_BUFFER_SIZE)
     * @return BluetoothError
     *  - OK: command was processed and data is being sent.
     *  - ARG: invalid arguments, or length exceeds SPP_TX_BUFFER_SIZE
     *  - NOT_INITIALIZED: device should be initialized first
     *  - FAILED: cannot send data (for an unknown reason)
     *  - BUSY: device is already processing data and is currently busy, try again later.
     */
    BluetoothError send(const char* message, const uint16_t length);

    /**
     * @brief Performs the various read/write operations and offloads
     * tasks to hardware peripheral (including DMA) to remove stress from the CPU.
     * It'll take care of loading/unloading peripheral registers and internal state machine handling.
     *
     * This method should be polled fast by client code to ensure data is processed in time.
     *
     * @return BluetoothError (OK most of the time)
     */
    BluetoothError update(void);

    /**
     * @brief Checks the size of the data received in the RX UART buffer
     * @param capacity number of bytes currently available in the internal RX buffer (never exceeds SPP_RX_BUFFER_SIZE)
     * @return BluetoothError (OVERFLOW if some bytes were discarded because the RX buffer was full)
     */
    BluetoothError get_new_data_length(uint16_t * const capacity);

    /**
     * @brief Reads available data (UART RX'ed data) and copy it in provided buffer.
     * Use the update() function to keep the pump working.
     * Pending data never exceeds SPP_RX_BUFFER_SIZE.
     *  Note that in case the received message is too long, you may have to issue consecutive "reads" and rebuild the message yourself.
     *  E.g: read 1 (reading 30 characters) -> destination buffer is full
     *       read 2 (reading the remaining 23 characters) -> destination buffer is filled with the characters and still has some spare room.
     *      -> read 1 won't clear the 'NEW DATA AVAILABLE' flag
     *      -> read 2 will clear the 'NEW DATA AVAILABLE'.
     * @param buffer destination buffer pointer (must point to a contiguous array of N slots)
     * @param dest_capacity destination buffer total capacity. If capacity is lower than received data, only the fitting data will be copied.
     * @param written how many bytes were copied in the destination buffer.
     * @return BluetoothError
     */
    BluetoothError read(char* const buffer, const uint16_t dest_capacity, uint16_t * const written);

    /**
     * @brief Clears the internal received data (ignoring the incoming buffer).
     * This mostly clears the internal state, optionally zeroing the internal buffer.
     *
     * @param zero_buffer : if set, this function will set the whole internal buffer to 0.
     * @return BluetoothError
     */
    BluetoothError clear_received_data(bool zero_buffer);
};

/**
 * @brief Used to configure pico w cypress chip
 */
struct BleDevice
{
   // To be defined later (different endpoint, different mechanism and protocol versions)
};


#endif