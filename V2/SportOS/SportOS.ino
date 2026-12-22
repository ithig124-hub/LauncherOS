// =====================================================================
//  SportOS.ino  --  v5.2  Always-On Pedometer Edition
//  LauncherOS-compatible Workout / Sport module
//  Target  : Waveshare ESP32-S3 Touch AMOLED 2.06
//  Build   : ESP32-S3 Dev Module, PSRAM=OPI, Partition=Minimal SPIFFS (large APP)
//  Output  : Export Compiled Binary -> copy SportOS.ino.bin to /WATCH/bin/sportos.bin
//
//  v5: Athletics event library, team/racket sports, basketball practice,
//      sampled acceleration/rotation, and an entered-mass/speed energy lab.
//      Workout timing is independent of screens; CSV saves work offline.
//      Motion comparison is experimental wrist repeatability, not coaching.
//  v5.1: Visible SPORTS / TRAIN / TOOLS Home tabs, direct sport entries,
//        and fixed Home navigation while sessions continue in the background.
//  v5.2: Display-off always leaves the ESP32 and QMI8658 running so daily
//        steps continue recording. The former deep-sleep button is now a
//        Screen Off control, and day rollover runs in the background loop.
//
//  Screen timeout port from LauncherOS:
//    + 15 s inactivity timeout; 220 ms fade out / 200 ms fade in
//    + Touch or BOOT wakes; AXP2101 side-button short press toggles display
//    + Wake touch is consumed until release; 2 s post-wake grace
//    + Nonblocking fades keep IMU sampling and workout timers running
//      while dark. Automatic screen-off does NOT put the CPU to sleep.
//
//  What's new vs v1 (improvements):
//    + REAL step counter via QMI8658 IMU (peak detection on accel magnitude)
//    + Auto-pause when motion stops (RUN / WALK)
//    + Shake-to-lap gesture
//    + Sport profiles (Run / Walk / Cycle / HIIT) with per-sport MET, stride, colour
//    + Workout MODES: Free Session, Training (Easy/Tempo/Long/Intervals/Fartlek),
//                     Race Day (target distance + target finish + virtual partner),
//                     Cross Country (laps + bumpiness score + hill flag)
//    + Auto-laps every 1 km (or 1 mi) + manual lap button
//    + Splits screen during workout (last 6 laps)
//    + Weekly km ring on watch face
//    + Settings: km / mi toggle (default km), weight, weekly goal, audio cues
//    + Sport-specific XP curve (XC > Race > Run > Training > Walk)
//    + Reusable LVGL helpers (mk_card / mk_btn / mk_label) → much less code
//
//  Required libraries (in addition to v1):
//    - SensorLib (SensorQMI8658.hpp)   bundled in Waveshare board kit
//    - Target LVGL 8.4; keep your LVGL 8 configuration / lv_conf.h.
//      The repository's newer LVGL 9 examples use a different UI API.
//    - Use at least 128 KiB for a fixed LVGL memory pool, or a custom
//      allocator with sufficient free heap for the expanded screens.
//
//  All v1 behaviour preserved: 3-card swipe loop, Launcher return,
//  AXP2101 battery, SD wallpaper, OTA flash of launcheros.bin, BOOT
//  long-press safety, watch face fonts/colours, splash visual.
// =====================================================================

#include <Arduino.h>
#include <FS.h>
#include <SD_MMC.h>
#include <Wire.h>
#include <WiFi.h>
#include <Preferences.h>
#include <time.h>
#include <sys/time.h>
#include <memory>
#include <math.h>

#include "Arduino_GFX_Library.h"
#include "Arduino_DriveBus_Library.h"
#include "lv_conf.h"
#include "lvgl.h"

#define XPOWERS_CHIP_AXP2101
#include "XPowersLib.h"

#include "SensorQMI8658.hpp"

#include <esp_ota_ops.h>
#include <esp_partition.h>
#include <esp_system.h>
#include <esp_bt.h>
#include <esp32-hal-cpu.h>
#include <Update.h>

// ---- Bluetooth LE companion link (watch_ble.h, shared with LauncherOS) -----
// Same BLE service, same NVS keys ("dcw"/"ble_name", "dcw"/"face_id").
// ---------------------------------------------------------------------
// Forward decls / sport + mode enums
// ---------------------------------------------------------------------
enum Sport  { SP_RUN=0, SP_WALK=1, SP_CYCLE=2, SP_HIIT=3, SP_XC=4,
    SP_SOCCER, SP_AMERICAN_FOOTBALL, SP_AFL, SP_RUGBY, SP_BASKETBALL,
    SP_NETBALL, SP_TENNIS, SP_BADMINTON, SP_VOLLEYBALL, SP_CRICKET,
    SP_HOCKEY, SP_HANDBALL, SP_BASEBALL, SP_TABLE_TENNIS, SP_BOXING,
    SP_STRENGTH, SP_YOGA, SP_ROWING, SP_HIKING, SP_TRACK, SP_FIELD, SP_COUNT };
enum Mode   { M_FREE=0, M_TRAINING=1, M_RACE=2, M_CROSS=3 };
enum Plan   { PL_EASY=0, PL_TEMPO=1, PL_LONG=2, PL_INTERVAL=3, PL_FARTLEK=4 };
enum PlusPage : uint8_t;

// v3: forward decls for new helpers that finalize_session calls
static void evaluate_achievements_after_session(int sec);
static void unlock_ach(int id);
static void daily_rollover_tick();
static void show_ach_toast(int id);
static void workout_engine_tick();
static void workout_ui_detach();
static void resume_session();
static void open_sports_hub();
static void open_athletics();
static void open_basketball();
static void open_motion_lab();
static void plus_tick();
static void motion_sample(float ax, float ay, float az, float gx, float gy, float gz, bool gyro_ok);
static bool motion_capture_busy();

// v4: forward decl so Arduino IDE auto-generated prototypes
//     (e.g. apply_preset_to_wk / start_with_preset) can reference this type
//     before its full definition appears later in the file.
struct XcPreset;
struct WbMusicState;
struct RunSummary;

#define WB_LOG(...) Serial.printf(__VA_ARGS__)
static bool wb_status_fill(char *buf, size_t n);
static void wb_show_hint(const char *to);
#define WB_STATUS_FILL(buf, n) wb_status_fill(buf, n)
#define WB_HINT(to) wb_show_hint(to)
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
        char out[120];
        snprintf(out, sizeof(out), "INFO {\"name\":\"%s\",\"proto\":2}\n", g_wb_name);
        wb_notify(out);
        return;
    }
    if (!strncmp(line, "M|", 2)) { wb_handle_music(line); return; }
    if (!strncmp(line, "H|", 2)) { wb_handle_hint(line); return; }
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
            char out[96];
            int n = snprintf(out, sizeof(out), "{\"name\":\"%s\",\"proto\":2}", g_wb_name);
            return os_mbuf_append(ctxt->om, out, (uint16_t)n) == 0 ? 0 : BLE_ATT_ERR_INSUFFICIENT_RES;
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
    // App switch hint (H| line): show the prompt in loop().
    if (g_wb_hint_pending) {
        g_wb_hint_pending = false;
        char to[16];
        strncpy(to, g_wb_hint_to, sizeof(to) - 1);
        to[sizeof(to) - 1] = 0;
        WB_HINT(to);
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




#define LCD_SDIO0 4
#define LCD_SDIO1 5
#define LCD_SDIO2 6
#define LCD_SDIO3 7
#define LCD_SCLK 11
#define LCD_CS 12
#define LCD_RESET 8
#define LCD_W 410
#define LCD_H 502
#define IIC_SDA 15
#define IIC_SCL 14
#define TP_INT 38
#define TP_RESET 9
static const int SDMMC_CLK=2,SDMMC_CMD=1,SDMMC_DATA=3;
#define BOOT_BTN 0
#define PWR_BTN 10
#define HC_WIFI_SSID "SportOS-Fallback"
#define HC_WIFI_PASS "changeme"

// Palette
#define ACCENT_SPORT  0x00FF80   // neon green   (RUN)
#define ACCENT_CYAN   0x00E5FF   // (WALK / UI primary)
#define ACCENT_AMBER  0xFFB300   // (CYCLE)
#define ACCENT_DANGER 0xFF4040   // (HIIT)
#define ACCENT_XC     0xB48BFF   // muted violet (CROSS COUNTRY)
#define ACCENT_RACE   0xFFD400   // gold         (RACE DAY)
#define ACCENT_TRAIN  0x6EE7FF   // ice cyan     (TRAINING)
#define COL_BG        0x000000
#define COL_CARD      0x0E0E0E
#define COL_BORDER    0x1C1C1C
#define COL_MUTED     0x666666
#define COL_MUTED2    0x888888
#define COL_MUTED3    0xBBBBBB

#define WEIGHT_KG_DEFAULT      70
#define DEFAULT_WEEKLY_GOAL_KM 20
#define DEFAULT_AUTO_LAP_M     1000
#define MAX_LAPS               64

// LauncherOS display settings. Set the timeout to 30000U for 30 seconds.
#define SCREEN_OFF_TIMEOUT_MS  15000U
#define WAKE_GRACE_MS           2000U
#define DEFAULT_BRIGHTNESS       140
#define SCREEN_FADE_OFF_MS       220U
#define SCREEN_FADE_ON_MS        200U
#define TOUCH_RELEASE_SAMPLES      3

Arduino_DataBus *g_bus = new Arduino_ESP32QSPI(LCD_CS,LCD_SCLK,LCD_SDIO0,LCD_SDIO1,LCD_SDIO2,LCD_SDIO3);
Arduino_GFX *gfx = new Arduino_CO5300(g_bus,LCD_RESET,0,LCD_W,LCD_H,22,0,0,0);
std::shared_ptr<Arduino_IIC_DriveBus> g_iic = std::make_shared<Arduino_HWIIC>(IIC_SDA,IIC_SCL,&Wire);
void Arduino_IIC_Touch_Interrupt(void);
std::unique_ptr<Arduino_IIC> FT3168(new Arduino_FT3x68(g_iic,FT3168_DEVICE_ADDRESS,DRIVEBUS_DEFAULT_VALUE,TP_INT,Arduino_IIC_Touch_Interrupt));
void Arduino_IIC_Touch_Interrupt(void){ FT3168->IIC_Interrupt_Flag = true; }
XPowersPMU g_pmu; bool g_has_pmu=false;
SensorQMI8658 g_imu; bool g_has_imu=false;

static lv_disp_draw_buf_t g_db; static lv_color_t *g_lvbuf=nullptr;
static lv_disp_drv_t g_dd; static lv_indev_drv_t g_id;
static lv_indev_t *g_touch_indev = nullptr;
static void lv_flush(lv_disp_drv_t*d,const lv_area_t*a,lv_color_t*p){
    uint32_t w=a->x2-a->x1+1, h=a->y2-a->y1+1;
    gfx->draw16bitRGBBitmap(a->x1,a->y1,(uint16_t*)p,w,h);
    lv_disp_flush_ready(d);
}

// =====================================================================
//  3-CARD SWIPE LOOP (Face <-> Apps <-> Battery)
// =====================================================================
#define SCREEN_FACE             0
#define SCREEN_APPS             1
#define SCREEN_BATTERY          2
#define NUM_SCREENS             3
#define SWIPE_THRESHOLD_PX      25
#define SWIPE_MAX_DURATION_MS   800
#define TAP_THRESHOLD_PX        20
#define CLICK_AFTER_SWIPE_MS    350
#define SCREEN_SWITCH_ANIM_MS   140

static lv_obj_t *screens[NUM_SCREENS] = { nullptr, nullptr, nullptr };
static int       current_screen   = SCREEN_FACE;
static int32_t   ts_x=0, ts_y=0, tc_x=0, tc_y=0;
static uint32_t  ts_ms=0;
static bool      touchActive=false;
static uint32_t  lastSwipeMs=0;
static volatile int g_pending_swipe = 0;
static lv_obj_t *g_transient_screen = nullptr;
static const char *g_transient_name = nullptr;
static bool      g_apps_built = false;
static lv_obj_t *g_plus_root = nullptr;
static lv_obj_t *g_workout_screen = nullptr;

static uint32_t lastTouchMs = 0, lastWakeMs = 0;
static bool screenIsOff = false;
static bool g_wake_requested = false;
static bool g_touch_block_until_release = false;
static bool g_touch_wake_armed = true;
static bool g_raw_touch_down = false;
static int g_touch_zero_streak = 0;
static uint8_t g_cur_brightness = DEFAULT_BRIGHTNESS;
static uint8_t g_fade_from = DEFAULT_BRIGHTNESS, g_fade_target = DEFAULT_BRIGHTNESS;
static uint32_t g_fade_start_ms = 0, g_fade_duration_ms = 0;
static bool g_fade_active = false;

static void fade_brightness(uint8_t target, uint32_t duration_ms);
static void brightness_tick();
static void screen_off();
static void screen_on();
static void screen_power_tick();
static void lv_touch_gesture(lv_indev_drv_t *, lv_indev_data_t *d);
static void goto_screen(int s);
static void build_screen_face();
static void build_screen_apps();
static void build_screen_battery();
static void update_battery_screen();
static void open_app_screen(lv_obj_t *s);
static void open_home();

// =====================================================================
//  Return to LauncherOS (factory partition)
// =====================================================================
// ---- shared time block (spec: TIME_CONTRACT.md) -----------------------------
#define TIME_SERIAL Serial
#define TIME_SRC_ID TIME_SRC_MODULE
// ===== SHARED TIME BLOCK v2 =================================================
//  Inlined verbatim into every app in this repo.  Spec + rationale:
//  TIME_CONTRACT.md.  Only the two lines above the block may differ per app:
//      #define TIME_SERIAL  Serial          // or USBSerial
//      #define TIME_SRC_ID  TIME_SRC_MODULE // or TIME_SRC_LAUNCHER
//
//  Namespace "rtcsave" -- the ONE place the watch's wall clock lives:
//      t    uint32  unix epoch seconds, UTC
//      gmt  int32   local offset from UTC, in SECONDS   (+28800 = UTC+8)
//      seq  uint32  write counter, ++ on every publish  (diagnostics)
//      man  uint8   1 = a human set this clock, 0 = machine (NTP/boot).  A boot
//                       refresh keeps it; a machine that lands a NEW epoch clears it.
//      src  uint8   0 = launcher, 1 = module            (diagnostics)
//
//  Two different things have to survive a reboot, and only one of them does:
//    * the EPOCH lives in the chip's RTC timer.  It survives every software
//      reset and every deep sleep, so a launcher <-> module reboot inherits
//      it for free -- but power loss wipes it, and then this snapshot is the
//      only thing between the user and "00:00".
//    * the TIMEZONE lives in the C library's TZ string, which is RAM-ONLY.
//      It dies on EVERY reboot and no app can inherit it from the previous
//      one.  NVS is therefore the offset's only home.
//  => frame: epoch is inherited through the RTC, backed up here.
//     timezone is stored here and re-applied by every single boot.
// ============================================================================
#define TIME_VALID_MIN      1700000000UL   // ~2023-11-14: "the RTC has been set"
#define TIME_ADOPT_SLACK_S  2L             // ignore sub-2 s snapshot/rtc skew
#define TIME_SRC_LAUNCHER   0
#define TIME_SRC_MODULE     1

static int32_t  g_tp_gmt   = 0;   // local offset from UTC, in seconds
static uint32_t g_tp_seq   = 0;   // last seq we read or wrote
static bool     g_tp_valid = false;   // a plausible wall clock is available

// Point the C library at the local UTC offset.  TZ is RAM-only, so this must
// run on EVERY boot in EVERY app or the watch silently renders UTC.
// POSIX counts the offset backwards from local to UTC, hence the minus.
static void time_apply_tz(int32_t gmt_sec) {
    long mins = -(gmt_sec / 60);
    long a    = labs(mins);
    char tz[24];
    snprintf(tz, sizeof(tz), "UTC%c%ld:%02ld", mins < 0 ? '-' : '+', a / 60, a % 60);
    setenv("TZ", tz, 1);
    tzset();
    g_tp_gmt = gmt_sec;
}

// Is the shared NVS snapshot a better clock than the one the chip is holding?
//   nothing saved yet            -> leave everything alone
//   chip has no valid clock      -> cold boot / dead battery: adopt the NVS
//   a human set it (man=1)       -> their correction wins in EITHER direction
//   snapshot runs ahead of the   -> somebody moved the clock forward: adopt
//   chip by more than the slack
//   otherwise                    -> the RTC is the live clock, keep it
//   Returns TIME_DEC_* below (uint8_t return keeps the Arduino .ino auto
//   prototype generator, which runs before this enum is declared, happy).
enum TimeDecision { TIME_DEC_NOTHING = 0, TIME_DEC_KEEP_RTC = 1, TIME_DEC_ADOPT = 2 };
static uint8_t time_decide(time_t rtc_now, uint32_t snap_t, uint8_t snap_man) {
    if (snap_t < TIME_VALID_MIN)                       return TIME_DEC_NOTHING;
    if (rtc_now < (time_t)TIME_VALID_MIN)              return TIME_DEC_ADOPT;
    if (snap_man && labs((long)snap_t - (long)rtc_now) > TIME_ADOPT_SLACK_S)
                                                       return TIME_DEC_ADOPT;
    if ((int32_t)(snap_t - (uint32_t)rtc_now) > TIME_ADOPT_SLACK_S)
                                                       return TIME_DEC_ADOPT;
    return TIME_DEC_KEEP_RTC;
}

// WRITE half of the contract: epoch + offset + provenance.  Call it after
// every NTP sync, after a manual set, before deep sleep, and on the way out of
// the app (before esp_restart()).
static void time_publish(const char *why, bool manual) {
    time_t now; time(&now);
    if (now < (time_t)TIME_VALID_MIN) return;      // RTC not set yet
    Preferences p;
    if (!p.begin("rtcsave", false)) return;
    uint32_t prev     = p.getULong("t", 0);
    uint8_t  prev_man = p.getUChar("man", 0);
    // A human's correction stays in force while the snapshot still describes
    // the same instant.  Every boot refreshes `t` by a second or so and must
    // not quietly demote the clock back to "machine" -- otherwise the man=1
    // rule above only survives a single reboot.  A machine that lands a
    // genuinely DIFFERENT epoch (an NTP sync) does take the clock over.
    bool machine_moved_it = !prev ||
                            labs((long)now - (long)prev) > TIME_ADOPT_SLACK_S;
    uint8_t man = (manual || (prev_man && !machine_moved_it)) ? 1 : 0;
    p.putULong("t",   (uint32_t)now);
    p.putLong ("gmt", g_tp_gmt);
    p.putUChar("man", man);
    p.putUChar("src", TIME_SRC_ID);
    g_tp_seq = p.getULong("seq", 0) + 1;           // read-modify-write, session open
    p.putULong("seq", g_tp_seq);
    p.end();
    TIME_SERIAL.printf("[time] publish t=%lu gmt=%ld seq=%lu man=%d (%s)\n",
                       (unsigned long)now, (long)g_tp_gmt,
                       (unsigned long)g_tp_seq, man, why);
}

// READ half: reconcile the EPOCH, then ALWAYS re-apply the TIMEZONE, then
// republish so the snapshot never lags the running clock by more than a boot.
// Call this at the very top of setup(), before anything that shows a time.
static void time_restore_from_nvs() {
    time_t rtc_now = 0; time(&rtc_now);

    uint32_t snap_t = 0, snap_seq = 0;
    int32_t  snap_gmt = 0;
    uint8_t  snap_man = 0;
    Preferences p;
    if (p.begin("rtcsave", true)) {
        snap_t   = p.getULong("t",   0);
        snap_gmt = p.getLong ("gmt", 0);
        snap_seq = p.getULong("seq", 0);
        snap_man = p.getUChar("man", 0);
        p.end();
    }
    if (snap_seq == 0 && snap_t) snap_seq = 1;     // pre-v2 snapshot

    uint8_t d = time_decide(rtc_now, snap_t, snap_man);
    if (d == TIME_DEC_ADOPT) {
        struct timeval tv = { (time_t)snap_t, 0 };
        settimeofday(&tv, NULL);                   // writes the chip RTC as well
        g_tp_valid = true;
        TIME_SERIAL.printf("[time] adopted NVS t=%lu (rtc was %ld man=%d)\n",
                           (unsigned long)snap_t, (long)rtc_now, snap_man);
    } else if (d == TIME_DEC_KEEP_RTC) {
        g_tp_valid = true;                         // v6.2 rule: never rewind a live RTC
        TIME_SERIAL.printf("[time] RTC live t=%ld -- NVS kept as fallback\n",
                           (long)rtc_now);
    } else {
        TIME_SERIAL.println("[time] no persisted clock -- waiting for NTP");
    }

    // TZ is the part that never survives a reboot: take it from here, always.
    if (snap_t) time_apply_tz(snap_gmt);
    g_tp_seq = snap_seq;
    time_publish("boot", false);                   // keep the snapshot current
}
// ===== END SHARED TIME BLOCK v2 =============================================
static void return_to_launcher(){
    wb_noswitch_arm("SportOS");    // tell LauncherOS: do not switch straight back
    time_publish("exit", false);   // hand the clock back to the launcher
    const esp_partition_t *factory = esp_partition_find_first(
        ESP_PARTITION_TYPE_APP, ESP_PARTITION_SUBTYPE_APP_FACTORY, NULL);
    if(factory){
        esp_ota_set_boot_partition(factory);
    } else {
        const esp_partition_t *other = esp_ota_get_next_update_partition(NULL);
        if(other && other != esp_ota_get_running_partition())
            esp_ota_set_boot_partition(other);
    }
    delay(80); esp_restart();
}

// =====================================================================
//  Wallpaper (raw RGB565 from /WATCH/PHOTOS)
// =====================================================================
static uint8_t *g_wp_buf=nullptr;
static lv_img_dsc_t g_wp_dsc;
static String pick_wallpaper(){
    Preferences p; p.begin("face",true);
    int idx=p.getInt("wp_idx",0); p.end();
    File dir=SD_MMC.open("/WATCH/PHOTOS"); if(!dir) return "";
    File f=dir.openNextFile(); int i=0; String found="";
    while(f){
        String n=f.name(); String lc=n; lc.toLowerCase();
        if(!f.isDirectory() && (lc.endsWith(".raw")||lc.endsWith(".bin"))){
            if(i==idx){ found=String("/WATCH/PHOTOS/")+f.name(); break; }
            i++;
        }
        f=dir.openNextFile();
    }
    return found;
}
static void make_wallpaper_bg(lv_obj_t *scr){
    String p=pick_wallpaper(); if(p.length()==0) return;
    File f=SD_MMC.open(p.c_str(),FILE_READ); if(!f) return;
    size_t sz=LCD_W*LCD_H*2;
    if(!g_wp_buf) g_wp_buf=(uint8_t*)heap_caps_malloc(sz,MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT);
    if(!g_wp_buf) g_wp_buf=(uint8_t*)heap_caps_malloc(sz,MALLOC_CAP_8BIT);
    if(!g_wp_buf){ f.close(); return; }
    f.read(g_wp_buf,sz); f.close();
    g_wp_dsc.header.cf=LV_IMG_CF_TRUE_COLOR;
    g_wp_dsc.header.always_zero=0; g_wp_dsc.header.reserved=0;
    g_wp_dsc.header.w=LCD_W; g_wp_dsc.header.h=LCD_H;
    g_wp_dsc.data_size=sz; g_wp_dsc.data=g_wp_buf;
    lv_obj_t *img=lv_img_create(scr);
    lv_img_set_src(img,&g_wp_dsc);
    lv_obj_align(img,LV_ALIGN_CENTER,0,0);
    lv_obj_move_background(img);
}

// =====================================================================
//  Start another OS image from /WATCH/bin (SpotifyOS, SportOS, ...)
// =====================================================================
static lv_obj_t *g_sp_flash = nullptr;
static uint32_t g_sp_flash_until = 0;

// Short message in the middle of the screen (deleted again from loop()).
static void sport_flash(const char *msg, uint32_t ms) {
    if (g_sp_flash) { lv_obj_del(g_sp_flash); g_sp_flash = nullptr; }
    lv_obj_t *b = lv_obj_create(lv_layer_top());
    lv_obj_remove_style_all(b);
    lv_obj_set_size(b, 330, 64);
    lv_obj_align(b, LV_ALIGN_CENTER, 0, 0);
    lv_obj_set_style_bg_color(b, lv_color_hex(COL_CARD), 0);
    lv_obj_set_style_bg_opa(b, LV_OPA_COVER, 0);
    lv_obj_set_style_border_color(b, lv_color_hex(ACCENT_CYAN), 0);
    lv_obj_set_style_border_width(b, 1, 0);
    lv_obj_set_style_radius(b, 18, 0);
    lv_obj_clear_flag(b, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_flag(b, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_t *l = lv_label_create(b);
    lv_label_set_text(l, msg);
    lv_obj_set_style_text_color(l, lv_color_hex(0xFFFFFF), 0);
    lv_obj_set_style_text_font(l, &lv_font_montserrat_16, 0);
    lv_obj_set_style_text_align(l, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_width(l, 300);
    lv_obj_center(l);
    g_sp_flash = b;
    g_sp_flash_until = millis() + ms;
    lv_timer_handler();
}

// Find a .bin in /WATCH/bin by file name, ignoring upper/lower case.
static String find_os_bin(const char *name) {
    File dir = SD_MMC.open("/WATCH/bin");
    if (!dir) return "";
    String want = String(name); want.toLowerCase();
    String found = "";
    File f = dir.openNextFile();
    while (f) {
        String n = f.name(); String lc = n; lc.toLowerCase();
        if (!f.isDirectory() && lc == want) { found = String("/WATCH/bin/") + n; f.close(); break; }
        f = dir.openNextFile();
    }
    dir.close();
    return found;
}

// Copy the image into the ota_0 slot, then reboot into it.
static void launch_os_from_sd(const char *name, const char *label) {
    String p = find_os_bin(name);
    File f = p.length() ? SD_MMC.open(p.c_str(), FILE_READ) : File();
    if (!f || f.size() < 10000) {
        if (f) f.close();
        char m[64]; snprintf(m, sizeof(m), "%s is not on the SD card", label);
        sport_flash(m, 1800);
        return;
    }
    wb_noswitch_clear();           // started by hand: drop any no-switch note
    lv_obj_t *ov = lv_obj_create(lv_layer_top()); lv_obj_remove_style_all(ov);
    lv_obj_set_size(ov, LCD_W, LCD_H); lv_obj_align(ov, LV_ALIGN_CENTER, 0, 0);
    lv_obj_set_style_bg_color(ov, lv_color_hex(COL_BG), 0);
    lv_obj_set_style_bg_opa(ov, LV_OPA_COVER, 0);
    lv_obj_clear_flag(ov, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_flag(ov, LV_OBJ_FLAG_CLICKABLE);
    char ttl[48]; snprintf(ttl, sizeof(ttl), "STARTING %s", label);
    lv_obj_t *t = lv_label_create(ov); lv_label_set_text(t, ttl);
    lv_obj_set_style_text_color(t, lv_color_hex(ACCENT_CYAN), 0);
    lv_obj_set_style_text_font(t, &lv_font_montserrat_18, 0);
    lv_obj_set_style_text_letter_space(t, 3, 0);
    lv_obj_align(t, LV_ALIGN_CENTER, 0, -40);
    lv_obj_t *bar = lv_bar_create(ov); lv_obj_set_size(bar, 280, 4);
    lv_obj_align(bar, LV_ALIGN_CENTER, 0, 20);
    lv_obj_set_style_bg_color(bar, lv_color_hex(COL_BORDER), LV_PART_MAIN);
    lv_obj_set_style_bg_color(bar, lv_color_hex(ACCENT_CYAN), LV_PART_INDICATOR);
    lv_obj_t *pct = lv_label_create(ov); lv_label_set_text(pct, "0 %");
    lv_obj_set_style_text_color(pct, lv_color_hex(0xFFFFFF), 0);
    lv_obj_set_style_text_font(pct, &lv_font_montserrat_22, 0);
    lv_obj_align(pct, LV_ALIGN_CENTER, 0, 55);
    lv_timer_handler();
    size_t sz = f.size();
    if (!Update.begin(sz)) { f.close(); lv_obj_del(ov); sport_flash("Could not start the app", 1800); return; }
    uint8_t buf[2048]; size_t total = 0;
    while (f.available()) {
        int n = f.read(buf, sizeof(buf)); if (n <= 0) break;
        Update.write(buf, n); total += n;
        int pp = (int)((total * 100) / sz);
        lv_bar_set_value(bar, pp, LV_ANIM_OFF);
        char b[8]; snprintf(b, 8, "%d %%", pp); lv_label_set_text(pct, b);
        if ((total & 0x3FFF) == 0) lv_timer_handler();
    }
    f.close();
    if (Update.end(true)) {
        time_publish("exit", false);
        delay(300); esp_restart();
    } else {
        lv_obj_del(ov);
        sport_flash("Could not start the app", 1800);
    }
}

// =====================================================================
//  SD-based OTA: flash /WATCH/bin/launcheros.bin
// =====================================================================
static void flash_launcher_bin(){
    File f=SD_MMC.open("/WATCH/bin/launcheros.bin",FILE_READ);
    if(!f || f.size()<10000){ if(f) f.close(); return_to_launcher(); return; }
    wb_noswitch_arm("SportOS");    // tell LauncherOS: do not switch straight back
    lv_obj_t *ov=lv_obj_create(lv_scr_act()); lv_obj_remove_style_all(ov);
    lv_obj_set_size(ov,LCD_W,LCD_H); lv_obj_align(ov,LV_ALIGN_CENTER,0,0);
    lv_obj_set_style_bg_color(ov,lv_color_hex(COL_BG),0);
    lv_obj_set_style_bg_opa(ov,LV_OPA_COVER,0);
    lv_obj_t *t=lv_label_create(ov); lv_label_set_text(t,"LOADING LAUNCHEROS");
    lv_obj_set_style_text_color(t,lv_color_hex(ACCENT_CYAN),0);
    lv_obj_set_style_text_font(t,&lv_font_montserrat_18,0);
    lv_obj_set_style_text_letter_space(t,3,0);
    lv_obj_align(t,LV_ALIGN_CENTER,0,-40);
    lv_obj_t *bar=lv_bar_create(ov); lv_obj_set_size(bar,280,4);
    lv_obj_align(bar,LV_ALIGN_CENTER,0,20);
    lv_obj_set_style_bg_color(bar,lv_color_hex(COL_BORDER),LV_PART_MAIN);
    lv_obj_set_style_bg_color(bar,lv_color_hex(ACCENT_CYAN),LV_PART_INDICATOR);
    lv_obj_t *pct=lv_label_create(ov); lv_label_set_text(pct,"0 %");
    lv_obj_set_style_text_color(pct,lv_color_hex(0xFFFFFF),0);
    lv_obj_set_style_text_font(pct,&lv_font_montserrat_22,0);
    lv_obj_align(pct,LV_ALIGN_CENTER,0,55);
    lv_timer_handler();
    size_t sz=f.size();
    if(!Update.begin(sz)){ f.close(); return_to_launcher(); return; }
    uint8_t buf[2048]; size_t total=0;
    while(f.available()){
        int n=f.read(buf,sizeof(buf)); if(n<=0) break;
        Update.write(buf,n); total+=n;
        int pp=(int)((total*100)/sz);
        lv_bar_set_value(bar,pp,LV_ANIM_OFF);
        char b[8]; snprintf(b,8,"%d %%",pp); lv_label_set_text(pct,b);
        if((total & 0x3FFF)==0) lv_timer_handler();
    }
    f.close();
    if(Update.end(true)){ delay(300); esp_restart(); } else { return_to_launcher(); }
}

// =====================================================================
//  WiFi / NTP / SD
// =====================================================================
struct WifiCred{ String ssid, pass; };
static WifiCred g_creds[6]; static int g_creds_n=0; static int g_gmt=0; static bool g_wifi_synced=false;
static void load_wifi_config(){
    g_creds_n=0;
    File f=SD_MMC.open("/WATCH/wifi/config.txt",FILE_READ);
    if(!f){ g_creds[g_creds_n++]={HC_WIFI_SSID,HC_WIFI_PASS}; return; }
    while(f.available()){
        String ln=f.readStringUntil('\n'); ln.trim();
        if(ln.length()==0 || ln.startsWith("#")) continue;
        int eq=ln.indexOf('='); if(eq<0) continue;
        String k=ln.substring(0,eq); k.trim();
        String v=ln.substring(eq+1); v.trim();
        for(int i=1;i<=5;i++){
            if(k=="WIFI"+String(i)+"_SSID"){ if(g_creds_n<5) g_creds[g_creds_n].ssid=v; }
            if(k=="WIFI"+String(i)+"_PASS"){ if(g_creds_n<5){ g_creds[g_creds_n].pass=v; g_creds_n++; } }
        }
        if(k=="GMT_OFFSET") g_gmt=v.toInt();
    }
    f.close();
    g_creds[g_creds_n++]={HC_WIFI_SSID,HC_WIFI_PASS};
}
static void wifi_quick_sync(){
    if(!g_creds_n) return;
    WiFi.mode(WIFI_STA);
    for(int i=0;i<g_creds_n;i++){
        WiFi.begin(g_creds[i].ssid.c_str(),g_creds[i].pass.c_str());
        uint32_t t=millis();
        while(WiFi.status()!=WL_CONNECTED && millis()-t<4000) delay(100);
        if(WiFi.status()==WL_CONNECTED){
            time_apply_tz(g_gmt*3600);   // pin the TZ string: the timezone is RAM-only and dies every reboot
            configTime(g_gmt*3600,0,"pool.ntp.org","time.google.com");
            struct tm tm; getLocalTime(&tm,3000); g_wifi_synced=true; break;
        }
    }
    WiFi.disconnect(true); WiFi.mode(WIFI_OFF);
}
static void sd_ensure_dirs(){
    if(!SD_MMC.exists("/WATCH"))          SD_MMC.mkdir("/WATCH");
    if(!SD_MMC.exists("/WATCH/workouts")) SD_MMC.mkdir("/WATCH/workouts");
}

// =====================================================================
//  Hardware boot (display, touch, PMIC, IMU, SD)
// =====================================================================
static void hw_boot(){
    Serial.begin(115200);
    pinMode(BOOT_BTN,INPUT_PULLUP); pinMode(PWR_BTN,INPUT_PULLUP); btStop();
    if(!gfx->begin()) Serial.println("gfx fail");
    gfx->fillScreen(0x0000);
    static_cast<Arduino_CO5300*>(gfx)->setBrightness(DEFAULT_BRIGHTNESS);

    // Force-clear stuck I2C
    pinMode(IIC_SCL,OUTPUT);
    for(int i=0;i<9;i++){ digitalWrite(IIC_SCL,LOW); delayMicroseconds(5);
                          digitalWrite(IIC_SCL,HIGH);delayMicroseconds(5); }
    Wire.begin(IIC_SDA,IIC_SCL);

    pinMode(TP_RESET,OUTPUT); digitalWrite(TP_RESET,LOW); delay(50);
    digitalWrite(TP_RESET,HIGH); delay(200);
    FT3168->begin();

    if(g_pmu.begin(Wire,AXP2101_SLAVE_ADDRESS,IIC_SDA,IIC_SCL)){
        g_has_pmu=true;
        g_pmu.disableTSPinMeasure();
        g_pmu.enableBattVoltageMeasure();
        // The side key is read through the AXP2101, as in LauncherOS.
        g_pmu.disableIRQ(XPOWERS_AXP2101_ALL_IRQ);
        g_pmu.clearIrqStatus();
        g_pmu.enableIRQ(XPOWERS_AXP2101_PKEY_SHORT_IRQ);
    }

    // SensorLib returns acceleration in g and rotation in degrees/second.
    // Wider range reduces clipping during sports; host polling is ~55 Hz.
    if(g_imu.begin(Wire, QMI8658_L_SLAVE_ADDRESS, IIC_SDA, IIC_SCL)){
        g_has_imu = true;
        g_imu.configAccelerometer(SensorQMI8658::ACC_RANGE_8G,
                                  SensorQMI8658::ACC_ODR_250Hz,
                                  SensorQMI8658::LPF_MODE_0);
        g_imu.enableAccelerometer();
        g_imu.configGyroscope(SensorQMI8658::GYR_RANGE_1024DPS,
                             SensorQMI8658::GYR_ODR_224_2Hz,
                             SensorQMI8658::LPF_MODE_0);
        g_imu.enableGyroscope();
    }

    lv_init();
    size_t px = LCD_W * 60;
    g_lvbuf = (lv_color_t*)heap_caps_malloc(px*sizeof(lv_color_t),MALLOC_CAP_INTERNAL|MALLOC_CAP_8BIT);
    if(!g_lvbuf) g_lvbuf = (lv_color_t*)heap_caps_malloc(px*sizeof(lv_color_t),MALLOC_CAP_8BIT);
    lv_disp_draw_buf_init(&g_db,g_lvbuf,NULL,px);
    lv_disp_drv_init(&g_dd); g_dd.flush_cb=lv_flush; g_dd.draw_buf=&g_db;
    g_dd.hor_res=LCD_W; g_dd.ver_res=LCD_H;
    lv_disp_drv_register(&g_dd);
    lv_indev_drv_init(&g_id); g_id.type=LV_INDEV_TYPE_POINTER; g_id.read_cb=lv_touch_gesture;
    g_touch_indev = lv_indev_drv_register(&g_id);

    SD_MMC.setPins(SDMMC_CLK,SDMMC_CMD,SDMMC_DATA);
    SD_MMC.begin("/sdcard",true);
    sd_ensure_dirs();
    load_wifi_config();
}

// =====================================================================
//  Boot splash (LauncherOS-style grid + arc)
// =====================================================================
static void splash_show(){
    lv_obj_t *s=lv_obj_create(NULL);
    lv_obj_set_style_bg_color(s,lv_color_hex(COL_BG),0);
    lv_obj_set_style_bg_opa(s,LV_OPA_COVER,0);
    lv_obj_clear_flag(s,LV_OBJ_FLAG_SCROLLABLE);
    for(int x=0;x<LCD_W;x+=40){
        lv_obj_t *v=lv_obj_create(s); lv_obj_remove_style_all(v);
        lv_obj_set_size(v,1,LCD_H); lv_obj_set_pos(v,x,0);
        lv_obj_set_style_bg_color(v,lv_color_hex(0x0A1A12),0);
        lv_obj_set_style_bg_opa(v,LV_OPA_COVER,0);
    }
    for(int y=0;y<LCD_H;y+=40){
        lv_obj_t *h=lv_obj_create(s); lv_obj_remove_style_all(h);
        lv_obj_set_size(h,LCD_W,1); lv_obj_set_pos(h,0,y);
        lv_obj_set_style_bg_color(h,lv_color_hex(0x0A1A12),0);
        lv_obj_set_style_bg_opa(h,LV_OPA_COVER,0);
    }
    lv_obj_t *arc=lv_arc_create(s);
    lv_obj_set_size(arc,280,280); lv_obj_align(arc,LV_ALIGN_CENTER,0,-20);
    lv_arc_set_rotation(arc,270); lv_arc_set_bg_angles(arc,0,360);
    lv_arc_set_value(arc,0); lv_obj_remove_style(arc,NULL,LV_PART_KNOB);
    lv_obj_set_style_arc_color(arc,lv_color_hex(0x0E2218),LV_PART_MAIN);
    lv_obj_set_style_arc_color(arc,lv_color_hex(ACCENT_SPORT),LV_PART_INDICATOR);
    lv_obj_set_style_arc_width(arc,6,LV_PART_MAIN);
    lv_obj_set_style_arc_width(arc,6,LV_PART_INDICATOR);

    lv_obj_t *t=lv_label_create(s); lv_label_set_text(t,"SPORT//OS");
    lv_obj_set_style_text_color(t,lv_color_hex(ACCENT_SPORT),0);
    lv_obj_set_style_text_font(t,&lv_font_montserrat_28,0);
    lv_obj_set_style_text_letter_space(t,4,0);
    lv_obj_align(t,LV_ALIGN_CENTER,0,-40);
    lv_obj_t *sub=lv_label_create(s); lv_label_set_text(sub,"00 %");
    lv_obj_set_style_text_color(sub,lv_color_hex(0xFFFFFF),0);
    lv_obj_set_style_text_font(sub,&lv_font_montserrat_22,0);
    lv_obj_align(sub,LV_ALIGN_CENTER,0,10);
    lv_obj_t *st=lv_label_create(s); lv_label_set_text(st,"BOOT IMU");
    lv_obj_set_style_text_color(st,lv_color_hex(COL_MUTED2),0);
    lv_obj_set_style_text_font(st,&lv_font_montserrat_14,0);
    lv_obj_set_style_text_letter_space(st,3,0);
    lv_obj_align(st,LV_ALIGN_BOTTOM_MID,0,-80);
    lv_scr_load(s);

    const char *steps[]={
        g_has_imu?"IMU OK":"IMU MISSING",
        "CAL GYRO","LOAD STATS","SYNC RTC","READY"
    };
    for(int p=0; p<=100; p+=4){
        lv_arc_set_value(arc,p);
        char buf[8]; snprintf(buf,8,"%02d %%",p); lv_label_set_text(sub,buf);
        if(p%20==0) lv_label_set_text(st,steps[p/20>4?4:p/20]);
        lv_timer_handler(); delay(30);
        if(p==40) wifi_quick_sync();
    }
}

// =====================================================================
//  Shared top strip (transient screens)
// =====================================================================
static lv_obj_t *g_batt_fill,*g_batt_pct,*g_batt_bolt,*g_clock_lbl,*g_date_lbl,*g_wifi_dot;
static void make_top_strip(lv_obj_t *p){
    lv_obj_t *c=lv_obj_create(p); lv_obj_remove_style_all(c);
    lv_obj_set_size(c,110,36); lv_obj_align(c,LV_ALIGN_TOP_LEFT,20,18);
    lv_obj_set_style_bg_color(c,lv_color_hex(COL_CARD),0);
    lv_obj_set_style_bg_opa(c,LV_OPA_COVER,0);
    lv_obj_set_style_radius(c,18,0);
    lv_obj_set_style_border_color(c,lv_color_hex(COL_BORDER),0);
    lv_obj_set_style_border_width(c,1,0);
    g_batt_fill=lv_obj_create(c); lv_obj_remove_style_all(g_batt_fill);
    lv_obj_set_size(g_batt_fill,0,18); lv_obj_align(g_batt_fill,LV_ALIGN_LEFT_MID,8,0);
    lv_obj_set_style_radius(g_batt_fill,9,0);
    lv_obj_set_style_bg_opa(g_batt_fill,LV_OPA_COVER,0);
    g_batt_bolt=lv_label_create(c); lv_label_set_text(g_batt_bolt,LV_SYMBOL_CHARGE);
    lv_obj_set_style_text_color(g_batt_bolt,lv_color_hex(ACCENT_SPORT),0);
    lv_obj_align(g_batt_bolt,LV_ALIGN_LEFT_MID,6,0); lv_obj_add_flag(g_batt_bolt,LV_OBJ_FLAG_HIDDEN);
    g_batt_pct=lv_label_create(c); lv_label_set_text(g_batt_pct,"--%");
    lv_obj_set_style_text_color(g_batt_pct,lv_color_hex(0xFFFFFF),0);
    lv_obj_set_style_text_font(g_batt_pct,&lv_font_montserrat_14,0);
    lv_obj_align(g_batt_pct,LV_ALIGN_RIGHT_MID,-10,0);
    g_wifi_dot=lv_obj_create(p); lv_obj_remove_style_all(g_wifi_dot);
    lv_obj_set_size(g_wifi_dot,10,10); lv_obj_align(g_wifi_dot,LV_ALIGN_TOP_RIGHT,-22,30);
    lv_obj_set_style_radius(g_wifi_dot,5,0); lv_obj_set_style_bg_opa(g_wifi_dot,LV_OPA_COVER,0);
    lv_obj_set_style_bg_color(g_wifi_dot,lv_color_hex(g_wifi_synced?ACCENT_SPORT:ACCENT_DANGER),0);
    g_clock_lbl=lv_label_create(p); lv_label_set_text(g_clock_lbl,"--:--");
    lv_obj_set_style_text_color(g_clock_lbl,lv_color_hex(0xFFFFFF),0);
    lv_obj_set_style_text_font(g_clock_lbl,&lv_font_montserrat_22,0);
    lv_obj_align(g_clock_lbl,LV_ALIGN_TOP_MID,0,68);
    g_date_lbl=lv_label_create(p); lv_label_set_text(g_date_lbl,"no sync");
    lv_obj_set_style_text_color(g_date_lbl,lv_color_hex(COL_MUTED2),0);
    lv_obj_set_style_text_font(g_date_lbl,&lv_font_montserrat_12,0);
    lv_obj_align(g_date_lbl,LV_ALIGN_TOP_MID,0,98);
}
void tick_top(){
    if (!g_batt_fill || !lv_obj_is_valid(g_batt_fill)) return;
    if(g_has_pmu){
        int pct=g_pmu.getBatteryPercent(); bool ch=g_pmu.isCharging();
        uint32_t c = pct<15?ACCENT_DANGER : pct<30?ACCENT_AMBER : ACCENT_CYAN;
        lv_obj_set_size(g_batt_fill,(94*pct)/100,18);
        lv_obj_set_style_bg_color(g_batt_fill,lv_color_hex(c),0);
        char b[8]; snprintf(b,8,"%d%%",pct); lv_label_set_text(g_batt_pct,b);
        if(ch) lv_obj_clear_flag(g_batt_bolt,LV_OBJ_FLAG_HIDDEN);
        else   lv_obj_add_flag(g_batt_bolt,LV_OBJ_FLAG_HIDDEN);
    }
    struct tm tm;
    if(getLocalTime(&tm,5)){
        char t[8],d[24]; strftime(t,8,"%H:%M",&tm); strftime(d,24,"%a %d %b",&tm);
        lv_label_set_text(g_clock_lbl,t); lv_label_set_text(g_date_lbl,d);
    }
}

// =====================================================================
//  Settings (NVS)
// =====================================================================
struct Settings {
    bool  use_miles      = false;
    int   weight_kg      = WEIGHT_KG_DEFAULT;
    int   weekly_goal_km = DEFAULT_WEEKLY_GOAL_KM;
    int   auto_lap_m     = DEFAULT_AUTO_LAP_M;
    bool  audio_cues     = true;
    int   week_iso       = -1;          // ISO week of weekly_done
    float weekly_done_km = 0.0f;
    // v3: daily step tracker (24h pedometer, always-on while watch is awake)
    int   daily_step_goal = 8000;
    int   today_steps     = 0;          // resets at local midnight
    String today_ymd      = "";         // YYYY-MM-DD of `today_steps`
    int   step_hist[7]    = {0,0,0,0,0,0,0}; // last 7 finished days, hist[0]=oldest
    // v3: achievements bitmap (bit per badge, see ACH_* enum below)
    uint32_t ach_unlocked = 0;
    // v4: XC tuning
    float stride_cal_xc   = 1.00f;     // multiplier on SPORTS[SP_XC].stride_m
    int   xc_alert_band   = 5;         // +/- sec/km tolerance before alert
    bool  xc_alerts_on    = true;      // master alert toggle
    float lab_mass_kg = 0.60f;         // entered object mass, independent of body weight
    float lab_speed_ms = 5.0f;         // entered speed, never inferred from wrist acceleration
};
static Settings S;
static Preferences nvs;
static void load_settings(){
    nvs.begin("sportos",true);
    S.use_miles      = nvs.getBool ("mi",     false);
    S.weight_kg      = nvs.getInt  ("wkg",    WEIGHT_KG_DEFAULT);
    S.weekly_goal_km = nvs.getInt  ("wgoal",  DEFAULT_WEEKLY_GOAL_KM);
    S.auto_lap_m     = nvs.getInt  ("alap",   DEFAULT_AUTO_LAP_M);
    S.audio_cues     = nvs.getBool ("aud",    true);
    S.week_iso       = nvs.getInt  ("wkiso",  -1);
    S.weekly_done_km = nvs.getFloat("wkkm",   0.0f);
    // v3
    S.daily_step_goal= nvs.getInt  ("dgoal",  8000);
    S.today_steps    = nvs.getInt  ("dstep",  0);
    S.today_ymd      = nvs.getString("dymd",  "");
    for(int i=0;i<7;i++){
        char k[8]; snprintf(k,8,"sh%d",i);
        S.step_hist[i] = nvs.getInt(k, 0);
    }
    S.ach_unlocked   = nvs.getUInt ("ach",    0);
    // v4
    S.stride_cal_xc  = nvs.getFloat("strxc",  1.00f);
    S.xc_alert_band  = nvs.getInt  ("xcab",   5);
    S.xc_alerts_on   = nvs.getBool ("xcao",   true);
    S.lab_mass_kg   = nvs.getFloat("labmass", 0.60f);
    S.lab_speed_ms  = nvs.getFloat("labspeed", 5.0f);
    if(!isfinite(S.lab_mass_kg) || S.lab_mass_kg<0.001f || S.lab_mass_kg>1000.0f) S.lab_mass_kg=0.60f;
    if(!isfinite(S.lab_speed_ms) || S.lab_speed_ms<0.0f || S.lab_speed_ms>300.0f) S.lab_speed_ms=5.0f;
    nvs.end();
}
static void save_settings(){
    nvs.begin("sportos",false);
    nvs.putBool ("mi",    S.use_miles);
    nvs.putInt  ("wkg",   S.weight_kg);
    nvs.putInt  ("wgoal", S.weekly_goal_km);
    nvs.putInt  ("alap",  S.auto_lap_m);
    nvs.putBool ("aud",   S.audio_cues);
    nvs.putInt  ("wkiso", S.week_iso);
    nvs.putFloat("wkkm",  S.weekly_done_km);
    nvs.putInt  ("dgoal", S.daily_step_goal);
    nvs.putInt  ("dstep", S.today_steps);
    nvs.putString("dymd", S.today_ymd);
    for(int i=0;i<7;i++){
        char k[8]; snprintf(k,8,"sh%d",i);
        nvs.putInt(k, S.step_hist[i]);
    }
    nvs.putUInt ("ach",   S.ach_unlocked);
    // v4
    nvs.putFloat("strxc", S.stride_cal_xc);
    nvs.putInt  ("xcab",  S.xc_alert_band);
    nvs.putBool ("xcao",  S.xc_alerts_on);
    nvs.putFloat("labmass", S.lab_mass_kg);
    nvs.putFloat("labspeed", S.lab_speed_ms);
    nvs.end();
}
static int iso_week_now(){
    struct tm tm; if(!getLocalTime(&tm,5)) return -1;
    char b[4]; strftime(b,4,"%V",&tm); return atoi(b);
}
static void register_weekly_km(float add_km){
    int w = iso_week_now();
    if(w<0) return;
    if(w != S.week_iso){ S.week_iso = w; S.weekly_done_km = 0; }
    S.weekly_done_km += add_km;
}

// Unit conversions
static inline float to_user_dist(float km){ return S.use_miles ? km*0.621371f : km; }
static inline const char* unit_dist(){ return S.use_miles ? "mi" : "km"; }
static inline float user_to_km(float v){  return S.use_miles ? v/0.621371f : v; }
static inline int   pace_sec_to_user(int sec_per_km){
    if(sec_per_km<=0) return 0;
    return S.use_miles ? (int)(sec_per_km*1.609344f) : sec_per_km;
}
static inline const char* unit_pace(){ return S.use_miles ? "/ mi" : "/ km"; }

// =====================================================================
//  Player stats / XP / streak (NVS)
// =====================================================================
struct PlayerStats {
    int xp=0, level=1, streak=0;
    float total_km=0; int total_sec=0;
    String last_day="";
};
static PlayerStats P;
static int xp_for_level(int lv){ return 100 + (lv-1)*60; }
static void load_player(){
    nvs.begin("sportos",true);
    P.xp=nvs.getInt("xp",0);
    P.level=nvs.getInt("lv",1);
    P.streak=nvs.getInt("st",0);
    P.total_km=nvs.getFloat("km",0);
    P.total_sec=nvs.getInt("sec",0);
    P.last_day=nvs.getString("day","");
    nvs.end();
}
static void save_player(){
    nvs.begin("sportos",false);
    nvs.putInt("xp",P.xp);
    nvs.putInt("lv",P.level);
    nvs.putInt("st",P.streak);
    nvs.putFloat("km",P.total_km);
    nvs.putInt("sec",P.total_sec);
    nvs.putString("day",P.last_day);
    nvs.end();
}
static void add_xp(int gain){
    P.xp += gain;
    while(P.xp >= xp_for_level(P.level)){ P.xp -= xp_for_level(P.level); P.level++; }
}
static void register_session_day(){
    struct tm tm; if(!getLocalTime(&tm,5)) return;
    char day[16]; strftime(day,16,"%Y-%m-%d",&tm);
    if(P.last_day==day) return;
    if(P.last_day.length()==0) P.streak=1;
    else {
        struct tm pt={}; int y,mo,d; sscanf(P.last_day.c_str(),"%d-%d-%d",&y,&mo,&d);
        pt.tm_year=y-1900; pt.tm_mon=mo-1; pt.tm_mday=d;
        time_t pp=mktime(&pt), nn=mktime(&tm);
        long diff=(nn-pp)/86400;
        if(diff==1) P.streak++; else if(diff>1) P.streak=1;
    }
    P.last_day=day;
}

// =====================================================================
//  Sport profiles (per-sport tuning)
// =====================================================================
struct SportProfile {
    const char *name;
    const char *letter;
    uint32_t    color;
    float       met;        // metabolic equivalent at moderate effort
    float       stride_m;   // base stride (0 for non-stepping sports)
    float       spm_default;// cadence (used as fallback when IMU unavailable)
    int         default_pace_sec; // sec / km for sports where pace matters
    float       xp_per_km;  // sport-specific XP weight
};
static const SportProfile SPORTS[] = {
    /* RUN   */ {"RUN",  "R", ACCENT_SPORT, 9.8f, 1.05f, 165, 360, 30.0f},
    /* WALK  */ {"WALK", "W", ACCENT_CYAN,  3.8f, 0.72f, 105, 720, 18.0f},
    /* CYCLE */ {"CYCLE","C", ACCENT_AMBER, 7.5f, 0.00f,   0, 180, 14.0f},
    /* HIIT  */ {"HIIT", "H", ACCENT_DANGER,10.0f,0.00f,   0,   0, 28.0f},
    /* XC    */ {"XC",   "X", ACCENT_XC,    11.5f,1.55f, 160, 420, 40.0f},
    // No invented distance/calorie measurements for the added sports.
    // Team/racket/strength modes use elapsed time and manual score records.
    {"SOCCER", "S", ACCENT_SPORT, 0,0,0,0,0},
    {"AMERICAN FOOTBALL", "F", ACCENT_AMBER, 0,0,0,0,0},
    {"AUSSIE RULES", "A", ACCENT_RACE, 0,0,0,0,0},
    {"RUGBY", "R", ACCENT_TRAIN, 0,0,0,0,0},
    {"BASKETBALL", "B", ACCENT_AMBER, 0,0,0,0,0},
    {"NETBALL", "N", ACCENT_XC, 0,0,0,0,0},
    {"TENNIS", "T", ACCENT_SPORT, 0,0,0,0,0},
    {"BADMINTON", "B", ACCENT_CYAN, 0,0,0,0,0},
    {"VOLLEYBALL", "V", ACCENT_AMBER, 0,0,0,0,0},
    {"CRICKET", "C", ACCENT_TRAIN, 0,0,0,0,0},
    {"HOCKEY", "H", ACCENT_XC, 0,0,0,0,0},
    {"HANDBALL", "H", ACCENT_CYAN, 0,0,0,0,0},
    {"BASEBALL", "B", ACCENT_RACE, 0,0,0,0,0},
    {"TABLE TENNIS", "T", ACCENT_SPORT, 0,0,0,0,0},
    {"BOXING FITNESS", "B", ACCENT_DANGER, 0,0,0,0,0},
    {"STRENGTH", "S", ACCENT_AMBER, 0,0,0,0,0},
    {"YOGA / MOBILITY", "Y", ACCENT_XC, 0,0,0,0,0},
    {"ROWING", "R", ACCENT_CYAN, 0,0,0,0,0},
    {"HIKING", "H", ACCENT_SPORT, 0,0.72f,105,900,18},
    {"ATHLETICS TRACK", "A", ACCENT_RACE, 0,1.05f,165,360,30},
    {"ATHLETICS FIELD", "A", ACCENT_TRAIN, 0,0,0,0,0}
};
static_assert(sizeof(SPORTS)/sizeof(SPORTS[0]) == SP_COUNT, "Sport profile mismatch");

// =====================================================================
//  Workout state (extended)
// =====================================================================
struct Lap { float km; uint32_t sec; int pace_sec_per_km; uint32_t ms=0; };
struct Workout {
    // identity
    Sport sport      = SP_RUN;
    Mode  mode       = M_FREE;
    Plan  plan       = PL_EASY;
    bool active = false;
    bool started = false;
    uint32_t completed_ms = 0;
    float next_auto_lap_km = 0;
    // timing
    uint32_t t_start = 0;
    uint32_t t_pause = 0;
    uint32_t paused_total = 0;
    bool     paused  = false;
    bool     auto_paused = false;
    // counters
    int   steps          = 0;
    float km             = 0;
    int   target_pace_sec= 360;
    // race-day specifics
    float race_target_km     = 5.0f;     // 5K, 10K, 21.0975, 42.195, or custom
    int   race_target_sec    = 30*60;    // 30:00
    // HIIT
    int hiit_work=30, hiit_rest=15, hiit_rounds=8, hiit_phase=0;
    uint32_t hiit_phase_start=0;
    // intervals (TRAINING / PL_INTERVAL)  e.g. 6 x 400 m, 90 s recovery
    int intv_reps=6, intv_dist_m=400, intv_recov_s=90;
    int intv_idx=0; bool intv_in_recov=false; uint32_t intv_phase_start=0; float intv_phase_km=0;
    // laps
    Lap   laps[MAX_LAPS];
    int   lap_count   = 0;
    float lap_start_km= 0;
    uint32_t lap_start_sec=0;
    uint32_t lap_start_ms=0;
    // XC
    float bumpiness = 0;        // smoothed IMU jerk magnitude
    bool  on_hill   = false;    // gravity-z tilt heuristic
    // v4: XC per-km pace plan (set via preset or custom builder)
    bool  xc_plan_active = false;
    int   xc_plan_n      = 0;           // number of km segments (1..12)
    int   xc_plan_sec[12]= {0};         // target sec/km for km 1..N
    int   xc_plan_km_done= 0;           // last whole km we switched on
};
static Workout WK;

// =====================================================================
//  IMU step detection + auto-pause + shake
// =====================================================================
//   - Read accel ~50 Hz from `loop()`
//   - Filter: high-pass-ish via running mean of magnitude, look for peaks
//     above 1.15 g with min 280 ms gap between steps
//   - last_step_ms drives auto-pause timeout
// ---------------------------------------------------------------------
struct ImuState {
    float mean = 1.0f;
    float prev = 1.0f;
    uint32_t last_step_ms = 0;
    uint32_t last_motion_ms = 0;
    float gz_lp = 1.0f;
    uint32_t last_shake_ms = 0;
};
static ImuState IMU;
static volatile int g_imu_pending_lap = 0;

static bool workout_active(); // fwd

static void imu_tick(){
    static uint32_t t_last = 0;
    uint32_t now = millis();
    if(now - t_last < 18) return;          // ~55 Hz
    t_last = now;
    if(!g_has_imu) return;
    if(!g_imu.getDataReady()) return;
    float ax=0, ay=0, az=0;
    if(!g_imu.getAccelerometer(ax,ay,az)) return;
    float gx=0, gy=0, gz=0;
    bool gyro_ok = g_imu.getGyroscope(gx,gy,gz);
    motion_sample(ax,ay,az,gx,gy,gz,gyro_ok);
    float mag = sqrtf(ax*ax + ay*ay + az*az);
    // smooth gravity-z for hill detection
    IMU.gz_lp = 0.97f*IMU.gz_lp + 0.03f*az;

    // running mean to track baseline (acts as DC removal)
    IMU.mean = 0.95f*IMU.mean + 0.05f*mag;
    float ac = mag - IMU.mean;             // ac-coupled magnitude

    // peak detector (positive going)
    bool peak = (IMU.prev < ac) && (ac > 0.18f);   // ~0.18 g threshold
    IMU.prev = ac;

    // motion timestamp
    if(fabsf(ac) > 0.06f) IMU.last_motion_ms = now;

    // step?
    if(peak && (now - IMU.last_step_ms) > 280){
        IMU.last_step_ms = now;
        // v3: count toward the 24h pedometer even outside workouts
        // Wrist flicks in ball/racket sessions are not reliable footsteps.
        if(!motion_capture_busy() && (!workout_active() || SPORTS[WK.sport].stride_m > 0)) S.today_steps++;
        if(workout_active() && !WK.paused && !WK.auto_paused){
            const SportProfile &sp = SPORTS[WK.sport];
            if(sp.stride_m > 0.0f){
                WK.steps++;
                // v4: per-sport stride calibration (currently only XC exposed in UI)
                float stride = sp.stride_m;
                if(WK.sport == SP_XC) stride *= S.stride_cal_xc;
                WK.km += stride / 1000.0f;
            }
        }
    }

    // shake (high jerk in any axis) -> lap
    float ajerk = fabsf(ac);
    if(ajerk > 0.9f && (now - IMU.last_shake_ms) > 1200){
        IMU.last_shake_ms = now;
        if(workout_active() && !WK.paused && !WK.auto_paused &&
           (WK.sport==SP_RUN || WK.sport==SP_WALK || WK.sport==SP_XC))
            g_imu_pending_lap = 1;
    }

    // hill flag (Cross Country only): if smoothed gz < 0.85 -> uphill,
    // > 1.10 -> downhill.  We just set a generic "on_hill" flag.
    if(WK.sport == SP_XC) WK.on_hill = (IMU.gz_lp < 0.88f) || (IMU.gz_lp > 1.12f);

    // bumpiness EMA (for XC) — variance proxy
    if(WK.sport == SP_XC) WK.bumpiness = 0.98f*WK.bumpiness + 0.02f*fabsf(ac);
}

// =====================================================================
//  Workout engine helpers
// =====================================================================
static lv_timer_t *aw_t = nullptr;
static lv_obj_t *aw_time,*aw_dist,*aw_pace,*aw_steps,*aw_cal,*aw_paceband;
static lv_obj_t *aw_hud,*aw_phase,*aw_lap,*aw_extra,*aw_partner;
// v4: Lap Pace / Lap Distance widgets (XC-friendly metrics)
static lv_obj_t *aw_lappace = nullptr, *aw_lapdist = nullptr;
// v4: ±5s alert state
static int  g_last_alert_state = 0;     // -1 too fast, 0 in band, +1 too slow
static uint32_t g_last_alert_ms = 0;

static bool workout_active(){ return WK.active; }

static uint32_t workout_elapsed_ms(){
    if(!WK.started) return 0;
    if(!WK.active) return WK.completed_ms;
    uint32_t end = (WK.paused || WK.auto_paused) ? WK.t_pause : millis();
    return end - WK.t_start - WK.paused_total;
}
static uint32_t elapsed_sec(){ return workout_elapsed_ms()/1000U; }
static void workout_toggle_pause(){
    if(!WK.active) return;
    if(!WK.paused){
        if(!WK.auto_paused) WK.t_pause=millis();
        WK.paused=true; WK.auto_paused=false;
    } else {
        WK.paused_total += millis()-WK.t_pause;
        WK.paused=false; WK.auto_paused=false;
        IMU.last_motion_ms=millis();
    }
}
static void workout_ui_detach(){
    if(aw_t){ lv_timer_del(aw_t); aw_t=nullptr; }
    aw_time=aw_dist=aw_pace=aw_steps=aw_cal=aw_paceband=nullptr;
    aw_hud=aw_phase=aw_lap=aw_extra=aw_partner=nullptr;
    aw_lappace=aw_lapdist=nullptr;
    g_workout_screen=nullptr;
}
static int current_pace_sec_per_km(){
    if(WK.km < 0.005f) return 0;
    return (int)(elapsed_sec()/WK.km);
}
static float estimate_calories(){
    float met = SPORTS[WK.sport].met;
    if(WK.sport == SP_XC && WK.on_hill) met *= 1.15f;     // hill bonus
    if(WK.mode == M_RACE) met *= 1.05f;                   // race-effort bias
    float hours = elapsed_sec() / 3600.0f;
    return met * S.weight_kg * hours;
}

static void log_lap(){
    if(WK.lap_count >= MAX_LAPS) return;
    float lkm  = WK.km - WK.lap_start_km;
    uint32_t lsec = elapsed_sec() - WK.lap_start_sec;
    int      pkm  = (lkm > 0.005f) ? (int)(lsec/lkm) : 0;
    uint32_t lms=workout_elapsed_ms()-WK.lap_start_ms;
    WK.laps[WK.lap_count++] = { lkm, lsec, pkm, lms };
    WK.lap_start_km  = WK.km;
    WK.lap_start_sec = elapsed_sec();
    WK.lap_start_ms = workout_elapsed_ms();
}

// =====================================================================
//  LVGL helpers — small primitives to cut UI duplication
// =====================================================================
static lv_obj_t* mk_label(lv_obj_t *p, const char *txt, const lv_font_t *font,
                          uint32_t col, lv_align_t align, int x, int y, int lspace=0){
    lv_obj_t *l = lv_label_create(p);
    lv_label_set_text(l, txt);
    lv_obj_set_style_text_color(l, lv_color_hex(col), 0);
    lv_obj_set_style_text_font(l, font, 0);
    if(lspace) lv_obj_set_style_text_letter_space(l, lspace, 0);
    lv_obj_align(l, align, x, y);
    return l;
}
static lv_obj_t* mk_pill(lv_obj_t *p, int w, int h, uint32_t bg, uint32_t border,
                         const char *txt, uint32_t txt_col, const lv_font_t *font,
                         lv_align_t align, int x, int y, lv_event_cb_t cb){
    lv_obj_t *b = lv_btn_create(p);
    lv_obj_set_size(b,w,h); lv_obj_align(b,align,x,y);
    lv_obj_set_style_bg_color(b,lv_color_hex(bg),0);
    lv_obj_set_style_border_color(b,lv_color_hex(border),0);
    lv_obj_set_style_border_width(b,1,0);
    lv_obj_set_style_radius(b,h/2,0);
    lv_obj_t *l = lv_label_create(b);
    lv_label_set_text(l,txt);
    lv_obj_set_style_text_color(l,lv_color_hex(txt_col),0);
    lv_obj_set_style_text_font(l,font,0);
    lv_obj_set_style_text_letter_space(l,2,0);
    lv_obj_center(l);
    if(cb) lv_obj_add_event_cb(b,cb,LV_EVENT_CLICKED,NULL);
    return b;
}
static lv_obj_t* mk_solid_btn(lv_obj_t *p, int w, int h, uint32_t bg,
                              const char *txt, uint32_t txt_col,
                              lv_align_t align, int x, int y, lv_event_cb_t cb){
    lv_obj_t *b = lv_btn_create(p);
    lv_obj_set_size(b,w,h); lv_obj_align(b,align,x,y);
    lv_obj_set_style_bg_color(b,lv_color_hex(bg),0);
    lv_obj_set_style_border_width(b,0,0);
    lv_obj_set_style_radius(b,h/2,0);
    lv_obj_t *l = lv_label_create(b);
    lv_label_set_text(l,txt);
    lv_obj_set_style_text_color(l,lv_color_hex(txt_col),0);
    lv_obj_set_style_text_font(l,&lv_font_montserrat_16,0);
    lv_obj_set_style_text_letter_space(l,3,0);
    lv_obj_center(l);
    if(cb) lv_obj_add_event_cb(b,cb,LV_EVENT_CLICKED,NULL);
    return b;
}
// Single reusable card with coloured accent bar + circular letter chip
static lv_obj_t* mk_card(lv_obj_t *list, uint32_t color, const char *letter,
                         const char *name, const char *desc,
                         lv_event_cb_t cb){
    lv_obj_t *card = lv_obj_create(list); lv_obj_remove_style_all(card);
    lv_obj_set_size(card, LV_PCT(100), 72);
    lv_obj_set_style_bg_color(card,lv_color_hex(COL_CARD),0);
    lv_obj_set_style_bg_opa(card,LV_OPA_COVER,0);
    lv_obj_set_style_radius(card,18,0);
    lv_obj_set_style_border_color(card,lv_color_hex(COL_BORDER),0);
    lv_obj_set_style_border_width(card,1,0);
    lv_obj_set_style_pad_all(card,14,0);
    lv_obj_set_style_bg_color(card,lv_color_hex(0x1A1A1A),LV_STATE_PRESSED);
    lv_obj_set_style_transform_zoom(card,250,LV_STATE_PRESSED);
    lv_obj_clear_flag(card,LV_OBJ_FLAG_SCROLLABLE);

    lv_obj_t *bar=lv_obj_create(card); lv_obj_remove_style_all(bar);
    lv_obj_set_size(bar,4,38); lv_obj_align(bar,LV_ALIGN_LEFT_MID,0,0);
    lv_obj_set_style_radius(bar,2,0);
    lv_obj_set_style_bg_color(bar,lv_color_hex(color),0);
    lv_obj_set_style_bg_opa(bar,LV_OPA_COVER,0);

    lv_obj_t *dot=lv_obj_create(card); lv_obj_remove_style_all(dot);
    lv_obj_set_size(dot,36,36); lv_obj_align(dot,LV_ALIGN_LEFT_MID,18,0);
    lv_obj_set_style_radius(dot,18,0);
    lv_obj_set_style_bg_color(dot,lv_color_hex(color),0);
    lv_obj_set_style_bg_opa(dot,60,0);
    lv_obj_set_style_border_color(dot,lv_color_hex(color),0);
    lv_obj_set_style_border_width(dot,1,0);
    mk_label(dot, letter, &lv_font_montserrat_22, color, LV_ALIGN_CENTER, 0, 0);

    mk_label(card, name, &lv_font_montserrat_18, 0xFFFFFF, LV_ALIGN_LEFT_MID, 64, -10, 2);
    mk_label(card, desc, &lv_font_montserrat_12, COL_MUTED, LV_ALIGN_LEFT_MID, 64, 12, 1);
    mk_label(card, LV_SYMBOL_RIGHT, &lv_font_montserrat_22, 0x333333,
             LV_ALIGN_RIGHT_MID, -8, 0);

    lv_obj_add_flag(card, LV_OBJ_FLAG_CLICKABLE);
    if(cb) lv_obj_add_event_cb(card, cb, LV_EVENT_CLICKED, NULL);
    return card;
}

// =====================================================================
//  Back-to-Launcher card
// =====================================================================
static void make_back_card(lv_obj_t *p){
    lv_obj_t *card=lv_btn_create(p);
    lv_obj_set_size(card,LCD_W-60,72);
    lv_obj_align(card,LV_ALIGN_BOTTOM_MID,0,-26);
    lv_obj_set_style_bg_color(card,lv_color_hex(COL_CARD),0);
    lv_obj_set_style_bg_opa(card,LV_OPA_COVER,0);
    lv_obj_set_style_border_color(card,lv_color_hex(ACCENT_CYAN),0);
    lv_obj_set_style_border_width(card,1,0);
    lv_obj_set_style_radius(card,16,0);
    mk_label(card, LV_SYMBOL_LEFT, &lv_font_montserrat_22, ACCENT_CYAN, LV_ALIGN_LEFT_MID, 20, 0);
    mk_label(card, "Back to Launcher",
             &lv_font_montserrat_18, 0xFFFFFF, LV_ALIGN_LEFT_MID, 56, -10);
    mk_label(card, "loads /WATCH/bin/launcheros.bin",
             &lv_font_montserrat_12, COL_MUTED, LV_ALIGN_LEFT_MID, 56, 12, 1);
    lv_obj_t *dot=lv_obj_create(card); lv_obj_remove_style_all(dot);
    lv_obj_set_size(dot,8,8); lv_obj_align(dot,LV_ALIGN_RIGHT_MID,-22,0);
    lv_obj_set_style_radius(dot,4,0); lv_obj_set_style_bg_opa(dot,LV_OPA_COVER,0);
    lv_obj_set_style_bg_color(dot,lv_color_hex(ACCENT_CYAN),0);
    lv_obj_add_event_cb(card,[](lv_event_t*){ flash_launcher_bin(); },LV_EVENT_CLICKED,NULL);
}

// =====================================================================
//  Watch face (clock + weekly km ring)
// =====================================================================
static lv_obj_t *wf_clk=nullptr,*wf_dt=nullptr,*wf_goal=nullptr,*wf_arc=nullptr;
static lv_obj_t *wf_step_arc=nullptr, *wf_step_lbl=nullptr;
static lv_timer_t *wf_tk=nullptr;
static void wf_upd(lv_timer_t*){
    struct tm tm; if(getLocalTime(&tm,5)){
        char t[8],d[24]; strftime(t,8,"%H:%M",&tm); strftime(d,24,"%a %d %b",&tm);
        if(wf_clk) lv_label_set_text(wf_clk,t);
        if(wf_dt)  lv_label_set_text(wf_dt,d);
    }
    // refresh weekly ring (in case ISO week rolled)
    int w = iso_week_now();
    if(w >= 0 && w != S.week_iso){ S.week_iso = w; S.weekly_done_km = 0; save_settings(); }
    if(wf_arc && S.weekly_goal_km > 0){
        int pct = (int)((S.weekly_done_km / (float)S.weekly_goal_km) * 100.0f);
        if(pct>100) pct=100;
        lv_arc_set_value(wf_arc, pct);
    }
    if(wf_goal){
        char b[32];
        snprintf(b, 32, "%.1f / %d %s",
                 to_user_dist(S.weekly_done_km),
                 (int)to_user_dist(S.weekly_goal_km),
                 unit_dist());
        lv_label_set_text(wf_goal,b);
    }
    // v3: daily-step ring + label, plus midnight rollover
    daily_rollover_tick();
    if(wf_step_arc && S.daily_step_goal>0){
        int pct = (int)((S.today_steps * 100.0f) / S.daily_step_goal);
        if(pct>100) pct=100;
        lv_arc_set_value(wf_step_arc, pct);
    }
    if(wf_step_lbl){
        char b[40];
        snprintf(b,40,"%d / %d steps", S.today_steps, S.daily_step_goal);
        lv_label_set_text(wf_step_lbl,b);
    }
}

// =====================================================================
//  Workout ACTIVE screen
// =====================================================================
static lv_obj_t *sm_xp_lbl=nullptr;
static void finish_workout();
static void open_summary(int xp_gain);
static void open_splits();

// Model tick is independent of the active LVGL page.
static void workout_engine_tick(){
    if(!WK.active) return;
    uint32_t now=millis();
    if((WK.sport==SP_RUN || WK.sport==SP_WALK || WK.sport==SP_XC) && !WK.paused){
        uint32_t since=now-IMU.last_motion_ms;
        if(g_has_imu && since>6000U && !WK.auto_paused){
            WK.auto_paused=true; WK.t_pause=now;
        } else if(g_has_imu && since<1500U && WK.auto_paused){
            WK.paused_total+=now-WK.t_pause; WK.auto_paused=false;
        }
    }
    if(WK.paused || WK.auto_paused){ g_imu_pending_lap=0; return; }
    if(g_imu_pending_lap){ g_imu_pending_lap=0; log_lap(); }
    bool intervals=(WK.mode==M_TRAINING && WK.plan==PL_INTERVAL);
    if(S.auto_lap_m>0 && SPORTS[WK.sport].stride_m>0 && WK.sport!=SP_TRACK && !intervals){
        if(WK.next_auto_lap_km<=0) WK.next_auto_lap_km=S.auto_lap_m/1000.0f;
        if(WK.km>=WK.next_auto_lap_km){
            log_lap();
            WK.next_auto_lap_km=(floorf(WK.km/(S.auto_lap_m/1000.0f))+1)*(S.auto_lap_m/1000.0f);
        }
    }
    uint32_t active_ms=workout_elapsed_ms();
    if(WK.sport==SP_HIIT){
        while(WK.hiit_phase<WK.hiit_rounds*2){
            uint32_t phase_ms=(uint32_t)max(1,(WK.hiit_phase%2==0)?WK.hiit_work:WK.hiit_rest)*1000U;
            if(active_ms-WK.hiit_phase_start<phase_ms) break;
            WK.hiit_phase_start+=phase_ms; WK.hiit_phase++;
        }
    }
    if(intervals && WK.intv_idx<WK.intv_reps){
        if(!WK.intv_in_recov && WK.km-WK.intv_phase_km>=WK.intv_dist_m/1000.0f){
            log_lap(); WK.intv_idx++;
            WK.intv_in_recov=true; WK.intv_phase_start=active_ms; WK.intv_phase_km=WK.km;
        } else if(WK.intv_in_recov && active_ms-WK.intv_phase_start>=(uint32_t)max(1,WK.intv_recov_s)*1000U){
            WK.intv_in_recov=false; WK.intv_phase_start=active_ms; WK.intv_phase_km=WK.km;
        }
    }
    if(WK.xc_plan_active && WK.sport==SP_XC && WK.xc_plan_n>0){
        int segment=min((int)WK.km,WK.xc_plan_n-1);
        WK.xc_plan_km_done=segment; WK.target_pace_sec=WK.xc_plan_sec[segment];
    }
}
static void aw_tick(lv_timer_t*){
    if(!aw_time || !aw_dist || !aw_pace) return;
    if(aw_phase && WK.sport==SP_HIIT){
        char phase[40];
        if(WK.hiit_phase>=WK.hiit_rounds*2) snprintf(phase,sizeof(phase),"ROUNDS COMPLETE");
        else {
            bool work=WK.hiit_phase%2==0;
            int remaining=max(0,(work?WK.hiit_work:WK.hiit_rest)-(int)((workout_elapsed_ms()-WK.hiit_phase_start)/1000U));
            snprintf(phase,sizeof(phase),"%s %d/%d  %ds",work?"WORK":"REST",WK.hiit_phase/2+1,WK.hiit_rounds,remaining);
        }
        lv_label_set_text(aw_phase,phase);
    } else if(aw_phase && WK.mode==M_TRAINING && WK.plan==PL_INTERVAL){
        char phase[40];
        if(WK.intv_idx>=WK.intv_reps) snprintf(phase,sizeof(phase),"REPS COMPLETE");
        else if(WK.intv_in_recov){
            int rem=max(0,WK.intv_recov_s-(int)((workout_elapsed_ms()-WK.intv_phase_start)/1000U));
            snprintf(phase,sizeof(phase),"RECOVER  %ds",rem);
        } else snprintf(phase,sizeof(phase),"REP %d/%d  %.0f m",WK.intv_idx+1,WK.intv_reps,(WK.km-WK.intv_phase_km)*1000);
        lv_label_set_text(aw_phase,phase);
    }
    // -- main numbers --
    uint32_t s = elapsed_sec();
    char b[36];
    snprintf(b,36,"%02d:%02d:%02d",s/3600,(s/60)%60,s%60);
    lv_label_set_text(aw_time,b);
    snprintf(b,36,"%.2f %s", to_user_dist(WK.km), unit_dist());
    lv_label_set_text(aw_dist,b);
    snprintf(b,36,"%d steps", WK.steps);
    lv_label_set_text(aw_steps,b);
    snprintf(b,36,"%.0f kcal", estimate_calories());
    lv_label_set_text(aw_cal,b);

    int pkm = current_pace_sec_per_km();
    int pu  = pace_sec_to_user(pkm);
    if(pu>0) snprintf(b,36,"%d:%02d %s", pu/60, pu%60, unit_pace());
    else     snprintf(b,36,"-- %s", unit_pace());
    lv_label_set_text(aw_pace,b);

    // -- pace band colour (RUN-style sports) --
    if((WK.sport==SP_RUN || WK.sport==SP_XC) && pkm>0 && WK.sport!=SP_HIIT){
        int diff = pkm - WK.target_pace_sec;
        uint32_t col = diff<-15 ? ACCENT_SPORT :
                       diff< 15 ? ACCENT_CYAN  :
                       diff< 60 ? ACCENT_AMBER : ACCENT_DANGER;
        lv_obj_set_style_bg_color(aw_paceband,lv_color_hex(col),0);
    }

    // -- lap label --
    if(aw_lap){
        snprintf(b,36,"LAP %d", WK.lap_count+1);
        lv_label_set_text(aw_lap,b);
    }

    // -- v4: Lap Pace + Lap Distance widgets (the two XC-friendly stats) --
    {
        float lap_km  = WK.km - WK.lap_start_km;            // distance into current lap
        uint32_t lap_sec = elapsed_sec() - WK.lap_start_sec; // time spent in current lap
        int lap_pace = (lap_km > 0.01f) ? (int)((float)lap_sec / lap_km) : 0;
        if(aw_lappace){
            int pu = pace_sec_to_user(lap_pace);
            if(pu>0) snprintf(b,36,"LAP %d:%02d", pu/60, pu%60);
            else     snprintf(b,36,"LAP --:--");
            lv_label_set_text(aw_lappace,b);
        }
        if(aw_lapdist){
            int m_into = (int)(lap_km * 1000.0f);
            int auto_lap_m = (S.auto_lap_m>0) ? S.auto_lap_m : 1000;
            snprintf(b,36,"%d / %d m", m_into, auto_lap_m);
            lv_label_set_text(aw_lapdist,b);
        }
    }

    // -- v4: ±N sec pace alert (XC mode) → flash pace band + buzz target --
    if(WK.sport == SP_XC && S.xc_alerts_on && WK.xc_plan_active && pkm>0){
        int diff = pkm - WK.target_pace_sec;
        int state = 0;
        if(diff < -S.xc_alert_band) state = -1;        // too fast → save legs
        else if(diff >  S.xc_alert_band) state = +1;   // too slow → pick it up
        uint32_t now = millis();
        if(state != 0 && state != g_last_alert_state && (now - g_last_alert_ms) > 2500){
            g_last_alert_state = state;
            g_last_alert_ms    = now;
            // flash the pace band white briefly as a visual buzz
            lv_obj_set_style_bg_color(aw_paceband,
                lv_color_hex(state<0?ACCENT_CYAN:ACCENT_DANGER), 0);
            lv_obj_set_style_bg_opa(aw_paceband, LV_OPA_COVER, 0);
            lv_obj_set_size(aw_paceband, LCD_W, 14);   // beefier band
        } else if(state == 0){
            g_last_alert_state = 0;
            lv_obj_set_size(aw_paceband, LCD_W, 6);
        }
    }

    // -- auto-pause indicator --
    if(WK.auto_paused){
        lv_obj_set_style_bg_color(aw_paceband,lv_color_hex(ACCENT_AMBER),0);
    }

    // -- mode-specific sub-line --
    if(aw_extra){
        if(WK.mode == M_RACE){
            float left_km = WK.race_target_km - WK.km;
            if(left_km < 0) left_km = 0;
            int   target_sec_left = WK.race_target_sec - (int)elapsed_sec();
            if(target_sec_left < 0) target_sec_left = 0;
            snprintf(b,36,"GOAL %.2f %s  T-%02d:%02d",
                     to_user_dist(WK.race_target_km), unit_dist(),
                     target_sec_left/60, target_sec_left%60);
            lv_label_set_text(aw_extra,b);
            // virtual partner: pos_partner_km = target_km * (elapsed / target_sec)
            if(aw_partner && WK.race_target_sec > 0){
                float frac = (float)elapsed_sec() / (float)WK.race_target_sec;
                if(frac > 1.0f) frac = 1.0f;
                float ppartner = WK.race_target_km * frac;
                float delta = WK.km - ppartner;          // +: ahead, -: behind
                char p[24];
                if(delta >= 0)
                    snprintf(p,24,"+%.2f %s ahead",
                             to_user_dist(delta), unit_dist());
                else
                    snprintf(p,24,"%.2f %s behind",
                             to_user_dist(delta), unit_dist());
                lv_label_set_text(aw_partner,p);
                lv_obj_set_style_text_color(aw_partner,
                    lv_color_hex(delta>=0?ACCENT_SPORT:ACCENT_DANGER),0);
            }
        } else if(WK.mode == M_CROSS){
            const char *terrain = WK.bumpiness < 0.04f ? "smooth" :
                                  WK.bumpiness < 0.10f ? "uneven" : "technical";
            // v4: if a per-km plan is active, show "KM 2/4  TGT 3:35" instead
            if(WK.xc_plan_active){
                int km_now = (int)WK.km + 1;
                if(km_now > WK.xc_plan_n) km_now = WK.xc_plan_n;
                int tgt = WK.target_pace_sec;
                int pu  = pace_sec_to_user(tgt);
                snprintf(b,36,"KM %d/%d  TGT %d:%02d  %s",
                         km_now, WK.xc_plan_n, pu/60, pu%60,
                         WK.on_hill ? "HILL" : "FLAT");
            } else {
                snprintf(b,36,"%s  %s",
                         WK.on_hill ? "HILL " : "FLAT ", terrain);
            }
            lv_label_set_text(aw_extra,b);
        } else if(WK.mode == M_TRAINING){
            const char *plans[]={"EASY","TEMPO","LONG","INTERVAL","FARTLEK"};
            lv_label_set_text(aw_extra, plans[WK.plan]);
        } else {
            lv_label_set_text(aw_extra,"FREE SESSION");
        }
    }
}

static void open_workout_active(){
    workout_ui_detach();
    lv_obj_t *s=lv_obj_create(NULL);
    lv_obj_set_style_bg_color(s,lv_color_hex(COL_BG),0);
    lv_obj_set_style_bg_opa(s,LV_OPA_COVER,0);
    lv_obj_clear_flag(s,LV_OBJ_FLAG_SCROLLABLE);

    const SportProfile &sp = SPORTS[WK.sport];

    aw_paceband=lv_obj_create(s); lv_obj_remove_style_all(aw_paceband);
    lv_obj_set_size(aw_paceband,LCD_W,6); lv_obj_align(aw_paceband,LV_ALIGN_TOP_MID,0,0);
    lv_obj_set_style_bg_color(aw_paceband,lv_color_hex(sp.color),0);
    lv_obj_set_style_bg_opa(aw_paceband,LV_OPA_COVER,0);

    aw_hud  = mk_label(s, sp.name, &lv_font_montserrat_18, sp.color,
                       LV_ALIGN_TOP_MID, 0, 22, 4);

    aw_extra = mk_label(s, "...", &lv_font_montserrat_14, ACCENT_CYAN,
                        LV_ALIGN_TOP_MID, 0, 46, 3);

    aw_time = mk_label(s, "00:00:00", &lv_font_montserrat_48, 0xFFFFFF,
                       LV_ALIGN_TOP_MID, 0, 70);

    aw_pace = mk_label(s, "-- / km", &lv_font_montserrat_28, ACCENT_CYAN,
                       LV_ALIGN_TOP_MID, 0, 138);

    aw_dist = mk_label(s, "0.00 km", &lv_font_montserrat_22, 0xFFFFFF,
                       LV_ALIGN_TOP_MID, 0, 195);

    aw_lap   = mk_label(s, "LAP 1",   &lv_font_montserrat_14, sp.color,
                        LV_ALIGN_TOP_MID, 0, 226, 3);

    // v4: Lap Pace (avg pace for current km) — much more stable than current pace on grass
    aw_lappace = mk_label(s, "LAP --:--", &lv_font_montserrat_18, sp.color,
                          LV_ALIGN_TOP_LEFT, 40, 222, 2);
    // v4: Lap Distance (how deep into the current km you are)
    aw_lapdist = mk_label(s, "0 m",       &lv_font_montserrat_18, ACCENT_AMBER,
                          LV_ALIGN_TOP_RIGHT, -40, 222, 2);

    aw_steps = mk_label(s, "0 steps", &lv_font_montserrat_14, COL_MUTED2,
                        LV_ALIGN_TOP_LEFT, 40, 250);
    aw_cal   = mk_label(s, "0 kcal",  &lv_font_montserrat_14, COL_MUTED2,
                        LV_ALIGN_TOP_RIGHT, -40, 250);

    if(WK.sport == SP_HIIT){
        aw_phase = mk_label(s, "WORK  1/8   30", &lv_font_montserrat_18,
                            ACCENT_DANGER, LV_ALIGN_TOP_MID, 0, 280);
    } else if(WK.mode == M_TRAINING && WK.plan == PL_INTERVAL){
        aw_phase = mk_label(s, "REP 1/6", &lv_font_montserrat_18,
                            ACCENT_RACE, LV_ALIGN_TOP_MID, 0, 280);
    } else aw_phase = nullptr;

    // virtual partner (Race Day only)
    if(WK.mode == M_RACE){
        aw_partner = mk_label(s, "+0.00 km ahead", &lv_font_montserrat_14,
                              ACCENT_SPORT, LV_ALIGN_TOP_MID, 0, 280);
    } else aw_partner = nullptr;

    // PAUSE pill
    mk_pill(s, 120, 48, COL_CARD, ACCENT_CYAN, WK.paused?"RESUME":"PAUSE", ACCENT_CYAN,
            &lv_font_montserrat_16, LV_ALIGN_BOTTOM_LEFT, 20, -90,
            [](lv_event_t *e){
        lv_obj_t *b=(lv_obj_t*)lv_event_get_target(e);
        lv_obj_t *lbl=lv_obj_get_child(b,0);
        workout_toggle_pause();
        lv_label_set_text(lbl,WK.paused?"RESUME":"PAUSE");
    });

    // LAP pill
    mk_pill(s, 100, 48, COL_CARD, sp.color, "LAP", sp.color,
            &lv_font_montserrat_16, LV_ALIGN_BOTTOM_MID, 0, -90,
            [](lv_event_t*){ log_lap(); });

    // SPLITS pill
    mk_pill(s, 100, 48, COL_CARD, ACCENT_TRAIN, "SPLITS", ACCENT_TRAIN,
            &lv_font_montserrat_14, LV_ALIGN_BOTTOM_RIGHT, -20, -90,
            [](lv_event_t*){ open_splits(); });

    // FINISH solid green button
    mk_solid_btn(s,220,50,ACCENT_SPORT,"FINISH",COL_BG,LV_ALIGN_BOTTOM_MID,-65,-30,
                 [](lv_event_t*){finish_workout();});
    mk_pill(s,110,50,COL_CARD,ACCENT_CYAN,"HOME",ACCENT_CYAN,&lv_font_montserrat_14,
            LV_ALIGN_BOTTOM_MID,110,-30,[](lv_event_t*){open_home();});

    g_workout_screen=s;
    aw_t = lv_timer_create(aw_tick, 250, NULL);
    open_app_screen(s);
}

// =====================================================================
//  Splits screen (live during workout)
// =====================================================================
static void open_splits(){
    workout_ui_detach(); // detach widgets only; the model keeps tracking

    lv_obj_t *s=lv_obj_create(NULL);
    lv_obj_set_style_bg_color(s,lv_color_hex(COL_BG),0);
    lv_obj_set_style_bg_opa(s,LV_OPA_COVER,0);
    lv_obj_clear_flag(s,LV_OBJ_FLAG_SCROLLABLE);

    mk_label(s,"SPLITS",&lv_font_montserrat_22, ACCENT_TRAIN,
             LV_ALIGN_TOP_MID,0,40,3);

    int n = WK.lap_count; if(n>6) n=6;
    int start = WK.lap_count - n;
    char b[64];
    for(int i=0;i<n;i++){
        const Lap &L = WK.laps[start+i];
        int pu = pace_sec_to_user(L.pace_sec_per_km);
        snprintf(b,64,"%2d   %.2f %s   %d:%02d   %d:%02d %s",
                 start+i+1,
                 to_user_dist(L.km), unit_dist(),
                 (int)L.sec/60, (int)L.sec%60,
                 pu/60, pu%60, unit_pace());
        mk_label(s,b,&lv_font_montserrat_14, 0xFFFFFF,
                 LV_ALIGN_TOP_LEFT, 36, 90 + i*32, 1);
    }
    if(n==0){
        mk_label(s,"no laps yet",&lv_font_montserrat_16, COL_MUTED,
                 LV_ALIGN_CENTER,0,0);
    }

    mk_pill(s, 200, 48, COL_CARD, ACCENT_CYAN, "BACK", ACCENT_CYAN,
            &lv_font_montserrat_16, LV_ALIGN_BOTTOM_MID, 0, -30,
            [](lv_event_t*){ open_workout_active(); });
    open_app_screen(s);
}

struct SessionExtras {
    char event_name[48] = "";
    char result_unit[12] = "";
    int event_index = -1;
    int score_a=0, score_b=0;
    int makes=0, misses=0, streak=0, best_streak=0;
    uint8_t shot_history[200] = {};
    int shot_count=0;
    float attempts[12] = {};
    uint8_t attempt_status[12] = {}; // 0=valid, 1=foul, 2=pass
    int attempt_count=0;
};
static SessionExtras EX;
static bool g_session_saved=false;
static String g_session_path;
static int g_last_xp_gain=0;
// ---- companion: saved run summary for the R| status line ------------------
struct RunSummary {
    char date[12];
    float dist_km;
    int dur_s, pace_s;
    bool has_date, has_dist, has_dur, has_pace;
};
static RunSummary g_run_last;
static bool g_run_has_last = false;
static bool g_run_sent_conn = false;
static bool g_run_send_now = false;

static void run_capture_current() {
    RunSummary r = {};
    struct tm tm;
    if (getLocalTime(&tm, 5)) { strftime(r.date, sizeof(r.date), "%Y-%m-%d", &tm); r.has_date = true; }
    int dur = (int)elapsed_sec();
    if (dur > 0) { r.dur_s = dur; r.has_dur = true; }
    if (WK.km > 0.0f) {
        r.dist_km = WK.km; r.has_dist = true;
        if (r.has_dur) { int p = (int)((float)dur / WK.km + 0.5f); if (p > 0) { r.pace_s = p; r.has_pace = true; } }
    }
    g_run_last = r; g_run_has_last = true;
}

static void run_load_latest_from_sd() {
    File dir = SD_MMC.open("/WATCH/workouts");
    if (!dir || !dir.isDirectory()) { if (dir) dir.close(); return; }
    String best = "";
    File e = dir.openNextFile();
    while (e) {
        if (!e.isDirectory()) {
            String nm = e.name(); int s = nm.lastIndexOf('/'); if (s >= 0) nm = nm.substring(s + 1);
            if (nm.startsWith("session_") && nm.endsWith(".csv") && (best.length() == 0 || nm > best)) best = nm;
        }
        e.close();
        e = dir.openNextFile();
    }
    e.close(); dir.close();
    if (!best.length()) return;
    RunSummary r = {};
    // session_YYYYMMDD_HHMMSS_seq.csv -> date YYYY-MM-DD (left out when unsynced)
    if (best.length() >= 17) {
        String d = best.substring(8, 12) + "-" + best.substring(12, 14) + "-" + best.substring(14, 16);
        bool dok = d.length() == 10;
        for (size_t k = 0; dok && k < 10; k++) {
            char c = d.charAt(k);
            if (k == 4 || k == 7) { if (c != '-') dok = false; }
            else if (c < '0' || c > '9') dok = false;
        }
        if (dok) { snprintf(r.date, sizeof(r.date), "%s", d.c_str()); r.has_date = true; }
    }
    File f = SD_MMC.open((String("/WATCH/workouts/") + best).c_str(), FILE_READ);
    if (!f) return;
    bool dist_v = false, dist_measured = true;
    int guard = 0;
    while (f.available() && guard++ < 400) {
        String ln = f.readStringUntil('\n'); ln.trim();
        if (ln.startsWith("duration_sec,")) {
            int v = ln.substring(13).toInt();
            if (v > 0) { r.dur_s = v; r.has_dur = true; }
        } else if (ln.startsWith("distance_km,")) {
            float v = ln.substring(12).toFloat();
            if (v > 0.0f) { r.dist_km = v; dist_v = true; }
        } else if (ln.startsWith("distance_source,")) {
            if (ln.substring(16) == "not measured") dist_measured = false;
        }
    }
    f.close();
    if (dist_v && dist_measured) {
        r.has_dist = true;
        if (r.has_dur && r.dist_km > 0.0f) {
            int p = (int)((float)r.dur_s / r.dist_km + 0.5f);
            if (p > 0) { r.pace_s = p; r.has_pace = true; }
        }
    }
    if (!r.has_dur && !r.has_dist) return;   // nothing real to hand over
    g_run_last = r; g_run_has_last = true;
}

static void wb_run_line(const RunSummary &r, char *out, size_t n) {
    int off = snprintf(out, n, "R");
    if (off < 0 || off >= (int)n) return;
    if (r.has_date && off + 16 < (int)n) off += snprintf(out + off, n - (size_t)off, "|date=%s", r.date);
    if (r.has_dist && off + 16 < (int)n) off += snprintf(out + off, n - (size_t)off, "|dist=%.2f", r.dist_km);
    if (r.has_dur && off + 14 < (int)n) off += snprintf(out + off, n - (size_t)off, "|dur=%d", r.dur_s);
    if (r.has_pace && off + 20 < (int)n) off += snprintf(out + off, n - (size_t)off, "|pace=%d:%02d", r.pace_s / 60, r.pace_s % 60);
    if (off + 2 < (int)n) snprintf(out + off, n - (size_t)off, "\n");
}

// Called every loop(): sends R| once after a phone connects (latest saved run
// log from the SD card) and after each new saved run.
static void wb_run_service() {
    if (!wb_connected()) { g_run_sent_conn = false; return; }
    if (!g_run_sent_conn) {
        g_run_sent_conn = true;
        if (!g_run_has_last) run_load_latest_from_sd();
        if (g_run_has_last) { char line[120]; wb_run_line(g_run_last, line, sizeof(line)); wb_notify_stat(line); }
        g_run_send_now = false;
    } else if (g_run_send_now) {
        g_run_send_now = false;
        if (g_run_has_last) { char line[120]; wb_run_line(g_run_last, line, sizeof(line)); wb_notify_stat(line); }
    }
}
static String allocate_csv_path(const char *prefix){
    sd_ensure_dirs();
    Preferences p; if(!p.begin("sportlog",false)) return "";
    uint32_t seq=p.getUInt("sequence",0);
    String path;
    struct tm tm;
    char stamp[24];
    if(getLocalTime(&tm,5)) strftime(stamp,sizeof(stamp),"%Y%m%d_%H%M%S",&tm);
    else snprintf(stamp,sizeof(stamp),"unsynced");
    for(int attempt=0;attempt<100;attempt++){
        seq++;
        char name[100]; snprintf(name,sizeof(name),"/WATCH/workouts/%s_%s_%08lu.csv",prefix,stamp,(unsigned long)seq);
        if(!SD_MMC.exists(name)){ path=name; break; }
    }
    if(p.putUInt("sequence",seq)!=sizeof(uint32_t)) path="";
    p.end(); return path;
}
// =====================================================================
//  Session log + summary
// =====================================================================
static void log_session_csv(){
    g_session_saved=false;
    String path=allocate_csv_path("session");
    if(path.length()==0) return;
    File f=SD_MMC.open(path.c_str(),FILE_WRITE);
    if(!f) return;
    const char *modes[] = {"FREE","TRAINING","RACE","XC"};
    f.println("# SportOS v5 session; estimated stride distance unless event distance is entered");
    f.printf ("sport,%s\n",  SPORTS[WK.sport].name);
    f.printf ("mode,%s\n",   modes[WK.mode]);
    f.printf ("duration_sec,%u\n",elapsed_sec());
    f.printf ("distance_km,%.3f\n",WK.km);
    f.printf ("steps,%d\n",WK.steps);
    f.printf ("calories,%.1f\n",estimate_calories());
    f.printf ("avg_pace_sec_per_km,%d\n", current_pace_sec_per_km());
    f.printf ("target_pace_sec,%d\n", WK.target_pace_sec);
    if(WK.mode==M_RACE){
        f.printf("race_target_km,%.3f\n",WK.race_target_km);
        f.printf("race_target_sec,%d\n",WK.race_target_sec);
    }
    if(WK.mode==M_CROSS){
        f.printf("bumpiness,%.3f\n",WK.bumpiness);
    }
    f.println("# laps");
    f.println("idx,km,sec,pace_sec_per_km,duration_ms");
    for(int i=0;i<WK.lap_count;i++){
        f.printf("%d,%.3f,%u,%d,%lu\n",
                 i+1, WK.laps[i].km, WK.laps[i].sec,
                 WK.laps[i].pace_sec_per_km,(unsigned long)WK.laps[i].ms);
    }
    f.printf("event,%s\n",EX.event_name);
    f.printf("result_units,%s\n",EX.result_unit);
    f.printf("distance_source,%s\n",WK.sport==SP_TRACK?"preset event distance (completion entered manually)":
             SPORTS[WK.sport].stride_m>0?"step and stride estimate":"not measured");
    f.printf("score_a,%d\nscore_b,%d\n",EX.score_a,EX.score_b);
    f.printf("makes,%d\nmisses,%d\nbest_streak,%d\n",EX.makes,EX.misses,EX.best_streak);
    f.printf("duration_ms,%lu\n",(unsigned long)workout_elapsed_ms());
    f.println("# field attempts: index,value,status (0 valid / 1 foul / 2 pass)");
    for(int i=0;i<EX.attempt_count;i++) f.printf("%d,%.3f,%u\n",i+1,EX.attempts[i],EX.attempt_status[i]);
    f.flush();
    g_session_saved=(f.getWriteError()==0);
    g_session_path=g_session_saved?path:String("");
    if(g_session_saved){ run_capture_current(); g_run_send_now=true; }
    f.close();
}

static void open_summary(int xp_gain){
    lv_obj_t *s=lv_obj_create(NULL);
    lv_obj_set_style_bg_color(s,lv_color_hex(COL_BG),0);
    lv_obj_set_style_bg_opa(s,LV_OPA_COVER,0);
    lv_obj_clear_flag(s,LV_OBJ_FLAG_SCROLLABLE);

    mk_label(s,"SESSION COMPLETE",&lv_font_montserrat_22, ACCENT_SPORT,
             LV_ALIGN_TOP_MID,0,40,3);

    char b[64];
    uint32_t sec=elapsed_sec();
    snprintf(b,64,"%02d:%02d:%02d",sec/3600,(sec/60)%60,sec%60);
    mk_label(s,b,&lv_font_montserrat_48, 0xFFFFFF, LV_ALIGN_TOP_MID,0,85);

    if(WK.sport==SP_BASKETBALL)
        snprintf(b,64,"%d / %d made   %.1f%%",EX.makes,EX.shot_count,EX.shot_count?100.0f*EX.makes/EX.shot_count:0);
    else if(WK.sport==SP_FIELD)
        snprintf(b,64,"%s - %d attempts",EX.event_name,EX.attempt_count);
    else if(WK.sport>=SP_SOCCER && SPORTS[WK.sport].stride_m==0)
        snprintf(b,64,"Manual score: %d - %d",EX.score_a,EX.score_b);
    else snprintf(b,64,"%.2f %s    %d steps",to_user_dist(WK.km),unit_dist(),WK.steps);
    mk_label(s,b,&lv_font_montserrat_16, COL_MUTED3, LV_ALIGN_TOP_MID,0,160);

    snprintf(b,64,"+%d XP   LV %d   STREAK %d",xp_gain,P.level,P.streak);
    sm_xp_lbl=mk_label(s,b,&lv_font_montserrat_18, ACCENT_SPORT,
                       LV_ALIGN_TOP_MID,0,200,2);

    lv_obj_t *xpb=lv_bar_create(s);
    lv_obj_set_size(xpb,300,6); lv_obj_align(xpb,LV_ALIGN_TOP_MID,0,240);
    lv_obj_set_style_bg_color(xpb,lv_color_hex(COL_BORDER),LV_PART_MAIN);
    lv_obj_set_style_bg_color(xpb,lv_color_hex(ACCENT_SPORT),LV_PART_INDICATOR);
    lv_obj_set_style_radius(xpb,3,LV_PART_MAIN);
    lv_obj_set_style_radius(xpb,3,LV_PART_INDICATOR);
    lv_bar_set_range(xpb,0,xp_for_level(P.level));
    lv_bar_set_value(xpb,P.xp,LV_ANIM_OFF);

    snprintf(b,64,"%.1f / %d %s this week",
             to_user_dist(S.weekly_done_km),
             (int)to_user_dist(S.weekly_goal_km), unit_dist());
    mk_label(s,b,&lv_font_montserrat_14, COL_MUTED2, LV_ALIGN_TOP_MID,0,275);

    if(g_session_saved){
        mk_label(s,"SAVED TO SD",&lv_font_montserrat_14,ACCENT_CYAN,LV_ALIGN_TOP_MID,0,315);
    } else {
        mk_pill(s,300,44,COL_CARD,ACCENT_DANGER,"SAVE FAILED - RETRY",ACCENT_DANGER,
                &lv_font_montserrat_14,LV_ALIGN_TOP_MID,0,310,[](lv_event_t*){
            log_session_csv(); open_summary(g_last_xp_gain);
        });
    }
    mk_pill(s, 220, 50, COL_CARD, ACCENT_SPORT, LV_SYMBOL_HOME "  HOME",
            ACCENT_SPORT, &lv_font_montserrat_16,
            LV_ALIGN_BOTTOM_MID, 0, -22,
            [](lv_event_t*){ open_home(); });
    open_app_screen(s);
}

static void finish_workout(){
    if(!WK.active) return;
    WK.completed_ms=workout_elapsed_ms(); WK.active=false;
    if(aw_t){ lv_timer_del(aw_t); aw_t=nullptr; }
    if(WK.lap_count==0 || WK.km > WK.lap_start_km + 0.01f) log_lap();

    uint32_t sec=elapsed_sec();
    int xp_gain = (int)(WK.km * SPORTS[WK.sport].xp_per_km) + (int)(sec/60)*5;
    if(WK.mode==M_RACE  && WK.km >= WK.race_target_km) xp_gain += 200;
    if(WK.mode==M_CROSS && WK.on_hill)                 xp_gain += 50;
    if(xp_gain<10) xp_gain=10;
    g_last_xp_gain=xp_gain;

    P.total_km += WK.km; P.total_sec += sec;
    register_session_day();
    register_weekly_km(WK.km);
    add_xp(xp_gain);
    evaluate_achievements_after_session(sec);
    save_player(); save_settings();
    log_session_csv();
    open_summary(xp_gain);
}

// =====================================================================
//  Generic "configure target pace" picker  (used by RUN/XC free session)
// =====================================================================
static lv_obj_t *pp_lbl=nullptr;
static void update_pp(){
    int pu = pace_sec_to_user(WK.target_pace_sec);
    char b[24]; snprintf(b,24,"%d:%02d %s", pu/60, pu%60, unit_pace());
    lv_label_set_text(pp_lbl,b);
}
static void begin_workout_model(){
    WK.active=true; WK.started=true; WK.completed_ms=0;
    WK.next_auto_lap_km=S.auto_lap_m/1000.0f;
    g_imu_pending_lap=0;
    WK.t_start=millis(); WK.t_pause=0; WK.paused_total=0;
    WK.paused=false; WK.auto_paused=false;
    WK.steps=0; WK.km=0; WK.lap_count=0;
    WK.lap_start_km=0; WK.lap_start_sec=0; WK.lap_start_ms=0; WK.bumpiness=0;
    WK.intv_idx=0; WK.intv_in_recov=false; WK.intv_phase_km=0;
    WK.intv_phase_start=0;
    WK.hiit_phase=0; WK.hiit_phase_start=0;
    WK.xc_plan_km_done = 0;
    g_last_alert_state = 0; g_last_alert_ms = 0;
    if(WK.xc_plan_active && WK.xc_plan_n > 0) WK.target_pace_sec = WK.xc_plan_sec[0];
    IMU.last_motion_ms = millis();
}
static void start_active_now(){
    if(workout_active()){ resume_session(); return; }
    EX=SessionExtras(); begin_workout_model(); open_workout_active();
}
static void open_pace_picker(const char *title, uint32_t accent,
                             const char *start_lbl){
    lv_obj_t *s=lv_obj_create(NULL);
    lv_obj_set_style_bg_color(s,lv_color_hex(COL_BG),0);
    lv_obj_set_style_bg_opa(s,LV_OPA_COVER,0);
    lv_obj_clear_flag(s,LV_OBJ_FLAG_SCROLLABLE);

    mk_label(s, title, &lv_font_montserrat_22, accent,
             LV_ALIGN_TOP_MID, 0, 60, 3);

    pp_lbl = mk_label(s,"", &lv_font_montserrat_48, 0xFFFFFF,
                      LV_ALIGN_CENTER, 0, -30);
    update_pp();

    mk_pill(s, 90,90, COL_CARD, accent, "-", accent,
            &lv_font_montserrat_28, LV_ALIGN_CENTER, -90, 80,
            [](lv_event_t*){
        WK.target_pace_sec = max(180, WK.target_pace_sec - 5); update_pp();
    });
    mk_pill(s, 90,90, COL_CARD, accent, "+", accent,
            &lv_font_montserrat_28, LV_ALIGN_CENTER, 90, 80,
            [](lv_event_t*){
        WK.target_pace_sec = min(900, WK.target_pace_sec + 5); update_pp();
    });

    mk_solid_btn(s, 220, 52, accent, start_lbl, COL_BG,
                 LV_ALIGN_BOTTOM_MID, 0, -22,
                 [](lv_event_t*){ start_active_now(); });
    open_app_screen(s);
}

// =====================================================================
//  RACE DAY picker (distance + target time)
// =====================================================================
static lv_obj_t *rd_dist_lbl=nullptr, *rd_time_lbl=nullptr, *rd_pace_lbl=nullptr;
static const float RACE_DIST_KM[] = { 5.0f, 10.0f, 21.0975f, 42.195f };
static const char *RACE_DIST_NAME[] = {"5 K","10 K","HALF","FULL"};
static int rd_dist_idx = 0;

static void rd_refresh(){
    char b[24];
    snprintf(b,24,"%s  (%.2f %s)",
             RACE_DIST_NAME[rd_dist_idx],
             to_user_dist(WK.race_target_km), unit_dist());
    lv_label_set_text(rd_dist_lbl,b);

    int hh = WK.race_target_sec/3600;
    int mm = (WK.race_target_sec/60)%60;
    int ss = WK.race_target_sec%60;
    if(hh>0) snprintf(b,24,"%d:%02d:%02d", hh, mm, ss);
    else     snprintf(b,24,"%02d:%02d", mm, ss);
    lv_label_set_text(rd_time_lbl,b);

    int pkm = (WK.race_target_km>0) ? (int)(WK.race_target_sec/WK.race_target_km) : 0;
    int pu  = pace_sec_to_user(pkm);
    snprintf(b,24,"target  %d:%02d %s", pu/60, pu%60, unit_pace());
    lv_label_set_text(rd_pace_lbl,b);
}
static void open_race_day(){
    if(workout_active()){ resume_session(); return; }
    WK=Workout();
    WK.sport = SP_RUN; WK.mode = M_RACE;
    WK.race_target_km  = RACE_DIST_KM[rd_dist_idx];
    if(WK.race_target_sec<300) WK.race_target_sec = 30*60;

    lv_obj_t *s=lv_obj_create(NULL);
    lv_obj_set_style_bg_color(s,lv_color_hex(COL_BG),0);
    lv_obj_set_style_bg_opa(s,LV_OPA_COVER,0);
    lv_obj_clear_flag(s,LV_OBJ_FLAG_SCROLLABLE);

    mk_label(s,"RACE DAY",&lv_font_montserrat_22, ACCENT_RACE,
             LV_ALIGN_TOP_MID,0,40,4);

    rd_dist_lbl = mk_label(s,"",&lv_font_montserrat_18, 0xFFFFFF,
                           LV_ALIGN_TOP_MID,0,90);
    mk_pill(s,80,40,COL_CARD,ACCENT_RACE,"<",ACCENT_RACE,
            &lv_font_montserrat_22, LV_ALIGN_TOP_MID,-130,135,
            [](lv_event_t*){
        rd_dist_idx = (rd_dist_idx+3)%4;
        WK.race_target_km = RACE_DIST_KM[rd_dist_idx];
        rd_refresh();
    });
    mk_pill(s,80,40,COL_CARD,ACCENT_RACE,">",ACCENT_RACE,
            &lv_font_montserrat_22, LV_ALIGN_TOP_MID,130,135,
            [](lv_event_t*){
        rd_dist_idx = (rd_dist_idx+1)%4;
        WK.race_target_km = RACE_DIST_KM[rd_dist_idx];
        rd_refresh();
    });

    rd_time_lbl = mk_label(s,"--:--",&lv_font_montserrat_48, 0xFFFFFF,
                           LV_ALIGN_TOP_MID,0,190);
    mk_pill(s,70,70,COL_CARD,ACCENT_RACE,"-1m",ACCENT_RACE,
            &lv_font_montserrat_18, LV_ALIGN_CENTER,-100,40,
            [](lv_event_t*){
        WK.race_target_sec = max(300, WK.race_target_sec-60); rd_refresh();
    });
    mk_pill(s,70,70,COL_CARD,ACCENT_RACE,"+1m",ACCENT_RACE,
            &lv_font_montserrat_18, LV_ALIGN_CENTER,100,40,
            [](lv_event_t*){
        WK.race_target_sec = min(6*3600, WK.race_target_sec+60); rd_refresh();
    });

    rd_pace_lbl = mk_label(s,"",&lv_font_montserrat_14, ACCENT_AMBER,
                           LV_ALIGN_CENTER,0,110,2);
    rd_refresh();

    mk_solid_btn(s, 220, 52, ACCENT_RACE, "START RACE", COL_BG,
                 LV_ALIGN_BOTTOM_MID, 0, -22,
                 [](lv_event_t*){
        WK.target_pace_sec = (WK.race_target_km>0)
            ? (int)(WK.race_target_sec / WK.race_target_km)
            : 360;
        start_active_now();
    });
    open_app_screen(s);
}

// =====================================================================
//  TRAINING picker (Plan list)
// =====================================================================
static void start_training(Plan plan){
    if(workout_active()){ resume_session(); return; }
    WK=Workout();
    WK.sport = SP_RUN; WK.mode = M_TRAINING; WK.plan = plan;
    switch(plan){
        case PL_EASY:    WK.target_pace_sec = 360; break;   // 6:00
        case PL_TEMPO:   WK.target_pace_sec = 300; break;   // 5:00
        case PL_LONG:    WK.target_pace_sec = 390; break;   // 6:30
        case PL_INTERVAL:
            WK.target_pace_sec = 270;                       // 4:30
            WK.intv_reps      = 6;
            WK.intv_dist_m    = 400;
            WK.intv_recov_s   = 90;
            break;
        case PL_FARTLEK: WK.target_pace_sec = 330; break;
    }
    open_pace_picker(plan==PL_INTERVAL?"INTERVAL  6 x 400 m":
                     plan==PL_TEMPO?   "TEMPO  RUN":
                     plan==PL_LONG?    "LONG  RUN":
                     plan==PL_EASY?    "EASY  RUN":
                                       "FARTLEK",
                     ACCENT_TRAIN, "START TRAINING");
}
static void open_training_picker(){
    lv_obj_t *s=lv_obj_create(NULL);
    lv_obj_set_style_bg_color(s,lv_color_hex(COL_BG),0);
    lv_obj_set_style_bg_opa(s,LV_OPA_COVER,0);
    lv_obj_clear_flag(s,LV_OBJ_FLAG_SCROLLABLE);

    mk_label(s,"TRAINING",&lv_font_montserrat_22, ACCENT_TRAIN,
             LV_ALIGN_TOP_MID,0,26,4);
    mk_label(s,"structured plans",&lv_font_montserrat_12, COL_MUTED,
             LV_ALIGN_TOP_MID,0,60,1);

    lv_obj_t *list=lv_obj_create(s); lv_obj_remove_style_all(list);
    lv_obj_set_size(list, LCD_W-50, LCD_H-160);
    lv_obj_align(list,LV_ALIGN_CENTER,0,30);
    lv_obj_set_flex_flow(list,LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_row(list,12,0);
    lv_obj_set_style_pad_all(list,8,0);
    lv_obj_set_scrollbar_mode(list,LV_SCROLLBAR_MODE_OFF);
    lv_obj_set_scroll_dir(list,LV_DIR_VER);

    mk_card(list, ACCENT_TRAIN, "E", "EASY",     "conversational pace",
            [](lv_event_t*){ if(millis()-lastSwipeMs<CLICK_AFTER_SWIPE_MS)return; start_training(PL_EASY); });
    mk_card(list, ACCENT_AMBER, "T", "TEMPO",    "comfortably hard",
            [](lv_event_t*){ if(millis()-lastSwipeMs<CLICK_AFTER_SWIPE_MS)return; start_training(PL_TEMPO); });
    mk_card(list, ACCENT_CYAN,  "L", "LONG RUN", "endurance builder",
            [](lv_event_t*){ if(millis()-lastSwipeMs<CLICK_AFTER_SWIPE_MS)return; start_training(PL_LONG); });
    mk_card(list, ACCENT_RACE,  "I", "INTERVALS","6 x 400 m / 90 s rec",
            [](lv_event_t*){ if(millis()-lastSwipeMs<CLICK_AFTER_SWIPE_MS)return; start_training(PL_INTERVAL); });
    mk_card(list, ACCENT_XC,    "F", "FARTLEK",  "play with pace",
            [](lv_event_t*){ if(millis()-lastSwipeMs<CLICK_AFTER_SWIPE_MS)return; start_training(PL_FARTLEK); });

    open_app_screen(s);
}

// =====================================================================
//  v3:  ACHIEVEMENTS  (8 badges, stored in S.ach_unlocked bitmap)
// =====================================================================
enum AchId {
    ACH_FIRST_KM    = 0,
    ACH_FIRST_5K    = 1,
    ACH_FIRST_10K   = 2,
    ACH_100KM_LIFE  = 3,
    ACH_SUB25_5K    = 4,
    ACH_STREAK_7    = 5,
    ACH_STEPS_10K   = 6,
    ACH_XC_FINISH   = 7,
    ACH__N          = 8
};
struct AchInfo { const char* name; const char* desc; uint32_t color; const char* icon; };
static const AchInfo ACH[ACH__N] = {
    {"FIRST KM",     "complete 1 km",          ACCENT_SPORT, "1"},
    {"FIRST 5K",     "finish a 5 km session",  ACCENT_CYAN,  "5"},
    {"FIRST 10K",    "finish a 10 km session", ACCENT_AMBER, "X"},
    {"CENTURY",      "100 km lifetime",        ACCENT_RACE,  "C"},
    {"SPEED DEMON",  "sub-25:00 5K",           ACCENT_DANGER,"!"},
    {"WEEK STREAK",  "7-day session streak",   0xFF2EC4,     "7"},
    {"DAILY 10K",    "10 000 steps in a day",  ACCENT_TRAIN, "S"},
    {"XC FINISHER",  "complete a XC distance", ACCENT_XC,    "X"}
};
static volatile int g_ach_toast = -1;
static void unlock_ach(int id){
    if(id<0||id>=ACH__N) return;
    if(S.ach_unlocked & (1u<<id)) return;
    S.ach_unlocked |= (1u<<id);
    g_ach_toast = id;
    save_settings();
}

// =====================================================================
//  v3:  daily rollover  (call from wf_upd)
// =====================================================================
static void daily_rollover_tick(){
    struct tm tm; if(!getLocalTime(&tm,5)) return;
    char ymd[16]; strftime(ymd,16,"%Y-%m-%d",&tm);
    if(S.today_ymd.length()==0){ S.today_ymd = ymd; return; }
    if(S.today_ymd == ymd) return;
    // new day: shift history left, drop oldest, append yesterday's total
    for(int i=0;i<6;i++) S.step_hist[i] = S.step_hist[i+1];
    S.step_hist[6]   = S.today_steps;
    S.today_steps    = 0;
    S.today_ymd      = ymd;
    save_settings();
}

// =====================================================================
//  v3:  achievement evaluation hook (called from finalize_session)
// =====================================================================
static void evaluate_achievements_after_session(int sec){
    if(WK.km >= 1.0f)              unlock_ach(ACH_FIRST_KM);
    if(WK.km >= 5.0f)              unlock_ach(ACH_FIRST_5K);
    if(WK.km >= 10.0f)             unlock_ach(ACH_FIRST_10K);
    if(P.total_km >= 100.0f)       unlock_ach(ACH_100KM_LIFE);
    if(WK.km >= 5.0f && sec <= 25*60) unlock_ach(ACH_SUB25_5K);
    if(P.streak >= 7)              unlock_ach(ACH_STREAK_7);
    if(S.today_steps >= 10000)     unlock_ach(ACH_STEPS_10K);
    if(WK.mode == M_CROSS)         unlock_ach(ACH_XC_FINISH);
}

// =====================================================================
//  v3:  Cross-Country distance picker  (3/4/5/6/8/10 km + LAPS-FREE)
//        --> 4 km is included, per athlete request
// =====================================================================
static const float XC_DIST_KM[]   = { 3.0f, 4.0f, 5.0f, 6.0f, 8.0f, 10.0f, 0.0f };
static const char* XC_DIST_NAME[] = {"3 KM","4 KM","5 KM","6 KM","8 KM","10 KM","FREE"};
static const int   XC_DIST_N      = (int)(sizeof(XC_DIST_KM)/sizeof(XC_DIST_KM[0]));
static int  xc_dist_idx = 1;   // default 4 km
static lv_obj_t *xc_dist_lbl = nullptr;

static void xc_refresh(){
    char b[32];
    if(XC_DIST_KM[xc_dist_idx] > 0)
        snprintf(b,32,"%s  (%.1f %s)",
                 XC_DIST_NAME[xc_dist_idx],
                 to_user_dist(XC_DIST_KM[xc_dist_idx]), unit_dist());
    else
        snprintf(b,32,"%s  (no target)", XC_DIST_NAME[xc_dist_idx]);
    if(xc_dist_lbl) lv_label_set_text(xc_dist_lbl,b);
}

// fwd
static void open_pace_picker(const char *title, uint32_t accent, const char *start_lbl);
static void open_xc_menu();
static void open_xc_dist_picker();
static void open_xc_preset_picker();
static void open_xc_builder();
static void open_xc_saved_list();
static void open_xc_countdown();

// =====================================================================
//  v4.1: READY · SET · GO! countdown for every XC start
// =====================================================================
static lv_obj_t  *rsg_lbl   = nullptr;
static lv_obj_t  *rsg_sub   = nullptr;
static lv_timer_t*rsg_t     = nullptr;
static int        rsg_step  = 0;   // 0=READY, 1=SET, 2=GO!, 3=launch

static void rsg_tick(lv_timer_t*){
    rsg_step++;
    if(rsg_step == 1){
        if(rsg_lbl){
            lv_label_set_text(rsg_lbl, "SET");
            lv_obj_set_style_text_color(rsg_lbl, lv_color_hex(ACCENT_AMBER), 0);
        }
        if(rsg_sub) lv_label_set_text(rsg_sub, "on the line");
    } else if(rsg_step == 2){
        if(rsg_lbl){
            lv_label_set_text(rsg_lbl, "GO!");
            lv_obj_set_style_text_color(rsg_lbl, lv_color_hex(ACCENT_SPORT), 0);
        }
        if(rsg_sub) lv_label_set_text(rsg_sub, "hammer the kick");
    } else {
        if(rsg_t){ lv_timer_del(rsg_t); rsg_t = nullptr; }
        rsg_lbl = rsg_sub = nullptr;
        start_active_now();
    }
}
static void open_xc_countdown(){
    if(workout_active()){ start_active_now(); return; }

    lv_obj_t *s=lv_obj_create(NULL);
    lv_obj_set_style_bg_color(s,lv_color_hex(COL_BG),0);
    lv_obj_set_style_bg_opa(s,LV_OPA_COVER,0);
    lv_obj_clear_flag(s,LV_OBJ_FLAG_SCROLLABLE);

    lv_obj_t *band = lv_obj_create(s); lv_obj_remove_style_all(band);
    lv_obj_set_size(band, LCD_W, 14); lv_obj_align(band, LV_ALIGN_TOP_MID, 0, 0);
    lv_obj_set_style_bg_color(band, lv_color_hex(ACCENT_DANGER), 0);
    lv_obj_set_style_bg_opa(band, LV_OPA_COVER, 0);

    mk_label(s, "CROSS COUNTRY", &lv_font_montserrat_18, ACCENT_XC,
             LV_ALIGN_TOP_MID, 0, 40, 4);

    rsg_lbl = mk_label(s, "READY", &lv_font_montserrat_48, ACCENT_DANGER,
                       LV_ALIGN_CENTER, 0, -20, 6);
    rsg_sub = mk_label(s, "settle into stance", &lv_font_montserrat_18, COL_MUTED2,
                       LV_ALIGN_CENTER, 0, 40, 3);

    if(WK.xc_plan_active && WK.xc_plan_n > 0){
        char sum[96]; int off = 0;
        for(int k=0; k<WK.xc_plan_n && k<6; k++){
            int pu = pace_sec_to_user(WK.xc_plan_sec[k]);
            off += snprintf(sum+off, 96-off, "%s%d:%02d",
                            k?" · ":"", pu/60, pu%60);
        }
        if(WK.xc_plan_n > 6) snprintf(sum+off, 96-off, "  +%d", WK.xc_plan_n-6);
        mk_label(s, sum, &lv_font_montserrat_14, ACCENT_XC,
                 LV_ALIGN_BOTTOM_MID, 0, -60, 1);
    }

    mk_pill(s, 120, 40, COL_CARD, COL_MUTED2, "SKIP", COL_MUTED2,
            &lv_font_montserrat_14, LV_ALIGN_BOTTOM_MID, 0, -16,
            [](lv_event_t*){
        if(rsg_t){ lv_timer_del(rsg_t); rsg_t = nullptr; }
        rsg_lbl = rsg_sub = nullptr;
        start_active_now();
    });

    rsg_step = 0;
    if(rsg_t) lv_timer_del(rsg_t);
    rsg_t = lv_timer_create(rsg_tick, 800, NULL);  // READY → SET → GO! → launch (2.4s total)
    open_app_screen(s);
}

// ---------- v4: XC pacing presets (built-in + user-saved) ----------
struct XcPreset {
    char  name[28];
    int   n;
    int   sec[12];   // sec/km per km
    bool  builtin;
};

// built-in presets (the ones we ship)
static const XcPreset XC_PRESETS_BUILTIN[] = {
    { "ACC 4K  CONTROLLED/STRONG", 4, {206, 215, 218, 202, 0,0,0,0,0,0,0,0}, true },
    //                          1km 3:26  2km 3:35  3km 3:38  4km 3:22 hammer
    { "EVEN 5K  (5:00/km)",        5, {300,300,300,300,300,0,0,0,0,0,0,0}, true },
    { "NEGATIVE SPLIT 3K",         3, {225,215,200, 0,0,0,0,0,0,0,0,0},    true },
    { "HILL REPEAT XC (4K)",       4, {210,230,210,230, 0,0,0,0,0,0,0,0},  true }
};
static const int XC_PRESETS_BUILTIN_N =
    (int)(sizeof(XC_PRESETS_BUILTIN)/sizeof(XC_PRESETS_BUILTIN[0]));

#define MAX_USER_PRESETS 8
static XcPreset g_user_presets[MAX_USER_PRESETS];
static int      g_user_presets_n = 0;

static void load_user_presets(){
    nvs.begin("sportos", true);
    g_user_presets_n = nvs.getInt("upn", 0);
    if(g_user_presets_n < 0) g_user_presets_n = 0;
    if(g_user_presets_n > MAX_USER_PRESETS) g_user_presets_n = MAX_USER_PRESETS;
    for(int i=0;i<g_user_presets_n;i++){
        char k[12];
        snprintf(k,12,"upN%d",i);
        String name = nvs.getString(k,"PRESET");
        strncpy(g_user_presets[i].name, name.c_str(), 27);
        g_user_presets[i].name[27] = 0;
        snprintf(k,12,"upC%d",i);
        g_user_presets[i].n = nvs.getInt(k, 4);
        for(int j=0;j<12;j++){
            snprintf(k,12,"u%d_%d",i,j);
            g_user_presets[i].sec[j] = nvs.getInt(k, 300);
        }
        g_user_presets[i].builtin = false;
    }
    nvs.end();
}
static void save_user_presets(){
    nvs.begin("sportos", false);
    nvs.putInt("upn", g_user_presets_n);
    for(int i=0;i<g_user_presets_n;i++){
        char k[12];
        snprintf(k,12,"upN%d",i); nvs.putString(k, g_user_presets[i].name);
        snprintf(k,12,"upC%d",i); nvs.putInt(k,   g_user_presets[i].n);
        for(int j=0;j<12;j++){
            snprintf(k,12,"u%d_%d",i,j); nvs.putInt(k, g_user_presets[i].sec[j]);
        }
    }
    nvs.end();
}
static void apply_preset_to_wk(const XcPreset &p){
    WK.xc_plan_active = true;
    WK.xc_plan_n      = p.n;
    for(int i=0;i<12;i++) WK.xc_plan_sec[i] = p.sec[i];
    WK.xc_plan_km_done = 0;
    WK.target_pace_sec = p.sec[0];
    // race target = N km
    WK.race_target_km  = (float)p.n;
}

// ---------- start_xc now opens the XC top menu (4 options) ----------
static void start_xc(){
    if(workout_active()){ resume_session(); return; }
    WK=Workout();
    WK.sport = SP_XC; WK.mode = M_CROSS;
    WK.xc_plan_active = false;
    WK.xc_plan_n      = 0;
    WK.xc_plan_km_done= 0;
    open_xc_menu();
}

static void open_xc_menu(){
    lv_obj_t *s=lv_obj_create(NULL);
    lv_obj_set_style_bg_color(s,lv_color_hex(COL_BG),0);
    lv_obj_set_style_bg_opa(s,LV_OPA_COVER,0);
    lv_obj_clear_flag(s,LV_OBJ_FLAG_SCROLLABLE);

    mk_label(s,"CROSS COUNTRY",&lv_font_montserrat_22, ACCENT_XC,
             LV_ALIGN_TOP_MID,0,26,4);
    mk_label(s,"choose how to pace",&lv_font_montserrat_12, COL_MUTED,
             LV_ALIGN_TOP_MID,0,60,1);

    lv_obj_t *list=lv_obj_create(s); lv_obj_remove_style_all(list);
    lv_obj_set_size(list, LCD_W-50, LCD_H-160);
    lv_obj_align(list,LV_ALIGN_CENTER,0,30);
    lv_obj_set_flex_flow(list,LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_row(list,12,0);
    lv_obj_set_style_pad_all(list,8,0);
    lv_obj_set_scrollbar_mode(list,LV_SCROLLBAR_MODE_OFF);
    lv_obj_set_scroll_dir(list,LV_DIR_VER);

    mk_card(list, ACCENT_RACE,  "P", "RACE PRESET",
            "ACC 4K · Even 5K · neg split · hill rep",
            [](lv_event_t*){ if(millis()-lastSwipeMs<CLICK_AFTER_SWIPE_MS)return; open_xc_preset_picker(); });
    mk_card(list, ACCENT_AMBER, "B", "BUILD CUSTOM",
            "pick km · set sec/km · save as preset",
            [](lv_event_t*){ if(millis()-lastSwipeMs<CLICK_AFTER_SWIPE_MS)return; open_xc_builder(); });
    mk_card(list, ACCENT_CYAN,  "S", "MY SAVED PLANS",
            "your custom XC presets",
            [](lv_event_t*){ if(millis()-lastSwipeMs<CLICK_AFTER_SWIPE_MS)return; open_xc_saved_list(); });
    mk_card(list, ACCENT_XC,    "F", "FREE XC",
            "just distance · hills · bumpiness",
            [](lv_event_t*){ if(millis()-lastSwipeMs<CLICK_AFTER_SWIPE_MS)return; open_xc_dist_picker(); });

    open_app_screen(s);
}

// ----- the old XC distance picker (now reachable via "FREE XC") -----
static lv_obj_t *xc_dist_lbl_v2 = nullptr;
static void xc_refresh_v2(){
    char b[32];
    if(XC_DIST_KM[xc_dist_idx] > 0)
        snprintf(b,32,"%s  (%.1f %s)",
                 XC_DIST_NAME[xc_dist_idx],
                 to_user_dist(XC_DIST_KM[xc_dist_idx]), unit_dist());
    else
        snprintf(b,32,"%s  (no target)", XC_DIST_NAME[xc_dist_idx]);
    if(xc_dist_lbl_v2) lv_label_set_text(xc_dist_lbl_v2,b);
}
static void open_xc_dist_picker(){
    lv_obj_t *s=lv_obj_create(NULL);
    lv_obj_set_style_bg_color(s,lv_color_hex(COL_BG),0);
    lv_obj_set_style_bg_opa(s,LV_OPA_COVER,0);
    lv_obj_clear_flag(s,LV_OBJ_FLAG_SCROLLABLE);

    mk_label(s,"FREE XC",&lv_font_montserrat_22, ACCENT_XC,
             LV_ALIGN_TOP_MID,0,32,4);
    mk_label(s,"choose race distance",&lv_font_montserrat_12, COL_MUTED,
             LV_ALIGN_TOP_MID,0,66,2);

    xc_dist_lbl_v2 = mk_label(s,"",&lv_font_montserrat_28, 0xFFFFFF,
                              LV_ALIGN_TOP_MID,0,120);
    xc_refresh_v2();

    mk_pill(s,90,90,COL_CARD,ACCENT_XC,"<",ACCENT_XC,
            &lv_font_montserrat_28, LV_ALIGN_CENTER,-110,0,
            [](lv_event_t*){
        xc_dist_idx = (xc_dist_idx + XC_DIST_N - 1) % XC_DIST_N;
        xc_refresh_v2();
    });
    mk_pill(s,90,90,COL_CARD,ACCENT_XC,">",ACCENT_XC,
            &lv_font_montserrat_28, LV_ALIGN_CENTER,110,0,
            [](lv_event_t*){
        xc_dist_idx = (xc_dist_idx + 1) % XC_DIST_N;
        xc_refresh_v2();
    });

    mk_label(s, "hills · bumpiness · shake to lap",
             &lv_font_montserrat_12, COL_MUTED2,
             LV_ALIGN_CENTER,0,80,2);

    mk_solid_btn(s, 240, 54, ACCENT_XC, "START XC", COL_BG,
                 LV_ALIGN_BOTTOM_MID, 0, -22,
                 [](lv_event_t*){
        WK.race_target_km  = XC_DIST_KM[xc_dist_idx];
        WK.target_pace_sec = 420;
        WK.xc_plan_active  = false;
        open_xc_countdown();
    });
    open_app_screen(s);
}

// ----- preset picker -----
static void start_with_preset(const XcPreset &p){
    apply_preset_to_wk(p);
    open_xc_countdown();
}
static void open_xc_preset_picker(){
    lv_obj_t *s=lv_obj_create(NULL);
    lv_obj_set_style_bg_color(s,lv_color_hex(COL_BG),0);
    lv_obj_set_style_bg_opa(s,LV_OPA_COVER,0);
    lv_obj_clear_flag(s,LV_OBJ_FLAG_SCROLLABLE);

    mk_label(s,"RACE PRESETS",&lv_font_montserrat_22, ACCENT_RACE,
             LV_ALIGN_TOP_MID,0,26,4);
    mk_label(s,"tap to load · then START XC",&lv_font_montserrat_12, COL_MUTED,
             LV_ALIGN_TOP_MID,0,60,1);

    lv_obj_t *list=lv_obj_create(s); lv_obj_remove_style_all(list);
    lv_obj_set_size(list, LCD_W-40, LCD_H-160);
    lv_obj_align(list,LV_ALIGN_CENTER,0,30);
    lv_obj_set_flex_flow(list,LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_row(list,10,0);
    lv_obj_set_style_pad_all(list,6,0);
    lv_obj_set_scrollbar_mode(list,LV_SCROLLBAR_MODE_OFF);
    lv_obj_set_scroll_dir(list,LV_DIR_VER);

    for(int i=0;i<XC_PRESETS_BUILTIN_N;i++){
        const XcPreset &p = XC_PRESETS_BUILTIN[i];
        // build a one-line summary "4 km  3:26 / 3:35 / 3:38 / 3:22"
        char sum[60]; int off = 0;
        for(int k=0;k<p.n && k<4;k++){
            int pu = pace_sec_to_user(p.sec[k]);
            off += snprintf(sum+off, 60-off, "%s%d:%02d", k?" · ":"", pu/60, pu%60);
        }
        if(p.n>4) snprintf(sum+off,60-off,"  +%d", p.n-4);

        lv_obj_t *card = lv_obj_create(list);
        lv_obj_remove_style_all(card);
        lv_obj_set_size(card, LCD_W-50, 70);
        lv_obj_set_style_bg_color(card, lv_color_hex(COL_CARD), 0);
        lv_obj_set_style_bg_opa(card, LV_OPA_COVER, 0);
        lv_obj_set_style_radius(card, 14, 0);
        lv_obj_set_style_border_color(card, lv_color_hex(ACCENT_RACE), 0);
        lv_obj_set_style_border_width(card, 2, 0);
        lv_obj_set_style_border_opa(card, 120, 0);
        lv_obj_clear_flag(card, LV_OBJ_FLAG_SCROLLABLE);
        lv_obj_add_flag(card, LV_OBJ_FLAG_CLICKABLE);

        mk_label(card, p.name, &lv_font_montserrat_14, 0xFFFFFF,
                 LV_ALIGN_TOP_LEFT, 16, 10, 1);
        mk_label(card, sum,    &lv_font_montserrat_14, ACCENT_AMBER,
                 LV_ALIGN_BOTTOM_LEFT, 16, -10, 1);

        // capture i via user_data
        lv_obj_set_user_data(card, (void*)(intptr_t)i);
        lv_obj_add_event_cb(card, [](lv_event_t *e){
            if(millis()-lastSwipeMs<CLICK_AFTER_SWIPE_MS) return;
            int idx = (int)(intptr_t)lv_obj_get_user_data(
                (lv_obj_t*)lv_event_get_target(e));
            start_with_preset(XC_PRESETS_BUILTIN[idx]);
        }, LV_EVENT_CLICKED, NULL);
    }

    mk_pill(s, 200, 46, COL_CARD, ACCENT_CYAN, LV_SYMBOL_LEFT "  XC MENU",
            ACCENT_CYAN, &lv_font_montserrat_14,
            LV_ALIGN_BOTTOM_MID, 0, -16,
            [](lv_event_t*){ open_xc_menu(); });
    open_app_screen(s);
}

// ----- saved (user) presets list with delete -----
static void open_xc_saved_list(){
    lv_obj_t *s=lv_obj_create(NULL);
    lv_obj_set_style_bg_color(s,lv_color_hex(COL_BG),0);
    lv_obj_set_style_bg_opa(s,LV_OPA_COVER,0);
    lv_obj_clear_flag(s,LV_OBJ_FLAG_SCROLLABLE);

    mk_label(s,"MY SAVED PLANS",&lv_font_montserrat_22, ACCENT_CYAN,
             LV_ALIGN_TOP_MID,0,26,4);
    char hdr[32]; snprintf(hdr,32,"%d / %d slots used",
                           g_user_presets_n, MAX_USER_PRESETS);
    mk_label(s,hdr,&lv_font_montserrat_12, COL_MUTED, LV_ALIGN_TOP_MID,0,60,1);

    if(g_user_presets_n == 0){
        mk_label(s,"no saved plans yet — build one!",
                 &lv_font_montserrat_14, COL_MUTED2, LV_ALIGN_CENTER, 0, 0, 1);
    } else {
        lv_obj_t *list=lv_obj_create(s); lv_obj_remove_style_all(list);
        lv_obj_set_size(list, LCD_W-40, LCD_H-180);
        lv_obj_align(list,LV_ALIGN_CENTER,0,30);
        lv_obj_set_flex_flow(list,LV_FLEX_FLOW_COLUMN);
        lv_obj_set_style_pad_row(list,10,0);
        lv_obj_set_style_pad_all(list,6,0);
        lv_obj_set_scrollbar_mode(list,LV_SCROLLBAR_MODE_OFF);
        lv_obj_set_scroll_dir(list,LV_DIR_VER);

        for(int i=0;i<g_user_presets_n;i++){
            const XcPreset &p = g_user_presets[i];
            char sum[60]; int off=0;
            for(int k=0;k<p.n && k<4;k++){
                int pu = pace_sec_to_user(p.sec[k]);
                off += snprintf(sum+off, 60-off, "%s%d:%02d", k?" · ":"", pu/60, pu%60);
            }
            if(p.n>4) snprintf(sum+off,60-off,"  +%d", p.n-4);

            lv_obj_t *card = lv_obj_create(list);
            lv_obj_remove_style_all(card);
            lv_obj_set_size(card, LCD_W-50, 76);
            lv_obj_set_style_bg_color(card, lv_color_hex(COL_CARD), 0);
            lv_obj_set_style_bg_opa(card, LV_OPA_COVER, 0);
            lv_obj_set_style_radius(card, 14, 0);
            lv_obj_set_style_border_color(card, lv_color_hex(ACCENT_CYAN), 0);
            lv_obj_set_style_border_width(card, 2, 0);
            lv_obj_set_style_border_opa(card, 120, 0);
            lv_obj_clear_flag(card, LV_OBJ_FLAG_SCROLLABLE);
            lv_obj_add_flag(card, LV_OBJ_FLAG_CLICKABLE);

            mk_label(card, p.name, &lv_font_montserrat_14, 0xFFFFFF,
                     LV_ALIGN_TOP_LEFT, 14, 8, 1);
            mk_label(card, sum,    &lv_font_montserrat_14, ACCENT_AMBER,
                     LV_ALIGN_BOTTOM_LEFT, 14, -8, 1);

            lv_obj_set_user_data(card, (void*)(intptr_t)i);
            lv_obj_add_event_cb(card, [](lv_event_t *e){
                if(millis()-lastSwipeMs<CLICK_AFTER_SWIPE_MS) return;
                int idx = (int)(intptr_t)lv_obj_get_user_data(
                    (lv_obj_t*)lv_event_get_target(e));
                start_with_preset(g_user_presets[idx]);
            }, LV_EVENT_CLICKED, NULL);

            // long-press → delete
            lv_obj_add_event_cb(card, [](lv_event_t *e){
                int idx = (int)(intptr_t)lv_obj_get_user_data(
                    (lv_obj_t*)lv_event_get_target(e));
                if(idx<0 || idx>=g_user_presets_n) return;
                for(int k=idx;k<g_user_presets_n-1;k++)
                    g_user_presets[k] = g_user_presets[k+1];
                g_user_presets_n--;
                save_user_presets();
                open_xc_saved_list();
            }, LV_EVENT_LONG_PRESSED, NULL);
        }
    }

    mk_label(s,"tap = start  ·  long-press = delete",
             &lv_font_montserrat_12, COL_MUTED, LV_ALIGN_BOTTOM_MID, 0, -70, 1);
    mk_pill(s, 200, 46, COL_CARD, ACCENT_CYAN, LV_SYMBOL_LEFT "  XC MENU",
            ACCENT_CYAN, &lv_font_montserrat_14,
            LV_ALIGN_BOTTOM_MID, 0, -16,
            [](lv_event_t*){ open_xc_menu(); });
    open_app_screen(s);
}

// ----- custom builder: pick km count, then set sec/km per km -----
static int  bld_n      = 4;
static int  bld_idx    = 0;
static int  bld_sec[12]= {210,215,215,210,300,300,300,300,300,300,300,300};
static lv_obj_t *bld_lbl_n = nullptr;
static lv_obj_t *bld_lbl_km = nullptr;
static lv_obj_t *bld_lbl_pace = nullptr;
static lv_obj_t *bld_lbl_summary = nullptr;

static void bld_refresh(){
    char b[28];
    snprintf(b,28,"%d KM", bld_n);
    if(bld_lbl_n) lv_label_set_text(bld_lbl_n, b);
    if(bld_lbl_km){
        snprintf(b,28,"KM %d / %d", bld_idx+1, bld_n);
        lv_label_set_text(bld_lbl_km, b);
    }
    if(bld_lbl_pace){
        int pu = pace_sec_to_user(bld_sec[bld_idx]);
        snprintf(b,28,"%d:%02d %s", pu/60, pu%60, unit_pace());
        lv_label_set_text(bld_lbl_pace, b);
    }
    if(bld_lbl_summary){
        char sum[120]; int off=0;
        for(int k=0;k<bld_n && k<6;k++){
            int pu = pace_sec_to_user(bld_sec[k]);
            off += snprintf(sum+off, 120-off, "%s%d:%02d",
                            k?" · ":"", pu/60, pu%60);
        }
        if(bld_n>6) snprintf(sum+off, 120-off, "  +%d", bld_n-6);
        lv_label_set_text(bld_lbl_summary, sum);
    }
}
static void open_xc_builder_save_screen();

static void open_xc_builder(){
    bld_idx = 0;
    if(bld_n < 1) bld_n = 1; if(bld_n > 12) bld_n = 12;
    lv_obj_t *s=lv_obj_create(NULL);
    lv_obj_set_style_bg_color(s,lv_color_hex(COL_BG),0);
    lv_obj_set_style_bg_opa(s,LV_OPA_COVER,0);
    lv_obj_clear_flag(s,LV_OBJ_FLAG_SCROLLABLE);

    mk_label(s,"BUILD CUSTOM",&lv_font_montserrat_22, ACCENT_AMBER,
             LV_ALIGN_TOP_MID,0,22,4);

    // distance picker row (KM count)
    mk_label(s,"DISTANCE",&lv_font_montserrat_12, COL_MUTED,
             LV_ALIGN_TOP_MID,0,56,2);
    bld_lbl_n = mk_label(s,"4 KM",&lv_font_montserrat_28, 0xFFFFFF,
                         LV_ALIGN_TOP_MID,0,76);
    mk_pill(s,60,40,COL_CARD,ACCENT_AMBER,"-",ACCENT_AMBER,
            &lv_font_montserrat_22, LV_ALIGN_TOP_MID,-110,80,
            [](lv_event_t*){ bld_n = max(1, bld_n-1); if(bld_idx>=bld_n) bld_idx=bld_n-1; bld_refresh(); });
    mk_pill(s,60,40,COL_CARD,ACCENT_AMBER,"+",ACCENT_AMBER,
            &lv_font_montserrat_22, LV_ALIGN_TOP_MID,110,80,
            [](lv_event_t*){ bld_n = min(12,bld_n+1); bld_refresh(); });

    // per-km section
    bld_lbl_km = mk_label(s,"KM 1 / 4",&lv_font_montserrat_18, ACCENT_XC,
                          LV_ALIGN_TOP_MID,0,132,2);
    bld_lbl_pace = mk_label(s,"3:30 / km",&lv_font_montserrat_28, 0xFFFFFF,
                            LV_ALIGN_TOP_MID,0,162);
    mk_pill(s,60,46,COL_CARD,ACCENT_XC,"-5",ACCENT_XC,
            &lv_font_montserrat_18, LV_ALIGN_TOP_MID,-130,170,
            [](lv_event_t*){ bld_sec[bld_idx] = max(150, bld_sec[bld_idx]-5); bld_refresh(); });
    mk_pill(s,60,46,COL_CARD,ACCENT_XC,"+5",ACCENT_XC,
            &lv_font_montserrat_18, LV_ALIGN_TOP_MID,130,170,
            [](lv_event_t*){ bld_sec[bld_idx] = min(900, bld_sec[bld_idx]+5); bld_refresh(); });

    mk_pill(s,90,40,COL_CARD,ACCENT_CYAN,"< PREV",ACCENT_CYAN,
            &lv_font_montserrat_12, LV_ALIGN_TOP_MID,-90,228,
            [](lv_event_t*){ if(bld_idx>0) bld_idx--; bld_refresh(); });
    mk_pill(s,90,40,COL_CARD,ACCENT_CYAN,"NEXT >",ACCENT_CYAN,
            &lv_font_montserrat_12, LV_ALIGN_TOP_MID, 90,228,
            [](lv_event_t*){ if(bld_idx<bld_n-1) bld_idx++; bld_refresh(); });

    bld_lbl_summary = mk_label(s,"",&lv_font_montserrat_14, ACCENT_AMBER,
                               LV_ALIGN_TOP_MID,0,278,1);

    bld_refresh();

    mk_pill(s, 130, 46, COL_CARD, ACCENT_RACE, "SAVE", ACCENT_RACE,
            &lv_font_montserrat_14, LV_ALIGN_BOTTOM_MID, -85, -22,
            [](lv_event_t*){ open_xc_builder_save_screen(); });
    mk_solid_btn(s, 180, 46, ACCENT_XC, "START XC", COL_BG,
                 LV_ALIGN_BOTTOM_MID, 60, -22,
                 [](lv_event_t*){
        WK.xc_plan_active = true;
        WK.xc_plan_n      = bld_n;
        for(int i=0;i<12;i++) WK.xc_plan_sec[i] = bld_sec[i];
        WK.xc_plan_km_done = 0;
        WK.race_target_km  = (float)bld_n;
        WK.target_pace_sec = bld_sec[0];
        open_xc_countdown();
    });
    open_app_screen(s);
}

// quick save: auto-name like "MY PLAN 4K (1)"
static void open_xc_builder_save_screen(){
    if(g_user_presets_n >= MAX_USER_PRESETS){
        // overwrite last slot
        g_user_presets_n = MAX_USER_PRESETS;
    }
    int slot = (g_user_presets_n < MAX_USER_PRESETS) ? g_user_presets_n
                                                     : MAX_USER_PRESETS - 1;
    XcPreset &p = g_user_presets[slot];
    snprintf(p.name, 28, "MY PLAN %dK #%d", bld_n, slot+1);
    p.n = bld_n;
    for(int i=0;i<12;i++) p.sec[i] = bld_sec[i];
    p.builtin = false;
    if(slot == g_user_presets_n) g_user_presets_n++;
    save_user_presets();

    // toast screen
    lv_obj_t *s=lv_obj_create(NULL);
    lv_obj_set_style_bg_color(s,lv_color_hex(COL_BG),0);
    lv_obj_set_style_bg_opa(s,LV_OPA_COVER,0);
    lv_obj_clear_flag(s,LV_OBJ_FLAG_SCROLLABLE);

    mk_label(s,"SAVED",&lv_font_montserrat_28, ACCENT_SPORT,
             LV_ALIGN_CENTER,0,-30,3);
    mk_label(s,p.name,&lv_font_montserrat_18, 0xFFFFFF,
             LV_ALIGN_CENTER,0,10,2);
    mk_label(s,"open MY SAVED PLANS to rename later",
             &lv_font_montserrat_12, COL_MUTED, LV_ALIGN_CENTER,0,50,1);

    mk_pill(s, 200, 46, COL_CARD, ACCENT_CYAN, "BACK", ACCENT_CYAN,
            &lv_font_montserrat_14, LV_ALIGN_BOTTOM_MID, 0, -22,
            [](lv_event_t*){ open_xc_builder(); });
    open_app_screen(s);
}

static void start_xc_orig_unused(){
    (void)0;  // v4: superseded by start_xc() → open_xc_menu(); kept as no-op stub
}

// =====================================================================
//  Free Session picker (RUN/WALK/CYCLE/HIIT — preserves v1 behaviour)
// =====================================================================
static void start_free(Sport sp){
    if(workout_active()){ resume_session(); return; }
    WK=Workout();
    WK.sport = sp; WK.mode = M_FREE; WK.target_pace_sec=SPORTS[sp].default_pace_sec;
    if(sp == SP_RUN){
        open_pace_picker("FREE RUN", ACCENT_SPORT, "START RUN");
    } else {
        start_active_now();
    }
}
static void open_free_picker(){
    lv_obj_t *s=lv_obj_create(NULL);
    lv_obj_set_style_bg_color(s,lv_color_hex(COL_BG),0);
    lv_obj_set_style_bg_opa(s,LV_OPA_COVER,0);
    lv_obj_clear_flag(s,LV_OBJ_FLAG_SCROLLABLE);

    mk_label(s,"FREE SESSION",&lv_font_montserrat_22, ACCENT_SPORT,
             LV_ALIGN_TOP_MID,0,26,4);
    mk_label(s,"untimed, no targets",&lv_font_montserrat_12, COL_MUTED,
             LV_ALIGN_TOP_MID,0,60,1);

    lv_obj_t *list=lv_obj_create(s); lv_obj_remove_style_all(list);
    lv_obj_set_size(list, LCD_W-50, LCD_H-160);
    lv_obj_align(list,LV_ALIGN_CENTER,0,30);
    lv_obj_set_flex_flow(list,LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_row(list,12,0);
    lv_obj_set_style_pad_all(list,8,0);
    lv_obj_set_scrollbar_mode(list,LV_SCROLLBAR_MODE_OFF);
    lv_obj_set_scroll_dir(list,LV_DIR_VER);

    mk_card(list, SPORTS[SP_RUN].color,  SPORTS[SP_RUN].letter,
            "RUN",   "real-time pace + zones",
            [](lv_event_t*){ if(millis()-lastSwipeMs<CLICK_AFTER_SWIPE_MS)return; start_free(SP_RUN); });
    mk_card(list, SPORTS[SP_WALK].color, SPORTS[SP_WALK].letter,
            "WALK",  "casual cadence",
            [](lv_event_t*){ if(millis()-lastSwipeMs<CLICK_AFTER_SWIPE_MS)return; start_free(SP_WALK); });
    mk_card(list, SPORTS[SP_CYCLE].color,SPORTS[SP_CYCLE].letter,
            "CYCLE", "timer + estimated calories",
            [](lv_event_t*){ if(millis()-lastSwipeMs<CLICK_AFTER_SWIPE_MS)return; start_free(SP_CYCLE); });
    mk_card(list, SPORTS[SP_HIIT].color, SPORTS[SP_HIIT].letter,
            "HIIT",  "interval timer",
            [](lv_event_t*){ if(millis()-lastSwipeMs<CLICK_AFTER_SWIPE_MS)return; start_free(SP_HIIT); });

    open_app_screen(s);
}

// =====================================================================
//  Stats screen
// =====================================================================
static void open_stats(){
    lv_obj_t *s=lv_obj_create(NULL);
    lv_obj_set_style_bg_color(s,lv_color_hex(COL_BG),0);
    lv_obj_set_style_bg_opa(s,LV_OPA_COVER,0);
    lv_obj_clear_flag(s,LV_OBJ_FLAG_SCROLLABLE);

    mk_label(s,"HUNTER STATS",&lv_font_montserrat_22, ACCENT_SPORT,
             LV_ALIGN_TOP_MID,0,40,3);

    char b[64];
    snprintf(b,64,"LEVEL %d", P.level);
    mk_label(s,b,&lv_font_montserrat_48, 0xFFFFFF, LV_ALIGN_TOP_MID,0,90);

    snprintf(b,64,"%d / %d XP",P.xp,xp_for_level(P.level));
    mk_label(s,b,&lv_font_montserrat_16, ACCENT_CYAN, LV_ALIGN_TOP_MID,0,160);

    lv_obj_t *xb=lv_bar_create(s);
    lv_obj_set_size(xb,300,8); lv_obj_align(xb,LV_ALIGN_TOP_MID,0,190);
    lv_obj_set_style_bg_color(xb,lv_color_hex(COL_BORDER),LV_PART_MAIN);
    lv_obj_set_style_bg_color(xb,lv_color_hex(ACCENT_SPORT),LV_PART_INDICATOR);
    lv_obj_set_style_radius(xb,4,LV_PART_MAIN);
    lv_obj_set_style_radius(xb,4,LV_PART_INDICATOR);
    lv_bar_set_range(xb,0,xp_for_level(P.level));
    lv_bar_set_value(xb,P.xp,LV_ANIM_OFF);

    snprintf(b,64,"%.2f %s total", to_user_dist(P.total_km), unit_dist());
    mk_label(s,b,&lv_font_montserrat_18, COL_MUTED3, LV_ALIGN_TOP_MID,0,215);

    snprintf(b,64,"%d:%02d:%02d total time",
             P.total_sec/3600,(P.total_sec/60)%60,P.total_sec%60);
    mk_label(s,b,&lv_font_montserrat_14, COL_MUTED2, LV_ALIGN_TOP_MID,0,250);

    snprintf(b,64,"STREAK %d days",P.streak);
    mk_label(s,b,&lv_font_montserrat_18, ACCENT_AMBER, LV_ALIGN_TOP_MID,0,280,2);

    snprintf(b,64,"WEEK %.1f / %d %s",
             to_user_dist(S.weekly_done_km),
             (int)to_user_dist(S.weekly_goal_km), unit_dist());
    mk_label(s,b,&lv_font_montserrat_14, ACCENT_SPORT, LV_ALIGN_TOP_MID,0,315,2);

    // v3: today's steps + 7-day mini bar chart
    snprintf(b,64,"TODAY  %d / %d steps", S.today_steps, S.daily_step_goal);
    mk_label(s,b,&lv_font_montserrat_14, ACCENT_CYAN, LV_ALIGN_TOP_MID,0,340,2);
    // 7-day bars (today highlighted on the right, cyan)
    int bx0 = (LCD_W-180)/2;
    int by  = 360;
    int peak = 1;
    for(int i=0;i<7;i++) if(S.step_hist[i]>peak) peak=S.step_hist[i];
    if(S.today_steps>peak) peak=S.today_steps;
    for(int i=0;i<8;i++){
        int val = (i<7) ? S.step_hist[i] : S.today_steps;
        int h = peak>0 ? (val*22)/peak : 0;
        if(h<2 && val>0) h=2;
        lv_obj_t *bar = lv_obj_create(s); lv_obj_remove_style_all(bar);
        lv_obj_set_size(bar, 14, h>0?h:1);
        lv_obj_set_pos(bar, bx0 + i*22, by + (24-h));
        lv_obj_set_style_bg_color(bar,
            lv_color_hex(i==7?ACCENT_CYAN:COL_MUTED2), 0);
        lv_obj_set_style_bg_opa(bar, i==7?LV_OPA_COVER:160, 0);
        lv_obj_set_style_radius(bar, 2, 0);
    }

    // v3: achievements row (8 dots, lit if unlocked) - placed above HOME pill
    int abx0 = (LCD_W-8*32)/2;
    int aby  = 395;
    for(int i=0;i<ACH__N;i++){
        bool got = (S.ach_unlocked & (1u<<i))!=0;
        lv_obj_t *dot = lv_obj_create(s); lv_obj_remove_style_all(dot);
        lv_obj_set_size(dot, 26,26);
        lv_obj_set_pos(dot, abx0+i*32, aby);
        lv_obj_set_style_radius(dot,13,0);
        lv_obj_set_style_bg_color(dot, lv_color_hex(got?ACH[i].color:0x111111),0);
        lv_obj_set_style_bg_opa(dot, LV_OPA_COVER,0);
        lv_obj_set_style_border_color(dot, lv_color_hex(got?ACH[i].color:COL_BORDER),0);
        lv_obj_set_style_border_width(dot,1,0);
        lv_obj_t *l = lv_label_create(dot); lv_label_set_text(l, ACH[i].icon);
        lv_obj_set_style_text_color(l, lv_color_hex(got?COL_BG:COL_MUTED),0);
        lv_obj_set_style_text_font(l, &lv_font_montserrat_12,0); lv_obj_center(l);
    }

    mk_pill(s, 220, 50, COL_CARD, ACCENT_CYAN, LV_SYMBOL_LEFT "  HOME",
            ACCENT_CYAN, &lv_font_montserrat_16,
            LV_ALIGN_BOTTOM_MID, 0, -22,
            [](lv_event_t*){ open_home(); });
    open_app_screen(s);
}

// =====================================================================
//  Settings screen
// =====================================================================
static lv_obj_t *set_unit_lbl=nullptr,*set_wt_lbl=nullptr,*set_goal_lbl=nullptr,*set_lap_lbl=nullptr;
static lv_obj_t *set_strxc_lbl=nullptr,*set_xcband_lbl=nullptr,*set_xcao_lbl=nullptr;
// Companion link row (watch_ble.h).  Pointer is cleared when the screen goes.
static lv_obj_t *set_comp_lbl=nullptr;
static lv_obj_t *set_ble_lbl=nullptr;
static char set_comp_last[64]="";
static void comp_set_refresh(bool force=false){
    if(set_ble_lbl) lv_label_set_text(set_ble_lbl, wb_is_on() ? "ON" : "OFF");
    if(!set_comp_lbl) return;
    char b[64];
    const char *st = wb_connected() ? "connected" : (wb_is_on() ? "not connected" : "Bluetooth off");
    snprintf(b,sizeof(b),"BT name: %s | %s", wb_name(), st);
    if(force || strcmp(b, set_comp_last)!=0){
        strncpy(set_comp_last, b, sizeof(set_comp_last)-1);
        set_comp_last[sizeof(set_comp_last)-1]=0;
        lv_label_set_text(set_comp_lbl,b);
    }
}
static void set_refresh(){
    char b[28];
    lv_label_set_text(set_unit_lbl, S.use_miles ? "MILES" : "KILOMETRES");
    snprintf(b,28,"%d kg", S.weight_kg);              lv_label_set_text(set_wt_lbl,  b);
    snprintf(b,28,"%d %s/wk",
             (int)to_user_dist(S.weekly_goal_km), unit_dist());
    lv_label_set_text(set_goal_lbl,b);
    snprintf(b,28,"%d m", S.auto_lap_m);              lv_label_set_text(set_lap_lbl, b);
    if(set_strxc_lbl){
        snprintf(b,28,"x %.2f", S.stride_cal_xc);
        lv_label_set_text(set_strxc_lbl, b);
    }
    if(set_xcband_lbl){
        snprintf(b,28,"+/- %d s", S.xc_alert_band);
        lv_label_set_text(set_xcband_lbl, b);
    }
    if(set_xcao_lbl){
        lv_label_set_text(set_xcao_lbl, S.xc_alerts_on ? "ON" : "OFF");
    }
}
static void open_settings(){
    lv_obj_t *s=lv_obj_create(NULL);
    lv_obj_set_style_bg_color(s,lv_color_hex(COL_BG),0);
    lv_obj_set_style_bg_opa(s,LV_OPA_COVER,0);
    lv_obj_clear_flag(s,LV_OBJ_FLAG_SCROLLABLE);

    mk_label(s,"SETTINGS",&lv_font_montserrat_22, ACCENT_CYAN,
             LV_ALIGN_TOP_MID,0,16,4);

    // v4: scrollable container so we can add new rows without crowding
    lv_obj_t *cont = lv_obj_create(s);
    lv_obj_remove_style_all(cont);
    lv_obj_set_size(cont, LCD_W-20, LCD_H-130);
    lv_obj_align(cont, LV_ALIGN_TOP_MID, 0, 50);
    lv_obj_set_scroll_dir(cont, LV_DIR_VER);
    lv_obj_set_scrollbar_mode(cont, LV_SCROLLBAR_MODE_OFF);
    lv_obj_clear_flag(cont, LV_OBJ_FLAG_SCROLL_ELASTIC);

    auto row = [&](int y, const char *name, uint32_t accent,
                   lv_event_cb_t cb_minus, lv_event_cb_t cb_plus,
                   lv_obj_t **lbl_out){
        mk_label(cont,name,&lv_font_montserrat_14, COL_MUTED,
                 LV_ALIGN_TOP_LEFT,30,y,2);
        *lbl_out = mk_label(cont,"-",&lv_font_montserrat_18, 0xFFFFFF,
                            LV_ALIGN_TOP_MID,0,y);
        mk_pill(cont,52,38,COL_CARD,accent,"-",accent,
                &lv_font_montserrat_18, LV_ALIGN_TOP_RIGHT,-90,y-8, cb_minus);
        mk_pill(cont,52,38,COL_CARD,accent,"+",accent,
                &lv_font_montserrat_18, LV_ALIGN_TOP_RIGHT,-30,y-8, cb_plus);
    };

    row(20,  "UNITS",     ACCENT_CYAN,
        [](lv_event_t*){ S.use_miles=!S.use_miles; save_settings(); set_refresh(); },
        [](lv_event_t*){ S.use_miles=!S.use_miles; save_settings(); set_refresh(); },
        &set_unit_lbl);
    row(78, "WEIGHT",    ACCENT_SPORT,
        [](lv_event_t*){ S.weight_kg=max(30, S.weight_kg-1); save_settings(); set_refresh(); },
        [](lv_event_t*){ S.weight_kg=min(200,S.weight_kg+1); save_settings(); set_refresh(); },
        &set_wt_lbl);
    row(136, "WEEKLY GOAL", ACCENT_TRAIN,
        [](lv_event_t*){ S.weekly_goal_km=max(1, S.weekly_goal_km-1); save_settings(); set_refresh(); },
        [](lv_event_t*){ S.weekly_goal_km=min(500,S.weekly_goal_km+1); save_settings(); set_refresh(); },
        &set_goal_lbl);
    row(194, "AUTO LAP",  ACCENT_AMBER,
        [](lv_event_t*){ S.auto_lap_m=max(0,   S.auto_lap_m-100); save_settings(); set_refresh(); },
        [](lv_event_t*){ S.auto_lap_m=min(5000,S.auto_lap_m+100); save_settings(); set_refresh(); },
        &set_lap_lbl);
    // v4: XC-specific rows
    row(252, "XC STRIDE CAL", ACCENT_XC,
        [](lv_event_t*){ S.stride_cal_xc = max(0.60f, S.stride_cal_xc - 0.05f); save_settings(); set_refresh(); },
        [](lv_event_t*){ S.stride_cal_xc = min(2.50f, S.stride_cal_xc + 0.05f); save_settings(); set_refresh(); },
        &set_strxc_lbl);
    row(310, "XC ALERT BAND", ACCENT_XC,
        [](lv_event_t*){ S.xc_alert_band = max(2,  S.xc_alert_band - 1); save_settings(); set_refresh(); },
        [](lv_event_t*){ S.xc_alert_band = min(30, S.xc_alert_band + 1); save_settings(); set_refresh(); },
        &set_xcband_lbl);
    row(368, "XC ALERTS", ACCENT_XC,
        [](lv_event_t*){ S.xc_alerts_on = !S.xc_alerts_on; save_settings(); set_refresh(); },
        [](lv_event_t*){ S.xc_alerts_on = !S.xc_alerts_on; save_settings(); set_refresh(); },
        &set_xcao_lbl);
    // Companion link: Bluetooth on/off (off at boot), name + status, Forget.
    lv_obj_t *ble_lbl = nullptr;
    row(426, "BLUETOOTH", ACCENT_CYAN,
        [](lv_event_t*){ wb_request(!wb_is_on()); comp_set_refresh(true); },
        [](lv_event_t*){ wb_request(!wb_is_on()); comp_set_refresh(true); },
        &ble_lbl);
    mk_label(cont,"COMPANION",&lv_font_montserrat_14, COL_MUTED,
             LV_ALIGN_TOP_LEFT,30,492,2);
    lv_obj_t *comp_lbl = mk_label(cont,"", &lv_font_montserrat_12, COL_MUTED2,
                                  LV_ALIGN_TOP_LEFT,30,516,0);
    mk_pill(cont,86,38,COL_CARD,ACCENT_CYAN,"FORGET",ACCENT_CYAN,
            &lv_font_montserrat_14, LV_ALIGN_TOP_RIGHT,-30,484,
            [](lv_event_t*){ wb_forget(); comp_set_refresh(true); });
    set_refresh();

    mk_pill(s, 220, 50, COL_CARD, ACCENT_CYAN, LV_SYMBOL_LEFT "  HOME",
            ACCENT_CYAN, &lv_font_montserrat_16,
            LV_ALIGN_BOTTOM_MID, 0, -22,
            [](lv_event_t*){ open_home(); });
    open_app_screen(s);
    g_transient_name = "Settings";
    set_comp_lbl = comp_lbl;      // set after open_app_screen cleared any old pointer
    set_ble_lbl  = ble_lbl;
    set_comp_last[0] = 0;
    comp_set_refresh(true);
}

// =====================================================================
//  Multi-Sport tools: manual events/scores and experimental wrist motion
// =====================================================================
struct AthleticsEvent {
    const char *name;
    uint8_t group;
    float metres;
    const char *result_unit; // seconds for timed events; entered m/points otherwise
    bool timed;
};
static const char *ATH_GROUPS[]={"SPRINTS","DISTANCE","HURDLES / STEEPLE","RELAYS","JUMPS","THROWS","COMBINED","ROAD / XC / WALK"};
static const AthleticsEvent ATH_EVENTS[]={
    {"50 m",0,50,"s",true},{"60 m",0,60,"s",true},{"70 m",0,70,"s",true},
    {"80 m",0,80,"s",true},{"100 m",0,100,"s",true},{"150 m",0,150,"s",true},
    {"200 m",0,200,"s",true},{"300 m",0,300,"s",true},{"400 m",0,400,"s",true},
    {"600 m",1,600,"s",true},{"800 m",1,800,"s",true},{"1000 m",1,1000,"s",true},
    {"1500 m",1,1500,"s",true},{"Mile",1,1609.344f,"s",true},{"3000 m",1,3000,"s",true},
    {"5000 m",1,5000,"s",true},{"10000 m",1,10000,"s",true},
    {"60 m hurdles",2,60,"s",true},{"80 m hurdles",2,80,"s",true},{"90 m hurdles",2,90,"s",true},
    {"100 m hurdles",2,100,"s",true},{"110 m hurdles",2,110,"s",true},
    {"200 m hurdles",2,200,"s",true},{"300 m hurdles",2,300,"s",true},{"400 m hurdles",2,400,"s",true},
    {"2000 m steeplechase",2,2000,"s",true},{"3000 m steeplechase",2,3000,"s",true},
    {"4 x 100 m relay",3,400,"s",true},{"4 x 200 m relay",3,800,"s",true},
    {"4 x 400 m relay",3,1600,"s",true},{"4 x 800 m relay",3,3200,"s",true},
    {"Mixed 4 x 400 m",3,1600,"s",true},{"Distance medley",3,4000,"s",true},
    {"Long jump",4,0,"m",false},{"Triple jump",4,0,"m",false},
    {"High jump",4,0,"m",false},{"Pole vault",4,0,"m",false},
    {"Shot put",5,0,"m",false},{"Discus",5,0,"m",false},
    {"Javelin",5,0,"m",false},{"Hammer",5,0,"m",false},
    {"Pentathlon total",6,0,"points",false},{"Heptathlon total",6,0,"points",false},
    {"Decathlon total",6,0,"points",false},
    {"5 km road",7,5000,"s",true},{"10 km road",7,10000,"s",true},
    {"Half marathon",7,21097.5f,"s",true},{"Marathon",7,42195,"s",true},
    {"2 km cross-country",7,2000,"s",true},{"3 km cross-country",7,3000,"s",true},
    {"5 km cross-country",7,5000,"s",true},{"1500 m race walk",7,1500,"s",true},
    {"3000 m race walk",7,3000,"s",true},{"5000 m race walk",7,5000,"s",true}
};
static const int ATH_EVENT_COUNT=sizeof(ATH_EVENTS)/sizeof(ATH_EVENTS[0]);
static int g_ath_group=0, g_ath_event=0;
static Sport g_selected_sport=SP_SOCCER;
static const char *BB_DRILLS[]={"Free throws","Mid-range","Three-pointers","Layups","Mixed shooting"};
static int g_bb_drill=0, g_score_step=1;
static String g_plus_notice;

struct MotionData {
    float ax=0,ay=0,az=0,gx=0,gy=0,gz=0;
    float magnitude_g=0, rotation_dps=0, peak_g=0, peak_dps=0;
    uint32_t last_ms=0;
    bool valid=false, gyro_valid=false, clipped=false;
};
static MotionData MOT;
struct MotionCapture {
    int state=0; // 0 idle, 1 ready, 2 recording, 3 complete, 4 failed
    uint32_t phase_ms=0, generation=0;
    int samples=0;
    float peak_g=0, peak_dps=0, sum_rotation_sq=0, rms_dps=0;
    bool clipped=false;
};
static MotionCapture CAP;
static bool motion_capture_busy(){ return CAP.state==1 || CAP.state==2; }
struct MotionReference { float peak_g=0, peak_dps=0, rms_dps=0; int count=0; };
static MotionReference REF;
static uint32_t g_reference_generation=0;
static float kinetic_energy_j(float mass_kg, float speed_ms){ return 0.5f*mass_kg*speed_ms*speed_ms; }
static int motion_match_score(){
    if(CAP.state!=3 || REF.count==0 || CAP.clipped) return -1;
    float error=(fabsf(CAP.peak_g-REF.peak_g)/max(0.25f,REF.peak_g)+
                 fabsf(CAP.peak_dps-REF.peak_dps)/max(20.0f,REF.peak_dps)+
                 fabsf(CAP.rms_dps-REF.rms_dps)/max(10.0f,REF.rms_dps))/3.0f;
    return max(0,min(100,(int)lroundf(100*(1-error))));
}
static void motion_sample(float ax,float ay,float az,float gx,float gy,float gz,bool gyro_ok){
    if(!isfinite(ax)||!isfinite(ay)||!isfinite(az)) return;
    gyro_ok=gyro_ok && isfinite(gx) && isfinite(gy) && isfinite(gz);
    MOT.ax=ax; MOT.ay=ay; MOT.az=az; MOT.gx=gx; MOT.gy=gy; MOT.gz=gz;
    MOT.magnitude_g=sqrtf(ax*ax+ay*ay+az*az);
    MOT.rotation_dps=gyro_ok?sqrtf(gx*gx+gy*gy+gz*gz):0;
    MOT.last_ms=millis(); MOT.valid=true; MOT.gyro_valid=gyro_ok;
    bool clip=fabsf(ax)>7.9f || fabsf(ay)>7.9f || fabsf(az)>7.9f ||
              (gyro_ok && (fabsf(gx)>1010 || fabsf(gy)>1010 || fabsf(gz)>1010));
    MOT.clipped=MOT.clipped||clip;
    MOT.peak_g=max(MOT.peak_g,MOT.magnitude_g); MOT.peak_dps=max(MOT.peak_dps,MOT.rotation_dps);
    if(CAP.state==2 && millis()-CAP.phase_ms<2000U && gyro_ok){
        CAP.samples++; CAP.peak_g=max(CAP.peak_g,MOT.magnitude_g);
        CAP.peak_dps=max(CAP.peak_dps,MOT.rotation_dps);
        CAP.sum_rotation_sq+=MOT.rotation_dps*MOT.rotation_dps;
        CAP.clipped=CAP.clipped||clip;
    }
}
static void motion_capture_tick(){
    uint32_t now=millis();
    if(CAP.state==1 && now-CAP.phase_ms>=1500U){
        CAP.state=2; CAP.phase_ms=now;
    } else if(CAP.state==2 && now-CAP.phase_ms>=2000U){
        CAP.state=(CAP.samples>=30)?3:4;
        if(CAP.samples>0) CAP.rms_dps=sqrtf(CAP.sum_rotation_sq/CAP.samples);
        lastTouchMs=now;
    }
}
static void arm_motion_capture(){
    if(CAP.state==1 || CAP.state==2) return;
    if(!g_has_imu){ g_plus_notice="Motion sensor unavailable"; return; }
    uint32_t generation=CAP.generation+1;
    CAP=MotionCapture(); CAP.generation=generation; CAP.state=1; CAP.phase_ms=millis();
    g_plus_notice="Ready: move after the countdown";
}
static void load_motion_reference(){
    Preferences p; if(!p.begin("sportmotion",true)) return;
    REF.count=p.getInt("n",0); REF.peak_g=p.getFloat("a",0);
    REF.peak_dps=p.getFloat("r",0); REF.rms_dps=p.getFloat("rms",0); p.end();
    if(REF.count<0 || REF.count>20 || !isfinite(REF.peak_g) || REF.peak_g<=0 ||
       !isfinite(REF.peak_dps) || REF.peak_dps<0 || !isfinite(REF.rms_dps) || REF.rms_dps<0) REF=MotionReference();
}
static void add_motion_reference(){
    if(CAP.state!=3 || CAP.clipped){ g_plus_notice="Record a complete, unclipped motion first"; return; }
    if(g_reference_generation==CAP.generation){ g_plus_notice="This capture is already in the reference"; return; }
    if(REF.count>=20){ g_plus_notice="Reference full: reset to start a new set"; return; }
    int n=REF.count;
    REF.peak_g=(REF.peak_g*n+CAP.peak_g)/(n+1);
    REF.peak_dps=(REF.peak_dps*n+CAP.peak_dps)/(n+1);
    REF.rms_dps=(REF.rms_dps*n+CAP.rms_dps)/(n+1); REF.count++;
    Preferences p;
    bool ok=p.begin("sportmotion",false);
    if(ok){
        ok=p.putFloat("a",REF.peak_g)==4 && p.putFloat("r",REF.peak_dps)==4 &&
           p.putFloat("rms",REF.rms_dps)==4 && p.putInt("n",REF.count)==4;
        p.end();
    }
    g_reference_generation=CAP.generation;
    g_plus_notice=ok?"Reference saved":"Reference active; persistent save failed";
}
static void reset_motion_reference(){
    REF=MotionReference(); g_reference_generation=0;
    Preferences p; bool ok=p.begin("sportmotion",false);
    if(ok){ ok=p.clear(); p.end(); }
    g_plus_notice=ok?"Reference cleared":"Reference cleared in RAM; save failed";
}
static bool save_motion_capture(){
    if(CAP.state!=3) return false;
    String path=allocate_csv_path("motion"); if(path.length()==0) return false;
    File f=SD_MMC.open(path.c_str(),FILE_WRITE); if(!f) return false;
    f.println("# Wrist sample summary; raw acceleration includes gravity; not ball energy or form assessment");
    f.printf("samples,%d\npeak_raw_g,%.4f\npeak_rotation_dps,%.3f\nrms_rotation_dps,%.3f\nclipped,%d\n",
             CAP.samples,CAP.peak_g,CAP.peak_dps,CAP.rms_dps,CAP.clipped);
    f.printf("entered_mass_kg,%.4f\nentered_speed_ms,%.4f\ncalculated_energy_j,%.4f\n",
             S.lab_mass_kg,S.lab_speed_ms,kinetic_energy_j(S.lab_mass_kg,S.lab_speed_ms));
    f.printf("experimental_reference_match,%d\n",motion_match_score());
    f.flush(); bool ok=f.getWriteError()==0; f.close(); return ok;
}

// Compact scrollable pages keep controls readable on the 410 x 502 display.
enum PlusPage : uint8_t { PLUS_NONE,PLUS_LIST,PLUS_SESSION,PLUS_ATH,PLUS_BASKET,PLUS_MOTION,PLUS_NUMBER,PLUS_CONFIRM };
static PlusPage g_plus_page=PLUS_NONE;
static lv_obj_t *plus_a=nullptr,*plus_b=nullptr,*plus_c=nullptr,*plus_d=nullptr,*plus_e=nullptr;
static lv_obj_t *plus_input=nullptr;
static lv_obj_t *plus_page(const char *title,const char *subtitle,PlusPage kind){
    g_plus_root=lv_obj_create(NULL); g_plus_page=kind;
    plus_a=plus_b=plus_c=plus_d=plus_e=nullptr;
    lv_obj_set_style_bg_color(g_plus_root,lv_color_hex(COL_BG),0);
    lv_obj_set_style_bg_opa(g_plus_root,LV_OPA_COVER,0);
    lv_obj_clear_flag(g_plus_root,LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_t *t=mk_label(g_plus_root,title,&lv_font_montserrat_22,ACCENT_SPORT,LV_ALIGN_TOP_MID,0,18,1);
    lv_obj_set_width(t,350); lv_obj_set_style_text_align(t,LV_TEXT_ALIGN_CENTER,0);
    lv_obj_t *sub=mk_label(g_plus_root,subtitle,&lv_font_montserrat_12,COL_MUTED3,LV_ALIGN_TOP_MID,0,52);
    lv_obj_set_width(sub,350); lv_obj_set_style_text_align(sub,LV_TEXT_ALIGN_CENTER,0);
    lv_obj_t *body=lv_obj_create(g_plus_root); lv_obj_remove_style_all(body);
    lv_obj_set_size(body,360,325); lv_obj_align(body,LV_ALIGN_TOP_MID,0,90);
    lv_obj_set_flex_flow(body,LV_FLEX_FLOW_COLUMN); lv_obj_set_style_pad_row(body,12,0);
    lv_obj_set_scroll_dir(body,LV_DIR_VER); lv_obj_set_scrollbar_mode(body,LV_SCROLLBAR_MODE_AUTO);
    lv_obj_clear_flag(body,LV_OBJ_FLAG_SCROLL_ELASTIC);
    return body;
}
static lv_obj_t *plus_text(lv_obj_t *parent,const char *text,uint32_t color=0xFFFFFF){
    lv_obj_t *l=lv_label_create(parent); lv_label_set_text(l,text);
    lv_obj_set_width(l,LV_PCT(100)); lv_label_set_long_mode(l,LV_LABEL_LONG_WRAP);
    lv_obj_set_style_text_font(l,&lv_font_montserrat_18,0); lv_obj_set_style_text_color(l,lv_color_hex(color),0);
    return l;
}
static lv_obj_t *plus_button(lv_obj_t *parent,const char *text,lv_event_cb_t cb,intptr_t data=0){
    lv_obj_t *b=lv_btn_create(parent); lv_obj_set_size(b,LV_PCT(100),48);
    lv_obj_set_style_bg_color(b,lv_color_hex(COL_CARD),0); lv_obj_set_style_radius(b,14,0);
    lv_obj_set_style_border_width(b,1,0); lv_obj_set_style_border_color(b,lv_color_hex(COL_BORDER),0);
    lv_obj_t *l=lv_label_create(b); lv_label_set_text(l,text); lv_obj_center(l);
    lv_obj_set_width(l,LV_PCT(100)); lv_obj_set_style_text_align(l,LV_TEXT_ALIGN_CENTER,0);
    lv_obj_set_style_text_font(l,&lv_font_montserrat_16,0);
    lv_obj_add_event_cb(b,cb,LV_EVENT_CLICKED,(void*)data); return b;
}
static void plus_show(lv_event_cb_t back){
    mk_pill(g_plus_root,166,48,COL_CARD,ACCENT_CYAN,"BACK",ACCENT_CYAN,
            &lv_font_montserrat_16,LV_ALIGN_BOTTOM_MID,-89,-24,back);
    mk_pill(g_plus_root,166,48,COL_CARD,ACCENT_SPORT,"HOME",ACCENT_SPORT,
            &lv_font_montserrat_16,LV_ALIGN_BOTTOM_MID,89,-24,[](lv_event_t*){open_home();});
    open_app_screen(g_plus_root);
}
static void open_sport_detail();
static void open_team_session();
static void open_ath_event();
static void open_ath_event_list();
static void finish_plus_confirm();
static void open_number_input(int target);
static void plus_begin(Sport sport,int event_index=-1){
    if(workout_active()){ resume_session(); return; }
    WK=Workout(); WK.sport=sport; EX=SessionExtras();
    if(event_index>=0 && event_index<ATH_EVENT_COUNT){
        EX.event_index=event_index; snprintf(EX.event_name,sizeof(EX.event_name),"%s",ATH_EVENTS[event_index].name);
        snprintf(EX.result_unit,sizeof(EX.result_unit),"%s",ATH_EVENTS[event_index].result_unit);
    } else if(sport==SP_BASKETBALL) snprintf(EX.event_name,sizeof(EX.event_name),"%s",BB_DRILLS[g_bb_drill]);
    begin_workout_model(); g_plus_notice="";
    resume_session();
}
static void resume_session(){
    if(!workout_active()){ open_sports_hub(); return; }
    if(WK.sport==SP_BASKETBALL) open_basketball();
    else if(WK.sport==SP_TRACK || WK.sport==SP_FIELD){ g_ath_event=EX.event_index; open_ath_event(); }
    else if(WK.sport>=SP_SOCCER) open_team_session();
    else open_workout_active();
}
static void open_sports_hub(){
    lv_obj_t *b=plus_page("SPORTS LIBRARY","Choose your sport and its training tools",PLUS_LIST);
    if(workout_active()) plus_button(b,"RESUME CURRENT SESSION",[](lv_event_t*){resume_session();});
    plus_button(b,"ATHLETICS - EVENT LIBRARY",[](lv_event_t*){open_athletics();});
    plus_button(b,"BASKETBALL - SHOOTING PRACTICE",[](lv_event_t*){open_basketball();});
    plus_button(b,"RUN / WALK / CYCLE / HIIT",[](lv_event_t*){
        if(workout_active()) resume_session(); else open_free_picker();
    });
    plus_button(b,"CROSS-COUNTRY TRAINING",[](lv_event_t*){start_xc();});
    for(int i=SP_SOCCER;i<=SP_HIKING;i++){
        if(i==SP_BASKETBALL) continue;
        plus_button(b,SPORTS[i].name,[](lv_event_t *e){
            g_selected_sport=(Sport)(intptr_t)lv_event_get_user_data(e); open_sport_detail();
        },i);
    }
    plus_show([](lv_event_t*){open_home();});
}
static void open_sport_detail(){
    lv_obj_t *b=plus_page(SPORTS[g_selected_sport].name,"Training timer and manual practice scores",PLUS_LIST);
    plus_text(b,g_selected_sport==SP_HIKING?"Hiking also estimates distance from steps and stride.":
                 "Record elapsed time and scores or drill repetitions. Points are entered manually.");
    plus_text(b,"Pause excludes rest from session time. Results save to SD, including without clock sync.",COL_MUTED3);
    plus_button(b,workout_active()?"RESUME CURRENT SESSION":"START SESSION",[](lv_event_t*){plus_begin(g_selected_sport);});
    plus_show([](lv_event_t*){open_sports_hub();});
}
static void adjust_score(int who,int direction){
    if(!WK.active) return;
    int &score=(who==0)?EX.score_a:EX.score_b;
    score=max(0,min(999,score+direction*g_score_step));
}
static void open_team_session(){
    lv_obj_t *b=plus_page(SPORTS[WK.sport].name,"Manual score / drill tracker",PLUS_SESSION);
    plus_a=plus_text(b,"TIME",ACCENT_CYAN); plus_b=plus_text(b,"SCORE"); plus_c=plus_text(b,"");
    plus_button(b,"YOUR SCORE +",[](lv_event_t*){adjust_score(0,1);});
    plus_button(b,"YOUR SCORE -",[](lv_event_t*){adjust_score(0,-1);});
    plus_button(b,"OTHER SCORE +",[](lv_event_t*){adjust_score(1,1);});
    plus_button(b,"OTHER SCORE -",[](lv_event_t*){adjust_score(1,-1);});
    plus_button(b,"CHANGE POINT INCREMENT",[](lv_event_t*){g_score_step=g_score_step==1?2:g_score_step==2?3:g_score_step==3?6:1;});
    plus_button(b,"PAUSE / RESUME",[](lv_event_t*){workout_toggle_pause();});
    plus_button(b,"FINISH AND SAVE",[](lv_event_t*){finish_plus_confirm();});
    plus_show([](lv_event_t*){open_sports_hub();});
}
static void open_athletics(){
    lv_obj_t *b=plus_page("ATHLETICS","Track timing, field attempts and entered totals",PLUS_LIST);
    if(workout_active()) plus_button(b,"RESUME CURRENT SESSION",[](lv_event_t*){resume_session();});
    for(int i=0;i<8;i++) plus_button(b,ATH_GROUPS[i],[](lv_event_t *e){g_ath_group=(int)(intptr_t)lv_event_get_user_data(e);open_ath_event_list();},i);
    plus_show([](lv_event_t*){open_sports_hub();});
}
static void open_ath_event_list(){
    lv_obj_t *b=plus_page(ATH_GROUPS[g_ath_group],"Includes school and club presets",PLUS_LIST);
    for(int i=0;i<ATH_EVENT_COUNT;i++) if(ATH_EVENTS[i].group==g_ath_group)
        plus_button(b,ATH_EVENTS[i].name,[](lv_event_t *e){g_ath_event=(int)(intptr_t)lv_event_get_user_data(e);open_ath_event();},i);
    plus_show([](lv_event_t*){open_athletics();});
}
static void field_attempt(float value,uint8_t status){
    if(!WK.active || WK.sport!=SP_FIELD || EX.attempt_count>=12) return;
    int i=EX.attempt_count++; EX.attempts[i]=value; EX.attempt_status[i]=status;
}
static void open_ath_event(){
    if(g_ath_event<0 || g_ath_event>=ATH_EVENT_COUNT){open_athletics();return;}
    const AthleticsEvent &event=ATH_EVENTS[g_ath_event];
    bool live=workout_active() && EX.event_index==g_ath_event;
    lv_obj_t *b=plus_page(event.name,event.timed?"Manual practice timing - tap Finish at the line":
        event.group==6?"Enter your calculated overall points":"Enter measured results; up to 12 attempts",PLUS_ATH);
    if(!live){
        plus_text(b,event.timed?"Use the stopwatch for the complete event. Distance is the preset course distance; finishing is manual.":
            "Measure the result separately and enter it here. The wrist sensor does not measure jump/throw distance.");
        plus_button(b,workout_active()?"RESUME CURRENT SESSION":"START EVENT",[](lv_event_t*){
            plus_begin(ATH_EVENTS[g_ath_event].timed?SP_TRACK:SP_FIELD,g_ath_event);
        });
    } else {
        plus_a=plus_text(b,"TIME",ACCENT_CYAN); plus_b=plus_text(b,"");
        plus_c=plus_text(b,"",COL_MUTED3);
        if(event.timed){
            plus_button(b,"MARK SPLIT",[](lv_event_t*){if(WK.active) log_lap();});
        } else {
            plus_button(b,"ENTER RESULT",[](lv_event_t*){open_number_input(2);});
            plus_button(b,"FOUL / FAILED ATTEMPT",[](lv_event_t*){field_attempt(0,1);});
            plus_button(b,"PASS",[](lv_event_t*){field_attempt(0,2);});
            plus_button(b,"UNDO LAST ATTEMPT",[](lv_event_t*){if(EX.attempt_count>0) EX.attempt_count--;});
        }
        plus_button(b,"PAUSE / RESUME",[](lv_event_t*){workout_toggle_pause();});
        plus_button(b,"FINISH AND SAVE",[](lv_event_t*){finish_plus_confirm();});
    }
    plus_show([](lv_event_t*){open_ath_event_list();});
}
static void recalc_shots(){
    EX.makes=EX.misses=EX.streak=EX.best_streak=0;
    for(int i=0;i<EX.shot_count;i++){
        if(EX.shot_history[i]){EX.makes++; EX.streak++; EX.best_streak=max(EX.best_streak,EX.streak);}
        else {EX.misses++; EX.streak=0;}
    }
}
static void basketball_shot(bool made){
    if(!WK.active || WK.sport!=SP_BASKETBALL) return;
    if(EX.shot_count>=200){g_plus_notice="200-shot limit reached; finish and start another session";return;}
    EX.shot_history[EX.shot_count++]=made?1:0; recalc_shots();
}
static void open_basketball(){
    bool live=workout_active() && WK.sport==SP_BASKETBALL;
    lv_obj_t *b=plus_page("BASKETBALL",live?EX.event_name:"Shooting drills and experimental wrist repeatability",PLUS_BASKET);
    if(!live){
        plus_text(b,BB_DRILLS[g_bb_drill],ACCENT_AMBER);
        plus_button(b,"CHANGE SHOOTING DRILL",[](lv_event_t*){g_bb_drill=(g_bb_drill+1)%5;open_basketball();});
        plus_button(b,workout_active()?"RESUME CURRENT SESSION":"START SHOOTING SESSION",[](lv_event_t*){plus_begin(SP_BASKETBALL);});
    } else {
        plus_a=plus_text(b,"TIME",ACCENT_CYAN); plus_b=plus_text(b,"MAKES / ATTEMPTS"); plus_c=plus_text(b,"STREAK");
        plus_button(b,"MADE SHOT",[](lv_event_t*){basketball_shot(true);});
        plus_button(b,"MISSED SHOT",[](lv_event_t*){basketball_shot(false);});
        plus_button(b,"UNDO LAST SHOT",[](lv_event_t*){if(EX.shot_count>0){EX.shot_count--;recalc_shots();}});
        plus_button(b,"PAUSE / RESUME",[](lv_event_t*){workout_toggle_pause();});
        plus_button(b,"FINISH AND SAVE",[](lv_event_t*){finish_plus_confirm();});
    }
    plus_text(b,"Wrist comparison: wear consistently on the shooting wrist. Make/miss results are entered by you.",COL_MUTED3);
    plus_d=plus_text(b,"CAPTURE STATUS",ACCENT_XC); plus_e=plus_text(b,"");
    plus_button(b,"ARM WRIST CAPTURE",[](lv_event_t*){arm_motion_capture();});
    plus_button(b,"ADD CAPTURE TO MY REFERENCE",[](lv_event_t*){add_motion_reference();});
    plus_button(b,"RESET MY REFERENCE",[](lv_event_t*){reset_motion_reference();});
    plus_button(b,"SAVE CAPTURE TO SD",[](lv_event_t*){g_plus_notice=save_motion_capture()?"Capture saved":"Capture incomplete or SD save failed";});
    plus_text(b,"Match compares sampled acceleration/rotation summaries with your reference. It is not a shooting-form grade.",COL_MUTED3);
    plus_show([](lv_event_t*){open_sports_hub();});
}
static bool g_finish_paused_here=false;
static void cancel_plus_finish(){
    if(g_finish_paused_here && WK.active && WK.paused) workout_toggle_pause();
    g_finish_paused_here=false; resume_session();
}
static void finish_plus_confirm(){
    if(!WK.active){open_home();return;}
    if(g_plus_root && g_plus_page==PLUS_CONFIRM) return;
    g_finish_paused_here=WK.active && !WK.paused;
    if(g_finish_paused_here) workout_toggle_pause();
    lv_obj_t *b=plus_page("FINISH SESSION?","Your completed result will be saved to SD",PLUS_CONFIRM);
    plus_text(b,"Time stopped when you tapped Finish. Save the result or continue the session.");
    plus_button(b,"CONFIRM FINISH AND SAVE",[](lv_event_t*){
        if(WK.active && WK.sport==SP_TRACK && EX.event_index>=0 && EX.event_index<ATH_EVENT_COUNT)
            WK.km=ATH_EVENTS[EX.event_index].metres/1000.0f;
        finish_workout();
    });
    plus_button(b,"KEEP SESSION",[](lv_event_t*){cancel_plus_finish();});
    plus_show([](lv_event_t*){cancel_plus_finish();});
}
static int g_number_target=0;
static void accept_number(){
    const char *text=lv_textarea_get_text(plus_input);
    char *end=nullptr; float value=strtof(text,&end);
    float low=g_number_target==0?0.001f:0.0f;
    float high=g_number_target==0?1000.0f:g_number_target==1?300.0f:
        (g_ath_event>=0 && ATH_EVENTS[g_ath_event].group==6)?100000.0f:200.0f;
    if(end==text || *end!='\0' || !isfinite(value) || value<low || value>high){
        char msg[80];snprintf(msg,sizeof(msg),"Enter %.3f to %.0f",low,high);lv_label_set_text(plus_a,msg);return;
    }
    if(g_number_target==0) S.lab_mass_kg=value;
    else if(g_number_target==1) S.lab_speed_ms=value;
    else {field_attempt(value,0);open_ath_event();return;}
    save_settings();open_motion_lab();
}
static void open_number_input(int target){
    if(target==2 && (!WK.active || WK.sport!=SP_FIELD || EX.attempt_count>=12)){g_plus_notice="Start an event; maximum 12 attempts";return;}
    g_number_target=target;
    plus_page(target==0?"ENTER MASS (kg)":target==1?"ENTER SPEED (m/s)":"ENTER MEASURED RESULT",
        target==2?ATH_EVENTS[g_ath_event].result_unit:"Energy uses these entered values",PLUS_NUMBER);
    plus_input=lv_textarea_create(g_plus_root);lv_textarea_set_one_line(plus_input,true);
    lv_textarea_set_accepted_chars(plus_input,"0123456789.");lv_textarea_set_max_length(plus_input,12);
    lv_obj_set_size(plus_input,340,52);lv_obj_align(plus_input,LV_ALIGN_TOP_MID,0,90);
    lv_obj_set_style_bg_color(plus_input,lv_color_hex(COL_CARD),0);
    lv_obj_set_style_text_color(plus_input,lv_color_hex(0xFFFFFF),0);
    lv_obj_set_style_border_color(plus_input,lv_color_hex(ACCENT_CYAN),0);
    char value[24];snprintf(value,sizeof(value),"%.3f",target==0?S.lab_mass_kg:target==1?S.lab_speed_ms:0.0f);
    lv_textarea_set_text(plus_input,value);
    plus_a=mk_label(g_plus_root,"",&lv_font_montserrat_12,ACCENT_DANGER,LV_ALIGN_TOP_MID,0,147);
    mk_pill(g_plus_root,160,44,COL_CARD,ACCENT_SPORT,"SAVE",ACCENT_SPORT,&lv_font_montserrat_16,LV_ALIGN_TOP_LEFT,25,174,[](lv_event_t*){accept_number();});
    mk_pill(g_plus_root,160,44,COL_CARD,ACCENT_CYAN,"CANCEL",ACCENT_CYAN,&lv_font_montserrat_16,LV_ALIGN_TOP_RIGHT,-25,174,[](lv_event_t*){
        if(g_number_target==2)open_ath_event();else open_motion_lab();
    });
    lv_obj_t *kb=lv_keyboard_create(g_plus_root);lv_keyboard_set_mode(kb,LV_KEYBOARD_MODE_NUMBER);
    lv_keyboard_set_textarea(kb,plus_input);lv_obj_set_size(kb,LCD_W,200);lv_obj_align(kb,LV_ALIGN_BOTTOM_MID,0,-78);
    lv_obj_set_style_bg_color(kb,lv_color_hex(COL_BG),0);
    lv_obj_set_style_bg_color(kb,lv_color_hex(COL_CARD),LV_PART_ITEMS);
    lv_obj_set_style_text_color(kb,lv_color_hex(0xFFFFFF),LV_PART_ITEMS);
    lv_obj_add_event_cb(kb,[](lv_event_t*){accept_number();},LV_EVENT_READY,NULL);
    plus_show([](lv_event_t*){if(g_number_target==2)open_ath_event();else open_motion_lab();});
}
static void open_motion_lab(){
    lv_obj_t *b=plus_page("MOTION LAB","Sensor readings + entered-mass energy playground",PLUS_MOTION);
    plus_a=plus_text(b,"ACCELERATION",ACCENT_CYAN);plus_b=plus_text(b,"ROTATION");
    plus_c=plus_text(b,"PEAKS",ACCENT_AMBER);
    plus_text(b,"Acceleration includes gravity: resting magnitude is about 1 g. Values describe this wrist sensor.",COL_MUTED3);
    plus_button(b,"RESET SAMPLED PEAKS",[](lv_event_t*){MOT.peak_g=MOT.magnitude_g;MOT.peak_dps=MOT.rotation_dps;MOT.clipped=false;});
    char label[100];
    snprintf(label,sizeof(label),"MASS: %.3f kg - EDIT",S.lab_mass_kg);
    plus_button(b,label,[](lv_event_t*){open_number_input(0);});
    snprintf(label,sizeof(label),"SPEED: %.3f m/s - EDIT",S.lab_speed_ms);
    plus_button(b,label,[](lv_event_t*){open_number_input(1);});
    snprintf(label,sizeof(label),"ENERGY: %.3f J",kinetic_energy_j(S.lab_mass_kg,S.lab_speed_ms));
    plus_text(b,label,ACCENT_SPORT);
    plus_text(b,"E = 0.5 x mass x speed squared. Calculated from your inputs; no ball speed or body energy is inferred from the wrist.",COL_MUTED3);
    plus_d=plus_text(b,"CAPTURE",ACCENT_XC);plus_e=plus_text(b,"");
    plus_button(b,"ARM 2-SECOND MOTION CAPTURE",[](lv_event_t*){arm_motion_capture();});
    plus_button(b,"SAVE CAPTURE + INPUTS TO SD",[](lv_event_t*){g_plus_notice=save_motion_capture()?"Capture saved":"Capture incomplete or SD save failed";});
    plus_show([](lv_event_t*){open_home();});
}
static void capture_status(char *out,size_t size){
    if(CAP.state==1) snprintf(out,size,"GET READY - %.1f s",max(0.0f,(1500.0f-(millis()-CAP.phase_ms))/1000));
    else if(CAP.state==2) snprintf(out,size,"RECORDING - MOVE NOW");
    else if(CAP.state==4) snprintf(out,size,"Capture failed: insufficient sensor data");
    else if(CAP.state==3){
        int match=motion_match_score();
        if(CAP.clipped) snprintf(out,size,"Range exceeded - repeat more gently");
        else if(match>=0) snprintf(out,size,"Peak %.2f g / %.0f dps\nWrist match %d/100 (experimental)",CAP.peak_g,CAP.peak_dps,match);
        else snprintf(out,size,"Peak %.2f g / %.0f dps\nNo reference saved",CAP.peak_g,CAP.peak_dps);
    } else snprintf(out,size,"Arm capture: 1.5 s ready + 2 s recording");
}
static void plus_tick(){
    motion_capture_tick();
    static uint32_t last=0;uint32_t now=millis();
    if(now-last<100U) return;last=now;
    if(!g_plus_root || g_plus_root!=lv_scr_act() || !lv_obj_is_valid(g_plus_root)) return;
    char b[256];
    bool live=workout_active();
    if(g_plus_page==PLUS_SESSION || (g_plus_page==PLUS_BASKET && live && WK.sport==SP_BASKETBALL) ||
       (g_plus_page==PLUS_ATH && live && EX.event_index==g_ath_event)){
        uint32_t ms=workout_elapsed_ms();
        snprintf(b,sizeof(b),"%02lu:%02lu.%02lu  %s",(unsigned long)(ms/60000U),(unsigned long)((ms/1000U)%60U),(unsigned long)((ms/10U)%100U),
                 (WK.paused||WK.auto_paused)?"PAUSED":"RUNNING");
        if(plus_a)lv_label_set_text(plus_a,b);
    }
    if(g_plus_page==PLUS_SESSION){
        snprintf(b,sizeof(b),"YOU %d  :  %d OTHER",EX.score_a,EX.score_b);lv_label_set_text(plus_b,b);
        snprintf(b,sizeof(b),"Point increment: %d%s",g_score_step,WK.sport==SP_HIKING?" | stride distance estimated":"");lv_label_set_text(plus_c,b);
    } else if(g_plus_page==PLUS_ATH && live && EX.event_index==g_ath_event){
        const AthleticsEvent &event=ATH_EVENTS[g_ath_event];
        if(event.timed){
            snprintf(b,sizeof(b),"Event distance: %.0f m\nSplits marked: %d",event.metres,WK.lap_count);lv_label_set_text(plus_b,b);
            if(WK.lap_count>0){uint32_t ms=WK.laps[WK.lap_count-1].ms;snprintf(b,sizeof(b),"Last split: %lu.%02lu s",(unsigned long)(ms/1000U),(unsigned long)((ms/10U)%100U));lv_label_set_text(plus_c,b);}
        } else {
            float best=0;int valid=0;
            for(int i=0;i<EX.attempt_count;i++)if(EX.attempt_status[i]==0){best=max(best,EX.attempts[i]);valid++;}
            snprintf(b,sizeof(b),"Attempts %d/12 | Valid %d\nBest %.3f %s",EX.attempt_count,valid,best,event.result_unit);lv_label_set_text(plus_b,b);
            String lines;
            for(int i=0;i<EX.attempt_count;i++){
                if(EX.attempt_status[i])snprintf(b,sizeof(b),"%d: %s\n",i+1,EX.attempt_status[i]==1?"FOUL":"PASS");
                else snprintf(b,sizeof(b),"%d: %.3f %s\n",i+1,EX.attempts[i],event.result_unit);
                lines+=b;
            }
            lv_label_set_text(plus_c,lines.c_str());
        }
    } else if(g_plus_page==PLUS_BASKET && live && WK.sport==SP_BASKETBALL){
        float pct=EX.shot_count?100.0f*EX.makes/EX.shot_count:0;
        snprintf(b,sizeof(b),"%d / %d MADE  |  %.1f%%",EX.makes,EX.shot_count,pct);lv_label_set_text(plus_b,b);
        snprintf(b,sizeof(b),"Streak %d  |  Best %d",EX.streak,EX.best_streak);lv_label_set_text(plus_c,b);
    } else if(g_plus_page==PLUS_MOTION){
        if(!MOT.valid || now-MOT.last_ms>500U){lv_label_set_text(plus_a,"Motion sensor unavailable / stale");lv_label_set_text(plus_b,"No fresh readings");}
        else {
            snprintf(b,sizeof(b),"X %.2f  Y %.2f  Z %.2f g\nMagnitude %.2f g / %.2f m/s2",MOT.ax,MOT.ay,MOT.az,MOT.magnitude_g,MOT.magnitude_g*9.80665f);
            lv_label_set_text(plus_a,b);
            snprintf(b,sizeof(b),MOT.gyro_valid?"Rotation %.1f degrees/s":"Gyroscope unavailable",MOT.rotation_dps);lv_label_set_text(plus_b,b);
        }
        snprintf(b,sizeof(b),"Sampled peaks: %.2f g / %.0f dps%s",MOT.peak_g,MOT.peak_dps,MOT.clipped?" (clipped)":"");lv_label_set_text(plus_c,b);
    }
    if(g_plus_page==PLUS_BASKET || g_plus_page==PLUS_MOTION){
        capture_status(b,sizeof(b));if(plus_d)lv_label_set_text(plus_d,b);
        snprintf(b,sizeof(b),"%s\nReference captures: %d",g_plus_notice.c_str(),REF.count);if(plus_e)lv_label_set_text(plus_e,b);
    }
}

// =====================================================================
//  Home: fixed tabs and directly visible sport entries
// =====================================================================
static int g_home_tab=0;
static lv_obj_t *g_home_list=nullptr;
static lv_obj_t *g_home_tabs[3]={nullptr,nullptr,nullptr};
static void populate_home_tab(){
    if(!g_home_list) return;
    lv_obj_clean(g_home_list);
    lv_obj_scroll_to_y(g_home_list,0,LV_ANIM_OFF);
    for(int i=0;i<3;i++){
        lv_obj_set_style_bg_color(g_home_tabs[i],lv_color_hex(i==g_home_tab?ACCENT_SPORT:COL_CARD),0);
        lv_obj_set_style_text_color(lv_obj_get_child(g_home_tabs[i],0),lv_color_hex(i==g_home_tab?COL_BG:0xFFFFFF),0);
    }
    if(g_home_tab==0){
        plus_button(g_home_list,"ATHLETICS - 54 EVENTS",[](lv_event_t*){open_athletics();});
        plus_button(g_home_list,"BASKETBALL",[](lv_event_t*){open_basketball();});
        // Each extra sport has a direct entry; no hidden four-sport picker.
        for(int i=SP_SOCCER;i<=SP_HIKING;i++){
            if(i==SP_BASKETBALL) continue;
            plus_button(g_home_list,SPORTS[i].name,[](lv_event_t *e){
                g_selected_sport=(Sport)(intptr_t)lv_event_get_user_data(e);open_sport_detail();
            },i);
        }
        for(int i=SP_RUN;i<=SP_HIIT;i++)
            plus_button(g_home_list,SPORTS[i].name,[](lv_event_t *e){start_free((Sport)(intptr_t)lv_event_get_user_data(e));},i);
        plus_button(g_home_list,"CROSS COUNTRY",[](lv_event_t*){start_xc();});
    } else if(g_home_tab==1){
        plus_button(g_home_list,"RACE DAY",[](lv_event_t*){open_race_day();});
        plus_button(g_home_list,"CROSS COUNTRY",[](lv_event_t*){start_xc();});
        plus_button(g_home_list,"RUN TRAINING",[](lv_event_t*){open_training_picker();});
        plus_button(g_home_list,"FREE SESSION - ALL SPORTS",[](lv_event_t*){open_sports_hub();});
    } else {
        plus_button(g_home_list,"MOTION LAB",[](lv_event_t*){open_motion_lab();});
        plus_button(g_home_list,"STATS",[](lv_event_t*){open_stats();});
        plus_button(g_home_list,"SETTINGS",[](lv_event_t*){open_settings();});
        plus_button(g_home_list,"SPOTIFY",[](lv_event_t*){
            if(millis()-lastSwipeMs<CLICK_AFTER_SWIPE_MS) return;
            launch_os_from_sd("spotifyos.bin","SpotifyOS");
        });
    }
}
static void open_home(){
    if(!g_apps_built) build_screen_apps();
    // Always land on the sports list at the top, even after visiting Tools.
    g_home_tab=0;populate_home_tab();
    goto_screen(SCREEN_APPS);
}
static void build_screen_apps(){
    lv_obj_t *s=lv_obj_create(NULL);screens[SCREEN_APPS]=s;
    lv_obj_set_style_bg_color(s,lv_color_hex(COL_BG),0);
    lv_obj_set_style_bg_opa(s,LV_OPA_COVER,0);
    lv_obj_clear_flag(s,LV_OBJ_FLAG_SCROLLABLE);
    mk_label(s,"SPORT//OS  5.2",&lv_font_montserrat_22,ACCENT_SPORT,LV_ALIGN_TOP_MID,0,20,2);
    mk_label(s,"Tap a tab | Scroll for more sports",&lv_font_montserrat_12,COL_MUTED3,LV_ALIGN_TOP_MID,0,52);
    const char *tabs[]={"SPORTS","TRAIN","TOOLS"};
    for(int i=0;i<3;i++){
        g_home_tabs[i]=mk_pill(s,112,44,COL_CARD,ACCENT_SPORT,tabs[i],0xFFFFFF,
            &lv_font_montserrat_14,LV_ALIGN_TOP_MID,(i-1)*120,78,nullptr);
        lv_obj_add_event_cb(g_home_tabs[i],[](lv_event_t *e){
            g_home_tab=(int)(intptr_t)lv_event_get_user_data(e);populate_home_tab();
        },LV_EVENT_CLICKED,(void*)(intptr_t)i);
    }
    g_home_list=lv_obj_create(s);lv_obj_remove_style_all(g_home_list);
    lv_obj_set_size(g_home_list,360,278);lv_obj_align(g_home_list,LV_ALIGN_TOP_MID,0,136);
    lv_obj_set_flex_flow(g_home_list,LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_row(g_home_list,10,0);
    lv_obj_set_scrollbar_mode(g_home_list,LV_SCROLLBAR_MODE_ON);
    lv_obj_set_style_bg_color(g_home_list,lv_color_hex(ACCENT_CYAN),LV_PART_SCROLLBAR);
    lv_obj_set_style_bg_opa(g_home_list,LV_OPA_COVER,LV_PART_SCROLLBAR);
    lv_obj_set_style_width(g_home_list,4,LV_PART_SCROLLBAR);
    lv_obj_set_scroll_dir(g_home_list,LV_DIR_VER);
    lv_obj_clear_flag(g_home_list,LV_OBJ_FLAG_SCROLL_ELASTIC);
    mk_pill(s,166,48,COL_CARD,ACCENT_CYAN,"WATCH",ACCENT_CYAN,&lv_font_montserrat_16,
        LV_ALIGN_BOTTOM_MID,-89,-24,[](lv_event_t*){goto_screen(SCREEN_FACE);});
    mk_pill(s,166,48,COL_CARD,ACCENT_SPORT,"RESUME",ACCENT_SPORT,&lv_font_montserrat_16,
        LV_ALIGN_BOTTOM_MID,89,-24,[](lv_event_t*){resume_session();});
    g_apps_built=true;populate_home_tab();
}

// =====================================================================
//  Watch face (with weekly km ring)
// =====================================================================
static void build_screen_face(){
    lv_obj_t *s=lv_obj_create(NULL);
    screens[SCREEN_FACE] = s;
    lv_obj_set_style_bg_color(s,lv_color_hex(COL_BG),0);
    lv_obj_set_style_bg_opa(s,LV_OPA_COVER,0);
    lv_obj_clear_flag(s,LV_OBJ_FLAG_SCROLLABLE);
    make_wallpaper_bg(s);

    // v4: rings removed — clean type-only watch face with big goal/steps
    wf_arc      = nullptr;
    wf_step_arc = nullptr;

    wf_clk = mk_label(s, "--:--",   &lv_font_montserrat_48, 0xFFFFFF,
                      LV_ALIGN_CENTER, 0, -90);
    lv_obj_set_style_text_opa(wf_clk, 240, 0);
    wf_dt  = mk_label(s, "no sync", &lv_font_montserrat_18, COL_MUTED3,
                      LV_ALIGN_CENTER, 0, -40);

    // BIG weekly km goal (was tiny under the ring)
    wf_goal = mk_label(s, "0 / 0 km", &lv_font_montserrat_28, ACCENT_SPORT,
                       LV_ALIGN_CENTER, 0, 25, 3);
    mk_label(s, "WEEKLY GOAL", &lv_font_montserrat_12, COL_MUTED2,
             LV_ALIGN_CENTER, 0, 60, 3);

    // BIG daily steps (was tiny under the inner ring)
    wf_step_lbl = mk_label(s, "0 / 0 steps", &lv_font_montserrat_28, ACCENT_CYAN,
                           LV_ALIGN_CENTER, 0, 105, 3);
    mk_label(s, "TODAY", &lv_font_montserrat_12, COL_MUTED2,
             LV_ALIGN_CENTER, 0, 140, 3);

    mk_pill(s,250,44,COL_CARD,ACCENT_SPORT,"HOME / SPORTS",ACCENT_SPORT,
             &lv_font_montserrat_16,LV_ALIGN_BOTTOM_MID,0,-24,[](lv_event_t*){open_home();});

    if(wf_tk) lv_timer_del(wf_tk);
    wf_tk = lv_timer_create(wf_upd, 1000, NULL);
    wf_upd(nullptr);
}

// =====================================================================
//  Battery screen (unchanged behaviour)
// =====================================================================
static lv_obj_t *batt_arc=nullptr,*batt_pct_lbl=nullptr;
static lv_obj_t *batt_state=nullptr,*batt_remain=nullptr,*batt_volt=nullptr;

static int batt_remain_min_estimate(int pct){ if(pct<=0) return 0; return (pct*360)/100; }
static void update_battery_screen(){
    if(!batt_arc || !g_has_pmu) return;
    int pct=g_pmu.getBatteryPercent();
    if(pct<0) pct=0; if(pct>100) pct=100;
    lv_arc_set_value(batt_arc,pct);
    char b[16]; snprintf(b,16,"%d%%",pct); lv_label_set_text(batt_pct_lbl,b);
    uint32_t col = pct<=15 ? ACCENT_DANGER : pct<=30 ? ACCENT_AMBER : ACCENT_SPORT;
    lv_obj_set_style_arc_color(batt_arc,lv_color_hex(col),LV_PART_INDICATOR);
    lv_obj_set_style_text_color(batt_pct_lbl,lv_color_hex(col),0);
    bool charging=g_pmu.isCharging();
    if(charging){
        lv_label_set_text(batt_state,LV_SYMBOL_CHARGE "  charging");
        lv_obj_set_style_text_color(batt_state,lv_color_hex(ACCENT_CYAN),0);
        lv_label_set_text(batt_remain,"");
    } else {
        lv_label_set_text(batt_state,"on battery");
        lv_obj_set_style_text_color(batt_state,lv_color_hex(COL_MUTED3),0);
        int mins=batt_remain_min_estimate(pct);
        char r[48]; int h=mins/60, m=mins%60;
        if(h>0) snprintf(r,48,"~ %d h %02d min remaining",h,m);
        else    snprintf(r,48,"~ %d min remaining",m);
        lv_label_set_text(batt_remain,r);
    }
    float mv=g_pmu.getBattVoltage();
    char v[32]; snprintf(v,32,"%.2f V",mv/1000.0f);
    lv_label_set_text(batt_volt,v);
}
static void build_screen_battery(){
    lv_obj_t *s=lv_obj_create(NULL); screens[SCREEN_BATTERY]=s;
    lv_obj_set_style_bg_color(s,lv_color_hex(COL_BG),0);
    lv_obj_set_style_bg_opa(s,LV_OPA_COVER,0);
    lv_obj_clear_flag(s,LV_OBJ_FLAG_SCROLLABLE);

    mk_label(s,"Battery",&lv_font_montserrat_22, 0xFFFFFF,
             LV_ALIGN_TOP_LEFT,24,22);
    mk_label(s,"AXP2101",&lv_font_montserrat_14, ACCENT_CYAN,
             LV_ALIGN_TOP_LEFT,24,50);

    batt_arc=lv_arc_create(s);
    lv_obj_set_size(batt_arc,280,280); lv_obj_align(batt_arc,LV_ALIGN_CENTER,0,-10);
    lv_arc_set_rotation(batt_arc,135); lv_arc_set_bg_angles(batt_arc,0,270);
    lv_arc_set_range(batt_arc,0,100); lv_arc_set_value(batt_arc,0);
    lv_obj_remove_style(batt_arc,NULL,LV_PART_KNOB);
    lv_obj_clear_flag(batt_arc,LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_style_arc_color(batt_arc,lv_color_hex(COL_CARD),LV_PART_MAIN);
    lv_obj_set_style_arc_width(batt_arc,14,LV_PART_MAIN);
    lv_obj_set_style_arc_color(batt_arc,lv_color_hex(ACCENT_SPORT),LV_PART_INDICATOR);
    lv_obj_set_style_arc_width(batt_arc,14,LV_PART_INDICATOR);

    batt_pct_lbl = mk_label(s,"--%",&lv_font_montserrat_48, 0xFFFFFF,
                            LV_ALIGN_CENTER,0,-10);
    batt_state   = mk_label(s,"on battery",&lv_font_montserrat_18, COL_MUTED3,
                            LV_ALIGN_CENTER,0,90);
    batt_remain  = mk_label(s,"",&lv_font_montserrat_16, 0xFFFFFF,
                            LV_ALIGN_CENTER,0,125);
    batt_volt    = mk_label(s,"",&lv_font_montserrat_14, COL_MUTED,
                            LV_ALIGN_CENTER,0,160);

    lv_obj_t *sleepBtn=lv_btn_create(s);
    lv_obj_set_size(sleepBtn,175,44); lv_obj_align(sleepBtn,LV_ALIGN_BOTTOM_RIGHT,-15,-40);
    lv_obj_set_style_radius(sleepBtn,22,0);
    lv_obj_set_style_bg_color(sleepBtn,lv_color_hex(COL_CARD),0);
    lv_obj_set_style_border_color(sleepBtn,lv_color_hex(ACCENT_CYAN),0);
    lv_obj_set_style_border_width(sleepBtn,1,0);
    lv_obj_add_event_cb(sleepBtn,[](lv_event_t*){
        if(millis()-lastSwipeMs<CLICK_AFTER_SWIPE_MS) return;
        // Turn off only the AMOLED panel. loop(), the ESP32 and QMI8658
        // continue running, so the daily pedometer keeps recording steps.
        screen_off();
    },LV_EVENT_CLICKED,NULL);
    mk_label(sleepBtn, LV_SYMBOL_POWER "  Screen Off",
             &lv_font_montserrat_16, ACCENT_CYAN, LV_ALIGN_CENTER,0,0);

    lv_obj_t *launchBtn=lv_btn_create(s);
    lv_obj_set_size(launchBtn,175,44); lv_obj_align(launchBtn,LV_ALIGN_BOTTOM_LEFT,15,-40);
    lv_obj_set_style_radius(launchBtn,22,0);
    lv_obj_set_style_bg_color(launchBtn,lv_color_hex(COL_CARD),0);
    lv_obj_set_style_border_color(launchBtn,lv_color_hex(ACCENT_SPORT),0);
    lv_obj_set_style_border_width(launchBtn,1,0);
    lv_obj_add_event_cb(launchBtn,[](lv_event_t*){
        if(millis()-lastSwipeMs<CLICK_AFTER_SWIPE_MS) return;
        return_to_launcher();
    },LV_EVENT_CLICKED,NULL);
    mk_label(launchBtn, LV_SYMBOL_HOME "  Launcher",
             &lv_font_montserrat_16, ACCENT_SPORT, LV_ALIGN_CENTER,0,0);

    mk_label(s, LV_SYMBOL_LEFT "  apps   ·   watch face  " LV_SYMBOL_RIGHT,
             &lv_font_montserrat_12, 0x444444, LV_ALIGN_BOTTOM_MID,0,-10);
}

// =====================================================================
//  Screen timeout / wake (LauncherOS behaviour, continuous SportOS tracking)
// =====================================================================
static void fade_brightness(uint8_t target, uint32_t duration_ms){
    g_fade_from = g_cur_brightness;
    g_fade_target = target;
    g_fade_start_ms = millis();
    g_fade_duration_ms = duration_ms;
    g_fade_active = (g_fade_from != target);
}
static void brightness_tick(){
    if(!g_fade_active) return;
    uint32_t elapsed = millis() - g_fade_start_ms;
    int value = g_fade_target;
    if(g_fade_duration_ms != 0 && elapsed < g_fade_duration_ms){
        value = (int)g_fade_from +
            (((int)g_fade_target - (int)g_fade_from) * (int32_t)elapsed) /
            (int32_t)g_fade_duration_ms;
    } else {
        g_fade_active = false;
    }
    if(value != g_cur_brightness){
        g_cur_brightness = (uint8_t)value;
        static_cast<Arduino_CO5300*>(gfx)->setBrightness(g_cur_brightness);
    }
}
static void screen_off(){
    if(screenIsOff) return;
    screenIsOff = true;
    g_wake_requested = false;
    g_pending_swipe = 0;
    // A finger already held when PWR is pressed must lift before tap-to-wake.
    g_touch_wake_armed = !g_raw_touch_down && !touchActive;
    g_touch_block_until_release = true;
    g_touch_zero_streak = 0;
    touchActive = false;
    if(g_touch_indev) lv_indev_reset(g_touch_indev, NULL);
    FT3168->IIC_Interrupt_Flag = false;
    // Save the latest daily total before the panel fades. Further steps are
    // checkpointed every minute while the screen remains dark.
    save_settings();
    fade_brightness(0, SCREEN_FADE_OFF_MS);
}
static void screen_on(){
    if(!screenIsOff) return;
    screenIsOff = false;
    g_wake_requested = false;
    g_pending_swipe = 0;
    touchActive = false;
    g_touch_block_until_release = true;
    g_touch_zero_streak = 0;
    if(g_touch_indev) lv_indev_reset(g_touch_indev, NULL);

    // Run only from loop(), never recursively from LVGL's input callback.
    // Refresh the current page before its first visible frame.
    if(g_transient_screen){
        if(aw_t) aw_tick(nullptr);
        tick_top();
    } else if(current_screen == SCREEN_FACE){
        wf_upd(nullptr);
    } else if(current_screen == SCREEN_BATTERY){
        update_battery_screen();
    }
    lv_obj_invalidate(lv_scr_act());
    lv_refr_now(NULL);
    lastTouchMs = lastWakeMs = millis();
    fade_brightness(DEFAULT_BRIGHTNESS, SCREEN_FADE_ON_MS);
}
static void screen_power_tick(){
    uint32_t now = millis();
    if(g_has_pmu){
        static uint32_t last_poll_ms = 0, last_fire_ms = 0;
        static bool have_fired = false;
        if(now - last_poll_ms >= 50U){
            last_poll_ms = now;
            g_pmu.getIrqStatus();
            bool short_press = g_pmu.isPekeyShortPressIrq();
            g_pmu.clearIrqStatus();
            if(short_press && (!have_fired || now - last_fire_ms >= 400U)){
                have_fired = true;
                last_fire_ms = now;
                if(screenIsOff) screen_on(); else screen_off();
            }
        }
    }

    // The touch callback confirms a finger from the controller's data.
    // A stale IRQ flag or a noisy TP_INT pulse alone must not wake the panel.
    if(screenIsOff && g_wake_requested) screen_on();
    now = millis(); // callbacks above may have advanced time
    if(!screenIsOff){
        bool in_wake_grace = (now - lastWakeMs < WAKE_GRACE_MS);
        if(touchActive || g_touch_block_until_release || in_wake_grace || CAP.state==1 || CAP.state==2)
            lastTouchMs = now;
        if(now - lastTouchMs >= SCREEN_OFF_TIMEOUT_MS) screen_off();
    }
    brightness_tick();
    // No delay/light sleep here: loop() must continue sampling the IMU.
}

// =====================================================================
//  Swipe / screen routing
// =====================================================================
static void lv_touch_gesture(lv_indev_drv_t *, lv_indev_data_t *d){
    int32_t x=FT3168->IIC_Read_Device_Value(FT3168->Arduino_IIC_Touch::Value_Information::TOUCH_COORDINATE_X);
    int32_t y=FT3168->IIC_Read_Device_Value(FT3168->Arduino_IIC_Touch::Value_Information::TOUCH_COORDINATE_Y);
    int     f=FT3168->IIC_Read_Device_Value(FT3168->Arduino_IIC_Touch::Value_Information::TOUCH_FINGER_NUMBER);
    uint32_t now = millis();
    g_raw_touch_down = (f>0 && x>=0 && x<LCD_W && y>=0 && y<LCD_H);
    bool pressed = g_raw_touch_down;
    if(pressed) g_touch_zero_streak = 0;
    else if(touchActive || g_touch_block_until_release){
        if(g_touch_zero_streak < TOUCH_RELEASE_SAMPLES) g_touch_zero_streak++;
        if(touchActive && g_touch_zero_streak < TOUCH_RELEASE_SAMPLES){
            pressed=true; x=tc_x; y=tc_y;
        }
    }
    if(screenIsOff || g_touch_block_until_release){
        // Wake-only gesture: do not click Pause/Finish or queue navigation.
        d->state = LV_INDEV_STATE_REL;
        touchActive = false;
        g_pending_swipe = 0;
        if(screenIsOff){
            if(g_raw_touch_down && g_touch_wake_armed) g_wake_requested = true;
            if(!g_raw_touch_down && g_touch_zero_streak >= TOUCH_RELEASE_SAMPLES)
                g_touch_wake_armed = true;
        } else if(!g_raw_touch_down && g_touch_zero_streak >= TOUCH_RELEASE_SAMPLES){
            g_touch_block_until_release = false;
            lastTouchMs = now;
        }
        return;
    }
    if(pressed){
        lastTouchMs = now;
        d->state = LV_INDEV_STATE_PR;
        d->point.x = x; d->point.y = y;
        if(!touchActive){ touchActive=true; ts_x=x; ts_y=y; ts_ms=millis(); }
        tc_x = x; tc_y = y;
    } else {
        d->state = LV_INDEV_STATE_REL;
        if(touchActive){
            touchActive = false;
            lastTouchMs = now;
            uint32_t dur = millis() - ts_ms;
            int32_t dx = tc_x - ts_x;
            int32_t dy = tc_y - ts_y;
            if(dur < SWIPE_MAX_DURATION_MS &&
               abs(dx) > SWIPE_THRESHOLD_PX && abs(dx) > abs(dy)){
                g_pending_swipe = (dx < 0) ? +1 : -1;
            }
        }
    }
}
static void goto_screen(int s){
    workout_ui_detach(); g_plus_root=nullptr;
    lastTouchMs = millis();
    while(s < 0)            s += NUM_SCREENS;
    while(s >= NUM_SCREENS) s -= NUM_SCREENS;
    if(s == current_screen && g_transient_screen == nullptr) return;
    current_screen  = s;
    g_pending_swipe = 0;
    // If we are leaving a transient (custom) screen, let lv_scr_load_anim
    // delete it AFTER the fade completes (auto_del=true).  Deleting it
    // ourselves via lv_obj_del_async while the fade still references the
    // "from" screen causes a use-after-free and reboots the watch.
    bool had_transient = (g_transient_screen != nullptr);
    g_transient_screen = nullptr;
    g_transient_name = nullptr;
    set_comp_lbl = nullptr; set_ble_lbl = nullptr; set_comp_last[0] = 0;   // Settings screen is going away
    if(screens[s])
        lv_scr_load_anim(screens[s], LV_SCR_LOAD_ANIM_FADE_ON,
                         SCREEN_SWITCH_ANIM_MS, 0, had_transient);
}
static bool screen_has_home(lv_obj_t *obj){
    if(lv_obj_check_type(obj,&lv_label_class) && strstr(lv_label_get_text(obj),"HOME")) return true;
    for(uint32_t i=0;i<lv_obj_get_child_cnt(obj);i++)
        if(screen_has_home(lv_obj_get_child(obj,i))) return true;
    return false;
}
static void add_legacy_home(lv_obj_t *s){
    if(s==g_plus_root || screen_has_home(s)) return;
    uint32_t count=lv_obj_get_child_cnt(s);
    // Share an existing bottom action row without hiding its primary action.
    lv_obj_t *action=nullptr;int bottom_actions=0;
    for(uint32_t i=0;i<count;i++){
        lv_obj_t *child=lv_obj_get_child(s,i);
        if(lv_obj_check_type(child,&lv_btn_class) &&
           lv_obj_get_style_align(child,0)==LV_ALIGN_BOTTOM_MID){
            action=child;bottom_actions++;
        }
    }
    if(bottom_actions==1){
        lv_coord_t y=lv_obj_get_style_y(action,0);
        lv_obj_set_width(action,220);lv_obj_align(action,LV_ALIGN_BOTTOM_MID,-65,y);
        mk_pill(s,110,48,COL_CARD,ACCENT_SPORT,"HOME",ACCENT_SPORT,&lv_font_montserrat_14,
                LV_ALIGN_BOTTOM_MID,110,y,[](lv_event_t*){open_home();});
        return;
    }
    lv_obj_t *viewport=lv_obj_create(s);lv_obj_remove_style_all(viewport);
    lv_obj_set_size(viewport,LCD_W,430);lv_obj_set_pos(viewport,0,0);
    lv_obj_set_scroll_dir(viewport,LV_DIR_VER);
    lv_obj_set_scrollbar_mode(viewport,LV_SCROLLBAR_MODE_ON);
    lv_obj_set_style_bg_color(viewport,lv_color_hex(ACCENT_CYAN),LV_PART_SCROLLBAR);
    lv_obj_set_style_bg_opa(viewport,LV_OPA_COVER,LV_PART_SCROLLBAR);
    lv_obj_t *canvas=lv_obj_create(viewport);lv_obj_remove_style_all(canvas);
    lv_obj_set_size(canvas,LCD_W,LCD_H);lv_obj_set_pos(canvas,0,0);
    lv_obj_clear_flag(canvas,LV_OBJ_FLAG_SCROLLABLE);
    for(uint32_t i=0;i<count;i++) lv_obj_set_parent(lv_obj_get_child(s,0),canvas);
    mk_pill(s,300,48,COL_CARD,ACCENT_SPORT,"HOME",ACCENT_SPORT,&lv_font_montserrat_16,
            LV_ALIGN_BOTTOM_MID,0,-24,[](lv_event_t*){open_home();});
}
static void open_app_screen(lv_obj_t *s){
    add_legacy_home(s);
    if(s!=g_workout_screen) workout_ui_detach();
    if(s!=g_plus_root) g_plus_root=nullptr;
    lastTouchMs = millis();
    // CRITICAL: pass auto_del=true when there is a previous transient screen
    // so LVGL deletes it AFTER the fade animation completes.  Doing
    // lv_obj_del_async(prev) ourselves runs at the start of the next
    // lv_timer_handler() pass — while the fade still holds a pointer to the
    // "from" screen — and crashes/reboots the watch on every workout start.
    lv_obj_t *prev = g_transient_screen;
    if(prev != nullptr){ set_comp_lbl = nullptr; set_ble_lbl = nullptr; set_comp_last[0] = 0; }
    if (prev != s) g_transient_name = nullptr;
    g_transient_screen = s;
    lv_scr_load_anim(s, LV_SCR_LOAD_ANIM_FADE_ON, 250, 0, prev != nullptr);
}

// =====================================================================
//  v3:  achievement toast  (pops a small badge top-of-screen for ~2.5 s)
// =====================================================================
static void show_ach_toast(int id){
    if(id<0||id>=ACH__N) return;
    const AchInfo &a = ACH[id];
    lv_obj_t *box = lv_obj_create(lv_scr_act());
    lv_obj_remove_style_all(box);
    lv_obj_set_size(box, 320, 64);
    lv_obj_align(box, LV_ALIGN_TOP_MID, 0, 12);
    lv_obj_set_style_bg_color(box, lv_color_hex(0x111111),0);
    lv_obj_set_style_bg_opa(box, 240,0);
    lv_obj_set_style_radius(box, 18,0);
    lv_obj_set_style_border_color(box, lv_color_hex(a.color),0);
    lv_obj_set_style_border_width(box, 2,0);
    lv_obj_clear_flag(box, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);

    lv_obj_t *dot = lv_obj_create(box); lv_obj_remove_style_all(dot);
    lv_obj_set_size(dot, 36,36); lv_obj_align(dot, LV_ALIGN_LEFT_MID, 12, 0);
    lv_obj_set_style_radius(dot,18,0);
    lv_obj_set_style_bg_color(dot, lv_color_hex(a.color),0);
    lv_obj_set_style_bg_opa(dot, 60,0);
    lv_obj_set_style_border_color(dot, lv_color_hex(a.color),0);
    lv_obj_set_style_border_width(dot,1,0);
    lv_obj_t *dl = lv_label_create(dot); lv_label_set_text(dl, a.icon);
    lv_obj_set_style_text_color(dl, lv_color_hex(a.color),0);
    lv_obj_set_style_text_font(dl, &lv_font_montserrat_18,0); lv_obj_center(dl);

    lv_obj_t *t1=lv_label_create(box); lv_label_set_text(t1,"ACHIEVEMENT UNLOCKED");
    lv_obj_set_style_text_color(t1, lv_color_hex(COL_MUTED2),0);
    lv_obj_set_style_text_font(t1, &lv_font_montserrat_12,0);
    lv_obj_set_style_text_letter_space(t1, 3, 0);
    lv_obj_align(t1, LV_ALIGN_TOP_LEFT, 60, 10);

    lv_obj_t *t2=lv_label_create(box); lv_label_set_text(t2, a.name);
    lv_obj_set_style_text_color(t2, lv_color_hex(a.color),0);
    lv_obj_set_style_text_font(t2, &lv_font_montserrat_18,0);
    lv_obj_align(t2, LV_ALIGN_BOTTOM_LEFT, 60, -8);

    lv_timer_t *tt = lv_timer_create([](lv_timer_t *t){
        lv_obj_t *o = (lv_obj_t*)t->user_data;
        if(o && lv_obj_is_valid(o)) lv_obj_del_async(o);
        lv_timer_del(t);
    }, 2500, NULL);
    tt->user_data = box;
}


// ============================================================================
//  Companion status lines (watch -> phone)
// ============================================================================
static const char *wb_scr_name() {
    if (g_transient_screen != nullptr) {
        if (g_transient_name) return g_transient_name;
        return WK.active ? "Workout" : "App";
    }
    switch (current_screen) {
        case SCREEN_FACE:    return "Face";
        case SCREEN_APPS:    return "Apps";
        case SCREEN_BATTERY: return "Battery";
    }
    return "Face";
}

// Fills the S| line from real values only; unknown fields are left out.
static bool wb_status_fill(char *buf, size_t n) {
    int pct = -1; bool chg = false;
    if (g_has_pmu) { pct = g_pmu.getBatteryPercent(); chg = g_pmu.isCharging(); }
    int off = snprintf(buf, n, "S");
    if (off < 0 || off >= (int)n) return false;
    if (pct >= 0 && pct <= 100 && off + 16 < (int)n)
        off += snprintf(buf + off, n - (size_t)off, "|batt=%d", pct);
    if (g_has_pmu && off + 10 < (int)n)
        off += snprintf(buf + off, n - (size_t)off, "|chg=%d", chg ? 1 : 0);
    if (off + 10 < (int)n)
        snprintf(buf + off, n - (size_t)off, "|scr=%s\n", wb_scr_name());
    return buf[0] != 0;
}

// ---- app switch hint prompt (H| line, only when hints are on) --------------
static lv_obj_t *g_hint_modal=nullptr;
static char g_hint_to[16]="";
static void hint_modal_close(){ if(g_hint_modal){ lv_obj_del(g_hint_modal); g_hint_modal=nullptr; } }
static void hint_no_cb(lv_event_t*){ if(millis()-lastSwipeMs<CLICK_AFTER_SWIPE_MS) return; hint_modal_close(); }
static void hint_yes_cb(lv_event_t*){
    if(millis()-lastSwipeMs<CLICK_AFTER_SWIPE_MS) return;
    char to[16]; strncpy(to,g_hint_to,sizeof(to)-1); to[sizeof(to)-1]=0;
    hint_modal_close();
    if(!to[0]) return;
    if(wb_ieq(to,"SpotifyOS")) launch_os_from_sd("spotifyos.bin","SpotifyOS");
    else if(wb_ieq(to,"LauncherOS")) return_to_launcher();
}
static void wb_show_hint(const char *to){
    if(!to || !to[0]) return;
    const char *label=nullptr;
    if(wb_ieq(to,"SpotifyOS")) label="SpotifyOS";
    else if(wb_ieq(to,"LauncherOS")) label="LauncherOS";
    else return;                        // SportOS: this firmware
    if(g_hint_modal) hint_modal_close();
    strncpy(g_hint_to,label,sizeof(g_hint_to)-1); g_hint_to[sizeof(g_hint_to)-1]=0;
    if(screenIsOff) screen_on();
    lastTouchMs=millis();
    lv_obj_t *scr=lv_scr_act();
    g_hint_modal=lv_obj_create(scr);
    lv_obj_remove_style_all(g_hint_modal);
    lv_obj_set_size(g_hint_modal,LCD_W,LCD_H);
    lv_obj_align(g_hint_modal,LV_ALIGN_TOP_LEFT,0,0);
    lv_obj_set_style_bg_color(g_hint_modal,lv_color_hex(0x000000),0);
    lv_obj_set_style_bg_opa(g_hint_modal,200,0);
    lv_obj_clear_flag(g_hint_modal,LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_flag(g_hint_modal,LV_OBJ_FLAG_CLICKABLE);
    lv_obj_t *card=lv_obj_create(g_hint_modal);
    lv_obj_set_size(card,LCD_W-70,230);
    lv_obj_align(card,LV_ALIGN_CENTER,0,0);
    lv_obj_set_style_bg_color(card,lv_color_hex(0x111111),0);
    lv_obj_set_style_bg_opa(card,LV_OPA_COVER,0);
    lv_obj_set_style_border_color(card,lv_color_hex(ACCENT_CYAN),0);
    lv_obj_set_style_border_width(card,1,0);
    lv_obj_set_style_radius(card,22,0);
    lv_obj_set_style_pad_all(card,20,0);
    lv_obj_clear_flag(card,LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_t *eb=lv_label_create(card);
    lv_label_set_text(eb,"APP SWITCH HINT");
    lv_obj_set_style_text_color(eb,lv_color_hex(ACCENT_CYAN),0);
    lv_obj_set_style_text_font(eb,&lv_font_montserrat_14,0);
    lv_obj_set_style_text_letter_space(eb,3,0);
    lv_obj_align(eb,LV_ALIGN_TOP_MID,0,2);
    char q[48]; snprintf(q,sizeof(q),"Switch to %s?",label);
    lv_obj_t *ql=lv_label_create(card);
    lv_label_set_text(ql,q);
    lv_obj_set_style_text_color(ql,lv_color_hex(0xFFFFFF),0);
    lv_obj_set_style_text_font(ql,&lv_font_montserrat_22,0);
    lv_obj_set_style_text_align(ql,LV_TEXT_ALIGN_CENTER,0);
    lv_obj_set_width(ql,LCD_W-130);
    lv_obj_align(ql,LV_ALIGN_TOP_MID,0,40);
    lv_obj_t *no=lv_btn_create(card);
    lv_obj_set_size(no,130,54); lv_obj_align(no,LV_ALIGN_BOTTOM_LEFT,0,0);
    lv_obj_set_style_radius(no,16,0); lv_obj_set_style_bg_color(no,lv_color_hex(COL_CARD),0);
    lv_obj_set_style_border_color(no,lv_color_hex(COL_BORDER),0); lv_obj_set_style_border_width(no,1,0);
    lv_obj_set_style_shadow_width(no,0,0);
    lv_obj_t *nl=lv_label_create(no); lv_label_set_text(nl,"No");
    lv_obj_set_style_text_color(nl,lv_color_hex(COL_MUTED3),0);
    lv_obj_set_style_text_font(nl,&lv_font_montserrat_18,0); lv_obj_center(nl);
    lv_obj_add_event_cb(no,hint_no_cb,LV_EVENT_CLICKED,NULL);
    lv_obj_t *yes=lv_btn_create(card);
    lv_obj_set_size(yes,130,54); lv_obj_align(yes,LV_ALIGN_BOTTOM_RIGHT,0,0);
    lv_obj_set_style_radius(yes,16,0); lv_obj_set_style_bg_color(yes,lv_color_hex(ACCENT_CYAN),0);
    lv_obj_set_style_shadow_width(yes,0,0);
    lv_obj_t *yl=lv_label_create(yes); lv_label_set_text(yl,"Yes");
    lv_obj_set_style_text_color(yl,lv_color_hex(0x000000),0);
    lv_obj_set_style_text_font(yl,&lv_font_montserrat_18,0); lv_obj_center(yl);
    lv_obj_add_event_cb(yes,hint_yes_cb,LV_EVENT_CLICKED,NULL);
}

// =====================================================================
//  Boot / loop
// =====================================================================
void setup(){
    wb_os_mark("SportOS");     // LauncherOS reads this to see where it came back from
    time_restore_from_nvs();   // adopt the shared clock before anything shows a time
    hw_boot();
    splash_show();
    load_player();
    load_settings();
    load_motion_reference();
    load_user_presets();
    // BLE starts at boot only when a phone was connected before
    // (/DualCore/last_phone.txt).  Otherwise it stays off until Settings.
    wb_boot();
    build_screen_face();
    build_screen_apps();
    build_screen_battery();
    current_screen = SCREEN_FACE;
    lv_scr_load_anim(screens[SCREEN_FACE], LV_SCR_LOAD_ANIM_FADE_ON, 260, 0, false);
    lastTouchMs = millis();
    lastWakeMs = lastTouchMs - WAKE_GRACE_MS; // startup gets a full 15 s idle timer
}
void loop(){
    // Support both the demo's custom tick and a standard LVGL 8 config.
#if !defined(LV_TICK_CUSTOM) || (LV_TICK_CUSTOM == 0)
    static uint32_t last_lv_ms = millis();
    uint32_t lv_now = millis();
    lv_tick_inc(lv_now - last_lv_ms);
    last_lv_ms = lv_now;
#endif
    // Keep LVGL workout timers and the daily pedometer alive when dark.
    lv_timer_handler();
    imu_tick();
    workout_engine_tick();
    plus_tick();
    wb_service();               // apply a pending Bluetooth on/off from Settings
    wb_run_service();           // R| run-log line on connect / new saved run
    uint32_t now = millis();
    if(g_sp_flash && (int32_t)(now - g_sp_flash_until) >= 0){ lv_obj_del(g_sp_flash); g_sp_flash = nullptr; }

    if(!screenIsOff && g_pending_swipe != 0 && g_transient_screen == nullptr && g_hint_modal == nullptr){
        int ev = g_pending_swipe; g_pending_swipe = 0;
        lastSwipeMs = now;
        goto_screen(current_screen + ev);
    }

    static uint32_t tB=0;
    if(now-tB > 1000){
        tB = now;
        if(current_screen == SCREEN_BATTERY) update_battery_screen();
        comp_set_refresh();     // companion row: name + connected state
    }

    static uint32_t t1=0;
    if(now-t1 > 2000){
        t1 = now;
        if(g_transient_screen) tick_top();
    }

    // v3: drain pending achievement toast (set from save context, rendered here)
    if(g_ach_toast >= 0){
        int id = g_ach_toast; g_ach_toast = -1;
        show_ach_toast(id);
    }

    // Persist and roll the daily pedometer every minute whether the AMOLED
    // is visible or dark. Screen-off never suspends this loop or the IMU.
    static uint32_t t_save = 0;
    if(now - t_save > 60000){
        t_save = now;
        daily_rollover_tick();
        save_settings();
        // also unlock daily-10k badge live, not just post-session
        if(S.today_steps >= 10000) unlock_ach(ACH_STEPS_10K);
    }

    // BOOT long-press -> Launcher
    static uint32_t btn_t = 0;
    static bool btn_was_down = false;
    if(digitalRead(BOOT_BTN) == LOW){
        lastTouchMs = millis();
        if(screenIsOff) screen_on();
        if(!btn_was_down){ btn_t = now; btn_was_down = true; }
        else if(now - btn_t > 1500) return_to_launcher();
    } else btn_was_down = false;

    screen_power_tick();
    delay(3);
}
