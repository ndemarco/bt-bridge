// Read-only FAT12 disk image holding btb.ps1 / btb.sh / btb.htm. Mounted
// at the host as a small removable drive in Rich mode (omitted in Simple).
//
// Three files:
//   BTB.PS1   PowerShell companion (Windows)         — direct CDC bridge
//   BTB.SH    Bash companion (Linux/macOS/BSD)       — direct CDC bridge
//   BTB.HTM   WebSerial UI for any Chromium browser  — double-click → GUI
//
// The image is computed at compile time as a static array of N × 512B
// sectors. TinyUSB's MSC callbacks dispatch SCSI reads to the right offset.
// Writes are refused.

#include <string.h>
#include <stdint.h>
#include <stdbool.h>
#include "tusb.h"

#define BLOCK_SIZE        512
#define SEC_PER_CLUSTER   4               // 2KB clusters → keeps FAT12 in 1 sector
#define CLUSTER_BYTES     (SEC_PER_CLUSTER * BLOCK_SIZE)
// 1024 sectors × 512B = 512KB volume. With 2KB clusters → 256 clusters,
// fits in a single-sector FAT12. ~510KB usable after 3 sectors of overhead.
#define BLOCK_COUNT       1024

// ---- Embedded script bodies ----
static const char s_btb_ps1[] =
"# btb.ps1 — Windows companion for bt-bridge. See bt-bridge spec §8.\r\n"
"param([Parameter(ValueFromRemainingArguments)]$args)\r\n"
"$port = Get-PnpDevice -Class Ports | Where-Object FriendlyName -like '*bt-bridge*' | ForEach-Object { ($_.FriendlyName -split '\\(|\\)')[1] }\r\n"
"if (-not $port) { Write-Error 'bt-bridge CDC port not found'; exit 1 }\r\n"
"$sp = New-Object System.IO.Ports.SerialPort $port,115200,'None',8,'One'\r\n"
"$sp.NewLine = \"`r`n\"; $sp.ReadTimeout = 2000; $sp.Open()\r\n"
"$sp.WriteLine('btb ' + ($args -join ' '))\r\n"
"try { while ($true) { Write-Output $sp.ReadLine() } } catch {}\r\n"
"$sp.Close()\r\n";

static const char s_btb_sh[] =
"#!/usr/bin/env bash\n"
"# btb.sh — Linux companion for bt-bridge. See bt-bridge spec §8.\n"
"set -e\n"
"PORT=$(ls /dev/serial/by-id/*bt-bridge* 2>/dev/null | head -1)\n"
"[ -z \"$PORT\" ] && PORT=$(ls /dev/ttyACM* 2>/dev/null | head -1)\n"
"[ -z \"$PORT\" ] && { echo 'bt-bridge CDC port not found' >&2; exit 1; }\n"
"stty -F \"$PORT\" 115200 raw -echo\n"
"exec 3<>\"$PORT\"\n"
"printf 'btb %s\\r\\n' \"$*\" >&3\n"
"timeout 2 cat <&3\n";

// WebSerial UI — double-click in any file manager to open in a browser.
// Requires a Chromium-based browser (Chrome/Edge/Brave/Opera). On file://
// some Chromium builds need chrome://flags/#enable-experimental-web-platform-features.
static const char s_btb_html[] =
"<!DOCTYPE html>\n"
"<html lang=\"en\"><head><meta charset=\"utf-8\"><title>bt-bridge</title>\n"
"<style>\n"
"body{font-family:system-ui,sans-serif;max-width:760px;margin:2em auto;padding:1em;color:#222}\n"
"h1{margin:0 0 .3em;font-size:1.5em}h2{margin:1.2em 0 .3em;font-size:1.1em}\n"
"button{font-size:1em;padding:.5em 1em;margin:.2em;cursor:pointer}button:disabled{opacity:.5;cursor:default}\n"
"#status{margin:1em 0;padding:.5em;background:#eee;border-radius:4px}#status.ok{background:#cfc}\n"
".passkey{font-size:3em;text-align:center;background:#ffe;padding:.5em;border:3px solid orange;border-radius:8px;margin:1em 0;letter-spacing:.2em;font-family:monospace}\n"
"table{width:100%;border-collapse:collapse;margin:1em 0}\n"
"th,td{text-align:left;padding:.4em;border-bottom:1px solid #ddd;font-family:monospace;font-size:.9em}\n"
"th{background:#f4f4f4}\n"
"#log{background:#222;color:#9f9;padding:1em;font-family:monospace;font-size:.8em;max-height:240px;overflow:auto;white-space:pre-wrap}\n"
".danger{background:#fcc}.warn{padding:1em;background:#ffd;border-left:4px solid orange;margin:1em 0}\n"
"</style></head><body>\n"
"<h1>bt-bridge</h1>\n"
"<div id=\"warn\" class=\"warn\" style=\"display:none\">This page uses the WebSerial API. Use a Chromium-based browser (Chrome / Edge / Brave / Opera). For file:// access you may need chrome://flags/#enable-experimental-web-platform-features.</div>\n"
"<button id=\"connect\">Connect to bt-bridge</button>\n"
"<div id=\"status\">Not connected</div>\n"
"<div id=\"passkey-box\" style=\"display:none\"><h2>Pairing passkey</h2><p>Type this on the keyboard, then press Enter:</p><div class=\"passkey\" id=\"passkey-val\"></div></div>\n"
"<h2>Bonded peripherals</h2>\n"
"<table><thead><tr><th>Slot</th><th>Active</th><th>Transport</th><th>Type</th><th>Address</th><th>Name</th><th></th></tr></thead><tbody id=\"slots-body\"><tr><td colspan=\"7\">Connect to see slots</td></tr></tbody></table>\n"
"<button id=\"pair\">Pair new</button> <button id=\"refresh\">Refresh</button> <button id=\"clear\" class=\"danger\">Clear all</button>\n"
"<h2>Settings</h2>\n"
"Simple-mode passkey: <input id=\"pk\" maxlength=\"6\" pattern=\"[0-9]{1,6}\" size=\"6\"> <button id=\"set-pk\">Set</button>\n"
"<p>Debug logs: <button id=\"dbg-on\">On</button> <button id=\"dbg-off\">Off</button></p>\n"
"<details><summary>Raw log</summary><pre id=\"log\"></pre></details>\n"
"<script>\n"
"let port,reader,writer;const $=id=>document.getElementById(id);\n"
"const log=m=>{const e=$('log');e.textContent+=m+'\\n';e.scrollTop=e.scrollHeight};\n"
"const setStatus=(t,ok)=>{$('status').textContent=t;$('status').className=ok?'ok':''};\n"
"const send=async c=>{if(!writer)return;await writer.write(new TextEncoder().encode(c+'\\r\\n'))};\n"
"if(!navigator.serial){$('warn').style.display='block';$('connect').disabled=true}\n"
"async function connect(){try{port=await navigator.serial.requestPort();await port.open({baudRate:115200});writer=port.writable.getWriter();reader=port.readable.getReader();setStatus('Connected',true);$('connect').disabled=true;readLoop();setTimeout(()=>send('btb list'),200);setTimeout(()=>send('btb passkey'),400)}catch(e){log('Connect failed: '+e.message)}}\n"
"async function readLoop(){const dec=new TextDecoder();let buf='';try{while(true){const{value,done}=await reader.read();if(done)break;buf+=dec.decode(value,{stream:true});let nl;while((nl=buf.indexOf('\\n'))>=0){const line=buf.slice(0,nl).replace(/\\r$/,'');buf=buf.slice(nl+1);handle(line)}}}catch(e){log('Read loop ended: '+e.message);setStatus('Disconnected',false)}}\n"
"let inList=false,slotRows=[];\n"
"function handle(line){log(line);const m=line.match(/PAIRING PASSKEY[^:]*:\\s*(\\d+)/);if(m){$('passkey-val').textContent=m[1];$('passkey-box').style.display='block';return}\n"
"if(/pairing OK|HOGP ready|all bonds wiped/.test(line)){$('passkey-box').style.display='none';setTimeout(()=>send('btb list'),500)}\n"
"if(line.startsWith('slot active')){inList=true;slotRows=[];return}\n"
"if(inList&&/^\\d/.test(line)){slotRows.push(line);if(slotRows.length===4){inList=false;renderSlots()}}\n"
"const pm=line.match(/passkey:\\s*(\\d+)/);if(pm)$('pk').value=pm[1]}\n"
"function renderSlots(){const tb=$('slots-body');tb.innerHTML='';slotRows.forEach((r,i)=>{const p=r.trim().split(/\\s+/);const tr=document.createElement('tr');tr.innerHTML='<td>'+p[0]+'</td><td>'+(p[1]==='1'?'\\u2713':'')+'</td><td>'+p[2]+'</td><td>'+p[3]+'</td><td>'+(p[4]||'')+'</td><td>'+(p.slice(5).join(' ')||'')+'</td><td>'+(p[1]==='1'?'<button onclick=\"rm('+i+')\">Remove</button>':'')+'</td>';tb.appendChild(tr)})}\n"
"window.rm=i=>{if(confirm('Remove slot '+i+'?')){send('btb remove '+i);setTimeout(()=>send('btb list'),500)}};\n"
"$('connect').onclick=connect;\n"
"$('pair').onclick=()=>send('btb pair');\n"
"$('refresh').onclick=()=>send('btb list');\n"
"$('clear').onclick=()=>{if(confirm('Wipe ALL bonded devices?'))send('btb clearall')};\n"
"$('set-pk').onclick=()=>{const v=$('pk').value.trim();if(/^\\d{1,6}$/.test(v))send('btb passkey set '+v);else alert('Passkey must be 0-999999')};\n"
"$('dbg-on').onclick=()=>send('btb debug on');\n"
"$('dbg-off').onclick=()=>send('btb debug off');\n"
"</script></body></html>\n";

#define PS1_LEN  (sizeof(s_btb_ps1)  - 1)
#define SH_LEN   (sizeof(s_btb_sh)   - 1)
#define HTML_LEN (sizeof(s_btb_html) - 1)

// ---- FAT12 image layout ----
// Block 0:    boot sector (BPB)
// Block 1:    FAT (single sector — fits 256 entries of 12 bits = 384B)
// Block 2:    root directory
// Blocks 3+:  file data, SEC_PER_CLUSTER sectors per cluster (2KB clusters)
//
// Cluster 2 = first data cluster (blocks 3..3+SEC_PER_CLUSTER-1).

#define DATA_START_BLOCK    3
#define PS1_CLUSTERS        ((PS1_LEN  + CLUSTER_BYTES - 1) / CLUSTER_BYTES)
#define SH_CLUSTERS         ((SH_LEN   + CLUSTER_BYTES - 1) / CLUSTER_BYTES)
#define HTML_CLUSTERS       ((HTML_LEN + CLUSTER_BYTES - 1) / CLUSTER_BYTES)
#define PS1_FIRST_CLUSTER   2
#define SH_FIRST_CLUSTER    (PS1_FIRST_CLUSTER  + PS1_CLUSTERS)
#define HTML_FIRST_CLUSTER  (SH_FIRST_CLUSTER   + SH_CLUSTERS)

// Static image (zero-initialized so all unused bytes are 0x00; we fill in
// the active parts via lookup in tud_msc_read10_cb rather than statically
// because computing FAT12 entries at compile time in C is painful).
// Instead: build each sector on demand into a scratch buffer.

static uint16_t fat12_entry(uint16_t cluster) {
    // Return the FAT12 entry for the given cluster:
    //   0x000 = free
    //   0x002..0xFEF = next cluster in chain
    //   0xFF8..0xFFF = end-of-chain
    //   0xFF7 = bad
    //   PS1 chain: PS1_FIRST_CLUSTER..PS1_FIRST_CLUSTER+PS1_CLUSTERS-1
    //   SH  chain: SH_FIRST_CLUSTER ..SH_FIRST_CLUSTER+SH_CLUSTERS-1
    if (cluster == 0) return 0xFF8;  // media descriptor mirror
    if (cluster == 1) return 0xFFF;  // reserved

    if (cluster >= PS1_FIRST_CLUSTER && cluster < PS1_FIRST_CLUSTER + PS1_CLUSTERS) {
        uint16_t next = cluster + 1;
        return (next == PS1_FIRST_CLUSTER + PS1_CLUSTERS) ? 0xFFF : next;
    }
    if (cluster >= SH_FIRST_CLUSTER && cluster < SH_FIRST_CLUSTER + SH_CLUSTERS) {
        uint16_t next = cluster + 1;
        return (next == SH_FIRST_CLUSTER + SH_CLUSTERS) ? 0xFFF : next;
    }
    if (cluster >= HTML_FIRST_CLUSTER && cluster < HTML_FIRST_CLUSTER + HTML_CLUSTERS) {
        uint16_t next = cluster + 1;
        return (next == HTML_FIRST_CLUSTER + HTML_CLUSTERS) ? 0xFFF : next;
    }
    return 0x000;
}

static void build_boot_sector(uint8_t *out) {
    memset(out, 0, BLOCK_SIZE);
    out[0] = 0xEB; out[1] = 0x3C; out[2] = 0x90;          // jmp/nop
    memcpy(&out[3], "MSDOS5.0", 8);                       // OEM name
    out[11] = (uint8_t)(BLOCK_SIZE & 0xFF);                // bytes/sec lo
    out[12] = (uint8_t)((BLOCK_SIZE >> 8) & 0xFF);         // bytes/sec hi
    out[13] = SEC_PER_CLUSTER;                             // sec/cluster
    out[14] = 1;  out[15] = 0;                             // reserved sectors
    out[16] = 1;                                           // num FATs
    out[17] = 16; out[18] = 0;                             // root dir entries (16 = 1 sector)
    out[19] = (uint8_t)(BLOCK_COUNT & 0xFF);
    out[20] = (uint8_t)((BLOCK_COUNT >> 8) & 0xFF);        // total sectors
    out[21] = 0xF8;                                        // media descriptor (fixed disk)
    out[22] = 1;  out[23] = 0;                             // sectors per FAT
    out[24] = 1;  out[25] = 0;                             // sectors per track
    out[26] = 1;  out[27] = 0;                             // num heads
    out[36] = 0x80;                                        // drive number
    out[38] = 0x29;                                        // extended boot sig
    out[39] = 'B'; out[40] = 'T'; out[41] = 'B'; out[42] = '1';  // volume serial
    memcpy(&out[43], "BT-BRIDGE  ", 11);                   // volume label
    memcpy(&out[54], "FAT12   ", 8);
    out[510] = 0x55; out[511] = 0xAA;
}

static void build_fat(uint8_t *out) {
    memset(out, 0, BLOCK_SIZE);
    // Pack two FAT12 entries into every three bytes.
    for (uint16_t c = 0; c < (BLOCK_SIZE * 2) / 3; c++) {
        uint16_t e = fat12_entry(c);
        if (e == 0) continue;
        uint32_t bit_off = c * 12u;
        uint32_t byte_off = bit_off / 8u;
        if ((c & 1) == 0) {
            out[byte_off]     = (uint8_t)(e & 0xFF);
            out[byte_off + 1] = (uint8_t)((out[byte_off + 1] & 0xF0) | ((e >> 8) & 0x0F));
        } else {
            out[byte_off]     = (uint8_t)((out[byte_off] & 0x0F) | ((e & 0x0F) << 4));
            out[byte_off + 1] = (uint8_t)((e >> 4) & 0xFF);
        }
    }
}

static void put_dir_entry(uint8_t *out, const char name8[8], const char ext3[3],
                          uint16_t first_cluster, uint32_t size) {
    memcpy(out + 0, name8, 8);
    memcpy(out + 8, ext3, 3);
    out[11] = 0x01;          // read-only
    out[26] = (uint8_t)(first_cluster & 0xFF);
    out[27] = (uint8_t)((first_cluster >> 8) & 0xFF);
    out[28] = (uint8_t)(size & 0xFF);
    out[29] = (uint8_t)((size >> 8) & 0xFF);
    out[30] = (uint8_t)((size >> 16) & 0xFF);
    out[31] = (uint8_t)((size >> 24) & 0xFF);
}

static void build_root_dir(uint8_t *out) {
    memset(out, 0, BLOCK_SIZE);
    // Volume label entry (0..31)
    memcpy(out, "BT-BRIDGE  ", 11);
    out[11] = 0x08;  // volume label attr
    // Files
    put_dir_entry(out + 32, "BTB     ", "PS1", PS1_FIRST_CLUSTER,  PS1_LEN);
    put_dir_entry(out + 64, "BTB     ", "SH ", SH_FIRST_CLUSTER,   SH_LEN);
    put_dir_entry(out + 96, "BTB     ", "HTM", HTML_FIRST_CLUSTER, HTML_LEN);
}

// ---- TinyUSB MSC callbacks ----

void tud_msc_inquiry_cb(uint8_t lun, uint8_t vendor_id[8],
                        uint8_t product_id[16], uint8_t product_rev[4]) {
    (void) lun;
    memcpy(vendor_id,   "nicky   ", 8);
    memcpy(product_id,  "bt-bridge       ", 16);
    memcpy(product_rev, "1.0 ", 4);
}

bool tud_msc_test_unit_ready_cb(uint8_t lun) {
    (void) lun;
    return true;
}

void tud_msc_capacity_cb(uint8_t lun, uint32_t *block_count, uint16_t *block_size) {
    (void) lun;
    *block_count = BLOCK_COUNT;
    *block_size  = BLOCK_SIZE;
}

bool tud_msc_start_stop_cb(uint8_t lun, uint8_t power_condition,
                           bool start, bool load_eject) {
    (void) lun; (void) power_condition; (void) start; (void) load_eject;
    return true;
}

int32_t tud_msc_read10_cb(uint8_t lun, uint32_t lba, uint32_t offset,
                          void *buffer, uint32_t bufsize) {
    (void) lun;
    if (lba >= BLOCK_COUNT) return -1;
    if (bufsize > BLOCK_SIZE - offset) bufsize = BLOCK_SIZE - offset;

    uint8_t sector[BLOCK_SIZE];
    memset(sector, 0, BLOCK_SIZE);

    if (lba == 0) {
        build_boot_sector(sector);
    } else if (lba == 1) {
        build_fat(sector);
    } else if (lba == 2) {
        build_root_dir(sector);
    } else {
        // Map LBA → (cluster, byte-offset within file).
        // Each cluster spans SEC_PER_CLUSTER sectors of CLUSTER_BYTES total.
        uint32_t data_lba = lba - DATA_START_BLOCK;
        uint16_t cluster  = (uint16_t)(data_lba / SEC_PER_CLUSTER) + 2;
        uint32_t in_cl    = (data_lba % SEC_PER_CLUSTER) * BLOCK_SIZE;

        if (cluster >= PS1_FIRST_CLUSTER && cluster < PS1_FIRST_CLUSTER + PS1_CLUSTERS) {
            uint32_t off  = (cluster - PS1_FIRST_CLUSTER) * CLUSTER_BYTES + in_cl;
            uint32_t copy = (PS1_LEN > off) ? PS1_LEN - off : 0;
            if (copy > BLOCK_SIZE) copy = BLOCK_SIZE;
            memcpy(sector, s_btb_ps1 + off, copy);
        } else if (cluster >= SH_FIRST_CLUSTER && cluster < SH_FIRST_CLUSTER + SH_CLUSTERS) {
            uint32_t off  = (cluster - SH_FIRST_CLUSTER) * CLUSTER_BYTES + in_cl;
            uint32_t copy = (SH_LEN > off) ? SH_LEN - off : 0;
            if (copy > BLOCK_SIZE) copy = BLOCK_SIZE;
            memcpy(sector, s_btb_sh + off, copy);
        } else if (cluster >= HTML_FIRST_CLUSTER && cluster < HTML_FIRST_CLUSTER + HTML_CLUSTERS) {
            uint32_t off  = (cluster - HTML_FIRST_CLUSTER) * CLUSTER_BYTES + in_cl;
            uint32_t copy = (HTML_LEN > off) ? HTML_LEN - off : 0;
            if (copy > BLOCK_SIZE) copy = BLOCK_SIZE;
            memcpy(sector, s_btb_html + off, copy);
        }
    }

    memcpy(buffer, sector + offset, bufsize);
    return (int32_t) bufsize;
}

int32_t tud_msc_write10_cb(uint8_t lun, uint32_t lba, uint32_t offset,
                           uint8_t *buffer, uint32_t bufsize) {
    (void) lun; (void) lba; (void) offset; (void) buffer; (void) bufsize;
    return -1;  // read-only
}

bool tud_msc_is_writable_cb(uint8_t lun) {
    (void) lun;
    return false;
}

int32_t tud_msc_scsi_cb(uint8_t lun, uint8_t const scsi_cmd[16],
                        void *buffer, uint16_t bufsize) {
    (void) lun; (void) scsi_cmd; (void) buffer; (void) bufsize;
    return 0;  // unsupported
}
