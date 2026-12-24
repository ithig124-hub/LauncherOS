// ============================================================================
//  watch_ble.h -- Bluetooth LE companion link for LauncherOS
// ----------------------------------------------------------------------------
//  Shared by LauncherOS.ino and SportOS.ino.  Keep the two copies identical.
//  Before including it, a sketch may set:
//    #define WB_LOG(...) <printf-like call>   serial log (default: silent)
//    #define WB_WITH_UI 1                     adds the LauncherOS Settings card
//    #define WB_STATUS_FILL(buf, n)           fills a status line (optional)
//    #define WB_FACE_COMMIT(buf, len, id, idn, err, errn)  applies a face
//    #define WB_MUSIC_CHANGED()               optional: called in loop() after M| data
//    #define WB_HINT(to)                      show "Switch to <to>?" prompt
//  and must call wb_init() in setup().  SportOS builds its own Settings row
//  from wb_name(), wb_connected() and wb_forget().
//
//  The watch advertises as a connectable BLE device.  The default name is
//  "DualCore"; a new name can be written over BLE and is stored in NVS
//  ("dcw"/"ble_name").  The phone companion app scans for the service UUID
//  below, connects, renames the watch, and sends files.  The same NVS keys
//  are used by both firmwares, so the name and the active face follow the
//  watch whichever firmware runs.
//
//  Service b7c10001-6a4e-4b1f-9a3e-2f7c8d9e0a10
//    CTRL  b7c10002  write + notify : text commands and replies
//    DATA  b7c10003  write         : raw file bytes
//    NAME  b7c10004  read + write  : Bluetooth name
//    INFO  b7c10005  read          : {"name":"...","proto":2}
//    STAT  b7c10006  notify        : status + run lines, watch -> phone
//    FACE  b7c10007  write         : chunked watch face upload, phone -> watch
//
//  CTRL commands (one line each):
//    PUT <path> <size> <crc32 as 8 hex>   -> "OK <path>"  / "ERR <why>"
//    <DATA writes: raw bytes>             (uses the same CRC-32 as zlib)
//    END                                  -> "DONE <bytes> <ms>" / "ERR <why>"
//    ABORT                                -> "ABORTED"
//    PING                                 -> "PONG"
//    INFO                                 -> "INFO {json}"
//    M|title=<t>|artist=<a>|playing=1|pos=42|dur=210
//                                         (music state; no reply; t and a are
//                                          percent-encoded; other fields out)
//    H|to=SpotifyOS|why=music             -> "A|hint=ok" / "A|hint=off" /
//                                            "A|hint=muted" / "A|hint=bad"
//                                         (app switch hint; ok = a prompt is
//                                          shown, off = hints are disabled,
//                                          muted = fresh /DualCore/no_switch.txt
//                                          note for that OS, bad = unknown target)
//    PHONE <name>                         -> "OK PHONE" / "ERR phone name"
//                                         (phone name for last_phone.txt)
//    NOTIF|app|title|text|unix_time       -> "OK NOTIF" / "ERR notif syntax" /
//                                            "ERR notif time"  (one phone
//                                            notification; see notif-protocol.md;
//                                            fields have no '|' or newline)
//    BATTERY                              -> "BATTERY <0-100>" / "ERR no_battery"
//    TIME                                 -> "TIME <unix_seconds>" / "ERR no_time"
//    NOTIF                                -> "OK notif" (capability probe)
//    LS /WATCH/fonts                      -> "ITEM <name> <size>" lines, then
//                                            "ENDLIST <count>" / "ERR ls path"
//    MEDIA <PLAY|PAUSE|NEXT|PREV|STOP>    -> "OK media" / "ERR media"
//  Writing NAME stores the new name (1-20 printable ASCII) and replies
//  "OK <name>" or "ERR <why>" on CTRL.
//
//  Saved phone: on every connect the watch stores the phone address in
//  /DualCore/last_phone.txt (lines addr=, type=, name=).  wb_boot() starts
//  BLE at boot when that file exists; without it Bluetooth stays off.
//
//  STAT lines (watch -> phone, UTF-8, one line per notification, "\n" end):
//    S|batt=87|chg=0|scr=Face   every 2 s or when a value changes
//    R|date=2026-12-22|dist=5.20|dur=1820|pace=5:50
//                               once per connect when a saved run exists, and
//                               after each new saved run (SportOS only)
//    Unknown fields are left out.  batt is 0-100, chg is 0/1, dist is km,
//    dur is seconds, pace is min:sec per km.
//
//  FACE lines (phone -> watch, UTF-8, one line per write):
//    F|start|len=<bytes>      -> "OK FACE <len>" / "ERR face <why>" on CTRL
//    F|data|<base64 chunk>    no reply
//    F|end                    -> "OK FACE <face_id>" / "ERR face <why>"
//    F|abort                  -> "ABORTED"
//  The decoded bytes are a DCF1 container: the text line "DCF1\n" followed by
//  one entry per file: the text line "FILE <name> <size>\n" then exactly
//  <size> raw bytes.  The first entry is "face.json"; the other entries are
//  the image assets "*.bin".  Base64 chunks use the standard alphabet, and
//  every chunk except the last has a length that is a multiple of 4.
//
//  Uses the NimBLE host that ships with the esp32 core 3.x precompiled SDK.
//  No pairing/bonding, no encryption (file paths are restricted to /WATCH).
// ============================================================================
#ifndef WATCH_BLE_H
#define WATCH_BLE_H

#include <Arduino.h>
#include <Preferences.h>
#include <time.h>
#include <SD_MMC.h>
#include <esp_heap_caps.h>
#include <freertos/FreeRTOS.h>
#include <freertos/portmacro.h>
#include "esp32-hal-alloc-ble-mem.h"          // keep BLE memory from being released
#include "nimble/nimble_port.h"
#include "nimble/nimble_port_freertos.h"
#include "host/ble_hs.h"
#include "host/util/util.h"
#include "host/ble_att.h"
#include "host/ble_gap.h"
#include "host/ble_gatt.h"
#include "host/ble_hs_mbuf.h"
#include "services/gap/ble_svc_gap.h"
#include "services/gatt/ble_svc_gatt.h"
#include <store/config/ble_store_config.h>

extern "C" void ble_store_config_init(void);

#define WB_DEFAULT_NAME "DualCore"
#define WB_FACE_MAX_LEN 1000000u
#define WB_PHONE_DIR  "/DualCore"
#define WB_PHONE_FILE "/DualCore/last_phone.txt"
// No-switch note: written when SportOS / SpotifyOS returns to LauncherOS.
// While the note is fresh, hints for that OS are muted.
#define WB_NOSWITCH_FILE  "/DualCore/no_switch.txt"
#define WB_NOSWITCH_TTL_S 300UL

// Battery rule: with no phone connected for this long after BLE is switched
// on (or after the phone disconnects), BLE stops itself.
#ifndef WB_IDLE_OFF_MS
#define WB_IDLE_OFF_MS 10000
#endif
// Optional hook a sketch can define to update its UI after that auto stop.
#ifndef WB_TIMEOUT_HOOK
#define WB_TIMEOUT_HOOK() do {} while (0)
#endif

#ifndef WB_LOG
#define WB_LOG(...) do {} while (0)
#endif

// Optional sketch hooks.  Defaults keep the header self-contained.
#ifndef WB_STATUS_FILL
static inline bool wb_status_fill_default(char *buf, size_t n) { (void)buf; (void)n; return false; }
#define WB_STATUS_FILL(buf, n) wb_status_fill_default(buf, n)
#endif
#ifndef WB_FACE_COMMIT
static inline bool wb_face_commit_default(const uint8_t *buf, size_t len, char *id_out,
                                          size_t id_n, char *err, size_t errn) {
    (void)buf; (void)len;
    if (id_out && id_n) id_out[0] = 0;
    if (err && errn) snprintf(err, errn, "unsupported");
    return false;
}
#define WB_FACE_COMMIT(buf, len, id_out, id_n, err, errn) \
    wb_face_commit_default(buf, len, id_out, id_n, err, errn)
#endif
#ifndef WB_MUSIC_CHANGED
#define WB_MUSIC_CHANGED() do {} while (0)
#endif
#ifndef WB_HINT
#define WB_HINT(to) do { (void)(to); } while (0)
#endif
#ifndef WB_NOTIF_LINE
#define WB_NOTIF_LINE(line) do { (void)(line); } while (0)
#endif
#ifndef WB_DISCONNECTED
#define WB_DISCONNECTED() do {} while (0)
#endif
// Battery percent (0-100) and unix time hooks; return <0 when unknown.
#ifndef WB_BATTERY_PCT
static inline int wb_battery_default(void) { return -1; }
#define WB_BATTERY_PCT() wb_battery_default()
#endif
#ifndef WB_TIME_NOW
static inline long long wb_time_default(void) { time_t t = time(nullptr); return t > 0 ? (long long)t : -1; }
#define WB_TIME_NOW() wb_time_default()
#endif

// UUIDs, little endian byte order (BLE_UUID128_INIT takes LSB first).
static const ble_uuid128_t WB_SVC_UUID  = BLE_UUID128_INIT(0x10,0x0a,0x9e,0x8d,0x7c,0x2f,0x3e,0x9a,0x1f,0x4b,0x4e,0x6a,0x01,0x00,0xc1,0xb7);
static const ble_uuid128_t WB_CTRL_UUID = BLE_UUID128_INIT(0x10,0x0a,0x9e,0x8d,0x7c,0x2f,0x3e,0x9a,0x1f,0x4b,0x4e,0x6a,0x02,0x00,0xc1,0xb7);
static const ble_uuid128_t WB_DATA_UUID = BLE_UUID128_INIT(0x10,0x0a,0x9e,0x8d,0x7c,0x2f,0x3e,0x9a,0x1f,0x4b,0x4e,0x6a,0x03,0x00,0xc1,0xb7);
static const ble_uuid128_t WB_NAME_UUID = BLE_UUID128_INIT(0x10,0x0a,0x9e,0x8d,0x7c,0x2f,0x3e,0x9a,0x1f,0x4b,0x4e,0x6a,0x04,0x00,0xc1,0xb7);
static const ble_uuid128_t WB_INFO_UUID = BLE_UUID128_INIT(0x10,0x0a,0x9e,0x8d,0x7c,0x2f,0x3e,0x9a,0x1f,0x4b,0x4e,0x6a,0x05,0x00,0xc1,0xb7);
static const ble_uuid128_t WB_STAT_UUID = BLE_UUID128_INIT(0x10,0x0a,0x9e,0x8d,0x7c,0x2f,0x3e,0x9a,0x1f,0x4b,0x4e,0x6a,0x06,0x00,0xc1,0xb7);
static const ble_uuid128_t WB_FACE_UUID = BLE_UUID128_INIT(0x10,0x0a,0x9e,0x8d,0x7c,0x2f,0x3e,0x9a,0x1f,0x4b,0x4e,0x6a,0x07,0x00,0xc1,0xb7);

enum WbChar { WB_CH_CTRL = 1, WB_CH_DATA, WB_CH_NAME, WB_CH_INFO, WB_CH_STAT, WB_CH_FACE };

// ---- music state (written by the BLE task, read in loop()) -----------------
struct WbMusicState {
    bool has_title, has_artist, has_playing, has_pos, has_dur;
    char title[129];
    char artist[97];
    uint8_t playing;
    int32_t pos, dur;
};
static WbMusicState g_wb_music;
static volatile bool g_wb_music_pending = false;
static portMUX_TYPE g_wb_music_mux = portMUX_INITIALIZER_UNLOCKED;

static void wb_music_get(WbMusicState &out) {
    portENTER_CRITICAL(&g_wb_music_mux);
    out = g_wb_music;
    portEXIT_CRITICAL(&g_wb_music_mux);
}

// ---- state -----------------------------------------------------------------
static char     g_wb_name[24] = WB_DEFAULT_NAME;
static bool     g_wb_started = false;
static volatile int8_t g_wb_want = -1;   // -1 none, 0 off, 1 on (set by wb_request)
static uint32_t g_wb_start_ms = 0;
static uint32_t g_wb_try_ms = 0;        // when the 10 s no-phone window started
static bool     g_wb_warned = false;
static volatile bool g_wb_synced = false;
static volatile bool g_wb_adv = false;
static volatile uint16_t g_wb_conn = BLE_HS_CONN_HANDLE_NONE;
static uint16_t g_wb_h_ctrl = 0, g_wb_h_data = 0, g_wb_h_name = 0, g_wb_h_info = 0;
static uint16_t g_wb_h_stat = 0, g_wb_h_face = 0;

// upload state
static Preferences g_wb_prefs;      // NVS namespace "dcw" (same in both firmwares)
static File     g_wb_file;
static bool     g_wb_put_active = false;
static bool     g_wb_put_failed = false;
static char     g_wb_put_path[80];
static uint32_t g_wb_put_size = 0;
static uint32_t g_wb_put_got = 0;
static uint32_t g_wb_put_crc_want = 0;
static uint32_t g_wb_put_crc = 0xFFFFFFFFu;
static uint32_t g_wb_put_ms = 0;

// face upload state (phone -> watch, F| lines on FACE)
static uint8_t *g_wb_face_buf = nullptr;
static uint32_t g_wb_face_len = 0, g_wb_face_got = 0;
static bool     g_wb_face_active = false;
static uint8_t *g_wb_face_done = nullptr;
static uint32_t g_wb_face_done_len = 0;

// status line state (watch -> phone, S| / R| lines on STAT)
static char     g_wb_stat_last[180] = "";
static uint32_t g_wb_stat_poll_ms = 0;
static uint32_t g_wb_stat_sent_ms = 0;
static bool     g_wb_stat_first = true;

// saved phone (/DualCore/last_phone.txt) and app switch hints
static char     g_wb_peer_addr[20] = "";    // phone BLE address "AA:BB:CC:DD:EE:FF"
static uint8_t  g_wb_peer_type = 0;
static char     g_wb_peer_name[44] = "";
static bool     g_wb_phone_saved = false;
static volatile bool g_wb_hint_pending = false;
static char     g_wb_hint_to[16] = "";

// Pending NOTIF| lines (written by the BLE task, drained in loop())
#define WB_NOTIF_Q 4
#define WB_NOTIF_LINE_MAX 400
static char     g_wb_notif_q[WB_NOTIF_Q][WB_NOTIF_LINE_MAX];
static uint8_t  g_wb_notif_q_head = 0, g_wb_notif_q_tail = 0;
static portMUX_TYPE g_wb_notif_mux = portMUX_INITIALIZER_UNLOCKED;
static volatile bool g_wb_disc_pending = false;
static volatile uint8_t g_wb_media_cmd = 0;   // last MEDIA key (PLAY/PAUSE/NEXT/PREV/STOP)

#ifdef WB_WITH_UI
// Settings card widgets (recreated when the Settings screen is rebuilt)
static lv_obj_t *g_wb_sub_lbl = nullptr;
static lv_obj_t *g_wb_forget_lbl = nullptr;
static char      g_wb_last_sub[96] = "";
#endif

// ---- helpers ---------------------------------------------------------------
static int wb_hexv(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}
static uint32_t wb_crc32_update(uint32_t crc, const uint8_t *buf, size_t len) {
    for (size_t i = 0; i < len; i++) {
        crc ^= buf[i];
        for (int b = 0; b < 8; b++) crc = (crc >> 1) ^ (0xEDB88320u & (uint32_t)(-(int32_t)(crc & 1u)));
    }
    return crc;
}

// Advertised name: 1-20 printable ASCII, no leading/trailing space, no quote
// or backslash (keeps the INFO JSON simple).
static bool wb_valid_name(const char *s) {
    if (!s) return false;
    size_t n = strlen(s);
    if (n < 1 || n > 20) return false;
    if (s[0] == ' ' || s[n - 1] == ' ') return false;
    for (size_t i = 0; i < n; i++) {
        char c = s[i];
        if (c < 0x20 || c > 0x7E || c == '\"' || c == '\\') return false;
    }
    return true;
}

// File path for PUT: must be under /WATCH/faces/, /WATCH/fonts/ or
// /WATCH/Photos/, made of safe segments only.
static bool wb_safe_path(const char *p) {
    if (!p) return false;
    size_t n = strlen(p);
    if (n < 8 || n > 70) return false;
    const char *rest = nullptr;
    if      (!strncmp(p, "/WATCH/faces/", 13))  rest = p + 13;
    else if (!strncmp(p, "/WATCH/fonts/", 13))  rest = p + 13;
    else if (!strncmp(p, "/WATCH/Photos/", 14)) rest = p + 14;
    else return false;
    if (!*rest) return false;
    int segs = 0;
    while (*rest) {
        const char *e = strchr(rest, '/');
        size_t sl = e ? (size_t)(e - rest) : strlen(rest);
        if (sl < 1 || sl > 40) return false;
        if (rest[0] == '.') return false;                    // no hidden, no ".."
        for (size_t i = 0; i < sl; i++) {
            char c = rest[i];
            bool ok = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
                      (c >= '0' && c <= '9') || c == '_' || c == '-' || c == '.';
            if (!ok) return false;
        }
        segs++;
        if (!e) break;
        rest = e + 1;
        if (!*rest) return false;
    }
    return segs >= 1 && segs <= 3;
}

// Create the parent folders of a /WATCH path on SD.
static void wb_make_parents(const char *path) {
    char tmp[80];
    strncpy(tmp, path, sizeof(tmp) - 1);
    tmp[sizeof(tmp) - 1] = 0;
    for (char *p = tmp + 1; *p; p++) {
        if (*p == '/') {
            *p = 0;
            if (!SD_MMC.exists(tmp)) SD_MMC.mkdir(tmp);
            *p = '/';
        }
    }
}

// Reply line on CTRL notify (UTF-8, caller adds "\n").
static void wb_notify(const char *s) {
    uint16_t c = g_wb_conn;
    if (c == BLE_HS_CONN_HANDLE_NONE || !g_wb_h_ctrl || !s) return;
    size_t n = strlen(s);
    if (n > 120) n = 120;
    struct os_mbuf *om = ble_hs_mbuf_from_flat(s, (uint16_t)n);
    if (om) ble_gatts_notify_custom(c, g_wb_h_ctrl, om);
}

// Line on STAT notify (watch -> phone).  Clamped to the current ATT MTU - 3
// and to 180 bytes.  Non-blocking: never waits for a reply or a buffer.
static bool wb_notify_stat(const char *s) {
    uint16_t c = g_wb_conn;
    if (c == BLE_HS_CONN_HANDLE_NONE || !g_wb_h_stat || !s) return false;
    size_t n = strlen(s);
    if (!n) return false;
    uint16_t mtu = ble_att_mtu(c);
    size_t maxn = (mtu > 3) ? (size_t)(mtu - 3) : 20;
    if (maxn > 180) maxn = 180;
    if (n > maxn) n = maxn;
    struct os_mbuf *om = ble_hs_mbuf_from_flat(s, (uint16_t)n);
    if (!om) return false;
    return ble_gatts_notify_custom(c, g_wb_h_stat, om) == 0;
}

// After a face file is saved, remember its folder as the active face
// (NVS "dcw"/"face_id", the key LauncherOS reads on Resync SD card).
static void wb_note_face(const char *path) {
    if (strncmp(path, "/WATCH/faces/", 13) != 0) return;
    const char *id = path + 13;
    const char *e = strchr(id, '/');
    size_t n = e ? (size_t)(e - id) : strlen(id);
    if (n < 1 || n > 32) return;
    char fid[34];
    memcpy(fid, id, n); fid[n] = 0;
    g_wb_prefs.begin("dcw", false);
    g_wb_prefs.putString("face_id", fid);
    g_wb_prefs.end();
    WB_LOG("[wb] active face -> '%s'\n", fid);
}

static void wb_abort_upload(bool delete_partial) {
    if (g_wb_file) g_wb_file.close();
    if (delete_partial && g_wb_put_path[0] && SD_MMC.exists(g_wb_put_path)) SD_MMC.remove(g_wb_put_path);
    g_wb_put_active = false;
    g_wb_put_failed = false;
    g_wb_put_path[0] = 0;
}

// ---- saved phone + hints ---------------------------------------------------
static bool wb_ieq(const char *a, const char *b) {
    if (!a || !b) return false;
    while (*a && *b) {
        char x = *a++, y = *b++;
        if (x >= 'A' && x <= 'Z') x = (char)(x - 'A' + 'a');
        if (y >= 'A' && y <= 'Z') y = (char)(y - 'A' + 'a');
        if (x != y) return false;
    }
    return *a == 0 && *b == 0;
}

static bool wb_addr_valid(const char *a) {
    if (!a || strlen(a) != 17) return false;
    for (int i = 0; i < 17; i++) {
        char c = a[i];
        if (i % 3 == 2) { if (c != ':') return false; }
        else if (!((c >= '0' && c <= '9') || (c >= 'A' && c <= 'F') || (c >= 'a' && c <= 'f'))) return false;
    }
    return true;
}

// 1-40 printable ASCII, no leading/trailing space.  Empty on failure.
static bool wb_clean_phone_name(const char *in, char *out, size_t n) {
    if (n) out[0] = 0;
    if (!in) return false;
    while (*in == ' ') in++;
    size_t l = strlen(in);
    while (l > 0 && in[l - 1] == ' ') l--;
    if (l < 1 || l > 40 || l >= n) return false;
    for (size_t i = 0; i < l; i++) {
        char c = in[i];
        if (c < 0x20 || c > 0x7E) return false;
    }
    memcpy(out, in, l);
    out[l] = 0;
    return true;
}

// Write /DualCore/last_phone.txt.  Called only when the phone is new or its
// name changed, so the card is not touched on every connection.
static void wb_phone_write() {
    if (!g_wb_peer_addr[0]) return;
    if (!SD_MMC.exists(WB_PHONE_DIR)) SD_MMC.mkdir(WB_PHONE_DIR);
    File f = SD_MMC.open(WB_PHONE_FILE, FILE_WRITE);
    if (!f) { WB_LOG("[wb] cannot write %s\n", WB_PHONE_FILE); return; }
    f.printf("addr=%s\n", g_wb_peer_addr);
    f.printf("type=%u\n", (unsigned)g_wb_peer_type);
    f.printf("name=%s\n", g_wb_peer_name);
    f.close();
    WB_LOG("[wb] saved phone %s '%s' -> %s\n", g_wb_peer_addr, g_wb_peer_name, WB_PHONE_FILE);
}

static bool wb_phone_load() {
    g_wb_peer_addr[0] = 0;
    g_wb_peer_type = 0;
    g_wb_peer_name[0] = 0;
    g_wb_phone_saved = false;
    if (!SD_MMC.exists(WB_PHONE_FILE)) return false;
    File f = SD_MMC.open(WB_PHONE_FILE, FILE_READ);
    if (!f) return false;
    int guard = 0;
    while (f.available() && guard++ < 12) {
        String ln = f.readStringUntil('\n'); ln.trim();
        if (ln.startsWith("addr=")) {
            String v = ln.substring(5); v.trim();
            if (wb_addr_valid(v.c_str())) {
                strncpy(g_wb_peer_addr, v.c_str(), sizeof(g_wb_peer_addr) - 1);
                g_wb_peer_addr[sizeof(g_wb_peer_addr) - 1] = 0;
            }
        } else if (ln.startsWith("type=")) {
            g_wb_peer_type = (uint8_t)ln.substring(5).toInt();
        } else if (ln.startsWith("name=")) {
            String v = ln.substring(5); v.trim();
            wb_clean_phone_name(v.c_str(), g_wb_peer_name, sizeof(g_wb_peer_name));
        }
    }
    f.close();
    g_wb_phone_saved = g_wb_peer_addr[0] != 0;
    return g_wb_phone_saved;
}

// Remember the connected phone.  The file is written only when the address
// is new or the name changed (once per new phone).
static void wb_phone_note_peer(uint16_t conn) {
    struct ble_gap_conn_desc desc;
    if (ble_gap_conn_find(conn, &desc) != 0) return;
    ble_addr_t a = desc.peer_id_addr;
    if (!a.val[0] && !a.val[1] && !a.val[2] && !a.val[3] && !a.val[4] && !a.val[5]) a = desc.peer_ota_addr;
    char buf[20];
    snprintf(buf, sizeof(buf), "%02X:%02X:%02X:%02X:%02X:%02X",
             a.val[5], a.val[4], a.val[3], a.val[2], a.val[1], a.val[0]);
    bool changed = false;
    if (strcmp(g_wb_peer_addr, buf) != 0) {
        strncpy(g_wb_peer_addr, buf, sizeof(g_wb_peer_addr) - 1);
        g_wb_peer_addr[sizeof(g_wb_peer_addr) - 1] = 0;
        g_wb_peer_type = a.type;
        g_wb_peer_name[0] = 0;               // new phone: wait for PHONE <name>
        changed = true;
    } else if (g_wb_peer_type != a.type) {
        g_wb_peer_type = a.type;
        changed = true;
    }
    if (changed) {
        g_wb_phone_saved = true;
        wb_phone_write();
    }
}

// ---- no-switch note (/DualCore/no_switch.txt) ------------------------------
// SportOS and SpotifyOS write this note just before they go back to
// LauncherOS.  It holds the OS it came back from (from=) and the epoch second
// when it stops counting (until=).  While it is fresh, hints to that OS get
// "A|hint=muted" instead of a prompt, so the watch cannot bounce back and
// forth.  It clears itself when it expires, and when hints are toggled.
static void wb_noswitch_clear() {
    if (SD_MMC.exists(WB_NOSWITCH_FILE)) {
        SD_MMC.remove(WB_NOSWITCH_FILE);
        WB_LOG("[wb] no-switch note cleared\n");
    }
}

static void wb_noswitch_arm(const char *from) {
    if (!from || !from[0]) return;
    time_t now; time(&now);
    uint32_t until = 0;
    if (now >= (time_t)1700000000) until = (uint32_t)now + (uint32_t)WB_NOSWITCH_TTL_S;
    if (!SD_MMC.exists(WB_PHONE_DIR)) SD_MMC.mkdir(WB_PHONE_DIR);
    File f = SD_MMC.open(WB_NOSWITCH_FILE, FILE_WRITE);
    if (!f) { WB_LOG("[wb] cannot write %s\n", WB_NOSWITCH_FILE); return; }
    f.printf("from=%s\n", from);
    f.printf("until=%lu\n", (unsigned long)until);
    f.close();
    WB_LOG("[wb] no-switch note from=%s until=%lu\n", from, (unsigned long)until);
}

// True when a fresh note names this OS.  An old or unset note is removed.
static bool wb_noswitch_muted(const char *to) {
    if (!to || !to[0] || !SD_MMC.exists(WB_NOSWITCH_FILE)) return false;
    char from[16] = "";
    uint32_t until = 0;
    File f = SD_MMC.open(WB_NOSWITCH_FILE, FILE_READ);
    if (!f) return false;
    int guard = 0;
    while (f.available() && guard++ < 8) {
        String ln = f.readStringUntil('\n'); ln.trim();
        if (ln.startsWith("from=")) {
            String v = ln.substring(5); v.trim();
            strncpy(from, v.c_str(), sizeof(from) - 1);
            from[sizeof(from) - 1] = 0;
        } else if (ln.startsWith("until=")) {
            until = (uint32_t)strtoul(ln.substring(6).c_str(), nullptr, 10);
        }
    }
    f.close();
    time_t now; time(&now);
    bool fresh = until > 0 && now >= (time_t)1700000000 && (time_t)until > now;
    if (!fresh) {
        SD_MMC.remove(WB_NOSWITCH_FILE);       // expired, or clock was not set
        WB_LOG("[wb] no-switch note expired, cleared\n");
        return false;
    }
    if (!wb_ieq(from, to)) return false;
    WB_LOG("[wb] hint to %s muted, %u s left\n", to, (unsigned)(until - (uint32_t)now));
    return true;
}

// ---- last running OS (NVS "dcw"/"last_os") --------------------------------
// SportOS and SpotifyOS mark themselves at boot.  LauncherOS reads the key at
// boot: when it names another OS, LauncherOS was just returned to and writes
// the no-switch note itself, so the mute works even if the other OS did not
// get to write it.  A normal LauncherOS boot finds "LauncherOS" and writes
// no note.
static void wb_os_mark(const char *os) {
    if (!os || !os[0]) return;
    g_wb_prefs.begin("dcw", false);
    g_wb_prefs.putString("last_os", os);
    g_wb_prefs.end();
}

// Called once at boot by LauncherOS.  Returns true when it armed the note.
static bool wb_noswitch_auto(const char *self) {
    char prev[16] = "";
    g_wb_prefs.begin("dcw", true);
    String v = g_wb_prefs.getString("last_os", "");
    g_wb_prefs.end();
    strncpy(prev, v.c_str(), sizeof(prev) - 1);
    prev[sizeof(prev) - 1] = 0;
    if (!prev[0] || wb_ieq(prev, self)) return false;    // was already here
    if (!(wb_ieq(prev, "SpotifyOS") || wb_ieq(prev, "SportOS"))) return false;
    const char *from = wb_ieq(prev, "SpotifyOS") ? "SpotifyOS" : "SportOS";
    wb_noswitch_arm(from);
    WB_LOG("[wb] returned from %s -> no-switch note armed\n", from);
    return true;
}

static bool wb_hints_get() {
    g_wb_prefs.begin("dcw", true);
    bool v = g_wb_prefs.getBool("hints", false);
    g_wb_prefs.end();
    return v;
}

static void wb_hints_set(bool on) {
    g_wb_prefs.begin("dcw", false);
    g_wb_prefs.putBool("hints", on);
    g_wb_prefs.end();
    wb_noswitch_clear();           // any toggle clears the no-switch note
    WB_LOG("[wb] app switch hints %s\n", on ? "on" : "off");
}

static void wb_handle_hint(const char *line) {
    // H|to=SpotifyOS|why=music   (why is phone-side info; the watch ignores it)
    char to[16] = "";
    const char *p = line + 2;
    while (*p) {
        const char *e = strchr(p, '|');
        size_t tl = e ? (size_t)(e - p) : strlen(p);
        if (tl > 3 && !strncmp(p, "to=", 3)) {
            size_t vl = tl - 3;
            if (vl >= sizeof(to)) vl = sizeof(to) - 1;
            memcpy(to, p + 3, vl);
            to[vl] = 0;
        }
        if (!e) break;
        p = e + 1;
    }
    if (!wb_hints_get()) { wb_notify("A|hint=off\n"); return; }
    if (!to[0] || !(wb_ieq(to, "SpotifyOS") || wb_ieq(to, "SportOS") || wb_ieq(to, "LauncherOS"))) {
        wb_notify("A|hint=bad\n");
        return;
    }
    if (wb_noswitch_muted(to)) { wb_notify("A|hint=muted\n"); return; }
    strncpy(g_wb_hint_to, to, sizeof(g_wb_hint_to) - 1);
    g_wb_hint_to[sizeof(g_wb_hint_to) - 1] = 0;
    g_wb_hint_pending = true;
    wb_notify("A|hint=ok\n");
}

// ---- F| face upload --------------------------------------------------------
static void wb_face_release() {
    if (g_wb_face_buf) heap_caps_free(g_wb_face_buf);
    g_wb_face_buf = nullptr;
    g_wb_face_len = g_wb_face_got = 0;
    g_wb_face_active = false;
}
static void wb_face_release_done() {
    if (g_wb_face_done) heap_caps_free(g_wb_face_done);
    g_wb_face_done = nullptr;
    g_wb_face_done_len = 0;
}
static int wb_b64v(char c) {
    if (c >= 'A' && c <= 'Z') return c - 'A';
    if (c >= 'a' && c <= 'z') return c - 'a' + 26;
    if (c >= '0' && c <= '9') return c - '0' + 52;
    if (c == '+') return 62;
    if (c == '/') return 63;
    return -1;
}

static void wb_handle_face(const char *line_in) {
    char line[320];
    strncpy(line, line_in, sizeof(line) - 1);
    line[sizeof(line) - 1] = 0;
    int l = strlen(line);
    while (l > 0 && (line[l - 1] == '\n' || line[l - 1] == '\r' || line[l - 1] == ' ')) line[--l] = 0;

    if (!strncmp(line, "F|start", 7)) {
        const char *lp = strstr(line, "len=");
        if (!lp) { wb_notify("ERR face syntax\n"); return; }
        char *endp = nullptr;
        unsigned long v = strtoul(lp + 4, &endp, 10);
        if (!endp || endp == lp + 4 || *endp || v < 1 || v > WB_FACE_MAX_LEN) {
            wb_notify("ERR face len\n");
            return;
        }
        wb_face_release();
        wb_face_release_done();
        g_wb_face_buf = (uint8_t *)heap_caps_malloc((size_t)v, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
        if (!g_wb_face_buf) g_wb_face_buf = (uint8_t *)heap_caps_malloc((size_t)v, MALLOC_CAP_8BIT);
        if (!g_wb_face_buf) { wb_notify("ERR face nomem\n"); return; }
        g_wb_face_len = (uint32_t)v;
        g_wb_face_got = 0;
        g_wb_face_active = true;
        char out[48];
        snprintf(out, sizeof(out), "OK FACE %lu\n", (unsigned long)v);
        wb_notify(out);
        return;
    }
    if (!strncmp(line, "F|data|", 7)) {
        if (!g_wb_face_active || !g_wb_face_buf) return;
        const char *p = line + 7;
        uint32_t used = g_wb_face_got;
        int vals[4];
        int nv = 0;
        bool bad = false;
        for (; *p && !bad; p++) {
            char c = *p;
            if (c == '\n' || c == '\r' || c == ' ' || c == '\t') continue;
            if (c == '=') break;
            int v = wb_b64v(c);
            if (v < 0) { bad = true; break; }
            vals[nv++] = v;
            if (nv == 4) {
                uint32_t o = (uint32_t)((vals[0] << 18) | (vals[1] << 12) | (vals[2] << 6) | vals[3]);
                if (used + 3 > g_wb_face_len) { bad = true; break; }
                g_wb_face_buf[used++] = (uint8_t)(o >> 16);
                g_wb_face_buf[used++] = (uint8_t)(o >> 8);
                g_wb_face_buf[used++] = (uint8_t)o;
                nv = 0;
            }
        }
        if (!bad) {
            if (nv == 2) {
                if (used + 1 > g_wb_face_len) bad = true;
                else g_wb_face_buf[used++] = (uint8_t)((vals[0] << 2) | (vals[1] >> 4));
            } else if (nv == 3) {
                if (used + 2 > g_wb_face_len) bad = true;
                else {
                    g_wb_face_buf[used++] = (uint8_t)((vals[0] << 2) | (vals[1] >> 4));
                    g_wb_face_buf[used++] = (uint8_t)(((vals[1] & 0x0F) << 4) | (vals[2] >> 2));
                }
            } else if (nv == 1) bad = true;
        }
        if (bad) {
            wb_face_release();
            wb_notify("ERR face base64\n");
        } else {
            g_wb_face_got = used;
        }
        return;
    }
    if (!strcmp(line, "F|end")) {
        if (!g_wb_face_active || !g_wb_face_buf) { wb_notify("ERR face no_start\n"); return; }
        if (g_wb_face_got != g_wb_face_len) {
            char out[64];
            snprintf(out, sizeof(out), "ERR face size %u/%u\n",
                     (unsigned)g_wb_face_got, (unsigned)g_wb_face_len);
            wb_face_release();
            wb_notify(out);
            return;
        }
        // Hand the complete buffer to loop() (wb_service): the sketch
        // validates, writes the SD card and updates LVGL there.
        wb_face_release_done();
        g_wb_face_done = g_wb_face_buf;
        g_wb_face_done_len = g_wb_face_len;
        g_wb_face_buf = nullptr;
        g_wb_face_len = g_wb_face_got = 0;
        g_wb_face_active = false;
        return;
    }
    if (!strcmp(line, "F|abort") || !strcmp(line, "F|ABORT")) {
        wb_face_release();
        wb_face_release_done();
        wb_notify("ABORTED\n");
        return;
    }
    wb_notify("ERR face cmd\n");
}

// ---- M| music state --------------------------------------------------------
static void wb_url_decode(const char *s, size_t n, char *out, size_t outn) {
    size_t o = 0;
    for (size_t i = 0; i < n && o + 1 < outn; i++) {
        char c = s[i];
        if (c == '%' && i + 2 < n) {
            int a = wb_hexv(s[i + 1]), b = wb_hexv(s[i + 2]);
            if (a >= 0 && b >= 0) { c = (char)((a << 4) | b); i += 2; }
        }
        out[o++] = c;
    }
    out[o] = 0;
}

static void wb_handle_music(const char *line) {
    WbMusicState m = {};
    const char *p = line + 2;            // after "M|"
    while (*p) {
        const char *e = strchr(p, '|');
        size_t tl = e ? (size_t)(e - p) : strlen(p);
        const char *eq = (const char *)memchr(p, '=', tl);
        if (eq) {
            size_t kl = (size_t)(eq - p);
            const char *v = eq + 1;
            size_t vl = tl - kl - 1;
            if (kl == 5 && !strncmp(p, "title", 5)) {
                wb_url_decode(v, vl, m.title, sizeof(m.title));
                m.has_title = true;
            } else if (kl == 6 && !strncmp(p, "artist", 6)) {
                wb_url_decode(v, vl, m.artist, sizeof(m.artist));
                m.has_artist = true;
            } else if (kl == 7 && !strncmp(p, "playing", 7)) {
                if (vl >= 1) {
                    if (v[0] == '1' || v[0] == 't' || v[0] == 'T') { m.playing = 1; m.has_playing = true; }
                    else if (v[0] == '0' || v[0] == 'f' || v[0] == 'F') { m.playing = 0; m.has_playing = true; }
                }
            } else if (kl == 3 && !strncmp(p, "pos", 3)) {
                char tmp[16];
                if (vl < sizeof(tmp)) {
                    memcpy(tmp, v, vl); tmp[vl] = 0;
                    char *endp = nullptr; long x = strtol(tmp, &endp, 10);
                    if (endp != tmp && *endp == 0 && x >= 0 && x <= 86400L) { m.pos = (int32_t)x; m.has_pos = true; }
                }
            } else if (kl == 3 && !strncmp(p, "dur", 3)) {
                char tmp[16];
                if (vl < sizeof(tmp)) {
                    memcpy(tmp, v, vl); tmp[vl] = 0;
                    char *endp = nullptr; long x = strtol(tmp, &endp, 10);
                    if (endp != tmp && *endp == 0 && x >= 0 && x <= 86400L) { m.dur = (int32_t)x; m.has_dur = true; }
                }
            }
        }
        if (!e) break;
        p = e + 1;
    }
    portENTER_CRITICAL(&g_wb_music_mux);
    g_wb_music = m;
    portEXIT_CRITICAL(&g_wb_music_mux);
    g_wb_music_pending = true;
}

// ---- NOTIF (phone -> watch) ------------------------------------------------
// NOTIF|app|title|text|unix_time  -> "OK NOTIF" / "ERR notif syntax|time"
// Queued here (BLE task); the sketch applies it in loop() via WB_NOTIF_LINE.
static void wb_handle_notif(const char *line) {
    if (strncmp(line, "NOTIF|", 6) != 0) { wb_notify("ERR notif syntax\n"); return; }
    const char *p  = line + 6;
    const char *p1 = strchr(p, '|');
    const char *p2 = p1 ? strchr(p1 + 1, '|') : nullptr;
    const char *pt = p2 ? strrchr(p2 + 1, '|') : nullptr;
    if (!pt) { wb_notify("ERR notif syntax\n"); return; }
    for (const char *c = pt + 1; *c; c++)
        if (*c < '0' || *c > '9') { wb_notify("ERR notif time\n"); return; }
    portENTER_CRITICAL(&g_wb_notif_mux);
    if ((uint8_t)((g_wb_notif_q_head + 1) % WB_NOTIF_Q) == g_wb_notif_q_tail)
        g_wb_notif_q_tail = (uint8_t)((g_wb_notif_q_tail + 1) % WB_NOTIF_Q);  // full: drop oldest
    strncpy(g_wb_notif_q[g_wb_notif_q_head], line, WB_NOTIF_LINE_MAX - 1);
    g_wb_notif_q[g_wb_notif_q_head][WB_NOTIF_LINE_MAX - 1] = 0;
    g_wb_notif_q_head = (uint8_t)((g_wb_notif_q_head + 1) % WB_NOTIF_Q);
    portEXIT_CRITICAL(&g_wb_notif_mux);
    wb_notify("OK NOTIF\n");
}

// ---- INFO JSON (name, proto, battery, time) --------------------------------
static void wb_info_json(char *out, size_t n) {
    int b = WB_BATTERY_PCT();
    long long t = WB_TIME_NOW();
    char bb[8], tb[24];
    if (b < 0 || b > 100) strcpy(bb, "null"); else snprintf(bb, sizeof(bb), "%d", b);
    if (t <= 0) strcpy(tb, "null"); else snprintf(tb, sizeof(tb), "%lld", t);
    snprintf(out, n, "{\"name\":\"%s\",\"proto\":2,\"battery\":%s,\"time\":%s}", g_wb_name, bb, tb);
}

// ---- LS (list /WATCH/fonts or /WATCH/faces) --------------------------------
static void wb_handle_ls(const char *line) {
    char path[32];
    const char *p = line + 2;
    while (*p == ' ') p++;
    size_t n = strlen(p);
    while (n && (p[n - 1] == ' ' || p[n - 1] == '/')) n--;
    if (n >= sizeof(path)) { wb_notify("ERR ls path\n"); return; }
    memcpy(path, p, n); path[n] = 0;
    if (strcmp(path, "/WATCH/fonts") != 0 && strcmp(path, "/WATCH/faces") != 0) {
        wb_notify("ERR ls path\n");
        return;
    }
    int count = 0;
    File d = SD_MMC.open(path);
    if (d && d.isDirectory()) {
        File e;
        while ((e = d.openNextFile())) {
            if (!e.isDirectory()) {
                const char *nm = e.name();
                const char *base = strrchr(nm, '/');
                if (base) nm = base + 1;
                if (nm[0] && nm[0] != '.') {
                    char out[120];
                    snprintf(out, sizeof(out), "ITEM %.70s %u\n", nm, (unsigned)e.size());
                    wb_notify(out);
                    count++;
                }
            }
            e.close();
        }
        d.close();
    }
    char out[32];
    snprintf(out, sizeof(out), "ENDLIST %d\n", count);
    wb_notify(out);
}

// ---- CTRL commands ---------------------------------------------------------
static void wb_handle_ctrl(const char *line_in) {
    char line[516];
    strncpy(line, line_in, sizeof(line) - 1);
    line[sizeof(line) - 1] = 0;
    // trim trailing CR/LF/spaces
    int l = strlen(line);
    while (l > 0 && (line[l - 1] == '\n' || line[l - 1] == '\r' || line[l - 1] == ' ')) line[--l] = 0;

    if (!strcmp(line, "PING")) { wb_notify("PONG\n"); return; }
    if (!strcmp(line, "INFO")) {
        char js[128], out[136];
        wb_info_json(js, sizeof(js));
        snprintf(out, sizeof(out), "INFO %s\n", js);
        wb_notify(out);
        return;
    }
    if (!strcmp(line, "BATTERY")) {
        int b = WB_BATTERY_PCT();
        if (b < 0 || b > 100) { wb_notify("ERR no_battery\n"); return; }
        char out[24];
        snprintf(out, sizeof(out), "BATTERY %d\n", b);
        wb_notify(out);
        return;
    }
    if (!strcmp(line, "TIME")) {
        long long t = WB_TIME_NOW();
        if (t <= 0) { wb_notify("ERR no_time\n"); return; }
        char out[32];
        snprintf(out, sizeof(out), "TIME %lld\n", t);
        wb_notify(out);
        return;
    }
    if (!strcmp(line, "NOTIF")) { wb_notify("OK notif\n"); return; }
    if (!strncmp(line, "LS", 2) && (line[2] == ' ' || line[2] == 0)) { wb_handle_ls(line); return; }
    if (!strncmp(line, "MEDIA", 5) && (line[5] == ' ' || line[5] == 0)) {
        const char *k = line + 5;
        while (*k == ' ') k++;
        uint8_t c = wb_ieq(k, "PLAY") ? 1 : wb_ieq(k, "PAUSE") ? 2 :
                    wb_ieq(k, "NEXT") ? 3 : wb_ieq(k, "PREV") ? 4 : wb_ieq(k, "STOP") ? 5 : 0;
        if (!c) { wb_notify("ERR media\n"); return; }
        g_wb_media_cmd = c;
        WB_LOG("[wb] media %s\n", k);
        wb_notify("OK media\n");
        return;
    }
    if (!strncmp(line, "M|", 2)) { wb_handle_music(line); return; }
    if (!strncmp(line, "H|", 2)) { wb_handle_hint(line); return; }
    if (!strncmp(line, "NOTIF|", 6)) { wb_handle_notif(line); return; }
    if (!strncmp(line, "PHONE", 5) && (line[5] == ' ' || line[5] == 0)) {
        const char *nm = (line[5] == ' ') ? line + 6 : "";
        char clean[44];
        if (!wb_clean_phone_name(nm, clean, sizeof(clean))) { wb_notify("ERR phone name\n"); return; }
        if (strcmp(clean, g_wb_peer_name) != 0) {
            strcpy(g_wb_peer_name, clean);
            g_wb_phone_saved = g_wb_phone_saved || g_wb_peer_addr[0] != 0;
            wb_phone_write();
        }
        wb_notify("OK PHONE\n");
        return;
    }
    if (!strncmp(line, "PUT ", 4)) {
        if (g_wb_put_active) wb_abort_upload(true);          // a new PUT replaces the old one
        const char *a = line + 4;
        const char *b = strchr(a, ' ');
        if (!b) { wb_notify("ERR syntax\n"); return; }
        char path[80];
        size_t pl = (size_t)(b - a);
        if (pl < 1 || pl >= sizeof(path)) { wb_notify("ERR path\n"); return; }
        memcpy(path, a, pl); path[pl] = 0;
        if (!wb_safe_path(path)) { wb_notify("ERR path\n"); return; }
        const char *sizep = b + 1;
        const char *c = strchr(sizep, ' ');
        if (!c) { wb_notify("ERR syntax\n"); return; }
        long sz = atol(sizep);
        if (sz <= 0 || sz > 1000000L) { wb_notify("ERR size\n"); return; }
        uint32_t want = 0;
        for (const char *h = c + 1; *h; h++) {
            int v = wb_hexv(*h);
            if (v < 0) { wb_notify("ERR crc\n"); return; }
            want = (want << 4) | (uint32_t)v;
        }
        wb_make_parents(path);
        g_wb_file = SD_MMC.open(path, FILE_WRITE);
        if (!g_wb_file) { wb_notify("ERR open\n"); return; }
        strncpy(g_wb_put_path, path, sizeof(g_wb_put_path) - 1);
        g_wb_put_path[sizeof(g_wb_put_path) - 1] = 0;
        g_wb_put_size = (uint32_t)sz;
        g_wb_put_got = 0;
        g_wb_put_crc_want = want;
        g_wb_put_crc = 0xFFFFFFFFu;
        g_wb_put_failed = false;
        g_wb_put_active = true;
        g_wb_put_ms = millis();
        char out[110];
        snprintf(out, sizeof(out), "OK %s\n", path);
        wb_notify(out);
        return;
    }
    if (!strcmp(line, "END")) {
        if (!g_wb_put_active) { wb_notify("ERR no_put\n"); return; }
        if (g_wb_file) g_wb_file.close();
        g_wb_put_active = false;
        uint32_t done_ms = millis() - g_wb_put_ms;
        uint32_t crc = g_wb_put_crc ^ 0xFFFFFFFFu;
        char out[64];
        if (g_wb_put_failed) {
            SD_MMC.remove(g_wb_put_path);
            g_wb_put_path[0] = 0;
            wb_notify("ERR write\n");
        } else if (g_wb_put_got != g_wb_put_size) {
            SD_MMC.remove(g_wb_put_path);
            g_wb_put_path[0] = 0;
            snprintf(out, sizeof(out), "ERR size %u/%u\n", (unsigned)g_wb_put_got, (unsigned)g_wb_put_size);
            wb_notify(out);
        } else if (crc != g_wb_put_crc_want) {
            SD_MMC.remove(g_wb_put_path);
            g_wb_put_path[0] = 0;
            snprintf(out, sizeof(out), "ERR crc %08x\n", (unsigned)crc);
            wb_notify(out);
        } else {
            WB_LOG("[wb] saved %s (%u bytes, %u ms)\n", g_wb_put_path,
                   (unsigned)g_wb_put_got, (unsigned)done_ms);
            wb_note_face(g_wb_put_path);
            snprintf(out, sizeof(out), "DONE %u %u\n", (unsigned)g_wb_put_got, (unsigned)done_ms);
            wb_notify(out);
            g_wb_put_path[0] = 0;
        }
        return;
    }
    if (!strcmp(line, "ABORT")) {
        wb_abort_upload(true);
        wb_notify("ABORTED\n");
        return;
    }
    wb_notify("ERR cmd\n");
}

// ---- rename ----------------------------------------------------------------
static void wb_set_name(const char *name, bool persist) {
    strncpy(g_wb_name, name, sizeof(g_wb_name) - 1);
    g_wb_name[sizeof(g_wb_name) - 1] = 0;
    if (persist) {
        g_wb_prefs.begin("dcw", false);
        g_wb_prefs.putString("ble_name", strcmp(g_wb_name, WB_DEFAULT_NAME) == 0 ? String("") : String(g_wb_name));
        g_wb_prefs.end();
    }
}

// ---- advertising / GAP -----------------------------------------------------
static int wb_gap_event(struct ble_gap_event *event, void *arg);

static void wb_advertise() {
    if (!g_wb_started || !g_wb_synced) return;
    if (g_wb_conn != BLE_HS_CONN_HANDLE_NONE) return;
    if (g_wb_adv) { ble_gap_adv_stop(); g_wb_adv = false; }

    struct ble_hs_adv_fields adv = {};
    adv.flags = BLE_HS_ADV_F_DISC_GEN | BLE_HS_ADV_F_BREDR_UNSUP;
    adv.uuids128 = &WB_SVC_UUID;
    adv.num_uuids128 = 1;
    adv.uuids128_is_complete = 1;
    ble_gap_adv_set_fields(&adv);

    struct ble_hs_adv_fields rsp = {};
    rsp.name = (const uint8_t *)g_wb_name;
    rsp.name_len = (uint8_t)strlen(g_wb_name);
    rsp.name_is_complete = 1;
    ble_gap_adv_rsp_set_fields(&rsp);

    struct ble_gap_adv_params p = {};
    p.conn_mode = BLE_GAP_CONN_MODE_UND;
    p.disc_mode = BLE_GAP_DISC_MODE_GEN;
    p.itvl_min = 160;            // 100 ms
    p.itvl_max = 320;            // 200 ms
    uint8_t own = 0;
    ble_hs_id_infer_auto(0, &own);
    int rc = ble_gap_adv_start(own, NULL, BLE_HS_FOREVER, &p, wb_gap_event, NULL);
    g_wb_adv = (rc == 0);
    if (g_wb_adv) g_wb_try_ms = millis();     // 10 s window to get a phone
}

static int wb_gap_event(struct ble_gap_event *event, void *arg) {
    (void)arg;
    switch (event->type) {
        case BLE_GAP_EVENT_CONNECT:
            if (event->connect.status == 0) {
                g_wb_conn = event->connect.conn_handle;
                g_wb_adv = false;
                g_wb_try_ms = 0;                 // connected: no auto stop
                g_wb_stat_last[0] = 0;           // send a status line at once
                g_wb_stat_first = true;
                g_wb_stat_sent_ms = 0;
                wb_phone_note_peer(event->connect.conn_handle);
                WB_LOG("[wb] connected\n");
            } else {
                g_wb_adv = false;
                wb_advertise();
            }
            break;
        case BLE_GAP_EVENT_DISCONNECT:
            g_wb_conn = BLE_HS_CONN_HANDLE_NONE;
            g_wb_adv = false;
            g_wb_disc_pending = true;
            wb_abort_upload(true);          // never leave a half file behind
            wb_face_release();              // drop a half face
            g_wb_stat_last[0] = 0;
            g_wb_stat_first = true;
            WB_LOG("[wb] disconnected\n");
            wb_advertise();
            break;
        case BLE_GAP_EVENT_ADV_COMPLETE:
            g_wb_adv = false;
            wb_advertise();
            break;
        case BLE_GAP_EVENT_MTU:
            WB_LOG("[wb] mtu %d\n", event->mtu.value);
            break;
        default:
            break;
    }
    return 0;
}

#ifdef WB_WITH_UI
static void wb_update_card_pub();
#endif

// ---- GATT access -----------------------------------------------------------
static int wb_gatt_access(uint16_t conn_handle, uint16_t attr_handle,
                          struct ble_gatt_access_ctxt *ctxt, void *arg) {
    (void)conn_handle; (void)attr_handle;
    int which = (int)(intptr_t)arg;

    if (ctxt->op == BLE_GATT_ACCESS_OP_WRITE_CHR) {
        uint16_t len = OS_MBUF_PKTLEN(ctxt->om);
        if (which == WB_CH_DATA) {
            if (!g_wb_put_active || g_wb_put_failed) return 0;
            uint8_t buf[512];
            uint16_t off = 0;
            while (off < len) {
                uint16_t n = len - off;
                if (n > sizeof(buf)) n = sizeof(buf);
                if (os_mbuf_copydata(ctxt->om, off, n, buf) != 0) { g_wb_put_failed = true; break; }
                if (g_wb_put_got + n > g_wb_put_size) n = (uint16_t)(g_wb_put_size - g_wb_put_got);
                if (n) {
                    size_t w = g_wb_file.write(buf, n);
                    if (w != n) { g_wb_put_failed = true; break; }
                    g_wb_put_crc = wb_crc32_update(g_wb_put_crc, buf, n);
                    g_wb_put_got += n;
                }
                off += n;
            }
            return 0;
        }
        if (which == WB_CH_CTRL) {
            if (len > 511) len = 511;
            char line[516];
            if (os_mbuf_copydata(ctxt->om, 0, len, line) != 0) return 0;
            line[len] = 0;
            wb_handle_ctrl(line);
            return 0;
        }
        if (which == WB_CH_FACE) {
            if (len > 319) len = 319;
            char line[324];
            if (os_mbuf_copydata(ctxt->om, 0, len, line) != 0) return 0;
            line[len] = 0;
            wb_handle_face(line);
            return 0;
        }
        if (which == WB_CH_NAME) {
            if (len > 20) len = 20;
            char nm[24];
            if (os_mbuf_copydata(ctxt->om, 0, len, nm) != 0) return 0;
            nm[len] = 0;
            while (len > 0 && (nm[len - 1] == '\n' || nm[len - 1] == '\r' || nm[len - 1] == ' ')) nm[--len] = 0;
            if (!wb_valid_name(nm)) { wb_notify("ERR name\n"); return 0; }
            wb_set_name(nm, true);
            if (g_wb_started) {
                ble_svc_gap_device_name_set(g_wb_name);
                if (g_wb_conn == BLE_HS_CONN_HANDLE_NONE) wb_advertise();
            }
            WB_LOG("[wb] renamed to '%s'\n", g_wb_name);
            char out[40];
            snprintf(out, sizeof(out), "OK %s\n", g_wb_name);
            wb_notify(out);
#ifdef WB_WITH_UI
            wb_update_card_pub();
#endif
            return 0;
        }
        return BLE_ATT_ERR_UNLIKELY;
    }

    if (ctxt->op == BLE_GATT_ACCESS_OP_READ_CHR) {
        if (which == WB_CH_NAME) {
            return os_mbuf_append(ctxt->om, g_wb_name, (uint16_t)strlen(g_wb_name)) == 0
                   ? 0 : BLE_ATT_ERR_INSUFFICIENT_RES;
        }
        if (which == WB_CH_INFO) {
            char out[128];
            wb_info_json(out, sizeof(out));
            return os_mbuf_append(ctxt->om, out, (uint16_t)strlen(out)) == 0 ? 0 : BLE_ATT_ERR_INSUFFICIENT_RES;
        }
        return BLE_ATT_ERR_UNLIKELY;
    }
    return BLE_ATT_ERR_UNLIKELY;
}

// Named static arrays: a compound literal in a C++ static initializer is
// not stored, and NimBLE then reads a NULL characteristics pointer.
static const struct ble_gatt_chr_def wb_gatt_chrs[] = {
    { .uuid = &WB_CTRL_UUID.u, .access_cb = wb_gatt_access, .arg = (void *)(intptr_t)WB_CH_CTRL,
      .flags = BLE_GATT_CHR_F_WRITE | BLE_GATT_CHR_F_NOTIFY },
    { .uuid = &WB_DATA_UUID.u, .access_cb = wb_gatt_access, .arg = (void *)(intptr_t)WB_CH_DATA,
      .flags = BLE_GATT_CHR_F_WRITE | BLE_GATT_CHR_F_WRITE_NO_RSP },
    { .uuid = &WB_NAME_UUID.u, .access_cb = wb_gatt_access, .arg = (void *)(intptr_t)WB_CH_NAME,
      .flags = BLE_GATT_CHR_F_READ | BLE_GATT_CHR_F_WRITE },
    { .uuid = &WB_INFO_UUID.u, .access_cb = wb_gatt_access, .arg = (void *)(intptr_t)WB_CH_INFO,
      .flags = BLE_GATT_CHR_F_READ },
    { .uuid = &WB_STAT_UUID.u, .access_cb = wb_gatt_access, .arg = (void *)(intptr_t)WB_CH_STAT,
      .flags = BLE_GATT_CHR_F_NOTIFY },
    { .uuid = &WB_FACE_UUID.u, .access_cb = wb_gatt_access, .arg = (void *)(intptr_t)WB_CH_FACE,
      .flags = BLE_GATT_CHR_F_WRITE | BLE_GATT_CHR_F_WRITE_NO_RSP },
    { 0 },
};

static const struct ble_gatt_svc_def wb_gatt_svcs[] = {
    {
        .type = BLE_GATT_SVC_TYPE_PRIMARY,
        .uuid = &WB_SVC_UUID.u,
        .characteristics = wb_gatt_chrs,
    },
    { 0 },
};

// ---- host life cycle -------------------------------------------------------
static void wb_on_reset(int reason) { (void)reason; }

static void wb_on_sync() {
    ble_hs_util_ensure_addr(0);
    uint8_t own = 0;                 // NimBLE writes through this pointer; never pass NULL
    ble_hs_id_infer_auto(0, &own);
    // Look up the characteristic handles here, in the host task, so the
    // caller of wb_start() never has to wait for the host to sync.
    ble_gatts_find_chr(&WB_SVC_UUID.u, &WB_CTRL_UUID.u, NULL, &g_wb_h_ctrl);
    ble_gatts_find_chr(&WB_SVC_UUID.u, &WB_DATA_UUID.u, NULL, &g_wb_h_data);
    ble_gatts_find_chr(&WB_SVC_UUID.u, &WB_NAME_UUID.u, NULL, &g_wb_h_name);
    ble_gatts_find_chr(&WB_SVC_UUID.u, &WB_INFO_UUID.u, NULL, &g_wb_h_info);
    ble_gatts_find_chr(&WB_SVC_UUID.u, &WB_STAT_UUID.u, NULL, &g_wb_h_stat);
    ble_gatts_find_chr(&WB_SVC_UUID.u, &WB_FACE_UUID.u, NULL, &g_wb_h_face);
    g_wb_synced = true;
    wb_advertise();
    WB_LOG("[wb] advertising as '%s'\n", g_wb_name);
}

static void wb_host_task(void *param) {
    (void)param;
    nimble_port_run();
    nimble_port_freertos_deinit();
}

static void wb_load_name() {
    strcpy(g_wb_name, WB_DEFAULT_NAME);
    g_wb_prefs.begin("dcw", true);
    String n = g_wb_prefs.getString("ble_name", "");
    g_wb_prefs.end();
    n.trim();
    if (wb_valid_name(n.c_str())) {
        strncpy(g_wb_name, n.c_str(), sizeof(g_wb_name) - 1);
        g_wb_name[sizeof(g_wb_name) - 1] = 0;
    }
}

// Start the NimBLE host, the GATT server and advertising.  Safe to call twice.
static bool wb_start() {
    if (g_wb_started) { wb_advertise(); return true; }
    wb_load_name();
    int rc = nimble_port_init();
    if (rc != 0) {
        WB_LOG("[wb] nimble_port_init failed (%d)\n", rc);
        return false;
    }
    ble_att_set_preferred_mtu(517);      // after host init: it takes the host lock
    ble_hs_cfg.reset_cb = wb_on_reset;
    ble_hs_cfg.sync_cb = wb_on_sync;
    ble_hs_cfg.sm_io_cap = BLE_HS_IO_NO_INPUT_OUTPUT;
    ble_hs_cfg.sm_bonding = 0;
    ble_hs_cfg.sm_mitm = 0;
    ble_hs_cfg.sm_sc = 1;
    ble_svc_gap_init();
    ble_svc_gatt_init();
    ble_gatts_count_cfg(wb_gatt_svcs);
    ble_gatts_add_svcs(wb_gatt_svcs);
    ble_svc_gap_device_name_set(g_wb_name);
    ble_store_config_init();
    g_wb_synced = false;
    g_wb_conn = BLE_HS_CONN_HANDLE_NONE;
    g_wb_adv = false;
    g_wb_start_ms = millis();
    g_wb_try_ms = millis();
    g_wb_warned = false;
    g_wb_stat_last[0] = 0;
    g_wb_stat_first = true;
    nimble_port_freertos_init(wb_host_task);
    g_wb_started = true;
    // No wait here: the host task calls wb_on_sync() and wb_advertise()
    // when it is ready.  Never block the caller (loop / LVGL event).
    WB_LOG("[wb] starting\n");
    return true;
}

// Stop advertising and shut the host down (used by the BLE toggle / Xander).
static void wb_stop() {
    if (!g_wb_started) return;
    g_wb_adv = false;
    ble_gap_adv_stop();
    uint16_t c = g_wb_conn;
    if (c != BLE_HS_CONN_HANDLE_NONE) ble_gap_terminate(c, BLE_ERR_REM_USER_CONN_TERM);
    wb_abort_upload(true);
    wb_face_release();
    wb_face_release_done();
    nimble_port_stop();
    nimble_port_deinit();
    g_wb_started = false;
    g_wb_synced = false;
    g_wb_conn = BLE_HS_CONN_HANDLE_NONE;
    g_wb_disc_pending = true;
    g_wb_try_ms = 0;
    g_wb_stat_last[0] = 0;
    g_wb_stat_first = true;
    WB_LOG("[wb] stopped\n");
}

static bool wb_connected() { return g_wb_conn != BLE_HS_CONN_HANDLE_NONE; }
static bool wb_is_on()    { return g_wb_started; }

// Ask loop() to start or stop BLE.  Safe to call inside an LVGL event.
static void wb_request(bool on) { g_wb_want = on ? 1 : 0; }
static const char *wb_name() { return g_wb_name; }

// "Forget": drop the phone and go back to the default advertised name.
static void wb_forget() {
    g_wb_prefs.begin("dcw", false);
    g_wb_prefs.putString("ble_name", "");
    g_wb_prefs.end();
    strcpy(g_wb_name, WB_DEFAULT_NAME);
    // Forget the saved phone too, so the next boot stays off until asked.
    g_wb_peer_addr[0] = 0;
    g_wb_peer_type = 0;
    g_wb_peer_name[0] = 0;
    g_wb_phone_saved = false;
    if (SD_MMC.exists(WB_PHONE_FILE)) SD_MMC.remove(WB_PHONE_FILE);
    if (g_wb_started) {
        ble_svc_gap_device_name_set(g_wb_name);
        uint16_t c = g_wb_conn;
        if (c != BLE_HS_CONN_HANDLE_NONE) ble_gap_terminate(c, BLE_ERR_REM_USER_CONN_TERM);
        else wb_advertise();
    }
}

// Called from loop(), never from an event: applies a pending start/stop
// request, finishes a face upload, pushes music changes to the UI, sends the
// S| status line, and logs a warning if the NimBLE host does not sync in 5 s.
static void wb_service() {
    int8_t w = g_wb_want;
    if (w >= 0) {
        g_wb_want = -1;
        if (w) {
            if (!wb_start()) WB_TIMEOUT_HOOK();   // show it as off if start failed
        } else {
            wb_stop();
        }
    }
    // A finished F| upload: validate + save + update the UI here, in loop().
    if (g_wb_face_done) {
        uint8_t *buf = g_wb_face_done;
        uint32_t blen = g_wb_face_done_len;
        g_wb_face_done = nullptr;
        g_wb_face_done_len = 0;
        char idbuf[40] = "";
        char err[64] = "";
        bool ok = WB_FACE_COMMIT(buf, (size_t)blen, idbuf, sizeof(idbuf), err, sizeof(err));
        heap_caps_free(buf);
        if (ok) {
            char out[80];
            snprintf(out, sizeof(out), "OK FACE %s\n", idbuf);
            wb_notify(out);
            WB_LOG("[wb] face '%s' active (%u bytes)\n", idbuf, (unsigned)blen);
        } else {
            char out[112];
            snprintf(out, sizeof(out), "ERR face %s\n", err[0] ? err : "bad");
            wb_notify(out);
            WB_LOG("[wb] face rejected: %s\n", err[0] ? err : "bad");
        }
    }
    // Music state changed (M| line): optional sketch hook in loop().
    if (g_wb_music_pending) {
        g_wb_music_pending = false;
        WB_MUSIC_CHANGED();
    }
    if (g_wb_media_cmd) g_wb_media_cmd = 0;   // MEDIA key acknowledged; consumed
    // App switch hint (H| line): show the prompt in loop().
    if (g_wb_hint_pending) {
        g_wb_hint_pending = false;
        char to[16];
        strncpy(to, g_wb_hint_to, sizeof(to) - 1);
        to[sizeof(to) - 1] = 0;
        WB_HINT(to);
    }
    // Pending NOTIF| lines (BLE task -> loop()).
    for (;;) {
        static char nl[WB_NOTIF_LINE_MAX];
        bool have = false;
        portENTER_CRITICAL(&g_wb_notif_mux);
        if (g_wb_notif_q_tail != g_wb_notif_q_head) {
            strcpy(nl, g_wb_notif_q[g_wb_notif_q_tail]);
            g_wb_notif_q_tail = (uint8_t)((g_wb_notif_q_tail + 1) % WB_NOTIF_Q);
            have = true;
        }
        portEXIT_CRITICAL(&g_wb_notif_mux);
        if (!have) break;
        WB_NOTIF_LINE(nl);
    }
    // Phone disconnected or Bluetooth stopped: drop pending, tell the sketch.
    if (g_wb_disc_pending) {
        g_wb_disc_pending = false;
        portENTER_CRITICAL(&g_wb_notif_mux);
        g_wb_notif_q_head = g_wb_notif_q_tail = 0;
        portEXIT_CRITICAL(&g_wb_notif_mux);
        WB_DISCONNECTED();
    }
    // S| status line: every 2 s or when a value changes.  The fill function
    // runs at most every 500 ms and only while a phone is connected.
    if (g_wb_conn != BLE_HS_CONN_HANDLE_NONE && g_wb_h_stat) {
        uint32_t now = millis();
        if (g_wb_stat_first || now - g_wb_stat_poll_ms >= 500) {
            g_wb_stat_poll_ms = now;
            char sb[180];
            sb[0] = 0;
            if (WB_STATUS_FILL(sb, sizeof(sb)) && sb[0]) {
                if (g_wb_stat_first || strcmp(sb, g_wb_stat_last) != 0 ||
                    now - g_wb_stat_sent_ms >= 2000) {
                    g_wb_stat_first = false;
                    if (wb_notify_stat(sb)) {
                        strncpy(g_wb_stat_last, sb, sizeof(g_wb_stat_last) - 1);
                        g_wb_stat_last[sizeof(g_wb_stat_last) - 1] = 0;
                        g_wb_stat_sent_ms = now;
                    }
                } else {
                    g_wb_stat_first = false;
                }
            } else {
                g_wb_stat_first = false;
            }
        }
    } else {
        g_wb_stat_last[0] = 0;
        g_wb_stat_first = true;
        g_wb_stat_poll_ms = 0;
        g_wb_stat_sent_ms = 0;
    }
    if (g_wb_started && !g_wb_synced && !g_wb_warned &&
        millis() - g_wb_start_ms > 5000) {
        g_wb_warned = true;
        WB_LOG("[wb] NimBLE host did not sync\n");
    }
    // Battery rule: no phone connected 10 s after switching on (or after a
    // disconnect) -> stop BLE again.
    if (g_wb_started && g_wb_conn == BLE_HS_CONN_HANDLE_NONE && g_wb_try_ms &&
        millis() - g_wb_try_ms > WB_IDLE_OFF_MS) {
        WB_LOG("[wb] no phone in 10 s, Bluetooth off\n");
        wb_stop();
        WB_TIMEOUT_HOOK();
    }
}

#ifdef WB_WITH_UI
// ---- Settings card: "Connect to companion" ---------------------------------
static void wb_update_card(bool force = false) {
    if (!g_wb_sub_lbl) return;
    if (screens[SCREEN_SETTINGS] == nullptr) {       // Settings screen was freed (Xander)
        g_wb_sub_lbl = nullptr;
        g_wb_forget_lbl = nullptr;
        g_wb_last_sub[0] = 0;
        return;
    }
    char buf[96];
    const char *st = wb_connected() ? "connected" : (g_ble_toggle ? "not connected" : "Bluetooth off");
    snprintf(buf, sizeof(buf), "Bluetooth name: %s | %s", g_wb_name, st);
    if (force || strcmp(buf, g_wb_last_sub) != 0) {
        strncpy(g_wb_last_sub, buf, sizeof(g_wb_last_sub) - 1);
        g_wb_last_sub[sizeof(g_wb_last_sub) - 1] = 0;
        lv_label_set_text(g_wb_sub_lbl, buf);
    }
}
// Small public wrapper so functions above can refresh the card too.
static void wb_update_card_pub() { wb_update_card(true); }

static void wb_forget_cb(lv_event_t *) {
    if (millis() - lastSwipeMs < CLICK_AFTER_SWIPE_MS) return;
    wb_forget();
    wb_update_card(true);
    ptt_flash("Bluetooth name reset to DualCore", 1500);
}

// Adds the card rows to a settings list (called from build_screen_settings).
static void wb_add_settings_card(lv_obj_t *parent) {
    lv_obj_t *row = lv_obj_create(parent);
    lv_obj_remove_style_all(row);
    lv_obj_set_size(row, LV_PCT(100), 72);
    lv_obj_set_style_bg_color(row, lv_color_hex(theme_fg()), 0);
    lv_obj_set_style_bg_opa(row, LV_OPA_COVER, 0);
    lv_obj_set_style_border_color(row, lv_color_hex(theme_primary()), 0);
    lv_obj_set_style_border_width(row, 1, 0);
    lv_obj_set_style_border_opa(row, 60, 0);
    lv_obj_set_style_radius(row, 14, 0);
    lv_obj_set_style_pad_left(row, 14, 0);
    lv_obj_set_style_pad_right(row, 14, 0);
    lv_obj_set_style_pad_top(row, 8, 0);
    lv_obj_set_style_pad_bottom(row, 8, 0);
    lv_obj_clear_flag(row, LV_OBJ_FLAG_SCROLLABLE);

    lv_obj_t *t = lv_label_create(row);
    lv_label_set_text(t, "Connect to companion");
    lv_obj_set_style_text_color(t, lv_color_hex(0xFFFFFF), 0);
    lv_obj_set_style_text_font(t, &lv_font_montserrat_18, 0);
    lv_obj_align(t, LV_ALIGN_TOP_LEFT, 0, 0);

    g_wb_sub_lbl = lv_label_create(row);
    lv_label_set_text(g_wb_sub_lbl, "");
    lv_label_set_long_mode(g_wb_sub_lbl, LV_LABEL_LONG_DOT);
    lv_obj_set_width(g_wb_sub_lbl, 250);
    lv_obj_set_style_text_color(g_wb_sub_lbl, lv_color_hex(0x888888), 0);
    lv_obj_set_style_text_font(g_wb_sub_lbl, &lv_font_montserrat_12, 0);
    lv_obj_align(g_wb_sub_lbl, LV_ALIGN_BOTTOM_LEFT, 0, 0);

    g_wb_forget_lbl = lv_label_create(row);
    lv_label_set_text(g_wb_forget_lbl, "Forget");
    lv_obj_set_style_text_color(g_wb_forget_lbl, lv_color_hex(theme_danger()), 0);
    lv_obj_set_style_text_font(g_wb_forget_lbl, &lv_font_montserrat_14, 0);
    lv_obj_align(g_wb_forget_lbl, LV_ALIGN_RIGHT_MID, 0, 0);
    lv_obj_add_flag(g_wb_forget_lbl, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_ext_click_area(g_wb_forget_lbl, 14);
    lv_obj_add_event_cb(g_wb_forget_lbl, wb_forget_cb, LV_EVENT_CLICKED, NULL);

    g_wb_last_sub[0] = 0;
    wb_update_card(true);
}

// Called once per second from loop(): keeps the Settings card text current.
static void wb_tick() { wb_service(); wb_update_card(false); }
#endif // WB_WITH_UI

// Boot entry point for sketches that want BLE on at boot (not used).
static void wb_init() {
    wb_start();
#ifdef WB_WITH_UI
    wb_update_card(true);
#endif
}

// Boot decision: start BLE without a tap only when a phone was connected
// before (/DualCore/last_phone.txt exists).  Returns true when it asked for
// BLE to start; loop() applies the request through wb_service().
static bool wb_boot() {
    bool have = wb_phone_load();
    if (have) {
        WB_LOG("[wb] saved phone %s '%s' -> start at boot\n", g_wb_peer_addr, g_wb_peer_name);
        wb_request(true);
    } else {
        WB_LOG("[wb] no saved phone -> Bluetooth off at boot\n");
    }
    return have;
}

#endif // WATCH_BLE_H
