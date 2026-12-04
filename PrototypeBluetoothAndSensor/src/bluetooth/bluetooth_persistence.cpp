#include "bluetooth_persistence.h"

// Specific to PlatformIO - Arduino implementation for now (CMSIS intrinsics through Arduino.h)
#include <Arduino.h>

#include <string.h>

// The RP2040 has no EEPROM: the LAST 4KB flash sector is reserved for this record.
// Erase+program goes through the RP2040 bootrom flash functions (silicon ROM, no SDK
// dependency — this is what the pico-sdk does internally). The whole flash is unmapped
// while XIP is off, so the write sequence runs from RAM (placed in .data) with
// interrupts disabled: only bootrom (ROM) code and RAM data are touched in that window.

#define BLE_FLASH_TOTAL_SIZE      (2U * 1024U * 1024U) // standard Raspberry Pi Pico (adjust for bigger variants)
#define BLE_FLASH_SECTOR_SIZE     (4096U)
#define BLE_FLASH_PAGE_SIZE       (256U)              // flash_range_program() needs a whole page
#define BLE_PERSIST_SECTOR_OFFSET (BLE_FLASH_TOTAL_SIZE - BLE_FLASH_SECTOR_SIZE)
#define BLE_PERSIST_XIP_ADDRESS   (0x10000000U + BLE_PERSIST_SECTOR_OFFSET) // memory-mapped view

#define BLE_PERSIST_MAGIC   (0x31454C42U) // "BLE1"
#define BLE_PERSIST_VERSION (1U)

/** @brief Persisted record layout (one flash page, everything past the record stays zeroed) */
struct BlePersistedRecord
{
    uint32_t magic;
    uint16_t version;
    uint16_t value; // opaque caller-defined value
    uint32_t crc;    // FNV-1a over the preceding bytes
};
static_assert(sizeof(BlePersistedRecord) == 12U, "unexpected padding in BlePersistedRecord");

// RP2040 bootrom flash function codes: ROM_TABLE_CODE(c1, c2) = (c1) | ((c2) << 8), see pico-sdk.
#define ROM_FUNC_CONNECT_INTERNAL_FLASH (0x4649U) // 'I','F'
#define ROM_FUNC_FLASH_EXIT_XIP         (0x5845U) // 'E','X'
#define ROM_FUNC_FLASH_RANGE_ERASE      (0x4552U) // 'R','E'
#define ROM_FUNC_FLASH_RANGE_PROGRAM    (0x5052U) // 'R','P'
#define ROM_FUNC_FLASH_FLUSH_CACHE      (0x4346U) // 'F','C'
#define ROM_FUNC_FLASH_ENTER_CMD_XIP    (0x5843U) // 'C','X'

typedef void (*rom_void_fn)(void);
typedef void *(*rom_table_lookup_fn)(const uint16_t *table, uint32_t code);
typedef void (*rom_flash_range_erase_fn)(uint32_t address, uint32_t count, uint32_t block_size, uint32_t sector_size);
typedef void (*rom_flash_range_program_fn)(uint32_t address, const uint8_t *data, uint32_t count);

/**
 * @brief Looks up a bootrom function pointer through the ROM function table (no SDK needed).
 * @note safe to call while executing from flash (XIP on).
 */
static void *spp_rom_func(uint32_t code)
{
    rom_table_lookup_fn lookup = (rom_table_lookup_fn)(uint32_t)*(const volatile uint16_t *)0x14;
    const uint16_t *func_table = (const uint16_t *)(uint32_t)*(const volatile uint16_t *)0x16;
    return lookup(func_table, code);
}

/**
 * @brief Erases the persistence sector and programs the record page.
 * This MUST run from RAM: the whole flash is unmapped between flash_exit_xip() and
 * flash_enter_cmd_xip(), so any code or constant fetched from flash in that window
 * would hard fault. Only bootrom (ROM) functions and RAM data are touched here.
 */
__attribute__((section(".data"), noinline))
static void spp_flash_write_record(uint32_t sector_offset,
                                   const uint8_t *page,
                                   const void *connect_flash,
                                   const void *exit_xip,
                                   const void *range_erase,
                                   const void *range_program,
                                   const void *flush_cache,
                                   const void *enter_cmd_xip)
{
    ((rom_void_fn)connect_flash)();
    ((rom_void_fn)exit_xip)();
    ((rom_flash_range_erase_fn)range_erase)(sector_offset, BLE_FLASH_SECTOR_SIZE, 4096U, 65536U);
    ((rom_flash_range_program_fn)range_program)(sector_offset, page, BLE_FLASH_PAGE_SIZE);
    ((rom_void_fn)flush_cache)(); // no-op on RP2040, mandatory on later chips
    ((rom_void_fn)enter_cmd_xip)(); // restore the XIP window: flash is memory-mapped again
}

/** @brief FNV-1a 32 bits: tiny, good enough to detect a blank/corrupted record. */
static uint32_t ble_persist_crc(const uint8_t *data, uint32_t length)
{
    uint32_t hash = 0x811C9DC5U;

    for(uint32_t i = 0U; i < length; i++)
    {
        hash ^= (uint32_t)data[i];
        hash *= 0x01000193U;
    }

    return hash;
}

bool ble_persist_load_u16(uint16_t * const out_value)
{
    const BlePersistedRecord *stored = (const BlePersistedRecord *)BLE_PERSIST_XIP_ADDRESS;

    if((stored->magic != BLE_PERSIST_MAGIC) || (stored->version != BLE_PERSIST_VERSION))
    {
        // Blank (0xFFFFFFFF) or unknown/foreign content: start from scratch.
        return false;
    }

    if(ble_persist_crc((const uint8_t *)stored, 8U) != stored->crc)
    {
        return false; // corrupted record
    }

    // Value decoding/validation is up to the caller (it owns the semantic).
    *out_value = stored->value;
    return true;
}

bool ble_persist_save_u16(uint16_t value)
{
    uint8_t page[BLE_FLASH_PAGE_SIZE] = {0};
    BlePersistedRecord *record = (BlePersistedRecord *)page;

    record->magic = BLE_PERSIST_MAGIC;
    record->version = BLE_PERSIST_VERSION;
    record->value = value;
    record->crc = ble_persist_crc(page, 8U);

    // Same content as what is already stored: spare the flash.
    if(0 == memcmp((const void *)BLE_PERSIST_XIP_ADDRESS, page, BLE_FLASH_PAGE_SIZE))
    {
        return true;
    }

    // Look up the bootrom flash functions while executing from flash is still safe.
    void *connect_flash = spp_rom_func(ROM_FUNC_CONNECT_INTERNAL_FLASH);
    void *exit_xip = spp_rom_func(ROM_FUNC_FLASH_EXIT_XIP);
    void *range_erase = spp_rom_func(ROM_FUNC_FLASH_RANGE_ERASE);
    void *range_program = spp_rom_func(ROM_FUNC_FLASH_RANGE_PROGRAM);
    void *flush_cache = spp_rom_func(ROM_FUNC_FLASH_FLUSH_CACHE);
    void *enter_cmd_xip = spp_rom_func(ROM_FUNC_FLASH_ENTER_CMD_XIP);

    if((connect_flash == nullptr) || (exit_xip == nullptr) || (range_erase == nullptr)
    || (range_program == nullptr) || (flush_cache == nullptr) || (enter_cmd_xip == nullptr))
    {
        return false; // should never happen on a RP2040
    }

    // The write sequence runs from RAM with interrupts disabled (see spp_flash_write_record):
    // any flash-resident code — including the IRQ vectors — is unreachable while XIP is off.
    // Called through a function pointer to avoid any linker long-branch trick.
    uint32_t primask = __get_PRIMASK();
    __disable_irq();
    void (*write_fn)(uint32_t, const uint8_t *, const void *, const void *, const void *, const void *, const void *, const void *) = spp_flash_write_record;
    write_fn(BLE_PERSIST_SECTOR_OFFSET, page, connect_flash, exit_xip, range_erase, range_program, flush_cache, enter_cmd_xip);
    __set_PRIMASK(primask);

    return true;
}
