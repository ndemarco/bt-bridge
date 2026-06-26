#include "cli.h"
#include "flash_store.h"
#include "bt_bonds.h"
#include "bt_classic_hid.h"
#include "bt_ble_hogp.h"

#include <stdio.h>
#include <stdarg.h>
#include <string.h>
#include <stdlib.h>
#include "tusb.h"
#include "btstack_run_loop.h"

#define CLI_TICK_MS 20
#define CLI_LINE_MAX 128

static char    s_line[CLI_LINE_MAX];
static uint8_t s_len = 0;
static bool    s_was_mounted = false;     // for banner-on-connect edge detection
static bool    s_debug = false;           // gates cli_dbg() output
static btstack_timer_source_t s_timer;

// All write helpers always attempt the write — no tud_cdc_connected() guard.
// TinyUSB buffers if no one's reading. The previous DTR-based guard was
// silently dropping passkey notifications when TeraTerm wasn't asserting DTR.

static void cli_print(const char *s) {
    if (!tud_mounted()) return;
    tud_cdc_write_str(s);
    tud_cdc_write_flush();
}

void cli_log(const char *fmt, ...) {
    if (!tud_mounted()) return;
    char buf[160];
    va_list ap;
    va_start(ap, fmt);
    int n = vsnprintf(buf, sizeof(buf), fmt, ap);
    va_end(ap);
    if (n > 0) {
        tud_cdc_write(buf, (uint32_t) ((n < (int) sizeof(buf)) ? n : (int) sizeof(buf)));
        tud_cdc_write_flush();
    }
}

void cli_dbg(const char *fmt, ...) {
    if (!s_debug || !tud_mounted()) return;
    char buf[160];
    va_list ap;
    va_start(ap, fmt);
    int n = vsnprintf(buf, sizeof(buf), fmt, ap);
    va_end(ap);
    if (n > 0) {
        tud_cdc_write(buf, (uint32_t) ((n < (int) sizeof(buf)) ? n : (int) sizeof(buf)));
        tud_cdc_write_flush();
    }
}

bool cli_debug_enabled(void) { return s_debug; }

static void cli_printf(const char *fmt, ...) {
    if (!tud_mounted()) return;
    char buf[160];
    va_list ap;
    va_start(ap, fmt);
    int n = vsnprintf(buf, sizeof(buf), fmt, ap);
    va_end(ap);
    if (n > 0) {
        tud_cdc_write(buf, (uint32_t)((n < (int)sizeof(buf)) ? n : (int)sizeof(buf)));
        tud_cdc_write_flush();
    }
}

static void cli_prompt(void) {
    cli_print("\r\nbt-bridge> ");
}

static void cli_banner(void) {
    cli_print("\r\n"
              "==============================\r\n"
              " bt-bridge CDC console\r\n"
              " commands: btb list | pair | remove <n> | bootmode <rich|simple> | clearall\r\n"
              "==============================");
    cli_prompt();
}

static void cmd_list(void) {
    cli_print("slot active transport dev addr               name\r\n");
    for (uint8_t i = 0; i < BOND_SLOT_COUNT; i++) {
        const bond_slot_t *s = bt_bonds_slot(i);
        if (!s) continue;
        const char *t  = (s->transport == BOND_TRANSPORT_BLE) ? "BLE     " : "Classic ";
        const char *d  = (s->dev_type == BOND_DEV_KEYBOARD) ? "kb   " :
                        (s->dev_type == BOND_DEV_MOUSE)    ? "mouse" :
                        (s->dev_type == BOND_DEV_COMBO)    ? "combo" : "?    ";
        cli_printf("%-4u %-6u %s %s %02x:%02x:%02x:%02x:%02x:%02x  %s\r\n",
                   i, s->active, t, d,
                   s->addr[0], s->addr[1], s->addr[2],
                   s->addr[3], s->addr[4], s->addr[5],
                   s->active ? s->name : "");
    }
}

static void cmd_pair(const char *arg) {
    (void) arg;  // arg ignored — we don't pre-classify dev_type
    bt_classic_hid_open_pairing(30000);
    bt_ble_hogp_open_pairing(30000);
    cli_print("OK pairing window open (30s)\r\n");
}

static void cmd_remove(const char *arg) {
    if (!arg) { cli_print("ERR usage: btb remove <slot>\r\n"); return; }
    int n = atoi(arg);
    if (n < 0 || n >= BOND_SLOT_COUNT) {
        cli_print("ERR slot out of range\r\n");
        return;
    }
    cli_print(bt_bonds_remove((uint8_t)n) ? "OK\r\n" : "ERR slot empty\r\n");
}

static void cmd_bootmode(const char *arg) {
    if (!arg) { cli_print("ERR usage: btb bootmode <rich|simple>\r\n"); return; }
    persistent_storage_t ps;
    flash_store_read(&ps);
    if (strcmp(arg, "rich") == 0)   ps.boot_mode = 0x00;
    else if (strcmp(arg, "simple") == 0) ps.boot_mode = 0x01;
    else { cli_print("ERR mode must be rich|simple\r\n"); return; }
    if (flash_store_write(&ps)) cli_print("OK reboot to apply\r\n");
    else                        cli_print("ERR flash write failed\r\n");
}

static void cmd_clearall(void) {
    bt_bonds_factory_reset();
    cli_print("OK all bonds wiped\r\n");
}

static void cmd_debug(const char *arg) {
    if (!arg) {
        cli_printf("OK debug %s\r\n", s_debug ? "on" : "off");
        return;
    }
    if (strcmp(arg, "on") == 0)  { s_debug = true;  cli_print("OK debug on\r\n");  return; }
    if (strcmp(arg, "off") == 0) { s_debug = false; cli_print("OK debug off\r\n"); return; }
    cli_print("ERR usage: btb debug [on|off]\r\n");
}

static void cmd_passkey(const char *arg) {
    persistent_storage_t ps;
    flash_store_read(&ps);

    if (!arg) {
        cli_printf("OK current Simple-mode passkey: %06lu (default %06u)\r\n"
                   "    set:   btb passkey set <NNNNNN>   (0..999999)\r\n"
                   "    reset: btb passkey reset          (back to default)\r\n",
                   (unsigned long) ps.fixed_passkey,
                   BT_BRIDGE_DEFAULT_PASSKEY);
        return;
    }
    if (strcmp(arg, "reset") == 0) {
        ps.fixed_passkey = BT_BRIDGE_DEFAULT_PASSKEY;
        cli_print(flash_store_write(&ps) ? "OK reset\r\n" : "ERR flash write failed\r\n");
        return;
    }
    if (strncmp(arg, "set ", 4) == 0 || strncmp(arg, "set\t", 4) == 0) {
        const char *val = arg + 4;
        while (*val == ' ' || *val == '\t') val++;
        char *end;
        unsigned long n = strtoul(val, &end, 10);
        if (end == val || *end != '\0' || n > 999999u) {
            cli_print("ERR passkey must be 0..999999\r\n");
            return;
        }
        ps.fixed_passkey = (uint32_t) n;
        if (flash_store_write(&ps)) {
            cli_printf("OK passkey set to %06lu (active in Simple mode after reboot)\r\n", n);
        } else {
            cli_print("ERR flash write failed\r\n");
        }
        return;
    }
    cli_print("ERR usage: btb passkey [set <NNNNNN> | reset]\r\n");
}

// Short cheat-sheet — bare `?`, `btb ?`, bare `btb`.
static void cmd_help_short(void) {
    cli_print(
        "commands (use 'btb help' for full detail, 'btb help <cmd>' per-command):\r\n"
        "  btb list                          show bonded slot table\r\n"
        "  btb pair                          open 30s pair window (Classic + BLE)\r\n"
        "  btb remove <slot>                 wipe a bonded slot by index 0..3\r\n"
        "  btb bootmode <rich|simple>        switch USB descriptor set (reboot)\r\n"
        "  btb passkey [set <NNNNNN>|reset]  Simple-mode fixed passkey\r\n"
        "  btb debug [on|off]                verbose diagnostic logs\r\n"
        "  btb clearall                      factory reset\r\n"
        "  btb help [cmd] | btb ? | ?        this list / full help / single section\r\n"
    );
}

// Per-command detailed help. Looked up by command name.
typedef struct { const char *name; const char *body; } help_topic_t;
static const help_topic_t s_help_topics[] = {
    { "list",
        "btb list\r\n"
        "    Print the bonded peripheral table. 4 slots total (0..3).\r\n"
        "    Columns: slot index, active flag, transport (Classic/BLE),\r\n"
        "    device type (kb/mouse/combo/?), address (6 bytes hex), name.\r\n"
        "    A slot with active=0 is empty. Empty slots show all zeros.\r\n"
    },
    { "pair",
        "btb pair\r\n"
        "    Open a pairing window for both transports simultaneously:\r\n"
        "      Classic: discoverable + inquiry scan\r\n"
        "      BLE:     active scan, looking for HID service UUID 0x1812\r\n"
        "    Window auto-closes after 30 seconds OR on first successful\r\n"
        "    pair. Put the peripheral in pair mode (long-press its slot\r\n"
        "    button until rapid flash) within the window.\r\n"
        "\r\n"
        "    For BLE keyboards: a 6-digit passkey will appear in this CDC\r\n"
        "    stream prefixed 'PAIRING PASSKEY (BLE): NNNNNN'. Type those\r\n"
        "    digits on the keyboard and press Enter.\r\n"
        "\r\n"
        "    Auto-pair note: if zero bonds exist at boot, the bridge opens\r\n"
        "    an indefinite pair window automatically — no need to type\r\n"
        "    'btb pair'. After the first bond, normal reconnect resumes.\r\n"
    },
    { "remove",
        "btb remove <slot>\r\n"
        "    Wipe one bonded slot by index (0..3). Erases both our slot\r\n"
        "    entry in flash and BTstack's stored link key for that peer.\r\n"
        "    Any active connection to that peer is dropped.\r\n"
        "\r\n"
        "    Note: the peripheral itself still has the bridge stored in\r\n"
        "    its own bond memory. To re-pair you'll need to factory-reset\r\n"
        "    the peripheral's slot (long-press its slot button 5+ sec).\r\n"
    },
    { "bootmode",
        "btb bootmode <rich|simple>\r\n"
        "    Change which USB descriptor set the bridge presents on next\r\n"
        "    power-up. Persisted in flash. Reboot to apply.\r\n"
        "\r\n"
        "    rich   = HID + CDC + MSC (this console + the BTB drive).\r\n"
        "             Modern host OS, normal everyday use.\r\n"
        "    simple = Two boot-protocol HID interfaces only (keyboard +\r\n"
        "             mouse). No CDC, no MSC. Strict-USB-Legacy hosts:\r\n"
        "             1996-era PC BIOSes, UEFI setup, KVM switches.\r\n"
        "\r\n"
        "    Lockout recovery (no CDC in Simple): 5 fast taps on the\r\n"
        "    BOOTSEL button post-boot wipes flash and reverts to Rich.\r\n"
    },
    { "passkey",
        "btb passkey                    show current fixed passkey\r\n"
        "btb passkey set <NNNNNN>       set fixed passkey (0..999999)\r\n"
        "btb passkey reset              reset to default 112233\r\n"
        "\r\n"
        "    In Simple mode the bridge has no display surface for a\r\n"
        "    randomly-generated passkey, so it uses this stored fixed\r\n"
        "    value during Passkey Entry pairing. Default: 112233.\r\n"
        "\r\n"
        "    In Rich mode the passkey is random per pair and displayed\r\n"
        "    via this CDC stream — the stored value is ignored.\r\n"
        "\r\n"
        "    Pre-pairing tip: pair the peripheral in Rich mode (random\r\n"
        "    passkey) once, then switch to Simple mode for the BIOS\r\n"
        "    machine. The bond survives the mode switch; no re-pair.\r\n"
    },
    { "debug",
        "btb debug [on|off]\r\n"
        "    Toggle verbose diagnostic logs. Default off.\r\n"
        "    Without argument, prints the current state.\r\n"
        "\r\n"
        "    With debug on you'll see:\r\n"
        "      - Per-advertising-report logs during pair scan\r\n"
        "      - GATT service / characteristic discovery dumps\r\n"
        "      - CCCD writes per input characteristic\r\n"
        "      - HID report kind detection\r\n"
        "    Adverts are deduped: only first sighting of an address +\r\n"
        "    only logged again if RSSI shifts by >=8 dBm.\r\n"
    },
    { "clearall",
        "btb clearall\r\n"
        "    Factory reset. Wipes:\r\n"
        "      - Our flash slot table (4 slots, magic, passkey, mode)\r\n"
        "      - BTstack's TLV bond storage (Classic link keys, BLE LTK/IRK)\r\n"
        "    Active connections drop. Boot mode resets to Rich.\r\n"
        "    Passkey resets to 112233.\r\n"
        "\r\n"
        "    After clearall the bridge enters auto-pair mode: the next\r\n"
        "    HID peripheral that advertises is paired automatically.\r\n"
    },
    { "help",
        "btb help [<command>]\r\n"
        "    No argument: print full help for every command.\r\n"
        "    With argument: print detailed help for that command only.\r\n"
        "    Short cheat-sheet: bare '?', 'btb ?', or bare 'btb'.\r\n"
    },
};

static void cmd_help_topic(const char *cmd) {
    for (size_t i = 0; i < sizeof(s_help_topics)/sizeof(s_help_topics[0]); i++) {
        if (strcmp(s_help_topics[i].name, cmd) == 0) {
            cli_print(s_help_topics[i].body);
            return;
        }
    }
    cli_printf("ERR no help for '%s' (try 'btb help')\r\n", cmd);
}

static void cmd_help_full(void) {
    cli_print(
        "bt-bridge — Bluetooth HID <-> USB HID bridge for Raspberry Pi Pico W.\r\n"
        "\r\n"
        "USAGE:\r\n"
        "    All commands begin with 'btb '. Output lines starting with 'OK'\r\n"
        "    indicate success, 'ERR' indicate failure. Event lines bracket-prefix\r\n"
        "    a category, e.g. '[BLE]', '[INFO]', '[PASSKEY]'.\r\n"
        "\r\n"
    );
    for (size_t i = 0; i < sizeof(s_help_topics)/sizeof(s_help_topics[0]); i++) {
        cli_print(s_help_topics[i].body);
        cli_print("\r\n");
    }
    cli_print(
        "FILES on the BT-BRIDGE mass-storage volume (Rich mode):\r\n"
        "    BTB.HTM    WebSerial UI for any Chromium browser\r\n"
        "    BTB.PS1    Windows PowerShell companion script\r\n"
        "    BTB.SH     Linux / macOS / FreeBSD bash companion script\r\n"
        "\r\n"
        "BOOT MODES:\r\n"
        "    Rich     HID (composite) + CDC + MSC. Modern OS, everyday use.\r\n"
        "    Simple   Two boot-HID interfaces only. BIOS/UEFI/KVM compatible.\r\n"
        "\r\n"
        "FACTORY RESET:\r\n"
        "    'btb clearall' from CDC (Rich only)\r\n"
        "    5 fast BOOTSEL taps post-boot (works in both modes)\r\n"
    );
}

static void dispatch(char *line) {
    while (*line == ' ' || *line == '\t') line++;

    // Bare `?` outside `btb ` prefix → short cheat-sheet.
    if (strcmp(line, "?") == 0)    { cmd_help_short(); return; }
    if (strcmp(line, "help") == 0) { cmd_help_full();  return; }

    if (strncmp(line, "btb", 3) != 0 || (line[3] != ' ' && line[3] != '\0')) {
        cli_print("ERR commands start with 'btb ' (try '?' or 'btb help')\r\n");
        return;
    }
    // Skip past "btb" and any whitespace; bare "btb" → short cheat-sheet.
    char *cmd = line + 3;
    while (*cmd == ' ' || *cmd == '\t') cmd++;
    if (*cmd == '\0') { cmd_help_short(); return; }

    char *arg = strchr(cmd, ' ');
    if (arg) { *arg++ = '\0'; while (*arg == ' ') arg++; if (!*arg) arg = NULL; }

    if      (strcmp(cmd, "list") == 0)     cmd_list();
    else if (strcmp(cmd, "pair") == 0)     cmd_pair(arg);
    else if (strcmp(cmd, "remove") == 0)   cmd_remove(arg);
    else if (strcmp(cmd, "bootmode") == 0) cmd_bootmode(arg);
    else if (strcmp(cmd, "passkey") == 0)  cmd_passkey(arg);
    else if (strcmp(cmd, "debug") == 0)    cmd_debug(arg);
    else if (strcmp(cmd, "clearall") == 0) cmd_clearall();
    else if (strcmp(cmd, "help") == 0)     { arg ? cmd_help_topic(arg) : cmd_help_full(); }
    else if (strcmp(cmd, "?") == 0)        cmd_help_short();
    else                                   cli_printf("ERR unknown command '%s' (try 'btb help')\r\n", cmd);
}

static void tick(btstack_timer_source_t *ts) {
    // Banner on first-mount edge.
    bool mounted = tud_mounted();
    if (mounted && !s_was_mounted) {
        cli_banner();
    }
    s_was_mounted = mounted;

    while (tud_cdc_available()) {
        char c;
        uint32_t n = tud_cdc_read(&c, 1);
        if (n == 0) break;
        if (c == '\r' || c == '\n') {
            cli_print("\r\n");                  // echo Enter
            if (s_len > 0) {
                s_line[s_len] = '\0';
                dispatch(s_line);
                s_len = 0;
            }
            cli_prompt();
        } else if (c == 0x7F || c == 0x08) {    // backspace / DEL
            if (s_len > 0) {
                s_len--;
                cli_print("\b \b");              // erase char visually
            }
        } else if (s_len < CLI_LINE_MAX - 1 && c >= 0x20 && c < 0x7F) {
            s_line[s_len++] = c;
            tud_cdc_write(&c, 1);                // echo printable
            tud_cdc_write_flush();
        }
    }
    btstack_run_loop_set_timer(ts, CLI_TICK_MS);
    btstack_run_loop_add_timer(ts);
}

void cli_init(void) {
    s_timer.process = tick;
    btstack_run_loop_set_timer(&s_timer, CLI_TICK_MS);
    btstack_run_loop_add_timer(&s_timer);
}
