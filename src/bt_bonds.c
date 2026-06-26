#include "bt_bonds.h"
#include "bt_classic_hid.h"
#include "bt_ble_hogp.h"
#include <string.h>
#include <stdio.h>
#include "btstack.h"

// Cached slot table (kept in RAM, written through to flash on changes).
static persistent_storage_t s_ps;

void bt_bonds_init(void) {
    flash_store_read(&s_ps);
}

const bond_slot_t *bt_bonds_slot(uint8_t idx) {
    if (idx >= BOND_SLOT_COUNT) return NULL;
    return &s_ps.slots[idx];
}

static bool save(void) {
    return flash_store_write(&s_ps);
}

void bt_bonds_reconnect_all(void) {
    for (uint8_t i = 0; i < BOND_SLOT_COUNT; i++) {
        const bond_slot_t *s = &s_ps.slots[i];
        if (!s->active) continue;
        if (s->transport == BOND_TRANSPORT_CLASSIC) {
            bt_classic_hid_connect(s->addr);
        } else {
            bt_ble_hogp_connect(s->addr, s->addr_type);
        }
    }
}

int bt_bonds_record(bond_transport_t transport, bond_dev_type_t dev_type,
                    uint8_t addr_type, const uint8_t addr[6], const char *name) {
    // Already bonded? Update in place.
    for (uint8_t i = 0; i < BOND_SLOT_COUNT; i++) {
        if (s_ps.slots[i].active && memcmp(s_ps.slots[i].addr, addr, 6) == 0) {
            s_ps.slots[i].transport = transport;
            s_ps.slots[i].dev_type  = dev_type;
            s_ps.slots[i].addr_type = addr_type;
            if (name) {
                strncpy(s_ps.slots[i].name, name, BOND_NAME_LEN - 1);
                s_ps.slots[i].name[BOND_NAME_LEN - 1] = '\0';
            }
            save();
            return i;
        }
    }
    // Allocate first empty slot.
    for (uint8_t i = 0; i < BOND_SLOT_COUNT; i++) {
        if (s_ps.slots[i].active) continue;
        bond_slot_t *s = &s_ps.slots[i];
        memset(s, 0, sizeof(*s));
        s->active = 1;
        s->transport = transport;
        s->dev_type = dev_type;
        s->addr_type = addr_type;
        memcpy(s->addr, addr, 6);
        if (name) {
            strncpy(s->name, name, BOND_NAME_LEN - 1);
            s->name[BOND_NAME_LEN - 1] = '\0';
        }
        save();
        return i;
    }
    return -1;
}

// Find the LE device DB index for an address, or -1 if not present.
static int le_db_find(uint8_t addr_type, const uint8_t addr[6]) {
    int count = le_device_db_count();
    for (int i = 0; i < count; i++) {
        int t;
        bd_addr_t a;
        sm_key_t irk;
        le_device_db_info(i, &t, a, irk);
        if (t == addr_type && memcmp(a, addr, 6) == 0) return i;
    }
    return -1;
}

bool bt_bonds_remove(uint8_t idx) {
    if (idx >= BOND_SLOT_COUNT) return false;
    bond_slot_t *s = &s_ps.slots[idx];
    if (!s->active) return false;

    // Tell BTstack to forget the bond crypto.
    bd_addr_t addr;
    memcpy(addr, s->addr, 6);
    if (s->transport == BOND_TRANSPORT_CLASSIC) {
        gap_drop_link_key_for_bd_addr(addr);
    } else {
        int dev_idx = le_db_find(s->addr_type, s->addr);
        if (dev_idx >= 0) le_device_db_remove(dev_idx);
    }

    memset(s, 0, sizeof(*s));
    save();
    return true;
}

void bt_bonds_factory_reset(void) {
    // Wipe identity sector.
    flash_store_factory_reset();

    // Drop all Classic link keys via the GAP shortcut.
    gap_delete_all_link_keys();

    // Walk LE device DB and remove every entry. le_device_db_count() shrinks
    // each pass since indices reflow, so we have to either loop-from-top or
    // restart. Simplest: keep removing index 0 until count is 0.
    while (le_device_db_count() > 0) {
        le_device_db_remove(0);
    }

    // Reload empty state into RAM cache.
    flash_store_read(&s_ps);
}
