#include "flash_store.h"
#include <string.h>
#include "pico/flash.h"          // flash_safe_execute (SDK ≥ 2.0)
#include "hardware/flash.h"      // flash_range_erase / flash_range_program
#include "hardware/regs/addressmap.h"  // XIP_BASE
#include "pico/error.h"

// Reserve the LAST 4KB sector of flash for our state.
// The linker doesn't know about this reservation; flash_store_init() asserts
// the program binary doesn't extend into it.
#define FLASH_STORE_OFFSET    (PICO_FLASH_SIZE_BYTES - FLASH_SECTOR_SIZE)
#define FLASH_STORE_XIP_ADDR  ((const uint8_t *)(XIP_BASE + FLASH_STORE_OFFSET))

// flash_range_program requires FLASH_PAGE_SIZE-aligned size & buffer.
// persistent_storage_t is 272B → round up to 512B (2 pages). Rest = 0xFF.
#define WRITE_BUF_SIZE \
    (((sizeof(persistent_storage_t) + FLASH_PAGE_SIZE - 1) / FLASH_PAGE_SIZE) \
     * FLASH_PAGE_SIZE)

static uint8_t __attribute__((aligned(FLASH_PAGE_SIZE))) g_write_buf[WRITE_BUF_SIZE];

// Linker symbol marking end of program in flash. Set by the standard
// Pico SDK linker script.
extern char __flash_binary_end[];

void flash_store_init(void) {
    uintptr_t prog_end_offset = (uintptr_t)__flash_binary_end - XIP_BASE;
    if (prog_end_offset > FLASH_STORE_OFFSET) {
        // Binary has grown into our reserved sector. Halt rather than corrupt.
        panic("flash_store: binary end 0x%x overlaps reserved sector at 0x%x",
              prog_end_offset, FLASH_STORE_OFFSET);
    }
}

void flash_store_read(persistent_storage_t *out) {
    memcpy(out, FLASH_STORE_XIP_ADDR, sizeof(persistent_storage_t));
    if (out->magic != BT_BRIDGE_FLASH_MAGIC ||
        out->version != BT_BRIDGE_FLASH_VERSION) {
        memset(out, 0, sizeof(persistent_storage_t));
        out->magic         = BT_BRIDGE_FLASH_MAGIC;
        out->version       = BT_BRIDGE_FLASH_VERSION;
        out->boot_mode     = 0x00;   // RICH
        out->fixed_passkey = BT_BRIDGE_DEFAULT_PASSKEY;
    }
    // Upgrade path: never-written field reads 0xFFFFFFFF (erased flash).
    if (out->fixed_passkey == 0xFFFFFFFFu) {
        out->fixed_passkey = BT_BRIDGE_DEFAULT_PASSKEY;
    }
}

// Runs with core1 locked out and IRQs disabled. Must be short.
// Both ops are in RAM (flash_range_* are __not_in_flash_func).
static void flash_write_op(void *param) {
    (void) param;
    flash_range_erase(FLASH_STORE_OFFSET, FLASH_SECTOR_SIZE);
    flash_range_program(FLASH_STORE_OFFSET, g_write_buf, WRITE_BUF_SIZE);
}

static void flash_erase_op(void *param) {
    (void) param;
    flash_range_erase(FLASH_STORE_OFFSET, FLASH_SECTOR_SIZE);
}

bool flash_store_write(const persistent_storage_t *in) {
    memset(g_write_buf, 0xFF, WRITE_BUF_SIZE);
    memcpy(g_write_buf, in, sizeof(persistent_storage_t));
    return flash_safe_execute(flash_write_op, NULL, 1000) == PICO_OK;
}

bool flash_store_factory_reset(void) {
    return flash_safe_execute(flash_erase_op, NULL, 1000) == PICO_OK;
}
