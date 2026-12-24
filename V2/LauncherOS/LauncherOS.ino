// ============================================================================
//  LauncherOS.ino   --   DualCore Watch launcher  (LVGL 8.3 / 8.4)
//  ----------------------------------------------------------------------------
//  ----------------------------------------------------------------------------
//  v1.2-XANDER -- PUSH-TO-TALK (one press, executes by itself).
//      * press BOOT anywhere in the launcher -> the mic opens and ESP_SR
//        MultiNet listens in COMMAND mode (no wake word needed)
//      * the match runs on its own: immediately after a "HEARD:" flash, or
//        when the ~6 s window closes if it heard nothing
//      * a second press only shortens the wait; the 6 s cap guarantees a
//        session can never hold the mic
//      * needs the 'model' partition in partitions.csv and srmodels.bin
//        flashed at 0x910000; without it voice disables itself and the
//        rest of the launcher is unaffected
//  ----------------------------------------------------------------------------
//  v1.1-XANDER -- VOICE-READY COMMAND LAYER (this pass).
//      * Xander's console now ACTS on its commands.  Every intent in the
//        voice spec (clock, brightness, radios, battery, memory, flash, SD,
//        system, restart/shutdown) calls a real launcher function instead
//        of printing a canned sentence.
//      * All ten OS .bin names are launchable from voice-shaped phrases:
//        "open AstroOS", "spotifyos", "go to dual link".  Names resolve
//        against the SD scan from boot, so an app that is not on the card
//        gets an honest answer instead of a dead tap or a bad flash.
//      * Mood handles on top of the names: "it's go time" -> SportOS,
//        "I'm bored" -> GameOS, "boot some tunes" -> SpotifyOS,
//        "take me to the stars" -> AstroOS, and ~60 more in kOs.
//      * kPhrase is written in the shape a recogniser returns (plain words,
//        no punctuation), so a speech front-end only has to hand over text.
//      * 12/24-hour clock, brightness and the wake level persist under
//        "dcw" (t24 / bright).  screen_on() now restores the saved level
//        instead of snapping back to 140 -- that was a latent bug.
//
//      NOTE ON AUDIO: the wake-word model is NOT compiled into the launcher.
//      The factory slot is 3 MB and the EI WATCH model alone is 2.5 MB, so
//      the voice front-end stays in the separate Xander sketch (Xander/);
//      this layer is what that front-end will hand recognised intents to.
//  ----------------------------------------------------------------------------
//  v7.1 -- UNIVERSAL CLOCK (shared time contract, see TIME_CONTRACT.md).
//      * the wall clock lives in ONE place: NVS "rtcsave" (t = epoch,
//        gmt = offset in SECONDS, seq, man, src).  The SHARED TIME BLOCK
//        below is inlined verbatim into every app under V2/.
//      * THE BUG THIS FIXES: the epoch rides in the chip's RTC across a
//        launcher <-> module reboot, but the TIMEZONE lives in the C
//        library's RAM-only TZ string and dies on EVERY reboot.  Every app
//        now re-applies TZ from the snapshot at boot, so UTC+8 renders as
//        UTC+8 everywhere instead of UTC.
//      * the launcher WRITES the clock to the chip (settimeofday) + NVS at
//        every sync point, when GMT_OFFSET is (re)read, every 5 min, on
//        entering deep sleep, and immediately before it reboots into an
//        app -- and ADOPTS the snapshot on the way back when a module
//        moved it.
//
//  v7.0 (merged) -- 11 themes, card-based Settings, launcher styles, 3D
//                   carousel loader, developer info, factory reset.
//
//      * THEME ENGINE  (11 built-in themes; "OG LauncherOS" is the default
//        and reproduces the pre-merge visual identity 1:1.  The remaining
//        10 themes come from v7.0.)  Selection is persisted in NVS under
//        the "wctheme"/"idx" key.  All UI elements (cards, pills, arcs,
//        sliders, toggles, loaders) read from theme_primary() / accent /
//        bg / fg / warn / danger.
//
//      * CARD-BASED SETTINGS SCREEN.  Toggle / Slider / Dropdown / Action
//        rows for WiFi, BLE, Haptics, Brightness (20-255), Theme,
//        Launcher Style, Quick-swap Wallpaper, Open Wallpaper Picker,
//        Open Developer Info, Reconnect WiFi, Factory Reset, Deep Sleep.
//        The base's storage summary card + full-screen wallpaper picker
//        are preserved -- picker opens as a subview from the Wallpaper
//        card row.
//
//      * LAUNCHER STYLES  (persisted as "launcher_style" in NVS).
//          - PILL (default):   the base's categorised pill list with
//                              Favourites + categories.txt bucketing.
//          - COVERFLOW:        3D-style infinite carousel (from v7.0),
//                              flat list of .bins.
//          - GRID:             scrollable tile grid (from v7.0),
//                              flat list of .bins.
//
//      * 3D CAROUSEL .BIN LOADER.  The OTA copy screen now renders a
//        subtly rotating ring of card slices around the progress %.
//        Real progress, ETA, and error handling are preserved.  If PSRAM
//        allocation for the ring fails we fall back to the v6.4 bar.
//
//      * FACTORY RESET modal + DEVELOPER INFO subview  (heap, PSRAM,
//        app / wallpaper counts, active theme, OS version).
//
//      * Everything from the v6.4 base is untouched: click-guard input,
//        release hysteresis, boot-partition anchor, category-based
//        favourites-first pill list, NVS app-list cache, twice-daily
//        NTP resync, deep sleep, wake-from-BOOT, brightness fades, OTA
//        size pre-check on .bin launch.
//  ----------------------------------------------------------------------------
//  v6.4 -- Settings screen + wallpaper picker + categorised app list.
//      * NEW screen inserted between APPS and BATTERY.  Swipe order is
//        now  FACE  <->  APPS  <->  SETTINGS  <->  BATTERY.
//      * Wallpaper picker: a scrollable 2-column grid on the Settings
//        screen shows every /WATCH/PHOTOS/*.bin as a tappable tile.
//        Tap = apply + persist (writes the same NVS "wp_idx" key the
//        long-press-on-face path used).  The current wallpaper is
//        highlighted with a gold border + star badge.
//      * Watch-face is now READ-ONLY: tapping or long-pressing it no
//        longer changes the wallpaper.  The whole "tap zone" object and
//        the face_tap_cb wiring have been removed -- the only way to
//        change the wallpaper is now the Settings picker.  Swipes across
//        the face still work (they're handled at the indev level).
//      * Storage summary cards on Settings: "bin" (N apps) and "PHOTOS"
//        (N wallpapers).  Currently informational -- lays the groundwork
//        for tap-to-manage later.
//      * App list is now bucketed.  If /WATCH/bin/categories.txt exists
//        (format:  AppName = Category  per line, # for comments), the
//        Apps screen shows Favourites first, then each Category as its
//        own section header + pill run, then an "Other" bucket for
//        anything unlisted.  With no categories.txt on the card the
//        list falls back to the v6.3 flat favourites-first layout.
//  ----------------------------------------------------------------------------
//  v6.3 -- battery pass + scrollable pill app list (favourites preserved).
//      Battery (all existing features and wake paths UNCHANGED):
//        * POWER_SAVE turned ON by default: CPU 80 MHz idle, BT off, WiFi
//          off between 12 h NTP resyncs, charge LED off.
//        * Light-sleep-when-off enabled with a 250 ms touch-poll tick.
//          BOOT button (GPIO0, ext1) still wakes the watch INSTANTLY --
//          this is the exact "current boot sequence" path the user wants
//          preserved.  Manual "Sleep Now" deep sleep is unchanged.
//        * Adaptive loop() idle (driven by LVGL's next-timer hint) so the
//          SoC isn't busy-looping at 5 ms while the UI is static.
//        * PMU re-read every 15 s (or 5 s while charging) instead of 3 s.
//        * Default brightness 180 -> 140 (~25 % less AMOLED current,
//          still fully readable outdoors).
//        * I2C bus at 400 kHz so touch + PMU transactions finish ~4x faster.
//        * WiFi sync window uses modem-sleep + lower TX power.
//      App list: replaced the 3-column tile grid with a scrollable column
//      of vertical pills.  Favourite styling is intact (gold border, gold
//      name, star badge on the right) and favourites still render first
//      with the same thin divider before the rest of the apps.
//  ----------------------------------------------------------------------------
//  v6.2 -- wake-time fix + 3-column app grid + favourites-first divider.
//      * Sleep/wake time bug: after waking the panel showed the OLD time
//        (the time-of-sleep) for up to a second.  Two root causes:
//          (1) screen_on() invalidated + faded up BEFORE the 1 Hz tick
//              had a chance to refresh face_time/face_date, so the user
//              saw the stale pre-sleep frame brighten.
//          (2) time_restore_from_nvs() ran unconditionally at the top of
//              setup() and settimeofday()-ed the NVS snapshot back into
//              the RTC -- but the RTC was still ticking across deep sleep
//              (we pinned RTC_PERIPH ON), so this REWOUND the clock back
//              to the moment we slept.  Now we check the RTC first and
//              only restore from NVS on a true cold boot.
//      * App grid: replaced the v5.x card list with a 3-column rounded-
//        square tile grid.  Favourites are rendered first with a gold
//        border + gold name text, followed by a thin full-width divider,
//        then the rest of the apps in cyan-bordered tiles.  Long-press
//        still toggles starred status.  See APP_TILE_SIZE / APP_TILE_GAP
//        tunables for layout.
//  ----------------------------------------------------------------------------

//  v5.14 -- "Post-swipe click-guard" (kills accidental app launch).
//      * Real cause of "screen turns off on second swipe": rapid flicks
//        that don't travel >25 px register as taps (dx=0 dy=0).  On the
//        Apps screen those taps hit an app tile -> load_app_from_sd ->
//        the panel shows the "Loading..." screen, fades down, reboots.
//        From the user's POV that looks identical to "the screen turned
//        off."
//      * Fix: CLICK_AFTER_SWIPE_MS = 350 ms guard.  After any swipe is
//        consumed, all LVGL CLICKED events on the watch face, app list,
//        WiFi reconnect button and Sleep Now button are suppressed for
//        350 ms.  A genuine deliberate tap still works (just wait 1/3 s
//        after the swipe); a rapid follow-up flick can no longer
//        accidentally launch anything.
//      * Log line "[TOUCH] click suppressed (post-swipe guard)" so you
//        can confirm in the serial monitor that it's firing.
//  ----------------------------------------------------------------------------
//  v5.13 -- release hysteresis (FT3168 single-sample fingers=0 flicker).
//      * THE real root cause of tap-to-off: the FT3168 occasionally
//        returns fingers=0 for a single sample mid-touch (I2C flicker /
//        capacitive noise).  Without hysteresis, that one bad sample
//        fires a false release, touchActive flips to false, and the
//        screen-off countdown starts running even though the finger
//        never actually lifted.
//      * Fix: require RELEASE_HYSTERESIS = 3 consecutive fingers=0 reads
//        before declaring the finger gone.  At LVGL's ~30 ms indev
//        poll that's ~90 ms -- imperceptible to humans but easily long
//        enough to outlast any single-sample blip.
//      * Dropped the v5.12 `digitalRead(TP_INT) == LOW` keep-alive layer:
//        TP_INT pulses low on each new-data IRQ rather than holding low
//        while a finger is on the panel, so it was an unreliable signal.
//        Now that touchActive is hysteresis-backed, it's reliable alone.
//        (TP_INT is still used for the WAKE-from-off path, which only
//        needs to catch the pulse, not measure duration.)
//  ----------------------------------------------------------------------------
//  v5.12 -- belt + braces keep-alive (superseded by v5.13 hysteresis).
//      * SCREEN_OFF_TIMEOUT_MS bumped 5000 -> 15000.  5 s was too short
//        for a watch face; 15 s matches typical smartwatch behaviour.
//      * Three INDEPENDENT keep-alive layers, ANY of which suspends the
//        auto-timeout:
//          (1) touchActive flag (from indev callback)
//          (2) digitalRead(TP_INT) == LOW  -- the hardware "finger on
//              panel" line.  Bypasses I2C-polling flicker where the
//              FT3168 momentarily reports fingers=0 mid-touch and the
//              indev callback fires a spurious release.
//          (3) WAKE_GRACE_MS = 2000 ms post-wake window during which
//              the auto-timeout cannot fire at all.  Stops any "tap to
//              wake -> immediately falls asleep again" edge case.
//      * Net effect: while ANY of (touch-active OR TP-INT-low OR within
//        2 s of wake) is true, lastTouchMs is forced to `now` -- the
//        timer literally cannot count down.
//  ----------------------------------------------------------------------------
//  v5.11 -- side PWR button toggle restored (it wasn't the tap-off cause).
//      * Side button short press goes back to toggling screen on/off, but
//        the 400 ms debounce from v5.10 is kept so a noisy IRQ line can't
//        double-fire and immediately toggle back.
//  ----------------------------------------------------------------------------
//  v5.10 -- attempted fix (REVERTED): made the side PWR button wake-only,
//        thinking the AXP2101 PKEY IRQ was firing falsely from touch noise.
//        User confirmed the tap-to-off bug persisted with the side button
//        disabled, so the side button was NOT the cause -- toggle restored.
//  ----------------------------------------------------------------------------
//  v5.9 -- "Pause-while-touching" pass.
//      * Screen-off countdown is now LITERALLY paused while a finger is on
//        the panel (touchActive == true).  Before, only press *samples*
//        reset the timer -- if the indev poll skipped a beat under load,
//        a long swipe that straddled the deadline could fire screen_off()
//        mid-gesture.  Now the timer cannot tick down at all while you're
//        touching the watch, no matter how slow the swipe.
//  ----------------------------------------------------------------------------
//  v5.8 -- "Smooth everywhere" pass.
//      * New fade_brightness(target, dur_ms) helper -- ramps the AMOLED
//        in 12 steps and pumps LVGL between each step.  No more snap-bright
//        / snap-black anywhere on the device.
//      * screen_on  fades 0 -> 180 in 200 ms (after repainting the new
//        frame first, so users never see a stale buffer brighten).
//      * screen_off fades 180 -> 0 in 220 ms instead of slamming to black.
//      * App launch: copy-screen loads with a 180 ms FADE_ON cross-fade,
//        then the panel fades down to 0 over 280 ms BEFORE esp_restart()
//        so the chip-reboot moment looks intentional, not crashy.
//      * Boot: panel starts at brightness 0; we render the first splash
//        frame then fade up to 180 over 260 ms.  Power-on is a soft rise.
//      * Splash -> watch face transitions with a 260 ms FADE_ON instead
//        of the old hard cut.
//      * deep_sleep_now() fades to black before powering down.
//  ----------------------------------------------------------------------------
//  v5.7 -- "Calmer boot + bulletproof tap-timeout" pass.
//      * Splash redesigned: dropped the 3 concentric pulsing/rotating arcs
//        and the top-to-bottom scanline sweep (felt like "huge cycles").
//        Replaced with a single soft pulsing dot, static title, thin
//        progress bar, subtle hardware-ID footer.  Reads as calm + premium.
//      * Removed letter-by-letter slide-in -- title fades in cleanly instead.
//      * Screen-off countdown is now explicitly "5 s timer that resets on
//        every tap": press samples, swipe-release, screen switches and
//        wake-taps all stamp `lastTouchMs`, closing the edge case where a
//        flick landing near the deadline could fire screen_off() mid-swipe.
//  ----------------------------------------------------------------------------
//  v5.6 -- "MiniOS-parity smooth switching" pass.
//      * Removed NAV_COOLDOWN_MS gating in goto_screen.  Back-to-back swipes
//        now fire at the speed of the finger, just like S3_MiniOS_206.
//      * Removed g_suppress_touch_until / WAKE_TOUCH_SUPPRESS_MS dead-weight
//        (it was already 0 -- the dispatch branch is gone entirely).
//      * Removed rounder_event_cb.  MiniOS doesn't snap flush regions and
//        the CO5300 panel handles unaligned areas fine -- saves a few cycles
//        on every flush, so the post-swipe redraw lands faster.
//      * Screen transition changed from LV_SCR_LOAD_ANIM_NONE (jarring) to
//        a 120 ms LV_SCR_LOAD_ANIM_FADE_ON cross-fade.  Reads as "instant"
//        to the eye but masks the swap -- this is the MiniOS feel.
//      * Tap detection consolidated: PR -> REL drives LVGL clickable widgets
//        directly (matches MiniOS, no parallel tap event needed).
//      * TAP_THRESHOLD_PX = 20, SWIPE_THRESHOLD_PX = 25  (1:1 with MiniOS).
//  ----------------------------------------------------------------------------
//  v5.2 fixes (swipe-not-working repair):
//      * my_touchpad_read no longer clears FT3168->IIC_Interrupt_Flag.
//        That stomp was preventing the Arduino_FT3x68 driver from
//        returning fresh X/Y mid-drag, so swipes stalled at the start
//        coordinate (dx/dy ~ 0) and never crossed the threshold.
//        Tap-to-wake kept working (a single PR event was registered)
//        but the carousel never advanced. Now matches the proven
//        S3_MiniOS_206 indev pattern exactly.
//      * goto_screen() normalises the target index BEFORE the
//        same-screen guard, so 2 -> 0 and 0 -> 2 transitions work.
//      * SWIPE_THRESHOLD 30 -> 25 px to match the MiniOS feel.
//      * USBSerial swipe debug lines kept (TOUCH Start / End / Swipe).
//  ----------------------------------------------------------------------------
//  v5 changes (unchanged):
//      - tileview removed; three independent screens.
//      - Screens: 0 = WATCH FACE, 1 = APPS, 2 = BATTERY.
//      - Manual touch-delta swipe detection inside the indev callback.
//      - Battery screen with big percentage arc + "X h Y min" estimate.
//      - Boot splash with letter-by-letter title slide.
//      - Favourites, wallpapers, NTP, BOOT return helper, OTA loader,
//        screen-off, etc.
// ============================================================================

#include <Arduino.h>
#include <FS.h>
#include <SD_MMC.h>
#include <Wire.h>
#include <WiFi.h>
#include <HTTPClient.h>
#include <WiFiClientSecure.h>
#include <mbedtls/sha256.h>
#include <Preferences.h>
#include <time.h>
#include <sys/time.h>
#include <memory>

#include "Arduino_GFX_Library.h"
#include "Arduino_DriveBus_Library.h"
#include "lv_conf.h"
#include "lvgl.h"

// v1.2 push-to-talk. These pull in ESP-IDF headers via sdkconfig, so they go
// LAST: everything above is already compiled against the Arduino macros it
// expects, and the IDF includes cannot disturb LVGL/GFX.
#include "ESP_I2S.h"
#include "ESP_SR.h"
#include "esp_heap_caps.h"

// ---- Heap helpers (esp_heap_caps for PSRAM draw-buffer + wallpaper) -------
// NOTE (LVGL 8.4 conversion): the v9 lv_*_core allocator overrides
// (lv_malloc_core / lv_realloc_core / lv_free_core / lv_mem_*_core, which
// used the v9-only lv_result_t / LV_RESULT_OK types) do NOT exist in
// LVGL 8.4 and have been removed.  In 8.4 the LVGL object pool is sized by
// LV_MEM_SIZE in lv_conf.h (LV_MEM_CUSTOM 0), exactly as the v6.4 base
// shipped.  To route LVGL's object pool into PSRAM instead, set
// LV_MEM_CUSTOM 1 in lv_conf.h and point LV_MEM_CUSTOM_ALLOC/FREE/REALLOC
// at ps_malloc/free/realloc.  The large buffers (LVGL draw buffer +
// wallpaper framebuffer) are already allocated straight from PSRAM via
// heap_caps_malloc() at their call sites.
#include "esp_heap_caps.h"
#include <string.h>

#define XPOWERS_CHIP_AXP2101
#include "XPowersLib.h"

// v1.6 wake word.  The Edge Impulse "WATCH" model (installed as
// WATCH_inferencing 1.0.1) supplies the one thing MultiNet cannot: a reliable
// "Xander".  Class index is resolved by name at boot, so a re-export with a
// different class order still works.  No .ino of its own -- it is a library.
#include <WATCH_inferencing.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#include <esp_ota_ops.h>
#include <esp_partition.h>
#include <esp_image_format.h>
#include <esp_app_format.h>      // ESP_APP_DESC_MAGIC_WORD
#include <esp_task_wdt.h>        // fed during the swap flash loops
#include <esp_system.h>
#include <esp_sleep.h>
#include <esp_bt.h>
#include <esp32-hal-cpu.h>

#include "HWCDC.h"
HWCDC USBSerial;

// ============================================================================
//  POWER-SAVING TUNABLES   (set POWER_SAVE 0 to disable everything below)
// ============================================================================
// v6.3 battery pass: ALL power-saving features are now ON by default.
//   * CPU drops to 80 MHz on idle screens   (~halves SoC draw)
//   * btStop() at boot                       (~5-10 mA)
//   * WiFi off after NTP, woken every 12 h   (<0.02 % radio uptime)
//   * Light sleep while screen is off        (~25 mA -> ~2-4 mA average)
//   * BOOT button always wakes instantly via ext1 (RTC-capable GPIO0)
#define POWER_SAVE              1

// Drop CPU from 240 MHz to this when sitting on a static screen.
// 80 MHz still runs the AMOLED + LVGL smoothly and roughly halves CPU draw.
#define CPU_FREQ_IDLE_MHZ      80
#define CPU_FREQ_BUSY_MHZ     240

// Default panel brightness (0-255).  AMOLED current scales ~linearly with
// pixel brightness, so dropping from 180 (~70%) to 140 (~55%) is the single
// biggest screen-on win.  Still fully readable outdoors on this panel.
#define DEFAULT_BRIGHTNESS    140

// Once NTP has synced, WiFi is turned OFF entirely.  We turn it back on
// every WIFI_RESYNC_INTERVAL_MS to refresh the clock then shut it again.
// 12 h is plenty -- the ESP32-S3 RTC drifts <2 s/day, and we re-anchor
// twice per day for a watch-quality clock at almost zero radio cost.
#define WIFI_RESYNC_INTERVAL_MS  (12UL * 60UL * 60UL * 1000UL)  // 12 hours

// When the screen is dark we drop the SoC into light sleep and only wake on
// either (a) BOOT (GPIO0) or the side POWER button (GPIO10, the AXP2101 IRQ
// line) via ext1 -- instant wake, no touch and no poll needed -- or (b) a
// 250 ms timer tick so we can poll the FT3168 TP_INT line (GPIO38 is not
// RTC-IO-capable on every S3 variant, so we don't trust ext1 for it).  250 ms
// is the sweet spot: users can't perceive the touch-wake latency but standby
// draw drops from ~25 mA -> ~2-4 mA average.
#define LIGHT_SLEEP_WHEN_OFF    1
#define LIGHT_SLEEP_POLL_MS    500     // v2.11: 250 -> 500 ms; the dark tick was the ~3 mA

// v2.13d: peripherals that were awake for no reason.
//   * There is NO IMU driver in this sketch -- the only "IMU" strings in it are
//     inside two knowledge articles -- so there is nothing to switch off there.
//   * Bluetooth: btStop() in setup().  WiFi: WIFI_OFF until a sync is asked
//     for.  Mic / speaker codec: started only for a PTT window (and now powered
//     back down when the window closes, see es7210_sleep()).
//   * The SD card was the exception: mounted at boot and left mounted through
//     every dark phase.  Set this to 0 to keep it mounted (old behaviour) if a
//     card ever fails to come back after a wake.
#define SD_SLEEP_WHEN_DARK      1

// v2.0 boot protocol types.  Same placement rule as PmState just below: the
// Arduino builder injects its generated prototypes immediately before the first
// function definition, and bk_rec_save()/bk_install()/bk_rollback() take a
// BootRec &, so this type has to be nameable above that point.  Left down beside
// the engine it fails the whole sketch with "'BootRec' does not name a type".
#define BK_NS        "dualboot"
#define BK_SV        2            // v2.16: the record now carries the kind
#define BK_ATT_OTA   2            // budget for otadata-only phases
#define BK_ATT_WRITE 3            // budget for write phases
#define NEXTBOOT_FILE "/WATCH/nextboot.txt"   // v2.16: SD marker, outside /WATCH/DualBoot/

enum : uint8_t { BK_IDLE = 0, BK_PREPARED, BK_ARMED, BK_INSTALLING, BK_INSTALLED };
// v2.16: which operation owns the transaction.  The launcher update and the
// DualBoot switch are two separate entry points with two separate images.
enum : uint8_t { BK_KIND_NONE = 0, BK_KIND_LAUNCHER, BK_KIND_DUALBOOT };
enum : uint8_t {
    BK_WHY_NONE = 0, BK_WHY_NO_CARD, BK_WHY_NO_IMAGE, BK_WHY_BAD_IMAGE,
    BK_WHY_BATTERY, BK_WHY_CLONE_UNBOOTABLE, BK_WHY_ORPHAN_HOME,
    BK_WHY_WRITE, BK_WHY_VERIFY, BK_WHY_BOOTSLOT,
    BK_WHY_RB_VERIFY, BK_WHY_RB_WRITE, BK_WHY_RESUME,
    BK_WHY_MARKER, BK_WHY_NOT_DUALBOOT
};

//  Forward declarations for the Xander record types.  The Arduino builder
//  splices the generated prototypes in above the first function definition,
//  so every type named in a signature has to be visible this early even though
//  the full definitions sit with the article/puzzle library further down.
struct XPuzzle;
struct XArticle;

struct BootRec {
    uint8_t  phase = BK_IDLE;
    uint8_t  kind  = BK_KIND_NONE;    // v2.16: 1 = launcher update, 2 = DualBoot switch
    uint32_t tx = 0, ilen = 0, icrc = 0, clen = 0, ccrc = 0;
    uint8_t  att = 0, why = BK_WHY_NONE;
    String   path;
};

// Watch-face types named in the inlined watch_face.h signatures.  The Arduino
// builder splices its generated prototypes in above the first function
// definition, so these forward declarations must sit this early.
struct WfJson;
struct WfLayer;
struct WfFace;
struct WbMusicState;

// v1.6 power states.  Declared here -- above the first function definition --
// because the Arduino builder injects generated prototypes at that point, and
// any prototype that mentions PmState has to see this enum first.
enum PmState {
    PM_ACTIVE = 0,
    PM_IDLE,            // reserved: v2.1 never enters it (no auto-dim)
    PM_NIGHT,
    PM_CHARGING,
    PM_LOW_BATT,
    PM_CRITICAL,
    PM_SCREEN_OFF,
    PM_STATE_COUNT
};

// Profiles live up here for the same reason: pm_prof() returns this type, so
// its generated prototype has to be able to name it.
enum PmProfileId { PMP_SAVER = 0, PMP_BALANCED = 1, PMP_PERFORMANCE = 2, PMP_COUNT = 3 };
struct PmProfileDef {
    const char *name;
    uint8_t  idle_bright;
    uint8_t  night_bright;
    uint8_t  low_bright;
    uint16_t cpu_active_mhz;
    uint16_t cpu_idle_mhz;
    uint16_t cpu_off_mhz;
    bool     wifi_ok;
    // v1.9: dark-screen time before the SoC parks in deep sleep.  0 = never.
    // Deep sleep costs a full reboot to answer (see pm_auto_deep), so the
    // performance profile does not do it.
    uint32_t deep_after_ms;
};
// ============================================================================

// ============================================================================
//  v7.0 THEME ENGINE  --  11 built-in themes.
//
//  Index 0 is "OG LauncherOS", which reproduces the pre-merge palette
//  1:1 (cyan primary + gold accent on true-black), so an existing user
//  who never touches Settings sees zero visual change.  Indices 1..10
//  are the 10 v7.0 built-ins, in the exact order v7.0 shipped them
//  (MilSpec Green -> Nord).
//
//  Colors are stored as 0xRRGGBB.  Wrap with lv_color_hex() at the
//  call site.  All base UI now routes through these accessors, so a
//  dropdown change in Settings propagates to every screen after we
//  rebuild them once (theme_apply_and_rebuild()).
// ============================================================================
struct LTheme {
    const char *name;
    uint32_t primary, accent, bg, fg, warn, danger;
};
static const LTheme kThemes[] = {
    // OG LauncherOS -- exact v6.4 palette.
    { "OG LauncherOS", 0x00E5FF, 0xFFB300, 0x000000, 0x141414, 0xFFB300, 0xFF4040 },
    // v7.0 built-ins (order preserved from LauncherOS1.ino).
    { "MilSpec Green", 0x9BD16A, 0x5FA046, 0x0B140A, 0x2F3F26, 0xE5B14F, 0xE5484D },
    { "Amber CRT",     0xFFB300, 0xFF7A00, 0x140A00, 0x3F2600, 0xFFEA00, 0xFF3B30 },
    { "Arctic",        0xEAF6FF, 0x66C0FF, 0x081018, 0x2A3F5A, 0xFFD54F, 0xFF6B6B },
    { "Desert Tan",    0xE8C48B, 0xB07A3A, 0x191308, 0x4B3820, 0xFFC857, 0xE05B49 },
    { "Night-Vision",  0x9EFF6E, 0x39FF14, 0x040A04, 0x18331A, 0xE7FF3B, 0xFF3B30 },
    { "Blood-Red",     0xFF4A4A, 0xE81E1E, 0x140404, 0x3F1010, 0xFFB03A, 0xFF1E1E },
    { "Cyber-Cyan",    0x50E3FF, 0x00C7C7, 0x030913, 0x113344, 0xFFEE58, 0xFF476F },
    { "Synthwave",     0xFF6EC7, 0x9B5DE5, 0x0F0518, 0x3A1F55, 0xF15BB5, 0xF15BB5 },
    { "Terminal Mono", 0xEDEDED, 0x8AE234, 0x000000, 0x2A2A2A, 0xE6DB74, 0xF92672 },
    { "Nord",          0xE5E9F0, 0x88C0D0, 0x2E3440, 0x4C566A, 0xEBCB8B, 0xBF616A },
};
static const int kThemeCount = sizeof(kThemes) / sizeof(kThemes[0]);
static int  g_theme_idx = 0;

static inline const LTheme &theme() { return kThemes[g_theme_idx]; }
static inline uint32_t theme_primary() { return theme().primary; }
static inline uint32_t theme_accent()  { return theme().accent;  }
static inline uint32_t theme_bg()      { return theme().bg;      }
static inline uint32_t theme_fg()      { return theme().fg;      }
static inline uint32_t theme_warn()    { return theme().warn;    }
static inline uint32_t theme_danger()  { return theme().danger;  }
static inline int      theme_count()   { return kThemeCount;     }
static inline const char *theme_name_at(int i) {
    return (i >= 0 && i < kThemeCount) ? kThemes[i].name : "";
}

// ---- v7.0 LAUNCHER STYLE (persisted) --------------------------------------
// PILL       = base's categorised pill list w/ Favourites (default).
// COVERFLOW  = infinite 3D carousel, flat list of .bins.
// GRID       = scrollable tile grid, flat list of .bins.
enum LauncherStyle : uint8_t {
    LS_PILL      = 0,
    LS_COVERFLOW = 1,
    LS_GRID      = 2,
};
static LauncherStyle g_launcher_style = LS_PILL;

// ---- v7.0 forward declarations (definitions live near the end of file) ----
static void theme_load_from_nvs();
static void theme_save(int idx);
static void launcher_style_load_from_nvs();
static void launcher_style_save();
static void rebuild_all_screens_and_reload(int keep_current);
static void populate_apps_coverflow(lv_obj_t *parent);
static void populate_apps_grid(lv_obj_t *parent);
static void apps_header_grid(lv_obj_t *s);
static void apps_header_carousel(lv_obj_t *s);
static void cards_on_hints_cb(lv_event_t *e);
static const char *wb_scr_name();
static bool wb_status_fill(char *buf, size_t n);
static bool wb_face_commit(const uint8_t *buf, size_t len, char *id_out, size_t id_n, char *err, size_t errn);
static lv_obj_t *card_toggle(lv_obj_t *parent, const char *title,
                             const char *subtitle, bool initial,
                             lv_event_cb_t cb);
static void card_slider(lv_obj_t *parent, const char *title,
                        const char *subtitle, int lo, int hi, int val,
                        lv_event_cb_t cb);
static void card_dropdown(lv_obj_t *parent, const char *title,
                          const char *subtitle, const char *opts,
                          int selected, lv_event_cb_t cb);
static void card_action(lv_obj_t *parent, const char *title,
                        const char *subtitle, const char *btn_text,
                        uint32_t accent, lv_event_cb_t cb);
static void cards_on_brightness_cb(lv_event_t *e);
static void cards_on_theme_cb(lv_event_t *e);
static void cards_on_style_cb(lv_event_t *e);
static void cards_on_quick_wp_cb(lv_event_t *e);
static void cards_on_wifi_cb(lv_event_t *e);
static void cards_on_ble_cb(lv_event_t *e);
static void cards_on_haptics_cb(lv_event_t *e);
// v1.6 power manager rows
static void cards_on_power_profile_cb(lv_event_t *e);
static void cards_on_timeout_cb(lv_event_t *e);
static void cards_on_night_cb(lv_event_t *e);
static void cards_on_night_sched_cb(lv_event_t *e);
static void cards_on_deep_cb(lv_event_t *e);
static void cards_open_wallpaper_cb(lv_event_t *e);
static void cards_open_developer_cb(lv_event_t *e);
static void cards_factory_reset_cb(lv_event_t *e);
static void cards_deep_sleep_cb(lv_event_t *e);
static void cards_reconnect_wifi_cb(lv_event_t *e);
static void cards_resync_sd_cb(lv_event_t *e);          // v2.8 remount + rescan
static void cards_open_update_cb(lv_event_t *e);        // Stable update check over WiFi
static void cards_on_night_upd_cb(lv_event_t *e);       // Silent Night Check toggle
static void cards_on_upd_days_cb(lv_event_t *e);        // Silent Night Check day gap
static bool upd_night_on();
static int  upd_days_index();
static void ptt_flash(const String &msg, uint32_t holdMs);   // toast, defined below
static bool sd_mount();                                 // v2.8, defined above setup()
static void sd_sleep(const char *why);                  // v2.13d, defined below
static void sd_wake();                                  // v2.13d
static const char *swap_boot_name(const esp_partition_t *p);   // v2.10, defined below
static const esp_partition_t *bk_home();                       // v2.10
static const esp_partition_t *bk_transit();                    // v2.10
static void show_wallpaper_picker();
static void show_developer_info();
static void settings_build();
static void settings_clock_cb(lv_event_t *e);
static lv_obj_t *g_set_bright_lbl = nullptr;
static void show_factory_reset_modal();
static bool loader_ring_start(lv_obj_t *scr);
static void loader_ring_stop();
static void cf_goto(int i, bool animate);
// ---- v1.0 XANDER forward declarations (module defined before setup()) -----
static void xander_open_home_cb(lv_event_t *e);
static void xander_open_settings_cb(lv_event_t *e);
static void x_stats_load();
// ============================================================================

// ============================================================================
//  TUNABLES
// ============================================================================
#define USE_CUSTOM_FONT          0
#if USE_CUSTOM_FONT
    extern const lv_font_t oswald_72;
    #define FACE_TIME_FONT  oswald_72
#else
    #define FACE_TIME_FONT  lv_font_montserrat_48
#endif

#define SCREEN_OFF_TIMEOUT_MS   10000     // v2.11: 10 s of no touch -> screen off
#define WAKE_GRACE_MS            2000     // for 2 s after wake the auto-timeout is suspended
#define CLICK_AFTER_SWIPE_MS      180     // ignore clicks this soon after a swipe.  v2.14.3: stamping moved into the touch read, so this now covers the flick itself rather than the next tap -- 350 ms of dead input was the cost of guarding the wrong event.
// --- MiniOS-parity swipe tuning (v5.6) ------------------------------------
// MiniOS dispatches NAV events the instant the finger releases -- no cooldown,
// no wake suppression, no rounder pass. We mirror that exactly here.
#define SWIPE_THRESHOLD_PX         25     // pixels of horizontal travel to count (matches MiniOS)
#define TAP_THRESHOLD_PX           20     // matches MiniOS TAP_THRESHOLD (tap vs swipe split)
// Screen-switch transition: 120 ms cross-fade reads as "instant + smooth"
// to the eye -- LV_SCR_LOAD_ANIM_NONE is jarring, a slide animation is too slow.
#define SCREEN_SWITCH_ANIM_MS     120

// Battery runtime estimate
#define BATT_CAPACITY_MAH         400     // tune to your pack
#define BATT_DRAW_ACTIVE_MA       120     // typical with AMOLED + WiFi
#define BATT_DRAW_SCREENOFF_MA     35

// ---- hardcoded WiFi fallback (matches S3_MiniOS_206) ----------------------
static const char *HC_WIFI_SSID = "Optus_9D2E3D";
static const char *HC_WIFI_PASS = "snucktemptGLeQU";

// ============================================================================
//  PIN MAP
// ============================================================================
#define LCD_SDIO0   4
#define LCD_SDIO1   5
#define LCD_SDIO2   6
#define LCD_SDIO3   7
#define LCD_SCLK   11
#define LCD_CS     12
#define LCD_RESET   8
#define LCD_WIDTH  410
#define LCD_HEIGHT 502

#define IIC_SDA    15
#define IIC_SCL    14
#define TP_INT     38
#define TP_RESET    9

static const int SDMMC_CLK  = 2;
static const int SDMMC_CMD  = 1;
static const int SDMMC_DATA = 3;

// Side power / sleep button -- GPIO 10 on this board (idles HIGH, LOW when pressed).
//
// v2.14.2: this is the pin the AXP2101 drives for the side button.  The button
// itself is the PMU's PWRKEY, and the only way the sketch ever hears about it is
// by reading the IRQ status over I2C -- which needs a running CPU.  That made
// the power button useless in deep sleep, where there is no CPU to poll: the
// watch sat dark until you found BOOT.  GPIO10 is RTC-capable on the S3 (RTC
// GPIOs are 0..21), so it can wake the SoC by itself, the same way GPIO0 does.
#define PWR_BTN_PIN  10
#define PWR_WAKE_PIN PWR_BTN_PIN
// Both lines are active LOW -- but they are NOT equally trustworthy.
//
// BOOT (GPIO0) is an unconditional wake input: it is always in the mask, in
// both sleep stages, and no runtime condition can take it out.
//
// GPIO10 is the AXP2101's open-drain IRQ.  Putting a LOW-level pin in an ext1
// mask is only safe while that pin idles HIGH: a line stuck LOW makes ANY_LOW
// fire immediately, on every entry, which spins the SoC out of sleep and looks
// exactly like "BOOT stopped waking it".  So the pin is read at rest before it
// is ever trusted (wake_mask()), and a wake with no PKEY event behind it
// demotes the mask back to BOOT-only for the rest of the session.
#define WAKE_PIN_MASK ((1ULL << 0) | (1ULL << PWR_WAKE_PIN))   // BOOT + POWER
#define WAKE_BOOT_ONLY (1ULL << 0)

static int g_wake_sel = -1;              // -1 unknown, 0 BOOT only, 1 BOOT + POWER

static void wake_drop_pwr(const char *why) {
    if (g_wake_sel == 0) return;
    g_wake_sel = 0;
    USBSerial.printf("[pm] POWER wake disabled (%s) -- BOOT still wakes it\n",
                     why ? why : "untrusted line");
}
// Read once, at the first sleep.  Anything but a stable HIGH means we leave the
// pin out of the mask; BOOT is unaffected either way.
static uint64_t wake_mask() {
    if (g_wake_sel < 0) {
        pinMode(PWR_BTN_PIN, INPUT_PULLUP);
        delay(2);
        bool high = (digitalRead(PWR_BTN_PIN) == HIGH);
        for (int i = 0; i < 4 && high; i++) {   // must HOLD high, not just blip
            delay(1);
            if (digitalRead(PWR_BTN_PIN) != HIGH) high = false;
        }
        g_wake_sel = high ? 1 : 0;
        USBSerial.printf("[pm] wake pins: BOOT always%s (gpio%d idles %s)\n",
                         g_wake_sel ? " + POWER" : "",
                         PWR_BTN_PIN, g_wake_sel ? "HIGH" : "LOW - not armed");
    }
    return (g_wake_sel == 1) ? WAKE_PIN_MASK : WAKE_BOOT_ONLY;
}

// ============================================================================
//  Display + touch + LVGL
// ============================================================================
Arduino_DataBus *bus = new Arduino_ESP32QSPI(
    LCD_CS, LCD_SCLK, LCD_SDIO0, LCD_SDIO1, LCD_SDIO2, LCD_SDIO3);
Arduino_GFX *gfx = new Arduino_CO5300(
    bus, LCD_RESET, 0, LCD_WIDTH, LCD_HEIGHT, 22, 0, 0, 0);

std::shared_ptr<Arduino_IIC_DriveBus> IIC_Bus =
    std::make_shared<Arduino_HWIIC>(IIC_SDA, IIC_SCL, &Wire);

void Arduino_IIC_Touch_Interrupt(void);

std::unique_ptr<Arduino_IIC> FT3168(new Arduino_FT3x68(
    IIC_Bus, FT3168_DEVICE_ADDRESS, DRIVEBUS_DEFAULT_VALUE,
    TP_INT, Arduino_IIC_Touch_Interrupt));

void Arduino_IIC_Touch_Interrupt(void) { FT3168->IIC_Interrupt_Flag = true; }

// LVGL 8.4 display + input drivers.  Partial 60-line RGB565 draw buffer;
// disp_drv / indev_drv are initialised and registered in setup().
static lv_disp_draw_buf_t draw_buf;
static lv_color_t        *lvgl_buf = nullptr;
static lv_disp_drv_t      disp_drv;
static lv_indev_drv_t     indev_drv;

static uint32_t lastTouchMs = 0;
static uint32_t lastWakeMs  = 0;              // set by screen_on(); enables WAKE_GRACE_MS window
static uint32_t lastSwipeMs = 0;              // set on every successful swipe -- powers CLICK_AFTER_SWIPE_MS guard
static bool     screenIsOff = false;

// Command hold.  A phrase can start something that outlives a single loop()
// pass -- copy an app from the card into OTA and reboot, run a WiFi sync,
// restart -- and the 15 s idle countdown must not fire underneath it.  While a
// hold is live the countdown is paused (loop() refreshes lastTouchMs), and
// screen_hold_release() restarts it from zero so the result is never painted
// onto a panel that went dark half way through.
static uint32_t g_screenHoldUntil = 0;          // millis deadline, 0 = no hold
static inline bool screen_held(uint32_t now) {
    return g_screenHoldUntil && (int32_t)(g_screenHoldUntil - now) > 0;
}
static void screen_hold(uint32_t ms)         { g_screenHoldUntil = millis() + ms; }
static void screen_hold_release()            { g_screenHoldUntil = 0; lastTouchMs = millis(); }

// Forward-declared so load_app_from_sd() (defined earlier in the file) can
// fade the panel down before esp_restart().
static void fade_brightness(uint8_t target, uint32_t dur_ms);
// v6.0: anchored at setup() so reboots from loaded apps land back here.
static void anchor_launcher_as_boot();

// Current AMOLED brightness (0-255). Defined here (rather than next to
// fade_brightness() further down) so the card-based Settings screen --
// which is built BEFORE fade_brightness() appears in the translation unit
// -- can seed its brightness slider from this value without triggering
// "'g_cur_brightness' was not declared in this scope".
static uint8_t g_cur_brightness = DEFAULT_BRIGHTNESS;

// v1.1: the level screen_on() restores.  g_cur_brightness tracks the panel
// LIVE (so it reads 0 while the screen is off) and is therefore unusable as a
// wake target -- waking would fade up to black.  Persisted under "dcw"/"bright"
// by the Settings slider and by Xander's brightness commands.
static uint8_t g_brightness_target = DEFAULT_BRIGHTNESS;

// ============================================================================
//  v1.6 POWER MANAGER  --  configuration + declarations
//  ----------------------------------------------------------------------------
//  One state machine owns every power decision in the launcher: panel
//  brightness, CPU clock, screen timeout, WiFi permission and the battery
//  policy.  Nothing else changes the clock or the panel on a schedule, so two
//  features can never fight over the same hardware knob.
//
//  States, highest priority first:
//      CRITICAL   <= PM_BATT_CRIT_PCT on battery  -> minimum brightness,
//                                                    WiFi blocked, one warning
//      LOW_BATT   <= PM_BATT_LOW_PCT  on battery  -> capped brightness,
//                                                    WiFi blocked, one warning
//      SCREEN_OFF                                  -> panel dark, light sleep
//      NIGHT      manual toggle or 22:00-07:00     -> dim profile
//      CHARGING                                    -> normal profile, no
//                                                    battery-derived limits
//      IDLE       no input for a few seconds       -> profile's idle level
//      ACTIVE                                      -> the user's own level
//
//  User activity is `lastTouchMs` and nothing else.  It is stamped by touch
//  (press and release), the BOOT button, the side PWR button, a recognised
//  Xander command and every screen_on(), so a redraw, a sensor sample or a
//  battery poll can never keep the panel awake on its own.
//
//  The CPU table deliberately keeps the awake clock at 80 MHz for Balanced
//  and Power Saver: that is what the firmware already ran at, and raising it
//  would spend battery to make an interface nobody called slow feel faster.
//  Only the Performance profile pays for 240/160 MHz.
// ============================================================================

// ---- power configuration ---------------------------------------------------
#define PM_BATT_LOW_PCT            20    // % at which LOW_BATT starts
#define PM_BATT_CRIT_PCT            7    // % at which CRITICAL starts
#define PM_BATT_OFF_PCT             2    // % at which the watch protects the cell
#define PM_BATT_HYST                3    // % of hysteresis before a level clears
#define PM_BATT_OFF_CONFIRMS        2    // consecutive readings needed to sleep
#define PM_BATT_OFF_SETTLE_MS   60000UL  // ...and they must be this far apart
#define PM_RAMP_INTERVAL_MS        24    // brightness step period
#define PM_NOTICE_MS             2600    // how long a power notice stays up
#define PM_LOG_INTERVAL_MS    600000UL   // diagnostics line every 10 min
#define PM_ENERGY_DUMP_MS     1800000UL  // measured energy table every 30 min
#define PM_ENERGY_MAX_DPCT         25    // a bigger % step is a bad read, not drain
#define PM_NIGHT_START_HOUR        22
#define PM_NIGHT_END_HOUR           7
#define PM_QUIET_FACE               1    // hide the wallpaper in the dim states
#define PM_DARK_SAMPLE_MS      300000UL  // PMIC read while the panel is dark (5 min)
#define PM_LOW_HOLD_MS           8000    // screen timeout cap at LOW_BATT
#define PM_CRIT_HOLD_MS          5000    // ...and at CRITICAL

// v2.1: no auto-dim.  While the panel is lit it holds the user's brightness
// for the whole screen-on window and goes straight to black at the timeout,
// which is how the pre-v1.6 firmware behaved.  The dim step in the middle of
// that window read as the watch falling asleep mid-use, and the quiet face
// that came with it swapped the wallpaper out and back on every glance.  Both
// are gone; PM_IDLE below is now reserved rather than reached.

// ---- power states ----------------------------------------------------------
// (enum PmState lives up in POWER-SAVING TUNABLES -- see the note there.)

// ---- profiles --------------------------------------------------------------
// (PmProfileId / PmProfileDef are declared in POWER-SAVING TUNABLES; the table
// itself is safe here because no generated prototype mentions it.)
//
// Brightness caps are absolute panel levels (0-255), applied as
// min(user_target, cap) so a user who dimmed to 60 keeps 60 in every state.
static const PmProfileDef kPmProfiles[PMP_COUNT] = {
    // name             idle night low   cpu: act  idle  off  wifi  deep-after
    // v2.1: every profile runs the SoC at 240 MHz while the panel is lit.  The
    // 80 MHz active clock was the lag -- LVGL and the QSPI flush both ride the
    // CPU, so a 3x downclock is a visibly choppy UI -- and the panel (~145 mA)
    // dominates the draw anyway, which makes the 10-15 mA it saved a bad trade.
    { "Power Saver",     45,   25,  30,         240,   80, 80,  false,   180000 },
    { "Balanced",        70,   35,  40,         240,   80, 80,  true,    180000 },
    { "Performance",    100,   50,  50,         240,  160, 80,  true,         0 },
};

// ---- runtime status --------------------------------------------------------
static PmState   g_pmState       = PM_ACTIVE;
static bool      g_pmReady       = false;
static uint32_t  g_pmStateSince  = 0;                       // millis of last transition
static uint32_t  g_pmStateMs[PM_STATE_COUNT] = { 0 };       // dwell time per state
static uint32_t  g_pmTransitions = 0;
static uint8_t   g_pmProfileIdx  = PMP_BALANCED;
static bool      g_pmNightManual = false;                   // settings toggle
static bool      g_pmNightSched  = true;                    // 22:00-07:00 window
static uint16_t  g_pmTimeoutMs   = 10000;                   // screen-off countdown (v2.11: 10 s)
static uint8_t   g_pmBattLatch   = 0;                       // 0 none, 1 low, 2 critical
static uint32_t  g_pmBattSampleMs = 0;                      // freshness of g_batt_pct
static uint8_t   g_pmOffStreak   = 0;                       // PM_BATT_OFF_PCT confirmations

// ---- energy ledger ---------------------------------------------------------
// Drain is measured, not modelled: the AXP2101 percentage is read at every
// state transition, so each sample covers exactly ONE state and the mAh can be
// attributed without guessing.  (Reading on a fixed timer instead would smear
// ACTIVE and SCREEN_OFF into the same window -- a 145 mA state and a 3 mA one
// averaged together is worse than no number at all.)
//
// No extra I2C traffic while nothing happens: the poll below only runs on a
// window boundary, and a dark screen produces none until the wake.
static float    g_pmEnMah[PM_STATE_COUNT];                  // mAh attributed per state
static uint32_t g_pmEnMeasMs[PM_STATE_COUNT];               // time those mAh were measured over
static float    g_pmEnTotalMah   = 0.0f;
static int      g_pmEnLastPct   = -1;                       // -1 = re-baseline next read
static uint32_t g_pmEnLastMs    = 0;
static uint32_t g_pmEnSamples   = 0;
static uint32_t g_pmEnDropped   = 0;
static uint32_t g_pmEnDumpNext  = 0;
static uint32_t  g_pmOffFirstMs  = 0;
static bool      g_pmOffDone     = false;                   // never shut down twice
static uint32_t  g_pmRampNext    = 0;                       // next brightness step
static uint32_t  g_pmLogNext     = 0;
static uint8_t   g_pmPctAtBoot   = 0;
static uint32_t  g_pmBootMs      = 0;
static bool      g_pmMicBusy     = false;   // ESP-SR bring-up holds a 240 MHz boost
static bool      g_pmQuietFace   = false;   // dim state: wallpaper hidden (see refresh_wallpaper)
static bool      g_pmWpDirty     = false;   // wallpaper changed while the face was quiet
static bool      g_pmDeepOn      = true;    // settings: allow auto deep sleep
static bool      g_pmVoiceArmed  = false;   // wake word is listening; set by aon_service()
// v2.0: millis() at which the panel went dark, 0 while it is lit.  The auto
// deep-sleep clock runs off THIS rather than the touch timer, so the dark
// phase is exactly "10 minutes of continuous darkness": every screen_on()
// (tap, BOOT, PWR, a voice command, a battery alert) restarts the countdown,
// and only a panel that has been dark for the whole interval may park the SoC.
static uint32_t  g_pmDarkSince   = 0;

static const uint16_t kPmTimeouts[] = { 10000, 15000, 30000, 60000 };
#define PM_TIMEOUT_CHOICES ((int)(sizeof(kPmTimeouts) / sizeof(kPmTimeouts[0])))

// ---- forward declarations (definitions live beside screen_off/deep_sleep) --
static void        pm_init();
static void        pm_service(uint32_t now);
static void        pm_activity(const char *why);
static void        pm_note_battery(uint32_t now);
static bool        pm_wifi_allowed();
static void        pm_restore_cpu();
static void        pm_log(uint32_t now);
static int         pm_profile_index();
static int         pm_timeout_index();
static const char *pm_state_name(PmState s);
static uint8_t     pm_wake_brightness();

// v1.1: 12/24-hour clock, persisted under "dcw"/"t24".  24-hour stays the
// default so the face looks exactly as it always has until the user asks.
static bool    g_time_24h = false;

// v1.1: set once SD_MMC.begin() succeeds, so the Xander status answers can
// describe the card without re-probing it (a probe on a missing card stalls).
static bool    g_sd_ok = false;

// State backing for the v7.0 card-based Settings toggles.  Defined here
// (rather than next to their event callbacks further down) for the same
// reason as g_cur_brightness above: build_screen_settings() reads them
// while wiring the card rows, and that runs BEFORE the callbacks appear
// in the translation unit.
static bool g_wifi_toggle    = true;    // WiFi manager is on by default (12 h resync)
static bool g_ble_toggle     = false;   // BLE starts only from Settings > Bluetooth (off at boot)
static lv_obj_t *g_ble_switch = nullptr; // Settings Bluetooth switch (for auto-off)
static bool g_haptics_toggle = true;    // Placeholder -- board has no vibe motor exposed

// ---- swipe queue ----------------------------------------------------------
// MiniOS-style: filled on finger-release in my_touchpad_read(), consumed
// immediately by loop().  No cooldown, no wake-grace gating.
enum SwipeEvent { SWIPE_NONE, SWIPE_LEFT, SWIPE_RIGHT, SWIPE_UP, SWIPE_DOWN };
static volatile SwipeEvent g_pending_swipe = SWIPE_NONE;

// ---- v2.14.3: is this point over a vertically scrollable list? -------------
// A vertical drag that STARTS on a list belongs to the list -- the finger is
// scrolling it -- so it must not also change screen when it lifts.  Lists are
// tagged LV_OBJ_FLAG_USER_1 by x_list_in(); we hit-test the live widget tree
// instead of hand-tracking rectangles, which cannot go stale when a screen is
// rebuilt.  Two levels covers every list in this sketch (a list inside the
// screen, or inside one container).
static bool x_hit_scroll_list(lv_obj_t *o, const lv_point_t *p, int depth) {
    if (!o) return false;
    for (uint32_t i = 0; i < lv_obj_get_child_cnt(o); i++) {
        lv_obj_t *c = lv_obj_get_child(o, i);
        if (!c) continue;
        if (lv_obj_has_flag(c, LV_OBJ_FLAG_USER_1)) {
            lv_area_t a;
            lv_obj_get_coords(c, &a);
            // Plain bounds test, not lv_area_is_point_on(): that helper is
            // internal in LVGL 8.4 (it is _lv_area_is_point_on, and calling the
            // public-looking name is a compile error).  Four comparisons cost
            // nothing and cannot drift with the library version.
            if (p->x >= a.x1 && p->x <= a.x2 &&
                p->y >= a.y1 && p->y <= a.y2) return true;
        }
        if (depth < 2 && x_hit_scroll_list(c, p, depth + 1)) return true;
    }
    return false;
}
static bool point_on_scroll_list(int32_t px, int32_t py) {
    lv_point_t p;
    p.x = (lv_coord_t)px;
    p.y = (lv_coord_t)py;
    lv_obj_t *scr = lv_scr_act();
    return scr && x_hit_scroll_list(scr, &p, 0);
}
// v1.1.6: true on every Settings screen (Settings, Xander Setup, Developer,
// Wallpaper picker, Watch Faces, Photos).  Gestures there only scroll; the
// user leaves with the explicit "<- Settings" pill or a Back row.
static bool settings_context_active();
// v1.1.6: on the main Settings screen a clear horizontal swipe still changes
// screen; a drag that is mostly vertical (a scroll with sideways drift) does not.
static bool settings_swipe_ok(bool horiz, int32_t dx, int32_t dy, bool on_list);

static int32_t  ts_x = 0, ts_y = 0;
static uint32_t ts_ms = 0;
static int32_t  tc_x = 0, tc_y = 0;
static bool     touchActive = false;

// LVGL 8.4 flush callback.
//   - `drv` is the registered lv_disp_drv_t.
//   - `color_p` points at the flushed area's pixels as lv_color_t.  With
//     LV_COLOR_DEPTH 16 (+ LV_COLOR_16_SWAP 0) each pixel is a native
//     little-endian RGB565 uint16_t (color_p->full), handed straight to
//     Arduino_GFX.
static void my_disp_flush(lv_disp_drv_t *drv, const lv_area_t *area,
                          lv_color_t *color_p) {
    uint32_t w = lv_area_get_width(area);
    uint32_t h = lv_area_get_height(area);
    gfx->draw16bitRGBBitmap(area->x1, area->y1, (uint16_t *)&color_p->full, w, h);
    lv_disp_flush_ready(drv);
}

static void my_touchpad_read(lv_indev_drv_t *drv, lv_indev_data_t *data) {
    // ------------------------------------------------------------------
    //  v5.6 swipe handler -- MiniOS-parity, no cooldown, no suppression.
    //
    //  Read order matches S3_MiniOS_206 exactly: X, Y, FINGER_NUMBER.
    //  The Arduino_FT3x68 driver caches the register block on the
    //  FIRST IIC_Read call, so reading coordinates first guarantees
    //  the X/Y match the finger-count we then read.
    //
    //  On release we classify the gesture exactly like MiniOS:
    //      |dx| > SWIPE_THRESHOLD_PX && |dx| > |dy|  -> NAV swipe
    //      |dx| < TAP_THRESHOLD_PX && |dy| < TAP_THRESHOLD_PX -> tap
    //      (taps are forwarded to LVGL via the PR/REL state machine,
    //       so LVGL clickable widgets fire LV_EVENT_CLICKED unchanged.)
    // ------------------------------------------------------------------
    int32_t x       = FT3168->IIC_Read_Device_Value(FT3168->Arduino_IIC_Touch::Value_Information::TOUCH_COORDINATE_X);
    int32_t y       = FT3168->IIC_Read_Device_Value(FT3168->Arduino_IIC_Touch::Value_Information::TOUCH_COORDINATE_Y);
    int     fingers = FT3168->IIC_Read_Device_Value(FT3168->Arduino_IIC_Touch::Value_Information::TOUCH_FINGER_NUMBER);

    bool pressed = (fingers > 0);

    // ------------------------------------------------------------------
    //  v5.13 -- release hysteresis.
    //  The FT3168 occasionally returns fingers=0 for a single sample
    //  mid-touch (I2C flicker / capacitive noise).  Without hysteresis
    //  that one bad sample fires a false release -> touchActive=false,
    //  lastTouchMs frozen, and the 15-second screen-off clock starts
    //  running even though the finger never actually lifted.  This was
    //  the real "tap-to-off" bug.
    //
    //  Fix: require RELEASE_HYSTERESIS consecutive fingers=0 reads
    //  before we believe the finger is actually gone.  At LVGL's
    //  default 30 ms indev poll, 3 in a row = ~90 ms -- imperceptible
    //  to humans but easily long enough to outlast any single-sample
    //  blip from the touch controller.
    // ------------------------------------------------------------------
    static int zero_streak = 0;
    const int  RELEASE_HYSTERESIS = 3;
    if (pressed) {
        zero_streak = 0;
    } else if (touchActive) {
        zero_streak++;
        if (zero_streak < RELEASE_HYSTERESIS) {
            // Treat as still pressed -- hold position, keep timer alive.
            pressed = true;
            x = tc_x;
            y = tc_y;
        }
    }

    if (pressed) {
        data->state   = LV_INDEV_STATE_PRESSED;
        data->point.x = x;
        data->point.y = y;
        lastTouchMs   = millis();

        if (!touchActive) {
            touchActive = true;
            ts_x = x; ts_y = y; ts_ms = millis();
            USBSerial.printf("[TOUCH] Start at (%d, %d)\n", x, y);
        }
        tc_x = x; tc_y = y;
    } else {
        data->state = LV_INDEV_STATE_RELEASED;

        if (touchActive) {
            touchActive   = false;
            uint32_t dur  = millis() - ts_ms;
            int32_t  dx   = tc_x - ts_x;
            int32_t  dy   = tc_y - ts_y;
            // v1.0-XANDER: classify BOTH axes.  Horizontal keeps the exact
            // MiniOS-parity behaviour (launcher nav); the dominant-vertical
            // case now emits SWIPE_UP / SWIPE_DOWN so the hidden Xander layer
            // can be revealed (up from the face) and exited (down anywhere).
            bool horiz = (abs(dx) > SWIPE_THRESHOLD_PX) && (abs(dx) >= abs(dy));
            bool vert  = (abs(dy) > SWIPE_THRESHOLD_PX) && (abs(dy) >  abs(dx));
            // v2.14.3: NO time limit.  A swipe is a journey of more than 25 px
            // in one direction, not a velocity.  Gating on `dur` meant a slow,
            // deliberate drag -- the one people make when the UI feels laggy,
            // or when they are being careful -- was thrown away and then handed
            // to LVGL as a CLICK on whatever was under the finger.  Distance
            // and direction decide; how long you took does not.
            //
            // The one exception is vertical over a list: that drag is a scroll,
            // so it is left to LVGL and the screen stays put.  Horizontal always
            // navigates -- nothing in this UI scrolls sideways except the
            // carousel, which handles its own swipes.
            // v1.1.6: on Settings screens a drag only scrolls the list.  A
            // clear horizontal swipe on the main Settings screen still moves
            // screen; sideways drift during a scroll does not.
            bool on_list = point_on_scroll_list(ts_x, ts_y);
            bool gestureSwipe = settings_context_active()
                                ? settings_swipe_ok(horiz, dx, dy, on_list)
                                : (horiz || (vert && !on_list));

            USBSerial.printf("[TOUCH] End  dx=%d dy=%d dur=%lu\n",
                             dx, dy, (unsigned long)dur);

            if (gestureSwipe) {
                // MiniOS dispatches the moment the finger lifts -- no cooldown,
                // no queue draining, no wake-grace. Match it exactly.
                // NOTE: on this panel the Y axis reads "inverted" vs a naive
                // top-left origin, so a physical UP flick yields dy > 0.  Map
                // accordingly: dy > 0 = SWIPE_UP (enter Xander), dy < 0 = DOWN.
                if (horiz) g_pending_swipe = (dx < 0) ? SWIPE_LEFT : SWIPE_RIGHT;
                else       g_pending_swipe = (dy > 0) ? SWIPE_UP   : SWIPE_DOWN;
                // v2.14.3: stamp the post-swipe click-guard HERE, not in
                // loop().  LVGL dispatches this release (and any CLICKED it
                // implies) inside lv_timer_handler(), which runs BEFORE loop()
                // consumes g_pending_swipe -- so stamping it there was always
                // one step too late: the flick's own click went through and
                // launched whatever was under the finger, while the guard then
                // swallowed a legitimate tap for the next 350 ms.  Stamped
                // here, the guard covers exactly the release that caused it.
                lastSwipeMs = millis();
                USBSerial.printf("[TOUCH] Swipe %s queued\n",
                                 horiz ? (dx < 0 ? "LEFT" : "RIGHT")
                                       : (dy > 0 ? "UP" : "DOWN"));
            }
            // Re-stamp the activity timer on release.  The screen-off
            // countdown is a 5-second timer that any touch -- press OR
            // release -- resets back to zero.  Stamping here closes the
            // edge case where a fast flick that lifts very close to the
            // SCREEN_OFF_TIMEOUT_MS deadline could fire screen_off()
            // between the release and the next press sample.
            lastTouchMs = millis();
            // Tap path (abs(dx) < TAP_THRESHOLD_PX && abs(dy) < TAP_THRESHOLD_PX)
            // needs no extra work: the PR -> REL transition above already drove
            // LVGL, so any clickable widget under the finger has fired its
            // LV_EVENT_CLICKED handler in the normal LVGL pipeline.
        }
    }
}

// rounder_event_cb removed in v5.6 -- MiniOS doesn't snap flush regions and
// the panel handles unaligned regions fine.  Dropping it shaves a few cycles
// off every LVGL flush, helping the post-swipe redraw feel snappier.

static void lvgl_pump() { lv_timer_handler(); }

// ============================================================================
//  AXP2101 PMU
// ============================================================================
XPowersPMU g_pmu;
static bool g_has_pmu = false;
static int  g_batt_pct = -1;
static bool g_charging = false;
static int  g_batt_mv  = 0;

static void pmu_init() {
    if (g_pmu.begin(Wire, AXP2101_SLAVE_ADDRESS, IIC_SDA, IIC_SCL)) {
        g_has_pmu = true;
        g_pmu.disableTSPinMeasure();
        g_pmu.enableBattVoltageMeasure();

        // --- Side PWR button (wired to AXP2101 PWRKEY, not a GPIO) ---------
        // Mirrors the official Waveshare 05_LVGL_AXP2101_ADC_Data demo.
        // We arm the short-press IRQ and clear any stale state so the very
        // first poll in loop() doesn't immediately trigger.
        g_pmu.disableIRQ(XPOWERS_AXP2101_ALL_IRQ);
        g_pmu.clearIrqStatus();
        g_pmu.enableIRQ(XPOWERS_AXP2101_PKEY_SHORT_IRQ |
                        XPOWERS_AXP2101_PKEY_LONG_IRQ);

        // v2.8: THE SD CARD'S POWER RAIL.  The TF slot on this board is fed
        // from AXP2101 ALDO3, and nothing in this sketch ever enabled it --
        // so the card was unpowered and SD_MMC.begin() could not have found
        // it at any pin assignment.  DualBoot's init_pmu() enables it as
        // "SD VDD", and Waveshare's own 07_LVGL_SD_Test does the same.
        g_pmu.setALDO3Voltage(3300);
        g_pmu.enableALDO3();

#if POWER_SAVE
        // v6.3: kill the charge LED -- it's a continuous 2-5 mA draw on
        // many Waveshare AMOLED watch boards, which is the same order of
        // magnitude as the SoC in light sleep.  All other AXP2101 rails
        // are left alone: this board's defaults are already minimal and
        // we don't want to risk killing a rail some app might depend on.
        g_pmu.setChargingLedMode(XPOWERS_CHG_LED_OFF);
#endif
    }
}
static void pmu_refresh() {
    if (!g_has_pmu) return;
    g_batt_pct = g_pmu.getBatteryPercent();
    g_charging = g_pmu.isCharging();
    g_batt_mv  = g_pmu.getBattVoltage();
}

// Returns minutes remaining, or -1 when charging / unknown.
static int batt_minutes_left() {
    if (!g_has_pmu || g_batt_pct < 0 || g_charging) return -1;
    float draw = screenIsOff ? BATT_DRAW_SCREENOFF_MA : BATT_DRAW_ACTIVE_MA;
    float mah_left = BATT_CAPACITY_MAH * (g_batt_pct / 100.0f);
    return (int)((mah_left / draw) * 60.0f);
}

// ============================================================================
//  WiFi / NTP
// ============================================================================
struct WifiNet { String ssid, pass; };
#define WIFI_SD_MAX 8                      // networks honoured from config.txt
static WifiNet g_nets[WIFI_SD_MAX];

// ---- v1.9 saved networks (NVS) ---------------------------------------------
// A network typed in on the watch beats both the SD list and the hardcoded
// fallback: the user chose it on purpose, so it is the network they mean.
// Slot 0 is the most recently used.  Declared up here because the connect
// paths (wifi_connect_and_sync, batt_wifi_reconnect_all) read them.
#define WIFI_SAVED_MAX 4
static String g_ws_ssid[WIFI_SAVED_MAX];
static String g_ws_pass[WIFI_SAVED_MAX];
static int    g_ws_n      = 0;
static bool   g_ws_loaded = false;

static int     g_net_count = 0;
static int     g_gmt_offset_sec = 0;
static bool    g_wifi_connected = false;
static bool    g_ntp_synced     = false;
static uint32_t g_last_sync_ms  = 0;

// ---- v6.1: persistent wall-clock (survives full power loss) ---------------
// The ESP32 internal RTC counts time across deep sleep, but only while the
// chip stays powered.  A full unplug / dead battery wipes it.  We therefore
// also snapshot the current unix time to NVS at every sync point and on
// every periodic tick, so a cold boot can resume the wall clock instantly --
// no NTP round-trip needed for the face to show a sensible time.
// ---- shared time block (spec: TIME_CONTRACT.md) -----------------------------
#define TIME_SERIAL USBSerial
#define TIME_SRC_ID TIME_SRC_LAUNCHER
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
static uint32_t g_last_time_save_ms = 0;   // v7.1: periodic-publish timer
#define TIME_PERSIST_INTERVAL_MS  (5UL * 60UL * 1000UL)   // save every 5 min

// v7.1: kept as a thin alias so every pre-existing call site keeps working.
static void time_save_now(const char *why) { time_publish(why, false); }

// The v6.2 rule (never rewind a live RTC) is now time_decide() in the shared
// time block above, which keeps it AND adds the reverse direction -- a snapshot
// a human or a module moved wins over the live RTC.  That bidirectionality is
// what makes the clock universal instead of launcher-only.

static void wifi_shutdown() {
    // Disconnect, drop the radio, stop the WiFi driver.
    // Saves ~70-100 mA continuous when we don't need it.
    WiFi.disconnect(true, true);
    WiFi.mode(WIFI_OFF);
    g_wifi_connected = false;
}

// ---- v2.1 WATCH/wifi/config.txt -------------------------------------------
// Accepts BOTH styles people actually write, because the old parser understood
// only the first and silently read the second as nothing at all:
//
//     WIFI1_SSID=...    WIFI1_PASS=...        numbered keys
//     SSID=...          PASSWORD=...          repeated plain pairs
//                                             (the "Fusion Labs compatible"
//                                              file shipped on the card)
//
// That second style parsed to zero networks, so the file on the card was dead
// weight: the board fell back to "no SD networks" and tried the one hardcoded
// AP.  A watch with its own config.txt therefore could not join anything the
// hardcoded AP didn't cover, even though the radio saw the networks fine.
static bool wifi_placeholder_value(const String &v) {
    return !v.length() ||
           v == "YourNetworkName" || v == "YourPassword" ||
           v == "YourHomeNetwork" || v == "YourWorkNetwork" ||
           v == "YourSSID" || v == "changeme";
}
static void wifi_sd_add(const String &ssid, const String &pass) {
    if (wifi_placeholder_value(ssid)) return;        // template line: skip
    for (int i = 0; i < g_net_count; i++) {
        if (g_nets[i].ssid == ssid) {                // one entry per SSID
            if (!g_nets[i].pass.length() && pass.length()) g_nets[i].pass = pass;
            return;
        }
    }
    if (g_net_count >= WIFI_SD_MAX) return;
    g_nets[g_net_count].ssid = ssid;
    g_nets[g_net_count].pass = wifi_placeholder_value(pass) ? String("") : pass;
    g_net_count++;
}
static void parse_wifi_config() {
    g_net_count = 0;
    File f = SD_MMC.open("/WATCH/wifi/config.txt", FILE_READ);
    if (!f) {
        USBSerial.println("[wifi] WATCH/wifi/config.txt not found");
        return;
    }
    String pend_ssid = "";
    String pend_pass = "";
    bool   pend_have_pass = false;
    while (f.available()) {
        String line = f.readStringUntil('\n');
        line.trim();
        if (!line.length() || line.startsWith("#") || line.startsWith(";")) continue;
        int eq = line.indexOf('=');
        if (eq < 0) continue;
        String key = line.substring(0, eq); key.trim(); key.toUpperCase();
        String val = line.substring(eq + 1); val.trim();
        if (key == "GMT_OFFSET") { g_gmt_offset_sec = val.toInt() * 3600; continue; }
        if (key == "SSID") {                          // plain-pair style
            if (pend_ssid.length())
                wifi_sd_add(pend_ssid, pend_have_pass ? pend_pass : String(""));
            pend_ssid = val; pend_pass = ""; pend_have_pass = false;
            continue;
        }
        if (key == "PASSWORD" || key == "PASS") {
            pend_pass = val; pend_have_pass = true;
            if (pend_ssid.length()) { wifi_sd_add(pend_ssid, pend_pass); pend_ssid = ""; }
            continue;
        }
        if (key.startsWith("WIFI") && key.indexOf('_') > 0) {
            const bool is_ssid = key.endsWith("_SSID");
            const bool is_pass = key.endsWith("_PASS") || key.endsWith("_PASSWORD");
            if (!is_ssid && !is_pass) continue;
            if (is_ssid) {
                wifi_sd_add(val, String(""));
            } else {
                for (int i = g_net_count - 1; i >= 0; i--)
                    if (!g_nets[i].pass.length()) { g_nets[i].pass = val; break; }
            }
        }
    }
    if (pend_ssid.length())
        wifi_sd_add(pend_ssid, pend_have_pass ? pend_pass : String(""));
    f.close();
    USBSerial.printf("[wifi] config.txt: %d network(s)\n", g_net_count);
    for (int i = 0; i < g_net_count; i++)
        USBSerial.printf("[wifi]   %d: %s (%s)\n", i + 1, g_nets[i].ssid.c_str(),
                         g_nets[i].pass.length() ? "password" : "open");
}

// ---- v1.9 saved networks ("net" namespace) --------------------------------
static void wifi_saved_load() {
    if (g_ws_loaded) return;
    g_ws_loaded = true;
    g_ws_n = 0;
    Preferences p;
    p.begin("net", true);
    int n = p.getInt("n", 0);
    if (n < 0) n = 0;
    if (n > WIFI_SAVED_MAX) n = WIFI_SAVED_MAX;
    for (int i = 0; i < n; i++) {
        String k = String("s") + i, w = String("p") + i;
        String ss = p.getString(k.c_str(), "");
        String pw = p.getString(w.c_str(), "");
        if (ss.length()) { g_ws_ssid[g_ws_n] = ss; g_ws_pass[g_ws_n] = pw; g_ws_n++; }
    }
    p.end();
}
static void wifi_saved_store() {
    Preferences p;
    p.begin("net", false);
    p.putInt("n", g_ws_n);
    for (int i = 0; i < WIFI_SAVED_MAX; i++) {
        String k = String("s") + i, w = String("p") + i;
        p.putString(k.c_str(), i < g_ws_n ? g_ws_ssid[i] : String(""));
        p.putString(w.c_str(), i < g_ws_n ? g_ws_pass[i] : String(""));
    }
    p.end();
}
// Newest first, one entry per SSID, oldest dropped past WIFI_SAVED_MAX.
static void wifi_saved_put(const String &ssid, const String &pass) {
    if (!ssid.length()) return;
    wifi_saved_load();
    int at = -1;
    for (int i = 0; i < g_ws_n; i++) if (g_ws_ssid[i] == ssid) { at = i; break; }
    if (at == 0) {
        if (pass.length()) g_ws_pass[0] = pass;
    } else if (at > 0) {
        String ss = g_ws_ssid[at], pw = g_ws_pass[at];
        for (int i = at; i > 0; i--) {
            g_ws_ssid[i] = g_ws_ssid[i - 1];
            g_ws_pass[i] = g_ws_pass[i - 1];
        }
        g_ws_ssid[0] = ss;
        g_ws_pass[0] = pass.length() ? pass : pw;
    } else {
        int last = (g_ws_n < WIFI_SAVED_MAX) ? g_ws_n : (WIFI_SAVED_MAX - 1);
        for (int i = last; i > 0; i--) {
            g_ws_ssid[i] = g_ws_ssid[i - 1];
            g_ws_pass[i] = g_ws_pass[i - 1];
        }
        g_ws_ssid[0] = ssid;
        g_ws_pass[0] = pass;
        if (g_ws_n < WIFI_SAVED_MAX) g_ws_n++;
    }
    wifi_saved_store();
}
static void wifi_saved_erase(int i) {
    wifi_saved_load();
    if (i < 0 || i >= g_ws_n) return;
    for (int k = i; k + 1 < g_ws_n; k++) {
        g_ws_ssid[k] = g_ws_ssid[k + 1];
        g_ws_pass[k] = g_ws_pass[k + 1];
    }
    g_ws_n--;
    wifi_saved_store();
}
static bool wifi_join(const char *ssid, const char *pass, uint32_t timeout_ms) {
    // v2.10: this is the reason "sync" walked every saved network and joined
    // none of them even with a good AP in range.
    //
    // Two things were wrong with the old version:
    //   * it reused one station for the whole list, so after the first
    //     association failed the driver sat in a dead state and every later
    //     begin() ran against it -- the first failure poisoned the rest;
    //   * the POWER_SAVE block above had already dropped TX to 8.5 dBm and
    //     enabled modem sleep, which the vendor demo never does while
    //     connecting (its connectWifi() just applies the STA config and lets
    //     the reconnect run at full power).
    //
    // So every attempt now gets its own clean radio: off, back on, full power,
    // no power save, config, begin.  Power save is restored by the caller once
    // a link is up, because the point of lowering it is idle current, not the
    // handful of seconds a join takes.
    USBSerial.printf("[wifi] join '%s' (%u s budget)\n", ssid,
                     (unsigned)(timeout_ms / 1000));
    WiFi.persistent(false);
    WiFi.mode(WIFI_OFF);                 // full radio reset between candidates
    delay(120);
    WiFi.mode(WIFI_STA);
    WiFi.setSleep(WIFI_PS_NONE);         // modem sleep can stall the WPA2 exchange
    WiFi.setTxPower(WIFI_POWER_19_5dBm); // an 8.5 dBm PA is not enough to associate
    WiFi.disconnect(false, false);
    delay(40);
    WiFi.begin(ssid, pass);

    uint32_t t0 = millis();
    while (millis() - t0 < timeout_ms) {
        if (WiFi.status() == WL_CONNECTED) {
            USBSerial.printf("[wifi] joined %s ip=%s rssi=%d\n", ssid,
                             WiFi.localIP().toString().c_str(), (int)WiFi.RSSI());
            return true;
        }
        lv_timer_handler();              // keep the splash/screen animating
        delay(50);
    }
    // Log what the driver thought, so a log line says WHY instead of only
    // that it did not work (3 = NO_AP_FOUND, 4 = CONNECT_FAIL, 6 = DISCONNECTED).
    USBSerial.printf("[wifi] could not join %s - status %d, rssi %d\n",
                     ssid, (int)WiFi.status(), (int)WiFi.RSSI());
    WiFi.disconnect(false, false);
    WiFi.mode(WIFI_OFF);                 // leave nothing half-open for the next one
    delay(80);
    return false;
}

// ---- v2.1 one ordered credential list -------------------------------------
// Order is the user's intent: what they typed in on the watch, then everything
// in WATCH/wifi/config.txt, then the hardcoded fallback.  EVERY connect path
// walks this whole list.  The old code treated the saved list as either/or with
// the SD file ("if (g_ws_n) ... else ..."), so a single saved network disabled
// config.txt and the fallback for good -- the other half of why a second watch
// with a perfectly good config.txt could not get online.
#define WIFI_CAND_MAX (WIFI_SAVED_MAX + WIFI_SD_MAX + 1)

static int wifi_candidates(String *ssid, String *pass, int max) {
    wifi_saved_load();
    if (!g_net_count) parse_wifi_config();       // nothing on the card is fine
    int n = 0;
    // v2.9: THE HARDCODED NETWORK GOES FIRST.  It is the one that must be used
    // on every boot, and it is the only entry that needs neither the SD card
    // nor NVS -- so even a wiped watch gets online.  Saved networks typed on
    // the watch follow, then WATCH/wifi/config.txt.  The dedupe loops below
    // drop any later entry that repeats it.
    if (n < max) { ssid[n] = HC_WIFI_SSID; pass[n] = HC_WIFI_PASS; n++; }
    for (int i = 0; i < g_ws_n && n < max; i++) {
        if (!g_ws_ssid[i].length()) continue;
        bool dup = false;
        for (int k = 0; k < n; k++) if (ssid[k] == g_ws_ssid[i]) { dup = true; break; }
        if (dup) continue;
        ssid[n] = g_ws_ssid[i]; pass[n] = g_ws_pass[i]; n++;
    }
    for (int i = 0; i < g_net_count && n < max; i++) {
        bool dup = false;
        for (int k = 0; k < n; k++) if (ssid[k] == g_nets[i].ssid) { dup = true; break; }
        if (dup) continue;
        ssid[n] = g_nets[i].ssid; pass[n] = g_nets[i].pass; n++;
    }
    return n;
}
// v2.12: THE WAIT THAT WAS NEVER THERE.  This used to loop `while
// (!g_ntp_synced)`, and g_ntp_synced is ALREADY true on any watch that booted
// with a clock (setup(): "if (g_tp_valid) g_ntp_synced = true;").  So the loop
// ran ZERO times, time_save_now() republished the OLD time, and the caller
// switched the radio off a few microseconds after configTime() -- the SNTP
// reply never had a chance to arrive.  That is exactly "it joins the network
// but the time does not sync": the join worked, the sync was never waited for.
// The wait is measured against the clock itself now: SNTP STEPS the epoch, so
// a jump of 2 s or more against the monotonic baseline is proof it answered.
#define NTP_WAIT_MS 9000
static bool ntp_sync_now() {
    time_apply_tz(g_gmt_offset_sec);
    const time_t   t0  = time(nullptr);
    const bool     had = (t0 >= (time_t)TIME_VALID_MIN);   // clock was already sane
    const uint32_t m0  = millis();
    configTime(g_gmt_offset_sec, 0, "pool.ntp.org");
    bool stepped = false, rearmed = false;
    while (millis() - m0 < NTP_WAIT_MS) {
        if (!rearmed && (millis() - m0) >= (NTP_WAIT_MS / 2)) {
            // One lost UDP packet should not cost the whole sync: re-init the
            // client, which issues a fresh request to the same server.
            configTime(g_gmt_offset_sec, 0, "pool.ntp.org");
            rearmed = true;
        }
        lv_timer_handler();                    // keep the screen alive while we wait
        const time_t t = time(nullptr);
        if (t >= (time_t)TIME_VALID_MIN) {
            const long elapsed = (long)((millis() - m0) / 1000UL);
            if (labs((long)t - (long)t0 - elapsed) >= 2) { stepped = true; break; }
        }
        delay(40);
    }
    const bool ok = stepped || had;           // a clock that was right already IS right
    g_ntp_synced = ok;
    USBSerial.printf("[ntp] %s after %lu ms%s\n",
                     ok ? (stepped ? "clock SET" : "clock already set") : "no answer",
                     (unsigned long)(millis() - m0), rearmed ? ", retried" : "");
    if (ok) time_save_now(stepped ? "ntp set" : "ntp ok");
    return ok;
}

static void wifi_connect_and_sync() {
    WiFi.mode(WIFI_STA);
#if POWER_SAVE
    // v6.3: every WiFi-on window costs current.  Drop modem-sleep on so
    // the radio idles between beacons, and lower TX power -- a watch
    // sitting next to a router doesn't need full +20 dBm.  Both still
    // let us complete the NTP round-trip in ~6 s.
    WiFi.setSleep(WIFI_PS_MIN_MODEM);
    WiFi.setTxPower(WIFI_POWER_8_5dBm);
    WiFi.persistent(false);   // don't burn flash writes on every reconnect
#endif
    // v1.9: networks saved on the watch come first, and when there are any the
    // SD list and the hardcoded fallback are skipped entirely -- someone who
    // typed their own password is not asking to be put on somebody else's
    // network, and walking five dead entries first cost up to 36 s.
    String cs[WIFI_CAND_MAX], cp[WIFI_CAND_MAX];
    const int nc = wifi_candidates(cs, cp, WIFI_CAND_MAX);
    USBSerial.printf("[wifi] %d credential(s) to try\n", nc);
    // v2.8: 12 s per network, DualBoot's WIFI_TRY_MS.  Six seconds is not
    // enough for a WPA2 handshake plus DHCP on a slow AP, so a perfectly good
    // password used to be recorded as a failure.
    const uint32_t budget_end = millis() + 32000;   // v2.9: boot cannot stall
    for (int i = 0; i < nc && !g_wifi_connected; i++) {
        if ((int32_t)(millis() - budget_end) >= 0) {
            USBSerial.println("[wifi] boot budget spent, giving up for now");
            break;
        }
        USBSerial.printf("[wifi] trying %s\n", cs[i].c_str());
        g_wifi_connected = wifi_join(cs[i].c_str(), cp[i].c_str(), 12000);
    }
    time_apply_tz(g_gmt_offset_sec);   // pin the TZ string: the timezone is RAM-only and dies every reboot
    if (g_wifi_connected) {
        // v2.10: wifi_join() connects at full power with no power save.  Now
        // that the link is up, go back to the low-current idle the POWER_SAVE
        // block asks for -- the NTP round trip is over in a few seconds.
#if POWER_SAVE
        WiFi.setSleep(WIFI_PS_MIN_MODEM);
        WiFi.setTxPower(WIFI_POWER_8_5dBm);
#endif
        ntp_sync_now();     // v2.12: the one real wait, shared by every path
    }

#if POWER_SAVE
    // Once the clock is set (or even if it failed), drop WiFi entirely.
    // It'll come back periodically via wifi_resync_if_due().
    g_last_sync_ms = millis();
    wifi_shutdown();
#endif
}

#if POWER_SAVE
// Re-wake WiFi every few hours, top up the RTC, drop it again.  Runs from
// loop() so it never blocks user input for more than a fraction of a second
// at a time.  Returns immediately if the interval hasn't elapsed.
static void wifi_resync_if_due() {
    if (millis() - g_last_sync_ms < WIFI_RESYNC_INTERVAL_MS) return;
    USBSerial.println("[ntp] periodic resync...");
    g_wifi_connected = false;
    wifi_connect_and_sync();          // re-connects, syncs, and shuts down
    g_last_sync_ms = millis();        // even on failure, back-off the next try
}
#endif

// ============================================================================
//  Favourites (NVS-backed)
// ============================================================================
Preferences g_prefs;
#define MAX_FAVS 16
static String g_favs[MAX_FAVS];
static int    g_fav_count = 0;

static void favs_load() {
    g_fav_count = 0;
    g_prefs.begin("dcw", true);
    String csv = g_prefs.getString("favs", "");
    g_prefs.end();
    int from = 0;
    while (from < (int)csv.length() && g_fav_count < MAX_FAVS) {
        int c = csv.indexOf(',', from);
        if (c < 0) c = csv.length();
        String it = csv.substring(from, c); it.trim();
        if (it.length()) g_favs[g_fav_count++] = it;
        from = c + 1;
    }
}
static void favs_save() {
    String csv;
    for (int i = 0; i < g_fav_count; i++) { if (i) csv += ","; csv += g_favs[i]; }
    g_prefs.begin("dcw", false); g_prefs.putString("favs", csv); g_prefs.end();
}
static bool favs_contains(const String &n){for(int i=0;i<g_fav_count;i++)if(g_favs[i]==n)return true;return false;}
static void favs_toggle(const String &n) {
    for (int i = 0; i < g_fav_count; i++) if (g_favs[i] == n) {
        for (int j=i;j<g_fav_count-1;j++) g_favs[j]=g_favs[j+1];
        g_fav_count--; favs_save(); return;
    }
    if (g_fav_count < MAX_FAVS) { g_favs[g_fav_count++] = n; favs_save(); }
}

// ============================================================================
//  ============      MINIMAL  "DualCore Watch"  splash  (v5.7)     ============
//  Boot screen redesigned: dropped the 3 pulsing/rotating arcs + the scanline
//  sweep (felt busy / "huge cycles").  Replaced with a single calm pulsing
//  dot, a thin progress bar, and the title.  Loads faster, reads cleaner.
// ============================================================================
static lv_obj_t *splash_screen = nullptr;
static lv_obj_t *splash_status = nullptr;
static lv_obj_t *splash_bar    = nullptr;

static void anim_opa(void *v, int32_t x){lv_obj_set_style_text_opa((lv_obj_t*)v,x,0);}
static void anim_scale(void *v, int32_t x){
    lv_obj_t *o = (lv_obj_t *)v;
    lv_obj_set_size(o, x, x);
    lv_obj_align(o, LV_ALIGN_CENTER, 0, -60);
}

static void build_splash() {
    splash_screen = lv_obj_create(NULL);
    lv_obj_set_style_bg_color(splash_screen, lv_color_hex(0x000000), 0);
    lv_obj_set_style_bg_opa(splash_screen, LV_OPA_COVER, 0);
    lv_obj_set_style_pad_all(splash_screen, 0, 0);
    lv_obj_set_style_border_width(splash_screen, 0, 0);
    lv_scr_load(splash_screen);

    // --- single calm pulsing dot (replaces 3 spinning arcs) ----------------
    lv_obj_t *dot = lv_obj_create(splash_screen);
    lv_obj_set_size(dot, 22, 22);
    lv_obj_align(dot, LV_ALIGN_CENTER, 0, -60);
    lv_obj_set_style_radius(dot, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_color(dot, lv_color_hex(theme_primary()), 0);
    lv_obj_set_style_bg_opa(dot, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(dot, 0, 0);
    lv_obj_set_style_shadow_color(dot, lv_color_hex(theme_primary()), 0);
    lv_obj_set_style_shadow_width(dot, 24, 0);
    lv_obj_set_style_shadow_opa(dot, 180, 0);

    { lv_anim_t a; lv_anim_init(&a); lv_anim_set_var(&a, dot);
      lv_anim_set_exec_cb(&a, anim_scale);
      lv_anim_set_values(&a, 18, 30);
      lv_anim_set_time(&a, 700);
      lv_anim_set_playback_time(&a, 700);
      lv_anim_set_repeat_count(&a, LV_ANIM_REPEAT_INFINITE);
      lv_anim_set_path_cb(&a, lv_anim_path_ease_in_out);
      lv_anim_start(&a); }

    // --- title (static, no per-letter slide -- simpler) --------------------
    lv_obj_t *title = lv_label_create(splash_screen);
    lv_label_set_text(title, "DualCore");
    lv_obj_set_style_text_color(title, lv_color_hex(0xFFFFFF), 0);
    lv_obj_set_style_text_font(title, &lv_font_montserrat_28, 0);
    lv_obj_align(title, LV_ALIGN_CENTER, 0, 10);
    lv_obj_set_style_text_opa(title, 0, 0);
    { lv_anim_t a; lv_anim_init(&a); lv_anim_set_var(&a, title);
      lv_anim_set_exec_cb(&a, anim_opa);
      lv_anim_set_values(&a, 0, 255);
      lv_anim_set_time(&a, 400);
      lv_anim_set_delay(&a, 80);
      lv_anim_start(&a); }

    // --- subtitle ----------------------------------------------------------
    lv_obj_t *sub = lv_label_create(splash_screen);
    lv_label_set_text(sub, "W A T C H");
    lv_obj_set_style_text_color(sub, lv_color_hex(theme_primary()), 0);
    lv_obj_set_style_text_font(sub, &lv_font_montserrat_18, 0);
    lv_obj_set_style_text_letter_space(sub, 6, 0);
    lv_obj_align(sub, LV_ALIGN_CENTER, 0, 52);
    lv_obj_set_style_text_opa(sub, 0, 0);
    { lv_anim_t a; lv_anim_init(&a); lv_anim_set_var(&a, sub);
      lv_anim_set_exec_cb(&a, anim_opa);
      lv_anim_set_values(&a, 0, 220);
      lv_anim_set_time(&a, 500);
      lv_anim_set_delay(&a, 250);
      lv_anim_start(&a); }

    // --- progress bar (thin, monochrome accent) ----------------------------
    splash_bar = lv_bar_create(splash_screen);
    lv_obj_set_size(splash_bar, 220, 3);
    lv_obj_align(splash_bar, LV_ALIGN_BOTTOM_MID, 0, -70);
    lv_obj_set_style_bg_color(splash_bar, lv_color_hex(0x111111), LV_PART_MAIN);
    lv_obj_set_style_bg_opa(splash_bar, LV_OPA_COVER, LV_PART_MAIN);
    lv_obj_set_style_bg_color(splash_bar, lv_color_hex(theme_primary()), LV_PART_INDICATOR);
    lv_obj_set_style_border_width(splash_bar, 0, LV_PART_MAIN);
    lv_bar_set_range(splash_bar, 0, 100);

    splash_status = lv_label_create(splash_screen);
    lv_label_set_text(splash_status, "booting");
    lv_obj_set_style_text_color(splash_status, lv_color_hex(0x888888), 0);
    lv_obj_set_style_text_font(splash_status, &lv_font_montserrat_14, 0);
    lv_obj_align(splash_status, LV_ALIGN_BOTTOM_MID, 0, -42);

    // --- hardware-ID footer (fades in late, very subtle) -------------------
    lv_obj_t *hwid = lv_label_create(splash_screen);
    lv_label_set_text(hwid, "ESP32-S3  ·  16 MB  ·  8 MB PSRAM");
    lv_obj_set_style_text_color(hwid, lv_color_hex(0x7A7A7A), 0);
    lv_obj_set_style_text_font(hwid, &lv_font_montserrat_12, 0);
    lv_obj_align(hwid, LV_ALIGN_BOTTOM_MID, 0, -16);
    lv_obj_set_style_text_opa(hwid, 0, 0);
    { lv_anim_t a; lv_anim_init(&a); lv_anim_set_var(&a, hwid);
      lv_anim_set_exec_cb(&a, anim_opa);
      lv_anim_set_values(&a, 0, 180);
      lv_anim_set_time(&a, 700);
      lv_anim_set_delay(&a, 600);
      lv_anim_start(&a); }
}
static void splash_progress(int pct, const char *msg) {
    if (!splash_bar) return;
    lv_bar_set_value(splash_bar, pct, LV_ANIM_ON);
    lv_label_set_text(splash_status, msg);
    uint32_t until = millis() + 250;
    while (millis() < until) { lvgl_pump(); delay(5); }
}

// ============================================================================
//  Wallpaper loader  -- /WATCH/PHOTOS/*.raw or *.bin (RGB565 LE, 410x502)
// ============================================================================
#define MAX_PHOTOS 24
static String g_photos[MAX_PHOTOS];
static int    g_photo_count = 0;
static int    g_photo_idx   = 0;
static lv_img_dsc_t g_face_img_dsc = { };
static uint8_t     *g_face_pixels  = nullptr;
static size_t       g_face_alloc   = 0;

// Photos live in /WATCH/Photos/<name>.bin (410x502 RGB565 LE raw).  The name
// order comes from index.txt when present, else from the folder listing.  The
// old /WATCH/PHOTOS folder is still read as a fallback.
static void scan_photos() {
    g_photo_count = 0;
    const char *base = "/WATCH/Photos";
    File dir = SD_MMC.open(base);
    if (!dir || !dir.isDirectory()) {
        if (dir) dir.close();
        base = "/WATCH/PHOTOS";
        dir = SD_MMC.open(base);
        if (!dir || !dir.isDirectory()) { if (dir) dir.close(); return; }
    }
    // 1) index.txt (one name per line)
    File ix = SD_MMC.open((String(base) + "/index.txt").c_str(), FILE_READ);
    if (ix && !ix.isDirectory()) {
        while (ix.available() && g_photo_count < MAX_PHOTOS) {
            String n = ix.readStringUntil('\n');
            n.trim();
            int s = n.lastIndexOf('/'); if (s >= 0) n = n.substring(s + 1);
            String lo = n; lo.toLowerCase();
            if (!(lo.endsWith(".bin") || lo.endsWith(".raw"))) continue;
            String full = String(base) + "/" + n;
            File f = SD_MMC.open(full.c_str());
            if (f && !f.isDirectory()) g_photos[g_photo_count++] = full;
            if (f) f.close();
        }
    }
    if (ix) ix.close();
    // 2) scan the folder too: photos sent over BLE have no index entry yet
    File f = dir.openNextFile();
    while (f && g_photo_count < MAX_PHOTOS) {
        if (!f.isDirectory()) {
            String n = f.name();
            int s = n.lastIndexOf('/'); if (s >= 0) n = n.substring(s+1);
            String lo = n; lo.toLowerCase();
            if (lo.endsWith(".raw") || lo.endsWith(".bin")) {
                String full = String(base) + "/" + n;
                bool have = false;
                for (int i = 0; i < g_photo_count; i++) if (g_photos[i].equalsIgnoreCase(full)) { have = true; break; }
                if (!have) g_photos[g_photo_count++] = full;
            }
        }
        f.close();
        f = dir.openNextFile();
    }
    if (f) f.close();
    dir.close();
}
static bool load_photo(int idx) {
    if (!g_photo_count) return false;
    if (idx < 0) idx = g_photo_count - 1;
    if (idx >= g_photo_count) idx = 0;
    File f = SD_MMC.open(g_photos[idx].c_str(), FILE_READ);
    if (!f) return false;
    size_t need = (size_t)LCD_WIDTH * LCD_HEIGHT * 2;
    if (!g_face_pixels || g_face_alloc < need) {
        if (g_face_pixels) heap_caps_free(g_face_pixels);
        g_face_pixels = (uint8_t *)heap_caps_malloc(need, MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT);
        if (!g_face_pixels) g_face_pixels = (uint8_t *)heap_caps_malloc(need, MALLOC_CAP_8BIT);
        if (!g_face_pixels) { f.close(); return false; }
        g_face_alloc = need;
    }
    memset(g_face_pixels, 0, need);
    size_t fsize = f.size();
    // Auto-detect & skip the 4-byte LVGL image header.
    //   * Headerless raw  : fsize == need  (410*502*2 = 411640)
    //   * LVGL .bin       : fsize == need + 4
    // The LVGL v8 header layout puts cf in the low 5 bits of byte 0 and
    // 'always_zero' in the next 3 bits, so byte 0 == LV_IMG_CF_TRUE_COLOR
    // (== 4) on a well-formed file.  We don't need to validate it strictly
    // -- the size delta is enough.
    if (fsize == need + 4) {
        f.seek(4);
        fsize -= 4;
    }
    f.read(g_face_pixels, fsize < need ? fsize : need);
    f.close();
    g_face_img_dsc.header.cf = LV_IMG_CF_TRUE_COLOR;
    g_face_img_dsc.header.always_zero = 0;
    g_face_img_dsc.header.w = LCD_WIDTH;
    g_face_img_dsc.header.h = LCD_HEIGHT;
    g_face_img_dsc.data_size = need;
    g_face_img_dsc.data = g_face_pixels;
    g_photo_idx = idx;
    return true;
}

// ============================================================================
//  Three independent screens swapped instantly (no animation)
// ============================================================================
#define SCREEN_FACE     0
#define SCREEN_APPS     1
#define SCREEN_SETTINGS 2
#define SCREEN_BATTERY  3
#define SCREEN_FACES    4     // custom faces list (Settings > Watch Faces)
#define SCREEN_PHOTOS   5     // photo background list (Settings > Photos)
#define NUM_SCREENS     6

static lv_obj_t *screens[NUM_SCREENS] = { nullptr };
static int        current_screen = SCREEN_FACE;
static uint32_t   last_nav_ms = 0;

// MiniOS-parity screen switch (v5.6).
//   * No cooldown -- a fresh swipe always fires the moment the finger lifts.
//   * Wrap index BEFORE the same-screen guard so edge transitions 2->0 / 0->2 work.
//   * 120 ms cross-fade reads as "instant + smooth" -- _NONE is jarring,
//     a slide is too slow.
static void goto_screen(int s) {
    // 1) wrap index BEFORE any equality check (fixes edge transitions).
    //    Only the four main tabs cycle.  Watch Faces (SCREEN_FACES) opens
    //    from Settings and has a Settings back arrow; Photos (SCREEN_PHOTOS)
    //    is not used (Settings > Wallpaper is the photo picker).
    if (s <= SCREEN_BATTERY) {
        while (s < 0)               s += (SCREEN_BATTERY + 1);
        while (s > SCREEN_BATTERY)  s -= (SCREEN_BATTERY + 1);
    } else if (s != SCREEN_FACES && s != SCREEN_PHOTOS) {
        return;
    }

    // 2) same-screen guard now operates on the normalised index
    if (s == current_screen) return;

    current_screen  = s;
    last_nav_ms     = millis();                     // kept for telemetry / future use
    lastTouchMs     = millis();                     // a screen switch counts as activity
    g_pending_swipe = SWIPE_NONE;                   // drop any stale queued swipe

    // Smooth fade -- short enough to feel instant, long enough to mask the swap.
    lv_scr_load_anim(screens[s], LV_SCR_LOAD_ANIM_FADE_ON,
                     SCREEN_SWITCH_ANIM_MS, 0, false);
}

// ---- custom faces / fonts / photos from SD (watch_face.h, inlined) --------
// ============================================================================
//  watch_face.h -- custom watch faces, fonts and photos from the SD card
// ----------------------------------------------------------------------------
//  Included by LauncherOS.ino just before the watch-face widget code.  This
//  file only adds things; it does not touch the built-in face.  When no custom
//  face is active the built-in face is drawn exactly as before.
//
//  SD layout
//    /WATCH/faces/<face_id>/face.json   + image assets beside it
//    /WATCH/fonts/<font_id>_<size>.bin  LVGL v8 binary fonts (ASCII 0x20-0x7E)
//    /WATCH/Photos/<name>.bin           410x502 RGB565 LE raw, 411640 bytes
//    /WATCH/Photos/index.txt            optional list of names, one per line
//
//  NVS: namespace "dcw", key "face_id".  "" or missing = built-in face.
//  Steps come from NVS "sportos"/"dstep" (read only, written by SportOS).
//  Heart rate has no source in this firmware, so it always shows "--".
//
//  NOTE: the brace character literals are written as '\x7b' and '\x7d' on
//  purpose.  The Arduino builder counts raw braces in the .ino text to find
//  C-linkage blocks, and a '\x7b' literal in this file makes that count
//  drift while the file is inlined into LauncherOS.ino.  Keep them escaped.
// ============================================================================
#ifndef WATCH_FACE_H
#define WATCH_FACE_H

static void build_screen_face();          // defined after this header
static String wp_display_name(int i);     // defined later in LauncherOS.ino

#define WF_MAX_FACES    16
#define WF_MAX_LAYERS   32
#define WF_MAX_FONT_SLOTS 12
#define WF_FONT_SIZES   8
static const uint16_t kWfFontSizes[WF_FONT_SIZES] = { 12, 14, 16, 18, 20, 22, 28, 48 };

// ---- layer types -----------------------------------------------------------
enum WfLayerType {
    WF_L_TIME = 0, WF_L_DATE, WF_L_DAY, WF_L_STEPS, WF_L_BATTERY,
    WF_L_HEART, WF_L_TEXT, WF_L_IMAGE
};
enum WfBgType { WF_BG_COLOR = 0, WF_BG_IMAGE, WF_BG_PHOTO };
enum WfAlign { WF_AL_LEFT = 0, WF_AL_CENTER, WF_AL_RIGHT };

struct WfLayer {
    uint8_t  type;
    int16_t  x, y;
    uint16_t size;
    uint32_t color;
    uint8_t  opacity;
    uint8_t  align;
    uint8_t  format;          // time: 12 or 24 (0 = follow the 12/24h setting)
    char     font[24];
    char     text[96];
    char     file[48];
};

struct WfFace {
    char     id[40];
    char     name[64];
    char     author[48];
    uint8_t  bg_type;
    uint32_t bg_color;
    char     bg_file[48];
    int      nlayers;
    WfLayer  layers[WF_MAX_LAYERS];
};

// ---- small JSON reader -----------------------------------------------------
struct WfJson {
    const char *p;
    const char *end;

    void ws() {
        while (p < end && (*p == ' ' || *p == '\n' || *p == '\r' || *p == '\t')) p++;
    }
    bool peek(char c) { ws(); return p < end && *p == c; }
    bool eat(char c)  { ws(); if (p < end && *p == c) { p++; return true; } return false; }

    static int hexv(char c) {
        if (c >= '0' && c <= '9') return c - '0';
        if (c >= 'a' && c <= 'f') return c - 'a' + 10;
        if (c >= 'A' && c <= 'F') return c - 'A' + 10;
        return -1;
    }

    // Parse a string.  Bytes are copied as-is; \\uXXXX becomes '?' unless it is
    // plain ASCII, which is enough for names and fixed text.
    bool str(char *out, size_t n) {
        ws();
        if (p >= end || *p != '"') return false;
        p++;
        size_t o = 0;
        while (p < end) {
            char c = *p++;
            if (c == '"') { if (out && n) out[o < n ? o : n - 1] = 0; return true; }
            if (c == '\\') {
                if (p >= end) return false;
                char e = *p++;
                if (e == 'n') c = '\n';
                else if (e == 't') c = '\t';
                else if (e == 'r') c = '\r';
                else if (e == 'b' || e == 'f') c = ' ';
                else if (e == 'u') {
                    if (p + 4 > end) return false;
                    int h0 = hexv(p[0]), h1 = hexv(p[1]), h2 = hexv(p[2]), h3 = hexv(p[3]);
                    p += 4;
                    int cp = (h0 < 0 || h1 < 0 || h2 < 0 || h3 < 0) ? 0x3F
                             : ((h0 << 12) | (h1 << 8) | (h2 << 4) | h3);
                    c = (cp >= 0x20 && cp < 0x7F) ? (char)cp : '?';
                } else c = e;
            }
            if (out && o + 1 < n) out[o++] = c;
        }
        return false;
    }

    bool num(double &v) {
        ws();
        char buf[32];
        size_t o = 0;
        if (p < end && (*p == '-' || *p == '+')) { buf[o++] = *p++; }
        while (p < end && o + 1 < sizeof(buf) &&
               ((*p >= '0' && *p <= '9') || *p == '.' || *p == 'e' || *p == 'E' ||
                *p == '+' || *p == '-')) {
            if ((*p == '+' || *p == '-') && o > 0 && buf[o - 1] != 'e' && buf[o - 1] != 'E') break;
            buf[o++] = *p++;
        }
        buf[o] = 0;
        if (!o) return false;
        v = atof(buf);
        return true;
    }

    bool literal(const char *lit) {
        ws();
        size_t n = strlen(lit);
        if ((size_t)(end - p) < n || strncmp(p, lit, n) != 0) return false;
        p += n;
        return true;
    }

    // Skip one JSON value (used for keys the firmware does not know).
    bool skip(int depth = 0) {
        if (depth > 8) return false;
        ws();
        if (p >= end) return false;
        char c = *p;
        if (c == '"') { char tmp[2]; return str(tmp, sizeof(tmp)); }   // may be long; see below
        if (c == '\x7b' || c == '[') {
            char close = (c == '\x7b') ? '\x7d' : ']';
            p++;
            ws();
            if (p < end && *p == close) { p++; return true; }
            while (p < end) {
                if (close == '\x7d') {
                    char k[2];
                    if (!str(k, sizeof(k))) return false;
                }
                if (!skip(depth + 1)) return false;
                ws();
                if (p < end && *p == ',') { p++; continue; }
                if (p < end && *p == close) { p++; return true; }
                return false;
            }
            return false;
        }
        if (literal("true") || literal("false") || literal("null")) return true;
        double d;
        return num(d);
    }
};

// Skip a (possibly long) string body without copying it.
static bool wf_json_skip_string(WfJson &j) {
    j.ws();
    if (j.p >= j.end || *j.p != '"') return false;
    j.p++;
    while (j.p < j.end) {
        char c = *j.p++;
        if (c == '\\') { if (j.p >= j.end) return false; j.p++; continue; }
        if (c == '"') return true;
    }
    return false;
}

// ---- name / colour helpers -------------------------------------------------
static bool wf_safe_token(const char *in, char *out, size_t n, bool lower) {
    if (!in || !in[0]) return false;
    size_t o = 0;
    for (size_t i = 0; in[i] && o + 1 < n; i++) {
        char c = in[i];
        if (lower && c >= 'A' && c <= 'Z') c = c - 'A' + 'a';
        bool ok = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
                  (c >= '0' && c <= '9') || c == '_' || c == '-' || c == '.';
        if (!ok) return false;
        if (c == '.' && in[i + 1] == '.') return false;
        out[o++] = c;
    }
    out[o] = 0;
    return o > 0 && in[o] == 0;
}

static uint32_t wf_parse_color_text(const char *s, uint32_t def) {
    if (!s) return def;
    if (*s == '#') s++;
    else if (s[0] == '0' && (s[1] == 'x' || s[1] == 'X')) s += 2;
    uint32_t v = 0;
    int n = 0;
    for (; s[n]; n++) {
        int h = WfJson::hexv(s[n]);
        if (h < 0) return def;
        v = (v << 4) | (uint32_t)h;
    }
    return n == 6 ? v : def;
}

// ---- face.json parser ------------------------------------------------------
static bool wf_parse_layer(WfJson &j, WfLayer &L) {
    memset(&L, 0, sizeof(L));
    L.size = 18; L.color = 0xFFFFFF; L.opacity = 255; L.align = WF_AL_LEFT;
    strcpy(L.font, "default");
    if (!j.eat('\x7b')) return false;
    if (j.eat('\x7d')) return true;
    while (j.p < j.end) {
        char key[20];
        if (!j.str(key, sizeof(key))) return false;
        if (!j.eat(':')) return false;
        double d = 0;
        if (!strcmp(key, "type")) {
            char t[16];
            if (!j.str(t, sizeof(t))) return false;
            if      (!strcmp(t, "time"))    L.type = WF_L_TIME;
            else if (!strcmp(t, "date"))    L.type = WF_L_DATE;
            else if (!strcmp(t, "day"))     L.type = WF_L_DAY;
            else if (!strcmp(t, "steps"))   L.type = WF_L_STEPS;
            else if (!strcmp(t, "battery")) L.type = WF_L_BATTERY;
            else if (!strcmp(t, "heart"))   L.type = WF_L_HEART;
            else if (!strcmp(t, "text"))    L.type = WF_L_TEXT;
            else if (!strcmp(t, "image"))   L.type = WF_L_IMAGE;
            else return false;                              // unknown layer: skip it
        }
        else if (!strcmp(key, "x"))      { if (!j.num(d)) return false; L.x = (int16_t)constrain((long)lround(d), -2000, 2000); }
        else if (!strcmp(key, "y"))      { if (!j.num(d)) return false; L.y = (int16_t)constrain((long)lround(d), -1000, 2000); }
        else if (!strcmp(key, "size"))   { if (!j.num(d)) return false; L.size = (uint16_t)constrain((long)lround(d), 8, 96); }
        else if (!strcmp(key, "opacity")){ if (!j.num(d)) return false; L.opacity = (uint8_t)constrain((long)lround(d), 0, 255); }
        else if (!strcmp(key, "format")) { if (!j.num(d)) return false; L.format = ((int)lround(d) == 12) ? 12 : 24; }
        else if (!strcmp(key, "color")) {
            if (j.peek('"')) {
                char c[16];
                if (!j.str(c, sizeof(c))) return false;
                L.color = wf_parse_color_text(c, 0xFFFFFF);
            } else if (j.num(d)) {
                L.color = (uint32_t)d & 0xFFFFFF;
            } else return false;
        }
        else if (!strcmp(key, "font")) {
            char f[24];
            if (!j.str(f, sizeof(f))) return false;
            if (!wf_safe_token(f, L.font, sizeof(L.font), true)) strcpy(L.font, "default");
        }
        else if (!strcmp(key, "align")) {
            char a[12];
            if (!j.str(a, sizeof(a))) return false;
            L.align = !strcmp(a, "center") ? WF_AL_CENTER : !strcmp(a, "right") ? WF_AL_RIGHT : WF_AL_LEFT;
        }
        else if (!strcmp(key, "text")) {
            if (!j.str(L.text, sizeof(L.text))) return false;
        }
        else if (!strcmp(key, "file")) {
            char f[48];
            if (!j.str(f, sizeof(f))) return false;
            if (!wf_safe_token(f, L.file, sizeof(L.file), false)) L.file[0] = 0;
        }
        else {
            if (j.peek('"')) { if (!wf_json_skip_string(j)) return false; }
            else if (!j.skip()) return false;
        }
        if (j.eat(',')) continue;
        if (j.eat('\x7d')) return true;
        return false;
    }
    return false;
}

static bool wf_parse_face(const String &json, WfFace &f, String &err) {
    memset(&f, 0, sizeof(f));
    f.bg_color = 0x05060A;
    WfJson j;
    j.p = json.c_str();
    j.end = j.p + json.length();
    if (!j.eat('\x7b')) { err = "not a JSON object"; return false; }
    if (j.eat('\x7d')) { err = "empty object"; return false; }
    while (j.p < j.end) {
        char key[20];
        if (!j.str(key, sizeof(key))) { err = "bad key"; return false; }
        if (!j.eat(':')) { err = "missing ':'"; return false; }
        double d = 0;
        if (!strcmp(key, "schema")) {
            if (!j.num(d)) { err = "schema is not a number"; return false; }
            if ((int)lround(d) != 1) { err = "unsupported schema"; return false; }
        }
        else if (!strcmp(key, "id")) {
            char t[40];
            if (j.str(t, sizeof(t)) && wf_safe_token(t, f.id, sizeof(f.id), true)) { /* ok */ }
        }
        else if (!strcmp(key, "name")) {
            if (!j.str(f.name, sizeof(f.name))) { err = "bad name"; return false; }
        }
        else if (!strcmp(key, "author")) {
            if (!j.str(f.author, sizeof(f.author))) { err = "bad author"; return false; }
        }
        else if (!strcmp(key, "background")) {
            if (!j.eat('\x7b')) { err = "background is not an object"; return false; }
            if (!j.eat('\x7d')) {
                while (j.p < j.end) {
                    char bk[16];
                    if (!j.str(bk, sizeof(bk))) { err = "bad background key"; return false; }
                    if (!j.eat(':')) { err = "missing ':'"; return false; }
                    if (!strcmp(bk, "type")) {
                        char t[12];
                        if (!j.str(t, sizeof(t))) { err = "bad background type"; return false; }
                        f.bg_type = !strcmp(t, "image") ? WF_BG_IMAGE
                                  : !strcmp(t, "photo") ? WF_BG_PHOTO : WF_BG_COLOR;
                    } else if (!strcmp(bk, "color")) {
                        if (j.peek('"')) {
                            char c[16];
                            if (!j.str(c, sizeof(c))) { err = "bad colour"; return false; }
                            f.bg_color = wf_parse_color_text(c, 0x05060A);
                        } else if (j.num(d)) f.bg_color = (uint32_t)d & 0xFFFFFF;
                        else { err = "bad colour"; return false; }
                    } else if (!strcmp(bk, "file")) {
                        char t[48];
                        if (j.str(t, sizeof(t)) && wf_safe_token(t, f.bg_file, sizeof(f.bg_file), false)) { /* ok */ }
                    } else {
                        if (j.peek('"')) { if (!wf_json_skip_string(j)) { err = "bad background"; return false; } }
                        else if (!j.skip()) { err = "bad background"; return false; }
                    }
                    if (j.eat(',')) continue;
                    if (j.eat('\x7d')) break;
                    err = "bad background object";
                    return false;
                }
            }
        }
        else if (!strcmp(key, "layers")) {
            if (!j.eat('[')) { err = "layers is not a list"; return false; }
            if (!j.eat(']')) {
                while (j.p < j.end) {
                    WfLayer L;
                    WfJson save = j;
                    bool ok = wf_parse_layer(j, L);
                    if (!ok) {
                        // unknown layer type or bad layer: skip this layer
                        j = save;
                        if (!j.skip()) { err = "bad layer"; return false; }
                    } else if (f.nlayers < WF_MAX_LAYERS) {
                        f.layers[f.nlayers++] = L;
                    }
                    if (j.eat(',')) continue;
                    if (j.eat(']')) break;
                    err = "bad layers list";
                    return false;
                }
            }
        }
        else {
            if (j.peek('"')) { if (!wf_json_skip_string(j)) { err = "bad field"; return false; } }
            else if (!j.skip()) { err = "bad field"; return false; }
        }
        if (j.eat(',')) continue;
        if (j.eat('\x7d')) break;
        err = "bad object";
        return false;
    }
    if (!f.name[0]) { err = "missing name"; return false; }
    if (!f.author[0]) strcpy(f.author, "Unknown");
    if (f.bg_type == WF_BG_IMAGE && !f.bg_file[0]) f.bg_type = WF_BG_COLOR;
    if (f.bg_type == WF_BG_PHOTO && !f.bg_file[0]) f.bg_type = WF_BG_COLOR;
    return true;
}

// ---- state -----------------------------------------------------------------
static String  g_wf_ids[WF_MAX_FACES];
static int     g_wf_id_count = 0;
static String  g_wf_active_id;          // "" = built-in
static bool    g_wf_custom_ok = false;  // active face parsed and ready
static WfFace  g_wf_face;

struct WfFontSlot { char key[40]; lv_font_t *font; };
static WfFontSlot g_wf_font_slots[WF_MAX_FONT_SLOTS];
static int        g_wf_font_used = 0;

struct WfImgSlot { uint8_t *buf; lv_img_dsc_t dsc; };
static WfImgSlot g_wf_imgs[WF_MAX_LAYERS];
static int       g_wf_img_count = 0;

struct WfLayerUi {
    lv_obj_t *obj;
    char      last[96];
};
static WfLayerUi g_wf_ui[WF_MAX_LAYERS];
static lv_obj_t *g_wf_bg_img = nullptr;

// Faces screen rows (kept so the active marker can be updated in place).
static lv_obj_t *g_wf_row_obj[WF_MAX_FACES];
static int       g_wf_row_idx[WF_MAX_FACES];   // -1 = built-in row, else index in g_wf_ids
static int       g_wf_row_count = 0;
static lv_obj_t *g_wf_faces_screen = nullptr;

// Photos screen rows.
static lv_obj_t *g_wf_photo_row[MAX_PHOTOS];

// ---- LVGL file system driver on SD ('S:/WATCH/...') ------------------------
static bool wf_fs_ready(lv_fs_drv_t *) { return g_sd_ok; }

static void *wf_fs_open(lv_fs_drv_t *, const char *path, lv_fs_mode_t mode) {
    if (mode != LV_FS_MODE_RD) return nullptr;
    File *f = new File();
    if (!f) return nullptr;
    *f = SD_MMC.open(path, FILE_READ);
    if (!*f || f->isDirectory()) { f->close(); delete f; return nullptr; }
    return f;
}
static lv_fs_res_t wf_fs_close(lv_fs_drv_t *, void *file_p) {
    File *f = (File *)file_p;
    if (!f) return LV_FS_RES_OK;
    f->close();
    delete f;
    return LV_FS_RES_OK;
}
static lv_fs_res_t wf_fs_read(lv_fs_drv_t *, void *file_p, void *buf, uint32_t btr, uint32_t *br) {
    if (br) *br = 0;
    File *f = (File *)file_p;
    if (!f) return LV_FS_RES_UNKNOWN;
    size_t got = f->read((uint8_t *)buf, btr);
    if (br) *br = (uint32_t)got;
    return LV_FS_RES_OK;
}
static lv_fs_res_t wf_fs_write(lv_fs_drv_t *, void *, const void *, uint32_t, uint32_t *bw) {
    if (bw) *bw = 0;
    return LV_FS_RES_NOT_IMP;
}
static lv_fs_res_t wf_fs_seek(lv_fs_drv_t *, void *file_p, uint32_t pos, lv_fs_whence_t whence) {
    File *f = (File *)file_p;
    if (!f) return LV_FS_RES_UNKNOWN;
    bool ok = false;
    if (whence == LV_FS_SEEK_SET) ok = f->seek(pos);
    else if (whence == LV_FS_SEEK_CUR) ok = f->seek(f->position() + pos);
    else ok = f->seek(f->size() + (int32_t)pos);
    return ok ? LV_FS_RES_OK : LV_FS_RES_UNKNOWN;
}
static lv_fs_res_t wf_fs_tell(lv_fs_drv_t *, void *file_p, uint32_t *pos_p) {
    File *f = (File *)file_p;
    if (!f) return LV_FS_RES_UNKNOWN;
    if (pos_p) *pos_p = (uint32_t)f->position();
    return LV_FS_RES_OK;
}

static void wf_fs_register() {
    static bool done = false;
    if (done) return;
    done = true;
    static lv_fs_drv_t drv;
    lv_fs_drv_init(&drv);
    drv.letter      = 'S';
    drv.cache_size  = 0;
    drv.ready_cb    = wf_fs_ready;
    drv.open_cb     = wf_fs_open;
    drv.close_cb    = wf_fs_close;
    drv.read_cb     = wf_fs_read;
    drv.write_cb    = wf_fs_write;
    drv.seek_cb     = wf_fs_seek;
    drv.tell_cb     = wf_fs_tell;
    lv_fs_drv_register(&drv);
}

// ---- fonts -----------------------------------------------------------------
static const lv_font_t *wf_builtin_font(int size) {
    int best = 0; int bd = 9999;
    for (int i = 0; i < WF_FONT_SIZES; i++) {
        int d = abs((int)kWfFontSizes[i] - size);
        if (d < bd) { bd = d; best = i; }
    }
    switch (kWfFontSizes[best]) {
        case 12: return &lv_font_montserrat_12;
        case 14: return &lv_font_montserrat_14;
        case 16: return &lv_font_montserrat_16;
        case 18: return &lv_font_montserrat_18;
        case 20: return &lv_font_montserrat_20;
        case 22: return &lv_font_montserrat_22;
        case 28: return &lv_font_montserrat_28;
        default: return &lv_font_montserrat_48;
    }
}

static void wf_free_fonts() {
    for (int i = 0; i < g_wf_font_used; i++) {
        if (g_wf_font_slots[i].font) lv_font_free(g_wf_font_slots[i].font);
        g_wf_font_slots[i].font = nullptr;
    }
    g_wf_font_used = 0;
}

// Font for a layer.  Tries /WATCH/fonts/<id>_<size>.bin, then the other sizes
// of the same font, then the built-in Montserrat (nearest size).
// A deleted or missing font therefore falls back to the default.  Never fails.
static const lv_font_t *wf_get_font(const char *id, int size) {
    if (id && id[0] && strcmp(id, "default") != 0 && g_sd_ok) {
        // nearest size first, then the rest
        int order[WF_FONT_SIZES];
        for (int i = 0; i < WF_FONT_SIZES; i++) order[i] = i;
        for (int a = 0; a < WF_FONT_SIZES; a++)
            for (int b = a + 1; b < WF_FONT_SIZES; b++)
                if (abs((int)kWfFontSizes[order[b]] - size) < abs((int)kWfFontSizes[order[a]] - size)) {
                    int t = order[a]; order[a] = order[b]; order[b] = t;
                }
        for (int k = 0; k < WF_FONT_SIZES; k++) {
            int sz = kWfFontSizes[order[k]];
            char key[40];
            snprintf(key, sizeof(key), "%s:%d", id, sz);
            for (int i = 0; i < g_wf_font_used; i++) {
                if (!strcmp(g_wf_font_slots[i].key, key) && g_wf_font_slots[i].font)
                    return g_wf_font_slots[i].font;
            }
            char path[80];
            snprintf(path, sizeof(path), "S:/WATCH/fonts/%s_%d.bin", id, sz);
            lv_font_t *lf = lv_font_load(path);
            if (!lf) continue;
            if (g_wf_font_used < WF_MAX_FONT_SLOTS) {
                strncpy(g_wf_font_slots[g_wf_font_used].key, key,
                        sizeof(g_wf_font_slots[g_wf_font_used].key) - 1);
                g_wf_font_slots[g_wf_font_used].key[sizeof(g_wf_font_slots[g_wf_font_used].key) - 1] = 0;
                g_wf_font_slots[g_wf_font_used].font = lf;
                g_wf_font_used++;
            }
            return lf;
        }
    }
    return wf_builtin_font(size);
}

// ---- SD helpers ------------------------------------------------------------
static bool wf_read_text(const String &path, String &out) {
    out = "";
    File f = SD_MMC.open(path.c_str(), FILE_READ);
    if (!f) return false;
    if (f.isDirectory()) { f.close(); return false; }
    size_t sz = f.size();
    if (sz > 8192) sz = 8192;
    out.reserve(sz + 1);
    uint8_t buf[256];
    size_t left = sz;
    while (left > 0) {
        size_t n = f.read(buf, left > sizeof(buf) ? sizeof(buf) : left);
        if (!n) break;
        out.concat((const char *)buf, n);
        left -= n;
    }
    f.close();
    return out.length() > 0;
}

static void wf_rm_rf(const String &path, int depth = 0) {
    if (depth > 4) return;
    File f = SD_MMC.open(path.c_str());
    if (!f) return;
    if (!f.isDirectory()) { f.close(); SD_MMC.remove(path.c_str()); return; }
    String kids[48];
    int n = 0;
    File e = f.openNextFile();
    while (e && n < 48) {
        String nm = e.name();
        int s = nm.lastIndexOf('/');
        if (s >= 0) nm = nm.substring(s + 1);
        if (nm.length() && nm != "." && nm != "..") kids[n++] = path + "/" + nm;
        e.close();
        e = f.openNextFile();
    }
    e.close();
    f.close();
    for (int i = 0; i < n; i++) wf_rm_rf(kids[i], depth + 1);
    SD_MMC.rmdir(path.c_str());
}

static bool wf_face_folder(const String &id) {
    char cid[40];
    if (!wf_safe_token(id.c_str(), cid, sizeof(cid), true)) return false;
    String p = String("/WATCH/faces/") + cid;
    File d = SD_MMC.open(p.c_str());
    bool ok = d && d.isDirectory();
    if (d) d.close();
    return ok;
}

static void wf_scan_faces() {
    g_wf_id_count = 0;
    if (!g_sd_ok) return;
    File dir = SD_MMC.open("/WATCH/faces");
    if (!dir || !dir.isDirectory()) { if (dir) dir.close(); return; }
    File e = dir.openNextFile();
    while (e && g_wf_id_count < WF_MAX_FACES) {
        if (e.isDirectory()) {
            String nm = e.name();
            int s = nm.lastIndexOf('/');
            if (s >= 0) nm = nm.substring(s + 1);
            char id[40];
            if (wf_safe_token(nm.c_str(), id, sizeof(id), true)) {
                String jp = String("/WATCH/faces/") + id + "/face.json";
                File jf = SD_MMC.open(jp.c_str());
                if (jf && !jf.isDirectory()) g_wf_ids[g_wf_id_count++] = String(id);
                if (jf) jf.close();
            }
        }
        e.close();
        e = dir.openNextFile();
    }
    e.close();
    dir.close();
}

static bool wf_face_index(const String &id, int &idx) {
    for (int i = 0; i < g_wf_id_count; i++) if (g_wf_ids[i] == id) { idx = i; return true; }
    return false;
}

// Load /WATCH/faces/<id>/face.json into g_wf_face.  Returns false on any error.
static bool wf_load_face(const String &id) {
    char cid[40];
    if (!wf_safe_token(id.c_str(), cid, sizeof(cid), true)) return false;
    String json;
    if (!wf_read_text(String("/WATCH/faces/") + cid + "/face.json", json)) return false;
    String err;
    WfFace f;
    if (!wf_parse_face(json, f, err)) {
        USBSerial.printf("[wf] face '%s' rejected: %s\n", cid, err.c_str());
        return false;
    }
    if (!f.id[0]) strncpy(f.id, cid, sizeof(f.id) - 1);
    g_wf_face = f;
    return true;
}

// Re-read the active face from NVS + SD.  Missing or broken face -> built-in.
static void wf_load_active() {
    g_wf_custom_ok = false;
    g_prefs.begin("dcw", true);
    String id = g_prefs.getString("face_id", "");
    g_prefs.end();
    id.trim();
    if (!id.length()) { g_wf_active_id = ""; return; }
    g_wf_active_id = id;
    if (!g_sd_ok) return;                       // no card: keep the id, show built-in
    int idx;
    if (!wf_face_index(id, idx) || !wf_load_face(id)) {
        USBSerial.printf("[wf] active face '%s' not usable -> built-in\n", id.c_str());
        g_wf_active_id = "";
        g_prefs.begin("dcw", false);
        g_prefs.putString("face_id", "");
        g_prefs.end();
        return;
    }
    g_wf_custom_ok = true;
}

static void wf_set_active(const String &id) {
    g_prefs.begin("dcw", false);
    g_prefs.putString("face_id", id);
    g_prefs.end();
    wf_load_active();
}

static bool wf_is_custom_active() { return g_wf_custom_ok && g_wf_active_id.length() > 0; }

// ---- PSRAM buffers ---------------------------------------------------------
static void wf_free_custom() {
    for (int i = 0; i < g_wf_img_count; i++) {
        if (g_wf_imgs[i].buf) heap_caps_free(g_wf_imgs[i].buf);
        g_wf_imgs[i].buf = nullptr;
    }
    g_wf_img_count = 0;
    wf_free_fonts();
    memset(g_wf_ui, 0, sizeof(g_wf_ui));
    g_wf_bg_img = nullptr;
}

// Load a full-screen 410x502 RGB565 LE raw file into the shared photo buffer.
static bool wf_load_bg_file(const String &path) {
    File f = SD_MMC.open(path.c_str(), FILE_READ);
    if (!f) return false;
    const size_t need = (size_t)LCD_WIDTH * LCD_HEIGHT * 2;
    if (!g_face_pixels || g_face_alloc < need) {
        if (g_face_pixels) heap_caps_free(g_face_pixels);
        g_face_pixels = (uint8_t *)heap_caps_malloc(need, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
        if (!g_face_pixels) g_face_pixels = (uint8_t *)heap_caps_malloc(need, MALLOC_CAP_8BIT);
        if (!g_face_pixels) { f.close(); g_face_alloc = 0; return false; }
        g_face_alloc = need;
    }
    memset(g_face_pixels, 0, need);
    size_t fsize = f.size();
    if (fsize == need + 4) f.seek(4);
    f.read(g_face_pixels, need);
    f.close();
    g_face_img_dsc.header.cf = LV_IMG_CF_TRUE_COLOR;
    g_face_img_dsc.header.always_zero = 0;
    g_face_img_dsc.header.w = LCD_WIDTH;
    g_face_img_dsc.header.h = LCD_HEIGHT;
    g_face_img_dsc.data_size = need;
    g_face_img_dsc.data = g_face_pixels;
    return true;
}

// Photo background by name ("beach.bin" in /WATCH/Photos/).  Returns the index
// in g_photos, or -1 when not found.
static int wf_photo_index_by_name(const char *file) {
    if (!file || !file[0]) return -1;
    for (int i = 0; i < g_photo_count; i++) {
        String p = g_photos[i];
        int s = p.lastIndexOf('/');
        String base = (s >= 0) ? p.substring(s + 1) : p;
        if (base.equalsIgnoreCase(file)) return i;
    }
    return -1;
}

// ---- background ------------------------------------------------------------
static void wf_refresh_bg() {
    if (!g_wf_bg_img) return;
    if (g_pmQuietFace) { lv_obj_add_flag(g_wf_bg_img, LV_OBJ_FLAG_HIDDEN); g_pmWpDirty = true; return; }
    bool shown = false;
    if (g_wf_face.bg_type == WF_BG_IMAGE) {
        String p = String("/WATCH/faces/") + g_wf_face.id + "/" + g_wf_face.bg_file;
        if (wf_load_bg_file(p)) {
            lv_img_set_src(g_wf_bg_img, &g_face_img_dsc);
            lv_obj_clear_flag(g_wf_bg_img, LV_OBJ_FLAG_HIDDEN);
            lv_obj_invalidate(g_wf_bg_img);
            shown = true;
        }
    } else if (g_wf_face.bg_type == WF_BG_PHOTO) {
        int idx = wf_photo_index_by_name(g_wf_face.bg_file);
        if (idx < 0 && g_photo_count > 0) idx = g_photo_idx;
        if (idx >= 0 && load_photo(idx)) {
            lv_img_set_src(g_wf_bg_img, &g_face_img_dsc);
            lv_obj_clear_flag(g_wf_bg_img, LV_OBJ_FLAG_HIDDEN);
            lv_obj_invalidate(g_wf_bg_img);
            shown = true;
        }
    }
    if (!shown) lv_obj_add_flag(g_wf_bg_img, LV_OBJ_FLAG_HIDDEN);
}

// ---- live values -----------------------------------------------------------
// Today's step count from SportOS (NVS "sportos"/"dstep", read only).
// ok=false -> show "--" (SportOS has never run, or the clock is not set).
static int wf_today_steps(bool &ok) {
    ok = false;
    if (!g_ntp_synced) return 0;
    struct tm tm;
    if (!getLocalTime(&tm, 5)) return 0;
    char ymd[12];
    strftime(ymd, sizeof(ymd), "%Y-%m-%d", &tm);
    if (!g_prefs.begin("sportos", true)) return 0;
    String d = g_prefs.getString("dymd", "");
    int st = g_prefs.getInt("dstep", 0);
    g_prefs.end();
    d.trim();
    if (!d.length()) return 0;              // no SportOS data yet
    ok = true;
    if (d != ymd) return 0;                 // stored value is from an older day
    return st < 0 ? 0 : st;
}

static void wf_layer_text(WfLayer &L, char *out, size_t n) {
    struct tm tm;
    bool have_time = g_ntp_synced && getLocalTime(&tm, 5);
    switch (L.type) {
        case WF_L_TIME: {
            if (!have_time) { snprintf(out, n, "--:--"); return; }
            int fmt = L.format ? L.format : (g_time_24h ? 24 : 12);
            strftime(out, n, fmt == 12 ? "%I:%M" : "%H:%M", &tm);
            return;
        }
        case WF_L_DATE:
            if (!have_time) { snprintf(out, n, "--"); return; }
            strftime(out, n, "%d %b %Y", &tm);
            return;
        case WF_L_DAY:
            if (!have_time) { snprintf(out, n, "---"); return; }
            strftime(out, n, "%A", &tm);
            return;
        case WF_L_STEPS: {
            bool ok = false;
            int st = wf_today_steps(ok);
            if (!ok) snprintf(out, n, "--");
            else     snprintf(out, n, "%d", st);
            return;
        }
        case WF_L_BATTERY:
            if (!g_has_pmu || g_batt_pct < 0) { snprintf(out, n, "--"); return; }
            snprintf(out, n, "%d%%", (int)g_batt_pct);
            return;
        case WF_L_HEART:
            snprintf(out, n, "--");       // no heart-rate source in this firmware
            return;
        case WF_L_TEXT:
            snprintf(out, n, "%s", L.text);
            return;
        default:
            snprintf(out, n, "");
            return;
    }
}

// Once-per-second refresh of the text layers of a custom face.
static void wf_tick() {
    if (!g_wf_custom_ok) return;
    for (int i = 0; i < g_wf_face.nlayers; i++) {
        WfLayer &L = g_wf_face.layers[i];
        if (L.type == WF_L_IMAGE || !g_wf_ui[i].obj) continue;
        char t[96];
        wf_layer_text(L, t, sizeof(t));
        if (strcmp(t, g_wf_ui[i].last) != 0) {
            strncpy(g_wf_ui[i].last, t, sizeof(g_wf_ui[i].last) - 1);
            g_wf_ui[i].last[sizeof(g_wf_ui[i].last) - 1] = 0;
            lv_label_set_text(g_wf_ui[i].obj, t);
        }
    }
}

// ---- custom face build -----------------------------------------------------
static void wf_build_face() {
    lv_obj_t *s = lv_obj_create(NULL);
    screens[SCREEN_FACE] = s;
    memset(g_wf_ui, 0, sizeof(g_wf_ui));
    g_wf_img_count = 0;
    g_wf_bg_img = nullptr;

    lv_obj_set_style_bg_color(s, lv_color_hex(g_wf_face.bg_color), 0);
    lv_obj_set_style_bg_opa(s, LV_OPA_COVER, 0);
    lv_obj_clear_flag(s, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_style_pad_all(s, 0, 0);

    // Background image / photo (hidden when the face has a colour background).
    g_wf_bg_img = lv_img_create(s);
    lv_obj_align(g_wf_bg_img, LV_ALIGN_TOP_LEFT, 0, 0);
    lv_obj_add_flag(g_wf_bg_img, LV_OBJ_FLAG_HIDDEN);
    lv_obj_clear_flag(g_wf_bg_img, LV_OBJ_FLAG_CLICKABLE);
    wf_refresh_bg();

    for (int i = 0; i < g_wf_face.nlayers; i++) {
        WfLayer &L = g_wf_face.layers[i];
        if (L.type == WF_L_IMAGE) {
            if (!L.file[0] || g_wf_img_count >= WF_MAX_LAYERS) continue;
            String p = String("/WATCH/faces/") + g_wf_face.id + "/" + L.file;
            File f = SD_MMC.open(p.c_str(), FILE_READ);
            if (!f) continue;                          // missing asset: skip layer
            uint8_t hdr[8];
            if (f.read(hdr, 8) != 8 || memcmp(hdr, "LVI1", 4) != 0) { f.close(); continue; }
            uint16_t w = (uint16_t)hdr[4] | ((uint16_t)hdr[5] << 8);
            uint16_t h = (uint16_t)hdr[6] | ((uint16_t)hdr[7] << 8);
            if (w < 1 || h < 1 || w > LCD_WIDTH || h > LCD_HEIGHT) { f.close(); continue; }
            size_t need = (size_t)w * h * 2;
            if (f.size() < need + 8) { f.close(); continue; }
            uint8_t *buf = (uint8_t *)heap_caps_malloc(need, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
            if (!buf) buf = (uint8_t *)heap_caps_malloc(need, MALLOC_CAP_8BIT);
            if (!buf) { f.close(); continue; }
            size_t got = f.read(buf, need);
            f.close();
            if (got != need) { heap_caps_free(buf); continue; }
            WfImgSlot &slot = g_wf_imgs[g_wf_img_count++];
            slot.buf = buf;
            memset(&slot.dsc, 0, sizeof(slot.dsc));
            slot.dsc.header.cf = LV_IMG_CF_TRUE_COLOR_CHROMA_KEYED;
            slot.dsc.header.w = w;
            slot.dsc.header.h = h;
            slot.dsc.data_size = need;
            slot.dsc.data = buf;
            lv_obj_t *img = lv_img_create(s);
            lv_img_set_src(img, &slot.dsc);
            lv_obj_align(img, LV_ALIGN_TOP_LEFT, L.x, L.y);
            lv_obj_set_style_img_opa(img, L.opacity, 0);
            lv_obj_clear_flag(img, LV_OBJ_FLAG_CLICKABLE);
            g_wf_ui[i].obj = img;
            g_wf_ui[i].last[0] = 0;
            continue;
        }
        // text layers
        lv_obj_t *lbl = lv_label_create(s);
        lv_obj_set_style_text_color(lbl, lv_color_hex(L.color), 0);
        lv_obj_set_style_text_opa(lbl, L.opacity, 0);
        lv_obj_set_style_text_font(lbl, wf_get_font(L.font, L.size), 0);
        lv_obj_t *par = lbl;
        (void)par;
        lv_obj_align(lbl,
                     L.align == WF_AL_CENTER ? LV_ALIGN_TOP_MID :
                     L.align == WF_AL_RIGHT  ? LV_ALIGN_TOP_RIGHT : LV_ALIGN_TOP_LEFT,
                     L.x, L.y);
        g_wf_ui[i].obj = lbl;
        g_wf_ui[i].last[0] = 0;
    }
    wf_tick();
}

// Rebuild the watch-face screen after the active face or its assets changed.
// The old screen is deleted after the new one is built; it must not be the
// screen that is showing right now.
static void wf_rebuild_face_screen() {
    lv_obj_t *old = screens[SCREEN_FACE];
    screens[SCREEN_FACE] = nullptr;
    wf_free_custom();
    build_screen_face();
    if (old && current_screen != SCREEN_FACE) lv_obj_del(old);
}

// Called when the SD card was remounted: rescan faces, reload the active
// face, and rebuild the face screen (only when it is not showing).
static void wf_resync() {
    wf_scan_faces();
    wf_load_active();
    if (current_screen != SCREEN_FACE) wf_rebuild_face_screen();
}

// ============================================================================
//  Faces screen (Settings > Watch Faces): switch or delete faces
// ============================================================================
static void wf_style_rows() {
    for (int r = 0; r < g_wf_row_count; r++) {
        bool active;
        if (g_wf_row_idx[r] < 0) active = !g_wf_custom_ok;
        else {
            int gi = g_wf_row_idx[r];
            active = g_wf_custom_ok && gi < g_wf_id_count && g_wf_ids[gi] == g_wf_active_id;
        }
        lv_obj_t *row = g_wf_row_obj[r];
        if (!row) continue;
        lv_obj_set_style_border_color(row, lv_color_hex(active ? theme_primary() : theme_fg()), 0);
        lv_obj_set_style_border_width(row, active ? 3 : 1, 0);
        lv_obj_set_style_border_opa(row, active ? 255 : 60, 0);
    }
}

// Row index (in g_wf_ids; -1 = built-in) of the face row that holds this widget.
static int wf_row_of_event(lv_event_t *e) {
    lv_obj_t *row = lv_obj_get_parent(lv_event_get_current_target(e));
    for (int r = 0; r < g_wf_row_count; r++)
        if (g_wf_row_obj[r] == row) return g_wf_row_idx[r];
    return -2;
}

static void wf_use_cb(lv_event_t *e) {
    if (millis() - lastSwipeMs < CLICK_AFTER_SWIPE_MS) return;
    int idx = wf_row_of_event(e);
    if (idx == -2) return;
    String id = "";
    if (idx >= 0) {
        if (idx >= g_wf_id_count) return;
        id = g_wf_ids[idx];
    }
    wf_set_active(id);
    if (wf_is_custom_active()) ptt_flash(String("Face: ") + g_wf_face.name, 1400);
    else ptt_flash("Face: Built-in", 1400);
    wf_style_rows();
    wf_rebuild_face_screen();          // current screen is Faces, so the old one is freed
}

static void wf_delete_cb(lv_event_t *e) {
    if (millis() - lastSwipeMs < CLICK_AFTER_SWIPE_MS) return;
    // Two taps: first tap arms, second tap within 2.5 s deletes.
    static lv_obj_t *armed = nullptr;
    static uint32_t armed_ms = 0;
    lv_obj_t *btn = lv_obj_get_parent(lv_event_get_current_target(e));
    (void)btn;
    int idx = wf_row_of_event(e);
    if (idx < 0 || idx >= g_wf_id_count) return;
    if (armed != btn || millis() - armed_ms > 2500) {
        armed = btn; armed_ms = millis();
        lv_obj_t *l = lv_obj_get_child(btn, 0);
        if (l) lv_label_set_text(l, "Sure?");
        return;
    }
    armed = nullptr;
    String id = g_wf_ids[idx];
    bool was_active = wf_is_custom_active() && id == g_wf_active_id;
    wf_rm_rf(String("/WATCH/faces/") + id);
    if (was_active) wf_set_active("");
    // Hide the row in place (never delete a widget inside its own event).
    for (int r = 0; r < g_wf_row_count; r++) {
        if (g_wf_row_idx[r] == idx && g_wf_row_obj[r]) {
            lv_obj_add_flag(g_wf_row_obj[r], LV_OBJ_FLAG_HIDDEN);
            g_wf_row_obj[r] = nullptr;
        }
    }
    // Compact the id list and remap the remaining rows.
    for (int i = idx; i < g_wf_id_count - 1; i++) g_wf_ids[i] = g_wf_ids[i + 1];
    if (g_wf_id_count > 0) g_wf_id_count--;
    for (int r = 0; r < g_wf_row_count; r++) {
        if (g_wf_row_obj[r] && g_wf_row_idx[r] > idx) g_wf_row_idx[r]--;
    }
    if (was_active) wf_rebuild_face_screen();
    wf_style_rows();
    ptt_flash("Face deleted", 1400);
}

static void wf_init() {
    wf_fs_register();
    g_wf_row_count = 0;
    wf_scan_faces();
    wf_load_active();
}

// v7.2: shared small nav pill for the dark-navy / cyan Settings look.
static lv_obj_t *nav_pill(lv_obj_t *parent, const char *txt, lv_align_t al,
                          int x, int y, lv_event_cb_t cb) {
    lv_obj_t *b = lv_btn_create(parent);
    lv_obj_remove_style_all(b);
    lv_obj_set_size(b, 104, 36);
    lv_obj_align(b, al, x, y);
    lv_obj_set_style_radius(b, 18, 0);
    lv_obj_set_style_bg_color(b, lv_color_hex(0x0C1526), 0);
    lv_obj_set_style_bg_opa(b, LV_OPA_COVER, 0);
    lv_obj_set_style_border_color(b, lv_color_hex(0x00E5FF), 0);
    lv_obj_set_style_border_width(b, 1, 0);
    lv_obj_t *l = lv_label_create(b);
    lv_label_set_text(l, txt);
    lv_obj_set_style_text_color(l, lv_color_hex(0xFFFFFF), 0);
    lv_obj_set_style_text_font(l, &lv_font_montserrat_14, 0);
    lv_obj_center(l);
    lv_obj_add_event_cb(b, cb, LV_EVENT_CLICKED, NULL);
    return b;
}

static void wf_faces_back_cb(lv_event_t *) {
    if (millis() - lastSwipeMs < CLICK_AFTER_SWIPE_MS) return;
    goto_screen(SCREEN_SETTINGS);
}

static void wf_build_faces_screen() {
    lv_obj_t *s = lv_obj_create(NULL);
    screens[SCREEN_FACES] = s;
    lv_obj_set_style_bg_color(s, lv_color_hex(0x050A16), 0);
    lv_obj_set_style_bg_opa(s, LV_OPA_COVER, 0);
    lv_obj_clear_flag(s, LV_OBJ_FLAG_SCROLLABLE);

    nav_pill(s, LV_SYMBOL_LEFT "  Settings", LV_ALIGN_TOP_LEFT, 14, 14, wf_faces_back_cb);
    nav_pill(s, LV_SYMBOL_HOME "  Clock", LV_ALIGN_TOP_RIGHT, -14, 14, settings_clock_cb);

    lv_obj_t *title = lv_label_create(s);
    lv_label_set_text(title, "Watch Faces");
    lv_obj_set_style_text_color(title, lv_color_hex(0xFFFFFF), 0);
    lv_obj_set_style_text_font(title, &lv_font_montserrat_20, 0);
    lv_obj_align(title, LV_ALIGN_TOP_MID, 0, 62);

    lv_obj_t *list = lv_obj_create(s);
    lv_obj_set_size(list, LCD_WIDTH - 24, LCD_HEIGHT - 130);
    lv_obj_align(list, LV_ALIGN_TOP_MID, 0, 104);
    lv_obj_set_style_bg_opa(list, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(list, 0, 0);
    lv_obj_set_style_pad_all(list, 4, 0);
    lv_obj_set_style_pad_row(list, 8, 0);
    lv_obj_set_flex_flow(list, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_scroll_dir(list, LV_DIR_VER);
    lv_obj_add_flag(list, LV_OBJ_FLAG_USER_1);      // vertical drag scrolls the list

    g_wf_row_count = 0;
    int rows = 1 + g_wf_id_count;
    for (int r = 0; r < rows && r < WF_MAX_FACES; r++) {
        int idx = r - 1;                             // -1 = built-in
        lv_obj_t *row = lv_obj_create(list);
        lv_obj_remove_style_all(row);
        lv_obj_set_size(row, LV_PCT(100), 78);
        lv_obj_set_style_bg_color(row, lv_color_hex(theme_fg()), 0);
        lv_obj_set_style_bg_opa(row, LV_OPA_COVER, 0);
        lv_obj_set_style_radius(row, 14, 0);
        lv_obj_set_style_border_width(row, 1, 0);
        lv_obj_set_style_border_color(row, lv_color_hex(theme_fg()), 0);
        lv_obj_set_style_border_opa(row, 60, 0);
        lv_obj_set_style_pad_left(row, 14, 0);
        lv_obj_set_style_pad_right(row, 10, 0);
        lv_obj_clear_flag(row, LV_OBJ_FLAG_SCROLLABLE);

        char nm[72], sub[72];
        if (idx < 0) {
            snprintf(nm, sizeof(nm), "Built-in face");
            snprintf(sub, sizeof(sub), "default clock");
        } else {
            WfFace tmp;
            String json;
            strncpy(tmp.name, g_wf_ids[idx].c_str(), sizeof(tmp.name) - 1);
            tmp.name[sizeof(tmp.name) - 1] = 0;
            strcpy(tmp.author, "");
            if (wf_read_text(String("/WATCH/faces/") + g_wf_ids[idx] + "/face.json", json)) {
                String err;
                WfFace f;
                if (wf_parse_face(json, f, err)) {
                    strncpy(tmp.name, f.name, sizeof(tmp.name) - 1);
                    strncpy(tmp.author, f.author, sizeof(tmp.author) - 1);
                }
            }
            snprintf(nm, sizeof(nm), "%s", tmp.name);
            snprintf(sub, sizeof(sub), "%s", tmp.author[0] ? tmp.author : g_wf_ids[idx].c_str());
        }
        lv_obj_t *t = lv_label_create(row);
        lv_label_set_text(t, nm);
        lv_label_set_long_mode(t, LV_LABEL_LONG_DOT);
        lv_obj_set_width(t, 220);
        lv_obj_set_style_text_color(t, lv_color_hex(0xFFFFFF), 0);
        lv_obj_set_style_text_font(t, &lv_font_montserrat_18, 0);
        lv_obj_align(t, LV_ALIGN_TOP_LEFT, 0, 2);
        lv_obj_t *st = lv_label_create(row);
        lv_label_set_text(st, sub);
        lv_label_set_long_mode(st, LV_LABEL_LONG_DOT);
        lv_obj_set_width(st, 220);
        lv_obj_set_style_text_color(st, lv_color_hex(0x9A9A9A), 0);
        lv_obj_set_style_text_font(st, &lv_font_montserrat_12, 0);
        lv_obj_align(st, LV_ALIGN_BOTTOM_LEFT, 0, 0);

        lv_obj_t *use = lv_label_create(row);
        lv_label_set_text(use, idx < 0 ? "Default" : "Use");
        lv_obj_set_style_text_color(use, lv_color_hex(theme_primary()), 0);
        lv_obj_set_style_text_font(use, &lv_font_montserrat_16, 0);
        lv_obj_align(use, LV_ALIGN_RIGHT_MID, idx < 0 ? -14 : -78, 0);
        lv_obj_add_flag(use, LV_OBJ_FLAG_CLICKABLE);
        lv_obj_set_ext_click_area(use, 14);
        lv_obj_add_event_cb(use, wf_use_cb, LV_EVENT_CLICKED, NULL);

        lv_obj_t *del = nullptr;
        if (idx >= 0) {
            del = lv_label_create(row);
            lv_label_set_text(del, "Delete");
            lv_obj_set_style_text_color(del, lv_color_hex(theme_danger()), 0);
            lv_obj_set_style_text_font(del, &lv_font_montserrat_14, 0);
            lv_obj_align(del, LV_ALIGN_RIGHT_MID, 0, 0);
            lv_obj_add_flag(del, LV_OBJ_FLAG_CLICKABLE);
            lv_obj_set_ext_click_area(del, 10);
            lv_obj_add_event_cb(del, wf_delete_cb, LV_EVENT_CLICKED, NULL);
        }
        (void)del;
        g_wf_row_obj[g_wf_row_count] = row;
        g_wf_row_idx[g_wf_row_count] = idx;
        g_wf_row_count++;
    }
    wf_style_rows();
    g_wf_faces_screen = s;
}

// ============================================================================
//  Photos screen (Settings > Photos): pick the photo background from SD
// ============================================================================
static void wf_photos_back_cb(lv_event_t *) {
    if (millis() - lastSwipeMs < CLICK_AFTER_SWIPE_MS) return;
    goto_screen(SCREEN_SETTINGS);
}

static void wf_style_photo_rows() {
    for (int i = 0; i < g_photo_count && i < MAX_PHOTOS; i++) {
        lv_obj_t *row = g_wf_photo_row[i];
        if (!row) continue;
        bool active = (i == g_photo_idx);
        lv_obj_set_style_border_color(row, lv_color_hex(active ? theme_primary() : theme_fg()), 0);
        lv_obj_set_style_border_width(row, active ? 3 : 1, 0);
        lv_obj_set_style_border_opa(row, active ? 255 : 60, 0);
    }
}

static void wf_photo_pick_cb(lv_event_t *e) {
    if (millis() - lastSwipeMs < CLICK_AFTER_SWIPE_MS) return;
    int idx = (int)(intptr_t)lv_event_get_user_data(e);
    if (idx < 0 || idx >= g_photo_count) return;
    g_photo_idx = idx;
    g_prefs.begin("dcw", false);
    g_prefs.putInt("wp_idx", g_photo_idx);
    g_prefs.end();
    wf_style_photo_rows();
    if (g_wf_custom_ok) wf_rebuild_face_screen();
    ptt_flash(String("Photo: ") + wp_display_name(idx).c_str(), 1400);
}

static void wf_build_photos_screen() {
    lv_obj_t *s = lv_obj_create(NULL);
    screens[SCREEN_PHOTOS] = s;
    lv_obj_set_style_bg_color(s, lv_color_hex(theme_bg()), 0);
    lv_obj_set_style_bg_opa(s, LV_OPA_COVER, 0);
    lv_obj_clear_flag(s, LV_OBJ_FLAG_SCROLLABLE);

    lv_obj_t *back = lv_label_create(s);
    lv_label_set_text(back, LV_SYMBOL_LEFT "  Settings");
    lv_obj_set_style_text_color(back, lv_color_hex(theme_primary()), 0);
    lv_obj_set_style_text_font(back, &lv_font_montserrat_18, 0);
    lv_obj_align(back, LV_ALIGN_TOP_LEFT, 20, 22);
    lv_obj_add_flag(back, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(back, wf_photos_back_cb, LV_EVENT_CLICKED, NULL);

    lv_obj_t *title = lv_label_create(s);
    lv_label_set_text(title, "Photos");
    lv_obj_set_style_text_color(title, lv_color_hex(0xFFFFFF), 0);
    lv_obj_set_style_text_font(title, &lv_font_montserrat_28, 0);
    lv_obj_align(title, LV_ALIGN_TOP_MID, 0, 54);

    if (g_photo_count == 0) {
        lv_obj_t *l = lv_label_create(s);
        lv_label_set_text(l, "No photos on SD.\n\nPut 410x502 .bin files in\n/WATCH/Photos/\nthen use Settings > Resync SD.\n\nDefault background is in use.");
        lv_obj_set_style_text_color(l, lv_color_hex(0xBBBBBB), 0);
        lv_obj_set_style_text_font(l, &lv_font_montserrat_16, 0);
        lv_obj_set_style_text_align(l, LV_TEXT_ALIGN_CENTER, 0);
        lv_obj_set_width(l, LCD_WIDTH - 40);
        lv_obj_align(l, LV_ALIGN_CENTER, 0, 20);
        return;
    }

    lv_obj_t *list = lv_obj_create(s);
    lv_obj_set_size(list, LCD_WIDTH - 24, LCD_HEIGHT - 130);
    lv_obj_align(list, LV_ALIGN_TOP_MID, 0, 104);
    lv_obj_set_style_bg_opa(list, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(list, 0, 0);
    lv_obj_set_style_pad_all(list, 4, 0);
    lv_obj_set_style_pad_row(list, 8, 0);
    lv_obj_set_flex_flow(list, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_scroll_dir(list, LV_DIR_VER);
    lv_obj_add_flag(list, LV_OBJ_FLAG_USER_1);

    memset(g_wf_photo_row, 0, sizeof(g_wf_photo_row));
    for (int i = 0; i < g_photo_count && i < MAX_PHOTOS; i++) {
        lv_obj_t *row = lv_obj_create(list);
        lv_obj_remove_style_all(row);
        lv_obj_set_size(row, LV_PCT(100), 62);
        lv_obj_set_style_bg_color(row, lv_color_hex(theme_fg()), 0);
        lv_obj_set_style_bg_opa(row, LV_OPA_COVER, 0);
        lv_obj_set_style_radius(row, 14, 0);
        lv_obj_set_style_border_width(row, 1, 0);
        lv_obj_set_style_border_color(row, lv_color_hex(theme_fg()), 0);
        lv_obj_set_style_border_opa(row, 60, 0);
        lv_obj_set_style_pad_left(row, 14, 0);
        lv_obj_clear_flag(row, LV_OBJ_FLAG_SCROLLABLE);

        lv_obj_t *t = lv_label_create(row);
        lv_label_set_text(t, wp_display_name(i).c_str());
        lv_label_set_long_mode(t, LV_LABEL_LONG_DOT);
        lv_obj_set_width(t, LCD_WIDTH - 150);
        lv_obj_set_style_text_color(t, lv_color_hex(0xFFFFFF), 0);
        lv_obj_set_style_text_font(t, &lv_font_montserrat_18, 0);
        lv_obj_align(t, LV_ALIGN_LEFT_MID, 0, 0);

        lv_obj_t *use = lv_label_create(row);
        lv_label_set_text(use, "Use");
        lv_obj_set_style_text_color(use, lv_color_hex(theme_primary()), 0);
        lv_obj_set_style_text_font(use, &lv_font_montserrat_16, 0);
        lv_obj_align(use, LV_ALIGN_RIGHT_MID, 0, 0);
        lv_obj_add_flag(use, LV_OBJ_FLAG_CLICKABLE);
        lv_obj_set_ext_click_area(use, 16);
        lv_obj_add_event_cb(use, wf_photo_pick_cb, LV_EVENT_CLICKED, (void *)(intptr_t)i);

        g_wf_photo_row[i] = row;
    }
    wf_style_photo_rows();
}

// Wrappers so the LauncherOS screen list can build these screens like the rest.
static void build_screen_faces()  { wf_build_faces_screen(); }
static void build_screen_photos() { wf_build_photos_screen(); }

#endif // WATCH_FACE_H

// ---- Bluetooth LE companion link (watch_ble.h, shared with SportOS, inlined)
#define WB_LOG(...) USBSerial.printf(__VA_ARGS__)
#define WB_WITH_UI 1
static void wb_ui_off();                 // Settings switch + text when BLE auto-offs
#define WB_TIMEOUT_HOOK() wb_ui_off()
static bool wb_status_fill(char *buf, size_t n);
static bool wb_face_commit(const uint8_t *buf, size_t len, char *id_out, size_t id_n, char *err, size_t errn);
static void wb_show_hint(const char *to);
static void notif_add_line(const char *line);    // notifications module below
static void notif_on_disconnect();
#define WB_STATUS_FILL(buf, n) wb_status_fill(buf, n)
#define WB_FACE_COMMIT(buf, len, id_out, id_n, err, errn) wb_face_commit(buf, len, id_out, id_n, err, errn)
#define WB_HINT(to) wb_show_hint(to)
static int wb_batt_level() { return (g_has_pmu && g_batt_pct >= 0 && g_batt_pct <= 100) ? g_batt_pct : -1; }
static long long wb_time_now() { time_t t = time(nullptr); return (long long)t >= 1700000000LL ? (long long)t : -1; }
#define WB_BATTERY_PCT() wb_batt_level()
#define WB_TIME_NOW() wb_time_now()
#define WB_NOTIF_LINE(line) notif_add_line(line)
#define WB_DISCONNECTED() notif_on_disconnect()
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


// BLE stopped itself after 10 s with no phone: show it as off in Settings.
static void wb_ui_off() {
    g_ble_toggle = false;
    if (screens[SCREEN_SETTINGS] && g_ble_switch) {
        lv_obj_clear_state(g_ble_switch, LV_STATE_CHECKED);
    } else {
        g_ble_switch = nullptr;
    }
    wb_update_card(true);
}
// ---- companion: face upload (F| lines on FACE) ----------------------------
// Validates the DCF1 container in RAM first.  Only a fully valid face touches
// the SD card, so a bad image keeps the old face and logs the reason.
static bool wb_face_commit(const uint8_t *buf, size_t len, char *id_out, size_t id_n,
                           char *err, size_t errn) {
    if (id_out && id_n) id_out[0] = 0;
    if (err && errn) err[0] = 0;
    auto seterr = [&](const char *a, const char *b) {
        if (b && b[0]) snprintf(err, errn, "%s %.40s", a, b);
        else snprintf(err, errn, "%s", a);
        WB_LOG("[wf] face upload rejected: %s\n", err);
    };
    if (!g_sd_ok) { seterr("no_sd", nullptr); return false; }
    if (!buf || len < 6 || memcmp(buf, "DCF1\n", 5) != 0) { seterr("bad_container", nullptr); return false; }
    struct FaceEntry { char name[48]; const uint8_t *data; size_t size; };
    static FaceEntry ents[40];
    int nent = 0;
    size_t pos = 5;
    auto is_al = [](char c) {
        return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9');
    };
    while (pos < len) {
        if (nent >= 40) { seterr("too_many_files", nullptr); return false; }
        size_t lim = pos + 64; if (lim > len) lim = len;
        size_t nl = pos;
        while (nl < lim && buf[nl] != '\n') nl++;
        if (nl >= lim || nl == pos) { seterr("bad_entry", nullptr); return false; }
        char hdr[72];
        size_t hl = nl - pos;
        if (hl >= sizeof(hdr)) { seterr("bad_entry", nullptr); return false; }
        memcpy(hdr, buf + pos, hl); hdr[hl] = 0;
        if (strncmp(hdr, "FILE ", 5) != 0) { seterr("bad_entry", nullptr); return false; }
        char *nm = hdr + 5;
        char *sp = strchr(nm, ' ');
        if (!sp) { seterr("bad_entry", nullptr); return false; }
        *sp = 0;
        char *szs = sp + 1;
        size_t nml = strlen(nm);
        bool name_ok = nml >= 1 && nml <= 47 && is_al(nm[0]);
        for (size_t k = 0; name_ok && k < nml; k++) {
            char c = nm[k];
            if (!(is_al(c) || c == '_' || c == '-' || c == '.')) name_ok = false;
        }
        if (name_ok && strstr(nm, "..")) name_ok = false;
        if (!name_ok) { seterr("bad_name", nullptr); return false; }
        char *endp = nullptr;
        unsigned long fsz = strtoul(szs, &endp, 10);
        if (!endp || endp == szs || *endp || fsz > 600000UL) { seterr("bad_size", nullptr); return false; }
        pos = nl + 1;
        if ((size_t)fsz > len - pos) { seterr("truncated", nullptr); return false; }
        if (nent == 0 && strcmp(nm, "face.json") != 0) { seterr("no_face_json", nullptr); return false; }
        for (int k = 0; k < nent; k++)
            if (!strcmp(ents[k].name, nm)) { seterr("dup_file", nm); return false; }
        strncpy(ents[nent].name, nm, sizeof(ents[nent].name) - 1);
        ents[nent].name[sizeof(ents[nent].name) - 1] = 0;
        ents[nent].data = buf + pos;
        ents[nent].size = (size_t)fsz;
        nent++;
        pos += (size_t)fsz;
    }
    if (nent < 1) { seterr("no_face_json", nullptr); return false; }
    if (ents[0].size < 2 || ents[0].size > 8192) { seterr("bad_face_json", nullptr); return false; }
    String json;
    json.reserve(ents[0].size + 1);
    for (size_t k = 0; k < ents[0].size; k++) json += (char)ents[0].data[k];
    WfFace f;
    String perr;
    if (!wf_parse_face(json, f, perr)) { seterr("bad_face:", perr.c_str()); return false; }
    bool idok = f.id[0] && strlen(f.id) <= 32 && is_al(f.id[0]);
    for (size_t k = 0; idok && f.id[k]; k++) {
        char c = f.id[k];
        if (!(is_al(c) || c == '_' || c == '-')) idok = false;
    }
    if (!idok) { seterr("bad_id", nullptr); return false; }
    // Every *.bin asset must be a valid LVI1 image layer, or a full-screen raw
    // photo (411,640 bytes; 411,644 with the 4-byte photo header).
    for (int k = 1; k < nent; k++) {
        const char *a = ents[k].name;
        size_t al = strlen(a);
        bool isbin = al >= 4 && a[al - 4] == '.' &&
                     (a[al - 3] == 'b' || a[al - 3] == 'B') &&
                     (a[al - 2] == 'i' || a[al - 2] == 'I') &&
                     (a[al - 1] == 'n' || a[al - 1] == 'N');
        if (!isbin) { seterr("bad_file", a); return false; }
        const uint8_t *d = ents[k].data;
        size_t ds = ents[k].size;
        bool israw = (ds == 411640 || ds == 411644);
        bool islvi = false;
        if (ds >= 8 && d[0] == 'L' && d[1] == 'V' && d[2] == 'I' && d[3] == '1') {
            uint16_t w = (uint16_t)d[4] | ((uint16_t)d[5] << 8);
            uint16_t h = (uint16_t)d[6] | ((uint16_t)d[7] << 8);
            if (w >= 1 && h >= 1 && w <= LCD_WIDTH && h <= LCD_HEIGHT && ds == (size_t)w * h * 2 + 8) islvi = true;
        }
        if (!israw && !islvi) { seterr("bad_image", a); return false; }
    }
    if (f.bg_type == WF_BG_IMAGE) {
        int bi = -1;
        for (int k = 1; k < nent; k++) if (!strcmp(ents[k].name, f.bg_file)) { bi = k; break; }
        if (bi < 0) { seterr("missing_image", f.bg_file); return false; }
        if (ents[bi].size != 411640 && ents[bi].size != 411644) { seterr("bad_image", f.bg_file); return false; }
    }
    for (int k = 0; k < f.nlayers; k++) {
        if (f.layers[k].type != WF_L_IMAGE || !f.layers[k].file[0]) continue;
        bool found = false;
        for (int e = 1; e < nent; e++) if (!strcmp(ents[e].name, f.layers[k].file)) { found = true; break; }
        if (!found) { seterr("missing_image", f.layers[k].file); return false; }
    }
    // Write to a staging folder, then swap it in for the real face folder.
    String staging = "/WATCH/faces/.incoming";
    if (!SD_MMC.exists("/WATCH/faces")) SD_MMC.mkdir("/WATCH/faces");
    wf_rm_rf(staging);
    if (!SD_MMC.mkdir(staging.c_str())) { seterr("sd_mkdir", nullptr); return false; }
    for (int k = 0; k < nent; k++) {
        String p = staging + "/" + ents[k].name;
        File wf = SD_MMC.open(p.c_str(), FILE_WRITE);
        if (!wf) { wf_rm_rf(staging); seterr("sd_open", ents[k].name); return false; }
        size_t wr = wf.write(ents[k].data, ents[k].size);
        wf.close();
        if (wr != ents[k].size) { wf_rm_rf(staging); seterr("sd_write", ents[k].name); return false; }
    }
    String target = String("/WATCH/faces/") + f.id;
    wf_rm_rf(target);
    if (!SD_MMC.rename(staging.c_str(), target.c_str())) { wf_rm_rf(staging); seterr("sd_rename", nullptr); return false; }
    // Make it the active face and refresh the Face screen and Watch Faces list.
    wf_scan_faces();
    wf_set_active(String(f.id));
    lv_obj_t *old_face = screens[SCREEN_FACE];
    screens[SCREEN_FACE] = nullptr;
    wf_free_custom();
    build_screen_face();
    if (old_face) {
        if (lv_scr_act() == old_face) lv_scr_load(screens[SCREEN_FACE]);
        lv_obj_del(old_face);
    }
    lv_obj_t *old_faces = screens[SCREEN_FACES];
    screens[SCREEN_FACES] = nullptr;
    wf_build_faces_screen();
    if (old_faces) {
        if (lv_scr_act() == old_faces) lv_scr_load(screens[SCREEN_FACES]);
        lv_obj_del(old_faces);
    }
    if (id_out && id_n) snprintf(id_out, id_n, "%s", f.id);
    return true;
}


// ---- watch-face widgets ---------------------------------------------------
static lv_obj_t *face_bg_img=nullptr, *face_bg_fill=nullptr;
static lv_obj_t *face_time=nullptr, *face_time_shadow=nullptr, *face_date=nullptr;
static lv_obj_t *face_batt_icon=nullptr, *face_batt_fill=nullptr;
static lv_obj_t *face_batt_bolt=nullptr, *face_batt_lbl=nullptr;
static lv_obj_t *face_status=nullptr;

// v1.8: what the clock last painted.  The face shows HH:MM, so 59 of every 60
// one-second ticks would repaint identical pixels -- a label invalidate plus a
// panel refresh per second, in every screen-on state, for nothing.
static char    g_faceLastHm[8]  = "";
static char    g_faceLastDt[32] = "";
static uint8_t g_faceLastDot    = 0xFF;

static void refresh_wallpaper() {
    if (wf_is_custom_active()) { wf_refresh_bg(); return; }   // custom face owns the background
    // v1.8: a dim power state (IDLE / NIGHT / LOW_BATT / CRITICAL) shows a
    // pure-black face instead of the wallpaper.  On an AMOLED every lit pixel
    // is current, so a photo at the same brightness level costs several times
    // what the clock alone does -- this is the one place that decides whether
    // the background is drawn, so the rule lives here rather than in the PM.
    if (g_pmQuietFace) {
        if (face_bg_img)  lv_obj_add_flag(face_bg_img, LV_OBJ_FLAG_HIDDEN);
        if (face_bg_fill) lv_obj_add_flag(face_bg_fill, LV_OBJ_FLAG_HIDDEN);
        g_pmWpDirty = true;          // paint the new one when the face wakes
        return;
    }
    if (!g_photo_count) {
        if (face_bg_img)  lv_obj_add_flag(face_bg_img, LV_OBJ_FLAG_HIDDEN);
        if (face_bg_fill) lv_obj_clear_flag(face_bg_fill, LV_OBJ_FLAG_HIDDEN);
        return;
    }
    if (!load_photo(g_photo_idx)) return;
    if (face_bg_fill) lv_obj_add_flag(face_bg_fill, LV_OBJ_FLAG_HIDDEN);
    lv_obj_clear_flag(face_bg_img, LV_OBJ_FLAG_HIDDEN);
    lv_img_set_src(face_bg_img, &g_face_img_dsc);
    lv_obj_invalidate(face_bg_img);
}

// v6.4: watch-face wallpaper cycling by tap / long-press has been REMOVED.
// The Settings screen picker is now the only way to change the wallpaper.
// save_wp_idx() is still defined here because the Settings picker calls it.
static void save_wp_idx() {
    g_prefs.begin("dcw", false);
    g_prefs.putInt("wp_idx", g_photo_idx);
    g_prefs.end();
}

static void update_face_time() {
    if (wf_is_custom_active()) { wf_tick(); return; }         // custom face layers
    if (!face_time) return;
    char hm[8] = "--:--", dt[32] = "no wifi";
    struct tm tm;
    if (g_ntp_synced && getLocalTime(&tm, 5)) {
        strftime(hm, sizeof(hm), g_time_24h ? "%H:%M" : "%I:%M", &tm);
        strftime(dt, sizeof(dt), "%a  %d %b", &tm);
    } else if (g_wifi_connected) {
        strcpy(dt, "syncing...");
    }
    uint8_t dotKey = g_ntp_synced ? 1 : (g_wifi_connected ? 2 : 3);
    if (!strcmp(g_faceLastHm, hm) && !strcmp(g_faceLastDt, dt) &&
        g_faceLastDot == dotKey) return;          // same pixels: do not repaint
    strcpy(g_faceLastHm, hm);
    strcpy(g_faceLastDt, dt);
    g_faceLastDot = dotKey;
    lv_label_set_text(face_time, hm);
    lv_label_set_text(face_time_shadow, hm);
    lv_label_set_text(face_date, dt);
    lv_color_t dot = g_ntp_synced     ? lv_color_hex(0x00FF80)
                   : g_wifi_connected ? lv_color_hex(0xFFB300)
                                      : lv_color_hex(0xFF4040);
    lv_obj_set_style_bg_color(face_status, dot, 0);
}

static void update_face_battery() {
    if (wf_is_custom_active()) { wf_tick(); return; }         // custom face layers
    if (!face_batt_icon) return;
    if (!g_has_pmu || g_batt_pct < 0) {
        lv_obj_add_flag(face_batt_icon, LV_OBJ_FLAG_HIDDEN);
        lv_obj_add_flag(face_batt_fill, LV_OBJ_FLAG_HIDDEN);
        lv_obj_add_flag(face_batt_bolt, LV_OBJ_FLAG_HIDDEN);
        lv_label_set_text(face_batt_lbl, "");
        return;
    }
    lv_obj_clear_flag(face_batt_icon, LV_OBJ_FLAG_HIDDEN);
    lv_obj_clear_flag(face_batt_fill, LV_OBJ_FLAG_HIDDEN);
    int pct = g_batt_pct; if (pct<0)pct=0; if (pct>100)pct=100;
    int fw = (28*pct)/100; if (fw<1 && pct>0) fw=1;
    lv_obj_set_width(face_batt_fill, fw);
    lv_color_t col = pct<=15 ? lv_color_hex(0xFF4040)
                   : pct<=30 ? lv_color_hex(0xFFB300)
                             : lv_color_hex(0xFFFFFF);
    lv_obj_set_style_bg_color(face_batt_fill, col, 0);
    if (g_charging) lv_obj_clear_flag(face_batt_bolt, LV_OBJ_FLAG_HIDDEN);
    else            lv_obj_add_flag(face_batt_bolt, LV_OBJ_FLAG_HIDDEN);
    char b[8]; snprintf(b, 8, "%d%%", pct); lv_label_set_text(face_batt_lbl, b);
}

static void build_screen_face() {
    wf_free_custom();
    if (wf_is_custom_active()) { wf_build_face(); return; }   // face.json from SD
    lv_obj_t *s = lv_obj_create(NULL);
    screens[SCREEN_FACE] = s;
    g_faceLastHm[0] = 0;              // fresh widgets: force the next tick to paint
    lv_obj_set_style_bg_color(s, lv_color_hex(0x000000), 0);
    lv_obj_set_style_bg_opa(s, LV_OPA_COVER, 0);
    lv_obj_clear_flag(s, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_style_pad_all(s, 0, 0);

    // Fallback gradient
    face_bg_fill = lv_obj_create(s);
    lv_obj_set_size(face_bg_fill, LCD_WIDTH, LCD_HEIGHT);
    lv_obj_align(face_bg_fill, LV_ALIGN_TOP_LEFT, 0, 0);
    lv_obj_set_style_radius(face_bg_fill, 0, 0);
    lv_obj_set_style_border_width(face_bg_fill, 0, 0);
    lv_obj_set_style_bg_color(face_bg_fill,      lv_color_hex(0x05060A), 0);
    lv_obj_set_style_bg_grad_color(face_bg_fill, lv_color_hex(0x0A1A2A), 0);
    lv_obj_set_style_bg_grad_dir(face_bg_fill,   LV_GRAD_DIR_VER, 0);
    lv_obj_clear_flag(face_bg_fill, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_clear_flag(face_bg_fill, LV_OBJ_FLAG_CLICKABLE);

    // Photo wallpaper
    face_bg_img = lv_img_create(s);
    lv_obj_align(face_bg_img, LV_ALIGN_TOP_LEFT, 0, 0);
    lv_obj_add_flag(face_bg_img, LV_OBJ_FLAG_HIDDEN);

    // v6.4: tap-zone REMOVED -- watch-face taps no longer change the
    // wallpaper.  Use the Settings screen picker (swipe left twice from
    // the face) to switch wallpapers.  Swipes across the face still
    // work because they're handled at the indev level, not here.

    // Translucent time
    face_time = lv_label_create(s);
    lv_label_set_text(face_time, "18:15");
    lv_obj_set_style_text_color(face_time, lv_color_hex(0xFFFFFF), 0);
    lv_obj_set_style_text_font(face_time, &FACE_TIME_FONT, 0);
    lv_obj_set_style_text_opa(face_time, 220, 0);
    lv_obj_set_style_text_letter_space(face_time, 2, 0);
    lv_obj_align(face_time, LV_ALIGN_TOP_MID, 0, 60);

    // Shadow behind time (for legibility on bright photos)
    face_time_shadow = lv_label_create(s);
    lv_label_set_text(face_time_shadow, "18:15");
    lv_obj_set_style_text_color(face_time_shadow, lv_color_hex(0x000000), 0);
    lv_obj_set_style_text_font(face_time_shadow, &FACE_TIME_FONT, 0);
    lv_obj_set_style_text_opa(face_time_shadow, 90, 0);
    lv_obj_set_style_text_letter_space(face_time_shadow, 2, 0);
    lv_obj_align(face_time_shadow, LV_ALIGN_TOP_MID, 2, 62);
    lv_obj_move_background(face_time_shadow);

    face_date = lv_label_create(s);
    lv_label_set_text(face_date, "");
    lv_obj_set_style_text_color(face_date, lv_color_hex(0xFFFFFF), 0);
    lv_obj_set_style_text_font(face_date, &lv_font_montserrat_18, 0);
    lv_obj_set_style_text_opa(face_date, 160, 0);
    lv_obj_align(face_date, LV_ALIGN_TOP_MID, 0, 145);

    // Battery indicator (top-left)
    face_batt_icon = lv_obj_create(s);
    lv_obj_set_size(face_batt_icon, 32, 14);
    lv_obj_align(face_batt_icon, LV_ALIGN_TOP_LEFT, 18, 18);
    lv_obj_set_style_radius(face_batt_icon, 3, 0);
    lv_obj_set_style_border_color(face_batt_icon, lv_color_hex(0xFFFFFF), 0);
    lv_obj_set_style_border_width(face_batt_icon, 1, 0);
    lv_obj_set_style_border_opa(face_batt_icon, 180, 0);
    lv_obj_set_style_bg_opa(face_batt_icon, LV_OPA_TRANSP, 0);
    lv_obj_clear_flag(face_batt_icon, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_clear_flag(face_batt_icon, LV_OBJ_FLAG_CLICKABLE);
    face_batt_fill = lv_obj_create(face_batt_icon);
    lv_obj_set_size(face_batt_fill, 0, 10);
    lv_obj_align(face_batt_fill, LV_ALIGN_LEFT_MID, 1, 0);
    lv_obj_set_style_radius(face_batt_fill, 2, 0);
    lv_obj_set_style_border_width(face_batt_fill, 0, 0);
    lv_obj_set_style_bg_color(face_batt_fill, lv_color_hex(0xFFFFFF), 0);
    lv_obj_set_style_bg_opa(face_batt_fill, 200, 0);
    face_batt_bolt = lv_label_create(s);
    lv_label_set_text(face_batt_bolt, LV_SYMBOL_CHARGE);
    lv_obj_set_style_text_color(face_batt_bolt, lv_color_hex(0xFFFFFF), 0);
    lv_obj_set_style_text_font(face_batt_bolt, &lv_font_montserrat_14, 0);
    lv_obj_align_to(face_batt_bolt, face_batt_icon, LV_ALIGN_CENTER, 0, 0);
    lv_obj_add_flag(face_batt_bolt, LV_OBJ_FLAG_HIDDEN);
    face_batt_lbl = lv_label_create(s);
    lv_label_set_text(face_batt_lbl, "");
    lv_obj_set_style_text_color(face_batt_lbl, lv_color_hex(0xFFFFFF), 0);
    lv_obj_set_style_text_font(face_batt_lbl, &lv_font_montserrat_14, 0);
    lv_obj_set_style_text_opa(face_batt_lbl, 180, 0);
    lv_obj_align_to(face_batt_lbl, face_batt_icon, LV_ALIGN_OUT_RIGHT_MID, 8, 0);

    face_status = lv_obj_create(s);
    lv_obj_set_size(face_status, 10, 10);
    lv_obj_align(face_status, LV_ALIGN_TOP_RIGHT, -20, 22);
    lv_obj_set_style_radius(face_status, 5, 0);
    lv_obj_set_style_border_width(face_status, 0, 0);
    lv_obj_set_style_bg_color(face_status, lv_color_hex(0xFF4040), 0);
    lv_obj_set_style_bg_opa(face_status, 200, 0);

    // v1.0-XANDER: subtle discovery hint -- swipe up from the face to reveal
    // the hidden Xander layer.  Kept dim so it never competes with the clock.
    lv_obj_t *xhint = lv_label_create(s);
    lv_label_set_text(xhint, LV_SYMBOL_UP "  Xander");
    lv_obj_set_style_text_color(xhint, lv_color_hex(theme_primary()), 0);
    lv_obj_set_style_text_opa(xhint, 120, 0);
    lv_obj_set_style_text_font(xhint, &lv_font_montserrat_12, 0);
    lv_obj_align(xhint, LV_ALIGN_BOTTOM_MID, 0, -10);

    // v1.1.1: the Settings pill was removed from the clock face on request.
    // Settings is still one swipe left away under Apps.

    refresh_wallpaper();
    update_face_time();
    update_face_battery();
}

// ============================================================================
//  App selector screen   --   v6.0 loader UX overhaul
//  ----------------------------------------------------------------------------
//  v6.0 changes (loader-only, hardware/pins/config untouched):
//    * Card-style list: each row is a rounded "tile" with a big app name,
//      a small dim size line, a right-aligned chevron, and a left-side
//      colour bar (favourite = gold, normal = cyan).  Section headers
//      ("Favourites" / "All apps") are pill-styled.
//    * Empty state is a centred icon + two-line hint, not raw text.
//    * Launch flow now goes through a confirmation modal -- a stray
//      tile-tap can no longer trigger an OTA copy + reboot by accident.
//    * Copy screen rewritten: smooth bar, animated %, "X.X / Y.Y KB",
//      live KB/s speed, live ETA in MM:SS, OK status colour shift.
//    * Errors no longer leave the user stranded on the copy screen --
//      they show a red banner with the failure reason and a "Back"
//      button to return to the app list.
//    * No saved app list.  Every boot walks every candidate folder (and one
//      level of subfolders) so the grid always matches the card.  The old NVS
//      "appcache" signature list was removed: it rebuilt each path as
//      <folder>/<stem>.bin, so a bin in a subfolder or in a second folder
//      disappeared on the next boot.
//    * "Back-to-launcher" recovery: on every boot, we mark the running
//      partition (= the launcher) as the bootable one.  So any loaded
//      app that calls esp_restart() / crashes / is power-cycled comes
//      back to LauncherOS automatically, instead of into the last app
//      that was flashed into the spare OTA slot.
// ============================================================================
struct AppEntry { String name, path; size_t size; String category; };
// 32 was tight on a card that also keeps a bin per OS version; 48 costs 1.6 KB
// of static RAM and is still far more than a 16 MB card's usable bin count.
#define MAX_APPS 48
static AppEntry  g_apps[MAX_APPS];
static int       g_app_count = 0;

// ---- v2.7: the last twelve messages, so a failure outlives the pill -------
static String    g_msg_ring[12];
static int       g_msg_n = 0;
static void log_msg(const String &m) {
    if (!m.length()) return;
    String e = m;
    e += "  [";
    e += String((unsigned long)(millis() / 1000UL));
    e += "s]";
    g_msg_ring[g_msg_n % 12] = e;
    g_msg_n++;
}
static String log_tail() {
    if (!g_msg_n) return String("(nothing yet)");
    String out;
    int n = g_msg_n < 6 ? g_msg_n : 6;
    for (int k = 0; k < n; k++) {
        int i = (g_msg_n - 1 - k + 120) % 12;
        if (!g_msg_ring[i].length()) continue;
        if (out.length()) out += "\n";
        out += g_msg_ring[i];
    }
    return out;
}

// ---- v2.7: the last three apps actually launched ---------------------------
static int       g_recent[3] = { -1, -1, -1 };
static int       g_recent_n = 0;
static void recent_push(int idx) {
    if (idx < 0 || idx >= g_app_count) return;
    int out[3], n = 0;
    out[n++] = idx;
    for (int i = 0; i < g_recent_n && n < 3; i++)
        if (g_recent[i] != idx) out[n++] = g_recent[i];
    for (int i = 0; i < n; i++) g_recent[i] = out[i];
    g_recent_n = n;
}
static String recent_line() {
    String s;
    for (int i = 0; i < g_recent_n; i++) {
        int idx = g_recent[i];
        if (idx < 0 || idx >= g_app_count) continue;
        if (s.length()) s += "  \xC2\xB7  ";
        s += g_apps[idx].name;
    }
    if (s.length()) s = String("recent:  ") + s;
    return s;
}
static lv_obj_t *g_list_widget = nullptr;
static String    bin_norm(const String &s);        // defined below the scanner
static bool      load_app_from_sd(const AppEntry &app);
static void      populate_app_list();

// ============================================================================
//  v6.4 category map  --  /WATCH/bin/categories.txt
//  ----------------------------------------------------------------------------
//  Format (case-insensitive on the key, no .bin extension):
//      AppName = Category
//  Lines starting with '#' or blank lines are ignored.  Unmapped apps
//  fall into the "Other" bucket.  If the file is missing altogether we
//  behave exactly like v6.3 (flat favourites-first list).
// ============================================================================
#define MAX_CAT_ENTRIES 48
struct CatEntry { String name; String category; };
static CatEntry g_cat[MAX_CAT_ENTRIES];
static int      g_cat_count = 0;
static bool     g_cat_file_present = false;

static String cat_trim(const String &s) {
    int a = 0, b = s.length();
    while (a < b && (s[a] == ' ' || s[a] == '\t' || s[a] == '\r')) a++;
    while (b > a && (s[b-1] == ' ' || s[b-1] == '\t' || s[b-1] == '\r')) b--;
    return s.substring(a, b);
}
static String cat_lookup(const String &appname) {
    for (int i = 0; i < g_cat_count; i++) {
        if (g_cat[i].name.equalsIgnoreCase(appname)) return g_cat[i].category;
    }
    return String("Other");
}
// ---- The one place the app folder is named --------------------------------
// Every card is formatted by a different computer, and a FAT directory that was
// created as "BIN" does not always answer to "bin".  The first spelling that
// really exists wins, and every path below is built from it, so a card can
// never be half-scanned because one string literal disagreed with the card.
static String g_apps_dir = "";
static const char *kAppDirCands[] = {
    "/WATCH/bin", "/WATCH/BIN", "/WATCH/Bin", "/WATCH/bins",
    "/WATCH/apps", "/WATCH/Apps", "/WATCH/APPS",
    // A card that was filled by dragging the repo's own `bin/` folder onto it
    // ends up with the .bin files one level higher than the launcher used to
    // look, so /bin and /apps are part of the search now.
    "/bin", "/BIN", "/Bin", "/apps", "/APPS",
};
#define APP_DIR_CANDS ((int)(sizeof(kAppDirCands) / sizeof(kAppDirCands[0])))

static bool app_dir_isdir(const char *path) {
    File d = SD_MMC.open(path);
    const bool ok = (d && d.isDirectory());
    if (d) d.close();
    return ok;
}

// `srmodels.bin` is the ESP-SR phrase model, not an app.  It has to sit in
// /WATCH/bin (sd_provision_model() copies it from there into the `model`
// partition on a blank chip), and the scan used to treat it like any other
// image: a tile called "srmodels" that, tapped, copied the language model over
// the launcher.  It is skipped everywhere an app is collected.
static bool app_is_voice_model(const String &stem) {
    String k = stem; k.trim(); k.toLowerCase();
    if (!k.length()) return false;
    if (k.startsWith("srmodels")) return true;      // srmodels, srmodels_v2, srmodels(1)
    if (k == "srmodel" || k == "srmodelbin") return true;
    return false;
}

// How many files in `path` would scan_apps() actually accept?  A card can hold
// both the right folder and a stale decoy (an empty /WATCH/bin next to the /bin
// just copied over), and "the folder exists" alone would pick the empty one.
static int app_dir_bin_count(const char *path) {
    if (!app_dir_isdir(path)) return 0;
    File d = SD_MMC.open(path);
    if (!d) return 0;
    int n = 0, seen = 0;
    File f = d.openNextFile();
    while (f && seen < 256) {
        if (!f.isDirectory()) {
            String nm = f.name();
            int sl = nm.lastIndexOf('/'); if (sl >= 0) nm = nm.substring(sl + 1);
            String lo = nm; lo.toLowerCase();
            if (lo.endsWith(".bin") && nm.length() > 4 && nm[0] != '.' && f.size() > 0 &&
                !app_is_voice_model(nm.substring(0, nm.length() - 4))) n++;
        }
        seen++;
        f = d.openNextFile();
    }
    d.close();
    return n;
}

static String apps_dir() {
    if (g_apps_dir.length()) return g_apps_dir;
    // 1. A known spelling that really holds .bin files wins immediately.
    String empty = "";
    for (int i = 0; i < APP_DIR_CANDS; i++) {
        if (!app_dir_isdir(kAppDirCands[i])) continue;
        if (app_dir_bin_count(kAppDirCands[i]) > 0) {
            g_apps_dir = kAppDirCands[i];
            if (g_apps_dir != "/WATCH/bin")
                USBSerial.printf("[scan] app folder is %s\n", g_apps_dir.c_str());
            return g_apps_dir;
        }
        if (!empty.length()) empty = kAppDirCands[i];
    }
    // 2. Unknown spelling: ask /WATCH and then the card root what they hold.  A
    //    card formatted on a Mac or Windows sometimes carries "BIn" / "bins " /
    //    "Bin.", and those would otherwise all look like a missing folder.
    const char *parents[] = { "/WATCH", "/" };
    for (int p = 0; p < 2; p++) {
        File d = SD_MMC.open(parents[p]);
        if (!d || !d.isDirectory()) { if (d) d.close(); continue; }
        File e = d.openNextFile();
        while (e) {
            if (e.isDirectory()) {
                String n = e.name();
                int sl = n.lastIndexOf('/'); if (sl >= 0) n = n.substring(sl + 1);
                String lo = n; lo.toLowerCase(); lo.trim();
                if (lo == "bin" || lo == "bins" || lo == "apps") {
                    String path = parents[p];
                    if (!path.endsWith("/")) path += "/";
                    path += n;
                    if (app_dir_bin_count(path.c_str()) > 0) {
                        g_apps_dir = path;
                        e.close(); d.close();
                        USBSerial.printf("[scan] app folder is %s\n", g_apps_dir.c_str());
                        return g_apps_dir;
                    }
                    if (!empty.length()) empty = path;
                }
            }
            e = d.openNextFile();
        }
        d.close();
    }
    if (empty.length()) {
        g_apps_dir = empty;
        USBSerial.printf("[scan] app folder is %s (no .bin inside)\n", g_apps_dir.c_str());
        return g_apps_dir;
    }
    // Not found: report the canonical path but do NOT cache the failure, so a
    // card inserted later is still probed again.
    return String(kAppDirCands[0]);
}

// When the walk finds nothing, print what the card actually holds.  One boot
// log then answers "which folder are the bins really in?" without guesswork.
static void scan_log_root() {
    File r = SD_MMC.open("/");
    if (!r || !r.isDirectory()) { if (r) r.close(); USBSerial.println("[scan] card root unreadable"); return; }
    USBSerial.print("[scan] card root holds:");
    File e = r.openNextFile();
    int n = 0;
    while (e && n < 16) {
        String nm = e.name();
        int sl = nm.lastIndexOf('/'); if (sl >= 0) nm = nm.substring(sl + 1);
        USBSerial.printf(" %s%s", nm.c_str(), e.isDirectory() ? "/" : "");
        n++;
        e = r.openNextFile();
    }
    if (!n) USBSerial.print(" (empty)");
    USBSerial.println();
    r.close();
}

static void load_categories_txt() {
    g_cat_count = 0;
    g_cat_file_present = false;
    const String cat_path = apps_dir() + "/categories.txt";
    if (!SD_MMC.exists(cat_path)) {
        USBSerial.println("[cat] categories.txt not present -- flat list");
        return;
    }
    File f = SD_MMC.open(cat_path, FILE_READ);
    if (!f) return;
    g_cat_file_present = true;
    String line;
    while (f.available() && g_cat_count < MAX_CAT_ENTRIES) {
        line = f.readStringUntil('\n');
        line = cat_trim(line);
        if (line.length() == 0 || line[0] == '#') continue;
        int eq = line.indexOf('=');
        if (eq <= 0) continue;
        String nm = cat_trim(line.substring(0, eq));
        String cat = cat_trim(line.substring(eq + 1));
        if (!nm.length() || !cat.length()) continue;
        g_cat[g_cat_count].name     = nm;
        g_cat[g_cat_count].category = cat;
        g_cat_count++;
    }
    f.close();
    USBSerial.printf("[cat] parsed %d category entries\n", g_cat_count);
}

// ---- back-to-launcher recovery --------------------------------------------
// Anchors the bootloader on the partition we're currently running from
// (= LauncherOS).  Loaded apps that reboot for any reason therefore land
// back here instead of into whichever OTA slot was last flashed.
static void anchor_launcher_as_boot() {
    const esp_partition_t *self = esp_ota_get_running_partition();
    if (!self) { USBSerial.println("[boot] no running partition?"); return; }
    esp_err_t e = esp_ota_set_boot_partition(self);
    USBSerial.printf("[boot] anchored launcher to %s (err=%d)\n",
                     self->label, (int)e);
}

// ---- OTA copy screen -------------------------------------------------------
static lv_obj_t *copy_screen = nullptr;
static lv_obj_t *copy_title  = nullptr;
static lv_obj_t *copy_sub    = nullptr;   // size + speed line
static lv_obj_t *copy_bar    = nullptr;
static lv_obj_t *copy_pct    = nullptr;
static lv_obj_t *copy_eta    = nullptr;
static lv_obj_t *copy_err_btn= nullptr;
static bool      copy_aborted = false;

static void copy_back_cb(lv_event_t *) {
    // User dismissed an error -- return to the app list.
    lv_scr_load_anim(screens[SCREEN_APPS], LV_SCR_LOAD_ANIM_FADE_ON, 220, 0, false);
    current_screen = SCREEN_APPS;
}

static void build_copy_screen(const String &n, size_t total_bytes) {
    copy_aborted = false;
    copy_screen = lv_obj_create(NULL);
    lv_obj_set_style_bg_color(copy_screen, lv_color_hex(0x000000), 0);
    lv_obj_set_style_bg_opa(copy_screen, LV_OPA_COVER, 0);
    lv_obj_set_style_pad_all(copy_screen, 0, 0);
    lv_obj_set_style_border_width(copy_screen, 0, 0);
    lv_obj_clear_flag(copy_screen, LV_OBJ_FLAG_SCROLLABLE);

    // "LOADING" eyebrow
    lv_obj_t *eyebrow = lv_label_create(copy_screen);
    lv_label_set_text(eyebrow, "LOADING APP");
    lv_obj_set_style_text_color(eyebrow, lv_color_hex(theme_primary()), 0);
    lv_obj_set_style_text_font(eyebrow, &lv_font_montserrat_14, 0);
    lv_obj_set_style_text_letter_space(eyebrow, 3, 0);
    lv_obj_align(eyebrow, LV_ALIGN_CENTER, 0, -120);

    // Big app name
    copy_title = lv_label_create(copy_screen);
    lv_label_set_text(copy_title, n.c_str());
    lv_obj_set_style_text_align(copy_title, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_style_text_color(copy_title, lv_color_hex(0xFFFFFF), 0);
    lv_obj_set_style_text_font(copy_title, &lv_font_montserrat_28, 0);
    lv_obj_set_width(copy_title, LCD_WIDTH - 60);
    lv_label_set_long_mode(copy_title, LV_LABEL_LONG_DOT);
    lv_obj_align(copy_title, LV_ALIGN_CENTER, 0, -80);

    // Big %
    copy_pct = lv_label_create(copy_screen);
    lv_label_set_text(copy_pct, "0%");
    lv_obj_set_style_text_color(copy_pct, lv_color_hex(theme_primary()), 0);
    lv_obj_set_style_text_font(copy_pct, &lv_font_montserrat_48, 0);
    lv_obj_align(copy_pct, LV_ALIGN_CENTER, 0, -20);

    // Progress bar
    copy_bar = lv_bar_create(copy_screen);
    lv_obj_set_size(copy_bar, LCD_WIDTH - 80, 8);
    lv_obj_align(copy_bar, LV_ALIGN_CENTER, 0, 40);
    lv_obj_set_style_bg_color(copy_bar, lv_color_hex(0x141414), LV_PART_MAIN);
    lv_obj_set_style_bg_opa(copy_bar, LV_OPA_COVER, LV_PART_MAIN);
    lv_obj_set_style_border_width(copy_bar, 0, LV_PART_MAIN);
    lv_obj_set_style_radius(copy_bar, 4, LV_PART_MAIN);
    lv_obj_set_style_bg_color(copy_bar, lv_color_hex(theme_primary()), LV_PART_INDICATOR);
    lv_obj_set_style_bg_grad_color(copy_bar, lv_color_hex(0x4DFFFF), LV_PART_INDICATOR);
    lv_obj_set_style_bg_grad_dir(copy_bar, LV_GRAD_DIR_HOR, LV_PART_INDICATOR);
    lv_obj_set_style_radius(copy_bar, 4, LV_PART_INDICATOR);
    lv_bar_set_range(copy_bar, 0, 1000);    // 0.1% resolution -> animation looks smooth
    lv_bar_set_value(copy_bar, 0, LV_ANIM_OFF);

    // Size / speed sub-line
    copy_sub = lv_label_create(copy_screen);
    char b[64];
    snprintf(b, sizeof(b), "0.0 / %.1f KB", total_bytes / 1024.0f);
    lv_label_set_text(copy_sub, b);
    lv_obj_set_style_text_color(copy_sub, lv_color_hex(0xBBBBBB), 0);
    lv_obj_set_style_text_font(copy_sub, &lv_font_montserrat_16, 0);
    lv_obj_align(copy_sub, LV_ALIGN_CENTER, 0, 70);

    // ETA line
    copy_eta = lv_label_create(copy_screen);
    lv_label_set_text(copy_eta, "preparing...");
    lv_obj_set_style_text_color(copy_eta, lv_color_hex(0x8A8A8A), 0);
    lv_obj_set_style_text_font(copy_eta, &lv_font_montserrat_14, 0);
    lv_obj_align(copy_eta, LV_ALIGN_CENTER, 0, 100);

    // (hidden until error) Back button
    copy_err_btn = lv_btn_create(copy_screen);
    lv_obj_set_size(copy_err_btn, 160, 44);
    lv_obj_align(copy_err_btn, LV_ALIGN_BOTTOM_MID, 0, -30);
    lv_obj_set_style_bg_color(copy_err_btn, lv_color_hex(0x222222), 0);
    lv_obj_set_style_border_color(copy_err_btn, lv_color_hex(theme_danger()), 0);
    lv_obj_set_style_border_width(copy_err_btn, 1, 0);
    lv_obj_set_style_radius(copy_err_btn, 22, 0);
    lv_obj_t *bl = lv_label_create(copy_err_btn);
    lv_label_set_text(bl, LV_SYMBOL_LEFT "  Back");
    lv_obj_set_style_text_color(bl, lv_color_hex(0xFF8080), 0);
    lv_obj_set_style_text_font(bl, &lv_font_montserrat_16, 0);
    lv_obj_center(bl);
    lv_obj_add_event_cb(copy_err_btn, copy_back_cb, LV_EVENT_CLICKED, NULL);
    lv_obj_add_flag(copy_err_btn, LV_OBJ_FLAG_HIDDEN);

    // Smooth fade INTO the loading screen (180 ms reads as deliberate).
    lv_scr_load_anim(copy_screen, LV_SCR_LOAD_ANIM_FADE_ON, 180, 0, false);
    uint32_t fade_start = millis();
    while (millis() - fade_start < 200) { lvgl_pump(); delay(5); }

    // v7.0: 3D-carousel-style loader ring.  Subtle rotation only (~1 turn
    // per 6 s).  If the heap is tight we skip it and keep the plain bar.
    loader_ring_start(copy_screen);
}

static void copy_progress(size_t done, size_t total, uint32_t elapsed_ms) {
    int permil = total ? (int)((uint64_t)done * 1000 / total) : 0;
    if (permil > 1000) permil = 1000;
    // Animate the bar smoothly to the new value.
    lv_bar_set_value(copy_bar, permil, LV_ANIM_ON);
    char b[64];
    snprintf(b, sizeof(b), "%d%%", permil / 10);
    lv_label_set_text(copy_pct, b);
    snprintf(b, sizeof(b), "%.1f / %.1f KB", done / 1024.0f, total / 1024.0f);
    lv_label_set_text(copy_sub, b);
    if (elapsed_ms > 250 && done > 0) {
        float kbps = (done / 1024.0f) * 1000.0f / (float)elapsed_ms;
        size_t remaining = (total > done) ? (total - done) : 0;
        float eta_s = (kbps > 0.1f) ? ((remaining / 1024.0f) / kbps) : 0.0f;
        int m = (int)eta_s / 60;
        int s = (int)eta_s % 60;
        snprintf(b, sizeof(b), "%.0f KB/s   ETA %d:%02d", kbps, m, s);
        lv_label_set_text(copy_eta, b);
    }
    lvgl_pump();
}

static void copy_error(const String &m) {
    copy_aborted = true;
    loader_ring_stop();
    lv_label_set_text(copy_title, "Couldn't load app");
    lv_obj_set_style_text_color(copy_title, lv_color_hex(theme_danger()), 0);
    lv_label_set_text(copy_sub, m.c_str());
    lv_obj_set_style_text_color(copy_sub, lv_color_hex(0xFF8080), 0);
    lv_label_set_text(copy_pct, "ERR");
    lv_obj_set_style_text_color(copy_pct, lv_color_hex(theme_danger()), 0);
    lv_label_set_text(copy_eta, "tap Back to return to the app list");
    lv_obj_set_style_bg_color(copy_bar, lv_color_hex(theme_danger()), LV_PART_INDICATOR);
    lv_obj_set_style_bg_grad_color(copy_bar, lv_color_hex(0xFF8080), LV_PART_INDICATOR);
    lv_obj_clear_flag(copy_err_btn, LV_OBJ_FLAG_HIDDEN);
    lvgl_pump();
}

static bool load_app_from_sd(const AppEntry &app) {
    wb_noswitch_clear();   // app opened by hand: drop any no-switch note
    for (int i = 0; i < g_app_count; i++)
        if (g_apps[i].path == app.path) { recent_push(i); break; }
    build_copy_screen(app.name, app.size);
#if POWER_SAVE
    setCpuFrequencyMhz(CPU_FREQ_BUSY_MHZ);   // OTA flash writes need speed
#endif
    const esp_partition_t *ota = esp_ota_get_next_update_partition(NULL);
    if (!ota) { copy_error("No free OTA partition"); return false; }
    // esp_ota_begin() would only say "failed" here, which reads as a corrupt file
    // rather than "this image cannot fit the slot it has to run from".
    if (app.size > ota->size) {
        copy_error(String("App is ") + String((unsigned)(app.size / 1024)) +
                   " KB, the slot is " + String((unsigned)(ota->size / 1024)) + " KB");
        return false;
    }
    File f = SD_MMC.open(app.path.c_str(), FILE_READ);
    if (!f) { copy_error("Cannot open .bin on SD"); return false; }
    esp_ota_handle_t h;
    if (esp_ota_begin(ota, app.size, &h) != ESP_OK) {
        copy_error("esp_ota_begin failed"); f.close(); return false;
    }
    uint8_t *buf = (uint8_t *)heap_caps_malloc(4096, MALLOC_CAP_8BIT);
    if (!buf) { esp_ota_end(h); f.close(); copy_error("Out of memory"); return false; }

    size_t written = 0;
    uint32_t t0 = millis();
    uint32_t lastUiMs = 0;
    while (true) {
        int n = f.read(buf, 4096);
        if (n <= 0) break;
        if (esp_ota_write(h, buf, n) != ESP_OK) {
            free(buf); f.close();
            copy_error("Flash write failed"); return false;
        }
        written += n;
        // Throttle UI updates to ~33 fps -- LVGL animations stay smooth
        // and we don't bottleneck the OTA write on label re-layout.
        uint32_t now = millis();
        if (now - lastUiMs >= 30 || written == app.size) {
            copy_progress(written, app.size, now - t0);
            lastUiMs = now;
        }
    }
    free(buf); f.close();
    if (esp_ota_end(h) != ESP_OK) { copy_error("esp_ota_end failed"); return false; }
    if (esp_ota_set_boot_partition(ota) != ESP_OK) {
        copy_error("Set boot partition failed"); return false;
    }
    copy_progress(app.size, app.size, millis() - t0);
    lv_label_set_text(copy_title, "Launching...");
    lv_obj_set_style_text_color(copy_title, lv_color_hex(0x00FF80), 0);
    lv_label_set_text(copy_eta, "");
    lv_obj_set_style_bg_color(copy_bar, lv_color_hex(0x00FF80), LV_PART_INDICATOR);
    lv_obj_set_style_bg_grad_color(copy_bar, lv_color_hex(0x80FFC0), LV_PART_INDICATOR);
    lvgl_pump();
    delay(350);
    // Fade the panel down before the reboot so chip-restart looks deliberate.
    time_save_now("launching app");
    loader_ring_stop();
    fade_brightness(0, 280);
    esp_restart();
    return true;
}

// ---- Confirmation modal ----------------------------------------------------
// A stray double-tap on a tile used to immediately start an OTA copy +
// reboot.  Now we surface a "Launch <name>?" dialog with explicit
// Cancel / Launch buttons so the destructive action requires intent.
static lv_obj_t *confirm_modal = nullptr;
static int g_confirm_idx = -1;

static void confirm_cancel_cb(lv_event_t *) {
    if (confirm_modal) { lv_obj_del(confirm_modal); confirm_modal = nullptr; }
    g_confirm_idx = -1;
}
static void confirm_launch_cb(lv_event_t *) {
    int idx = g_confirm_idx;
    if (confirm_modal) { lv_obj_del(confirm_modal); confirm_modal = nullptr; }
    g_confirm_idx = -1;
    if (idx >= 0 && idx < g_app_count) load_app_from_sd(g_apps[idx]);
}

static void show_launch_confirm(int idx) {
    if (idx < 0 || idx >= g_app_count) return;
    if (confirm_modal) return;   // already open
    g_confirm_idx = idx;

    lv_obj_t *scr = lv_scr_act();
    // dim backdrop
    confirm_modal = lv_obj_create(scr);
    lv_obj_remove_style_all(confirm_modal);
    lv_obj_set_size(confirm_modal, LCD_WIDTH, LCD_HEIGHT);
    lv_obj_align(confirm_modal, LV_ALIGN_TOP_LEFT, 0, 0);
    lv_obj_set_style_bg_color(confirm_modal, lv_color_hex(0x000000), 0);
    lv_obj_set_style_bg_opa(confirm_modal, 200, 0);
    lv_obj_clear_flag(confirm_modal, LV_OBJ_FLAG_SCROLLABLE);

    // card
    lv_obj_t *card = lv_obj_create(confirm_modal);
    lv_obj_set_size(card, LCD_WIDTH - 60, 280);
    lv_obj_align(card, LV_ALIGN_CENTER, 0, 0);
    lv_obj_set_style_bg_color(card, lv_color_hex(0x141414), 0);
    lv_obj_set_style_bg_opa(card, LV_OPA_COVER, 0);
    lv_obj_set_style_border_color(card, lv_color_hex(theme_primary()), 0);
    lv_obj_set_style_border_width(card, 1, 0);
    lv_obj_set_style_radius(card, 22, 0);
    lv_obj_set_style_pad_all(card, 20, 0);
    lv_obj_clear_flag(card, LV_OBJ_FLAG_SCROLLABLE);

    lv_obj_t *eyebrow = lv_label_create(card);
    lv_label_set_text(eyebrow, "LAUNCH APP");
    lv_obj_set_style_text_color(eyebrow, lv_color_hex(theme_primary()), 0);
    lv_obj_set_style_text_font(eyebrow, &lv_font_montserrat_14, 0);
    lv_obj_set_style_text_letter_space(eyebrow, 3, 0);
    lv_obj_align(eyebrow, LV_ALIGN_TOP_MID, 0, 4);

    lv_obj_t *name = lv_label_create(card);
    lv_label_set_text(name, g_apps[idx].name.c_str());
    lv_obj_set_style_text_color(name, lv_color_hex(0xFFFFFF), 0);
    lv_obj_set_style_text_font(name, &lv_font_montserrat_20, 0);
    lv_obj_set_style_text_align(name, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_width(name, LCD_WIDTH - 120);
    lv_label_set_long_mode(name, LV_LABEL_LONG_DOT);
    lv_obj_align(name, LV_ALIGN_TOP_MID, 0, 36);

    lv_obj_t *info = lv_label_create(card);
    char b[64];
    snprintf(b, sizeof(b), "%.1f KB  ·  flashes to OTA slot", g_apps[idx].size / 1024.0f);
    lv_label_set_text(info, b);
    lv_obj_set_style_text_color(info, lv_color_hex(0x888888), 0);
    lv_obj_set_style_text_font(info, &lv_font_montserrat_14, 0);
    lv_obj_align(info, LV_ALIGN_TOP_MID, 0, 76);

    lv_obj_t *hint = lv_label_create(card);
    lv_label_set_text(hint, "Reboot to return here.");
    lv_obj_set_style_text_color(hint, lv_color_hex(0x7A7A7A), 0);
    lv_obj_set_style_text_font(hint, &lv_font_montserrat_12, 0);
    lv_obj_align(hint, LV_ALIGN_TOP_MID, 0, 104);

    // Cancel
    lv_obj_t *cancel = lv_btn_create(card);
    lv_obj_set_size(cancel, 130, 50);
    lv_obj_align(cancel, LV_ALIGN_BOTTOM_LEFT, 0, 0);
    lv_obj_set_style_bg_color(cancel, lv_color_hex(0x222222), 0);
    lv_obj_set_style_border_width(cancel, 0, 0);
    lv_obj_set_style_radius(cancel, 25, 0);
    lv_obj_t *cl = lv_label_create(cancel);
    lv_label_set_text(cl, "Cancel");
    lv_obj_set_style_text_color(cl, lv_color_hex(0xCCCCCC), 0);
    lv_obj_set_style_text_font(cl, &lv_font_montserrat_16, 0);
    lv_obj_center(cl);
    lv_obj_add_event_cb(cancel, confirm_cancel_cb, LV_EVENT_CLICKED, NULL);

    // Launch
    lv_obj_t *launch = lv_btn_create(card);
    lv_obj_set_size(launch, 130, 50);
    lv_obj_align(launch, LV_ALIGN_BOTTOM_RIGHT, 0, 0);
    lv_obj_set_style_bg_color(launch, lv_color_hex(theme_primary()), 0);
    lv_obj_set_style_bg_grad_color(launch, lv_color_hex(0x00FF80), 0);
    lv_obj_set_style_bg_grad_dir(launch, LV_GRAD_DIR_HOR, 0);
    lv_obj_set_style_border_width(launch, 0, 0);
    lv_obj_set_style_radius(launch, 25, 0);
    lv_obj_t *ll = lv_label_create(launch);
    lv_label_set_text(ll, "Launch  " LV_SYMBOL_PLAY);
    lv_obj_set_style_text_color(ll, lv_color_hex(0x000000), 0);
    lv_obj_set_style_text_font(ll, &lv_font_montserrat_16, 0);
    lv_obj_center(ll);
    lv_obj_add_event_cb(launch, confirm_launch_cb, LV_EVENT_CLICKED, NULL);
}

// ---- Directory scan --------------------------------------------------------
// One walker for the whole card.  This used to read a single folder -- whichever
// spelling of /WATCH/bin won -- so a card holding a flat /WATCH/bin and a few
// more bins in /WATCH/apps, or in /WATCH/bin/<App>/<App>.bin, listed only what
// happened to sit in the winning folder.  That reads as "some of the bins are
// missing".  Every candidate folder is scanned now, one level of subfolders
// included, and a name found twice is kept once (first folder wins).
static int app_walk(const String &dir, int depth) {
    File d = SD_MMC.open(dir);
    if (!d || !d.isDirectory()) { if (d) d.close(); return 0; }
    String subs[16];
    int subn = 0, added = 0, seen = 0;
    File f = d.openNextFile();
    while (f && seen < 512) {
        String n = f.name();
        int sl = n.lastIndexOf('/'); if (sl >= 0) n = n.substring(sl + 1);
        const bool isdir = f.isDirectory();
        const size_t sz = isdir ? 0 : (size_t)f.size();
        if (isdir) {
            if (depth > 0 && n.length() && n[0] != '.' && subn < 16) subs[subn++] = n;
        } else if (sz > 0 && n.length() > 4 && n[0] != '.') {
            String lo = n; lo.toLowerCase();
            // "._AstroOS.bin" is AppleDouble metadata, not an image; flashing it
            // would brick the boot into the OTA slot.  Same for dotfiles.
            if (lo.endsWith(".bin")) {
                const String stem = n.substring(0, n.length() - 4);
                if (app_is_voice_model(stem)) {
                    USBSerial.printf("[scan]   %-14s voice model, not listed\n", n.c_str());
                    f = d.openNextFile(); seen++;
                    continue;
                }
                // bin_norm, not lower-case: "Dual_Link.bin" vs "DualLink.bin" is
                // one app, and app_resolve() already treats them as one, so the
                // grid must not offer two tiles that launch the same file.
                const String k = bin_norm(stem);
                bool dup = false;
                for (int i = 0; i < g_app_count; i++) {
                    if (bin_norm(g_apps[i].name) == k) { dup = true; break; }
                }
                if (!dup && g_app_count >= MAX_APPS) {
                    USBSerial.printf("[scan] %s skipped, all %d app slots are full\n",
                                     n.c_str(), MAX_APPS);
                } else if (!dup) {
                    g_apps[g_app_count].path = dir + "/" + n;
                    g_apps[g_app_count].name = stem;
                    g_apps[g_app_count].size = sz;
                    USBSerial.printf("[scan]   %-14s %6.1f KB  %s\n",
                                     stem.c_str(), sz / 1024.0f,
                                     g_apps[g_app_count].path.c_str());
                    g_app_count++; added++;
                }
            }
        }
        f = d.openNextFile();
        seen++;
    }
    d.close();
    for (int i = 0; i < subn; i++) added += app_walk(dir + "/" + subs[i], depth - 1);
    return added;
}

static void scan_apps() {
    g_app_count = 0;
    const String primary = apps_dir();
    const uint32_t t0 = millis();
    // /WATCH/bin is the documented drop folder, so it gets two levels:
    // /WATCH/bin/App.bin, /WATCH/bin/App/App.bin and /WATCH/bin/v1.8/App.bin
    // all land in the list.  The other candidates only get one, they are
    // fallbacks for cards filled outside the documented layout.
    const int in_primary = app_walk(primary, 2);
    USBSerial.printf("[scan] %s: %d apps\n", primary.c_str(), in_primary);
    for (int i = 0; i < APP_DIR_CANDS; i++) {
        const String c = kAppDirCands[i];
        if (c == primary || !app_dir_isdir(c.c_str())) continue;  // same folder, or absent
        const int n = app_walk(c, 1);
        if (n) USBSerial.printf("[scan] %s: %d more\n", c.c_str(), n);
    }
    USBSerial.printf("[scan] found %d apps in %u ms (fresh)\n",
                     g_app_count, (unsigned)(millis() - t0));
    if (g_app_count == 0) scan_log_root();
}

// ---- one lookup for every "launch <bin>" path ------------------------------
// /WATCH/bin is filled by whatever computer the card was last plugged into, so
// the file may be "Dual_Link.bin", "dual link.bin" or "DUALLINK.BIN" while the
// command (voice or tap) says "Dual_Link".  A bin can sit in any of the scanned folders,
// not just the winning one.  Resolving in one place means both the app grid and the voice
// paths agree on what "on the card" means.
static String bin_stem(const String &s) {
    String t = s;
    t.trim();
    if (t.length() > 4) {
        String tail = t.substring(t.length() - 4);
        tail.toLowerCase();
        if (tail == ".bin") t = t.substring(0, t.length() - 4);
    }
    return t;
}
static String bin_norm(const String &s) {
    String out; out.reserve(s.length());
    for (size_t i = 0; i < s.length(); i++) {
        char ch = s[i];
        if (ch >= 'A' && ch <= 'Z') ch = (char)(ch - 'A' + 'a');
        if ((ch >= 'a' && ch <= 'z') || (ch >= '0' && ch <= '9')) out += ch;
    }
    return out;
}
// Walks `dir` for a .bin whose normalised stem equals `w`.  `depth` > 0 also
// looks one level down, because some cards are copied as
// /WATCH/bin/<App>/<App>.bin instead of a flat folder.
static bool app_probe_in(const String &dir, const String &w, int depth) {
    File d = SD_MMC.open(dir);
    if (!d || !d.isDirectory()) { if (d) d.close(); return false; }
    File f = d.openNextFile();
    while (f) {
        String n = f.name();
        int sl = n.lastIndexOf('/'); if (sl >= 0) n = n.substring(sl + 1);
        if (!f.isDirectory() && n.length() > 4 && n[0] != '.') {
            String lo = n; lo.toLowerCase();
            if (lo.endsWith(".bin") && f.size() > 0 && g_app_count < MAX_APPS) {
                String stem = n.substring(0, n.length() - 4);
                if (bin_norm(stem) == w && !app_is_voice_model(stem)) {
                    g_apps[g_app_count].name = stem;
                    g_apps[g_app_count].path = dir + "/" + n;
                    g_apps[g_app_count].size = (size_t)f.size();
                    g_app_count++;
                    d.close();
                    return true;
                }
            }
        }
        f = d.openNextFile();
    }
    d.close();
    if (depth <= 0) return false;
    d = SD_MMC.open(dir);
    if (!d || !d.isDirectory()) { if (d) d.close(); return false; }
    f = d.openNextFile();
    while (f) {
        String n = f.name();
        int sl = n.lastIndexOf('/'); if (sl >= 0) n = n.substring(sl + 1);
        const bool isdir = f.isDirectory();
        f = d.openNextFile();            // release this entry before recursing
        if (isdir && n.length() && n[0] != '.') {
            if (app_probe_in(dir + "/" + n, w, depth - 1)) { d.close(); return true; }
        }
    }
    d.close();
    return false;
}
// Index into g_apps[], or -1.  Trying, in order: the boot scan, a forced
// rescan (card updated since boot), then the card itself -- which also appends
// the late find to g_apps so the rest of the launch path works unchanged.
static int app_resolve(const char *wantName) {
    String want = bin_stem(String(wantName));
    const String w = bin_norm(want);
    if (!w.length()) return -1;
    for (int pass = 0; pass < 2; pass++) {
        for (int i = 0; i < g_app_count; i++)
            if (bin_norm(g_apps[i].name) == w) return i;
        if (pass == 0) scan_apps();     // a bin may have landed since boot
    }
    if (app_probe_in(apps_dir(), w, 1)) {
        USBSerial.printf("[scan] %s picked up from %s after boot\n",
                         want.c_str(), apps_dir().c_str());
        return g_app_count - 1;
    }
    return -1;
}

// ---- List interactions -----------------------------------------------------
static void list_event_cb(lv_event_t *e) {
    lv_event_code_t code = lv_event_get_code(e);
    int idx = (int)(intptr_t)lv_event_get_user_data(e);
    if (idx < 0 || idx >= g_app_count) return;
    // Post-swipe click-guard (preserved from v5.14).
    if (code == LV_EVENT_CLICKED && millis() - lastSwipeMs < CLICK_AFTER_SWIPE_MS) {
        USBSerial.println("[TOUCH] click suppressed (post-swipe guard)");
        return;
    }
    if (code == LV_EVENT_CLICKED) show_launch_confirm(idx);
    else if (code == LV_EVENT_LONG_PRESSED) { favs_toggle(g_apps[idx].name); populate_app_list(); }
}

static void compute_order(int *out) {
    int n = 0;
    for (int i = 0; i < g_fav_count; i++)
        for (int j = 0; j < g_app_count; j++)
            if (g_apps[j].name == g_favs[i]) { out[n++] = j; break; }
    for (int j = 0; j < g_app_count; j++)
        if (!favs_contains(g_apps[j].name)) out[n++] = j;
}

// ============================================================================
//  v6.3 APP LIST  --  scrollable vertical pills, favourites first,
//  thin divider between favs and the rest, gold border + gold name on
//  favourites (golden favourite styling preserved 1:1 from v6.2).
//  Each row is a capsule: full-width, ~56 px tall, big radius so the
//  ends look properly rounded -- reads as a "pill" rather than a card.
// ============================================================================
//
// Row geometry: panel is LCD_WIDTH - 30 = 380 px wide, pad_all 6 each
// side -> 368 inner.  Pills span the inner width; height 56 px gives
// a comfortable touch target (well over the 48 px Material minimum)
// without crowding -- 5 pills visible at once, the rest scroll.
#define APP_PILL_HEIGHT     56
#define APP_PILL_RADIUS     28        // h/2 -> true capsule
#define APP_PILL_GAP        10

// Full-width divider row that visually separates the favourites block
// from the rest of the apps in the vertical pill list.
static void add_grid_divider(lv_obj_t *parent) {
    lv_obj_t *row = lv_obj_create(parent);
    lv_obj_remove_style_all(row);
    lv_obj_set_size(row, LV_PCT(100), 14);
    lv_obj_clear_flag(row, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_clear_flag(row, LV_OBJ_FLAG_CLICKABLE);

    lv_obj_t *line = lv_obj_create(row);
    lv_obj_remove_style_all(line);
    lv_obj_set_size(line, LV_PCT(70), 1);
    lv_obj_align(line, LV_ALIGN_CENTER, 0, 0);
    lv_obj_set_style_bg_color(line, lv_color_hex(0x2A2A2A), 0);
    lv_obj_set_style_bg_opa(line, LV_OPA_COVER, 0);
}

// One pill row.  Favourites get a gold border + gold name text on a
// slightly warmer background, otherwise it's a cyan-tinted border on
// near-black.  Star badge on the right for favourites, first-letter
// glyph in a circle on the left as a quick visual anchor.
static void add_app_tile(lv_obj_t *parent, int idx, bool isFav) {
    lv_obj_t *pill = lv_obj_create(parent);
    lv_obj_remove_style_all(pill);
    lv_obj_set_size(pill, LV_PCT(100), APP_PILL_HEIGHT);
    lv_obj_set_style_bg_color(pill, lv_color_hex(isFav ? 0x1A1408 : 0x0E0E0E), 0);
    lv_obj_set_style_bg_opa(pill, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(pill, APP_PILL_RADIUS, 0);
    lv_obj_set_style_pad_left(pill, 14, 0);
    lv_obj_set_style_pad_right(pill, 16, 0);
    lv_obj_set_style_pad_top(pill, 0, 0);
    lv_obj_set_style_pad_bottom(pill, 0, 0);
    // Gold for favourites, soft cyan for the rest (1 px keeps the row
    // light visually; favs bumped to 2 px for the "starred" emphasis).
    lv_obj_set_style_border_color(pill, lv_color_hex(isFav ? 0xFFB300 : 0x1C1C1C), 0);
    lv_obj_set_style_border_width(pill, isFav ? 2 : 1, 0);
    lv_obj_clear_flag(pill, LV_OBJ_FLAG_SCROLLABLE);
    // Pressed-state: subtle warmer bg + faint zoom for tactile feedback.
    lv_obj_set_style_bg_color(pill, lv_color_hex(isFav ? 0x2A1E10 : 0x1A1A1A), LV_STATE_PRESSED);
    lv_obj_set_style_transform_zoom(pill, 250, LV_STATE_PRESSED);  // ~0.98x

    // Circular first-letter glyph on the left.  Favs tint gold, others cyan.
    char glyph[2] = { 0, 0 };
    if (!g_apps[idx].name.isEmpty()) {
        glyph[0] = g_apps[idx].name.charAt(0);
        if (glyph[0] >= 'a' && glyph[0] <= 'z') glyph[0] -= 32;
    } else {
        glyph[0] = '?';
    }
    lv_obj_t *circ = lv_obj_create(pill);
    lv_obj_remove_style_all(circ);
    lv_obj_set_size(circ, 36, 36);
    lv_obj_align(circ, LV_ALIGN_LEFT_MID, 0, 0);
    lv_obj_set_style_radius(circ, 18, 0);
    lv_obj_set_style_bg_color(circ, lv_color_hex(isFav ? 0x2A1E08 : 0x141414), 0);
    lv_obj_set_style_bg_opa(circ, LV_OPA_COVER, 0);
    lv_obj_set_style_border_color(circ, lv_color_hex(isFav ? 0xFFB300 : 0x00E5FF), 0);
    lv_obj_set_style_border_width(circ, 1, 0);
    lv_obj_clear_flag(circ, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_clear_flag(circ, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_t *g = lv_label_create(circ);
    lv_label_set_text(g, glyph);
    lv_obj_set_style_text_color(g, lv_color_hex(isFav ? 0xFFD060 : 0x00E5FF), 0);
    lv_obj_set_style_text_font(g, &lv_font_montserrat_20, 0);
    lv_obj_center(g);

    // App name -- single line, ellipsised; gold for favourites else white.
    lv_obj_t *name = lv_label_create(pill);
    lv_label_set_text(name, g_apps[idx].name.c_str());
    lv_obj_set_style_text_color(name, lv_color_hex(isFav ? 0xFFD060 : 0xFFFFFF), 0);
    lv_obj_set_style_text_font(name, &lv_font_montserrat_18, 0);
    // Left side reserved for the 36 px circle + 14 px gap; right side
    // reserved for ~20 px star.  Keep label area inside that envelope so
    // long names ellipsise instead of overflowing the pill.
    lv_obj_set_width(name, LCD_WIDTH - 30 - 12 - 36 - 14 - 30);
    lv_label_set_long_mode(name, LV_LABEL_LONG_DOT);
    lv_obj_align(name, LV_ALIGN_LEFT_MID, 36 + 14, 0);

    // Star marker on favourites, right-aligned inside the pill.
    if (isFav) {
        lv_obj_t *star = lv_label_create(pill);
        lv_label_set_text(star, LV_SYMBOL_OK);
        lv_obj_set_style_text_color(star, lv_color_hex(theme_accent()), 0);
        lv_obj_set_style_text_font(star, &lv_font_montserrat_16, 0);
        lv_obj_align(star, LV_ALIGN_RIGHT_MID, 0, 0);
    }

    lv_obj_add_flag(pill, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(pill, list_event_cb, LV_EVENT_CLICKED,      (void*)(intptr_t)idx);
    lv_obj_add_event_cb(pill, list_event_cb, LV_EVENT_LONG_PRESSED, (void*)(intptr_t)idx);
}

// ---- v6.4 category section header (bigger than a divider) -----------------
static void add_section_header(lv_obj_t *parent, const char *text, uint32_t color) {
    lv_obj_t *row = lv_obj_create(parent);
    lv_obj_remove_style_all(row);
    lv_obj_set_size(row, LV_PCT(100), 28);
    lv_obj_clear_flag(row, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_clear_flag(row, LV_OBJ_FLAG_CLICKABLE);

    lv_obj_t *lbl = lv_label_create(row);
    lv_label_set_text(lbl, text);
    lv_obj_set_style_text_color(lbl, lv_color_hex(color), 0);
    lv_obj_set_style_text_font(lbl, &lv_font_montserrat_14, 0);
    lv_obj_set_style_text_letter_space(lbl, 2, 0);
    lv_obj_align(lbl, LV_ALIGN_LEFT_MID, 8, 4);

    lv_obj_t *line = lv_obj_create(row);
    lv_obj_remove_style_all(line);
    lv_obj_set_size(line, LV_PCT(55), 1);
    lv_obj_align(line, LV_ALIGN_RIGHT_MID, -8, 4);
    lv_obj_set_style_bg_color(line, lv_color_hex(0x1E1E1E), 0);
    lv_obj_set_style_bg_opa(line, LV_OPA_COVER, 0);
}

static void populate_app_list() {
    if (!g_list_widget) return;
    // The only scan used to be the one during the splash, so a card pushed in
    // after boot left this screen empty forever.  Re-walk now that the user is
    // actually looking at the list (only when it is empty -- a populated list is
    // refreshed through app_resolve / the scan at boot).
    if (!g_app_count && g_sd_ok) scan_apps();
    lv_obj_clean(g_list_widget);

    if (!g_app_count) {
        // Empty-state: centred icon + helpful two-line hint.
        lv_obj_t *wrap = lv_obj_create(g_list_widget);
        lv_obj_remove_style_all(wrap);
        lv_obj_set_size(wrap, LV_PCT(100), LV_PCT(100));
        lv_obj_clear_flag(wrap, LV_OBJ_FLAG_SCROLLABLE);

        lv_obj_t *ico = lv_label_create(wrap);
        lv_label_set_text(ico, LV_SYMBOL_SD_CARD);
        lv_obj_set_style_text_color(ico, lv_color_hex(0x4E4E4E), 0);
        lv_obj_set_style_text_font(ico, &lv_font_montserrat_48, 0);
        lv_obj_align(ico, LV_ALIGN_CENTER, 0, -50);

        lv_obj_t *t1 = lv_label_create(wrap);
        lv_label_set_text(t1, "No apps yet");
        lv_obj_set_style_text_color(t1, lv_color_hex(0xCCCCCC), 0);
        lv_obj_set_style_text_font(t1, &lv_font_montserrat_20, 0);
        lv_obj_align(t1, LV_ALIGN_CENTER, 0, 10);

        lv_obj_t *t2 = lv_label_create(wrap);
        lv_label_set_text(t2, "Drop compiled .bin files into\n/WATCH/bin/ on the SD card.");
        lv_obj_set_style_text_align(t2, LV_TEXT_ALIGN_CENTER, 0);
        lv_obj_set_style_text_color(t2, lv_color_hex(0x8A8A8A), 0);
        lv_obj_set_style_text_font(t2, &lv_font_montserrat_14, 0);
        lv_obj_align(t2, LV_ALIGN_CENTER, 0, 60);
        return;
    }

    // ---- Favourites first (unchanged) --------------------------------------
    bool any_favs = false;
    for (int j = 0; j < g_app_count; j++) {
        if (favs_contains(g_apps[j].name)) { any_favs = true; break; }
    }
    if (any_favs) {
        add_section_header(g_list_widget, "FAVOURITES", 0xFFB300);
        for (int i = 0; i < g_fav_count; i++) {
            for (int j = 0; j < g_app_count; j++) {
                if (g_apps[j].name == g_favs[i]) {
                    add_app_tile(g_list_widget, j, true);
                    break;
                }
            }
        }
    }

    // ---- v6.3 fallback path: no categories.txt -> flat rest of the list ----
    if (!g_cat_file_present) {
        if (any_favs) add_grid_divider(g_list_widget);
        for (int j = 0; j < g_app_count; j++) {
            if (favs_contains(g_apps[j].name)) continue;
            add_app_tile(g_list_widget, j, false);
        }
        return;
    }

    // ---- v6.4 bucketed path -----------------------------------------------
    // Collect unique category names, alphabetically, keeping "Other" last.
    String cats[MAX_CAT_ENTRIES + 1];
    int    ncats = 0;
    for (int j = 0; j < g_app_count; j++) {
        if (favs_contains(g_apps[j].name)) continue;
        String c = cat_lookup(g_apps[j].name);
        bool dup = false;
        for (int k = 0; k < ncats; k++) if (cats[k] == c) { dup = true; break; }
        if (!dup) cats[ncats++] = c;
    }
    // simple alpha sort with "Other" forced to the end
    for (int a = 0; a < ncats - 1; a++) {
        for (int b = a + 1; b < ncats; b++) {
            bool aIsOther = cats[a].equalsIgnoreCase("Other");
            bool bIsOther = cats[b].equalsIgnoreCase("Other");
            bool swap = false;
            if (aIsOther && !bIsOther) swap = true;
            else if (!aIsOther && !bIsOther && cats[a].compareTo(cats[b]) > 0) swap = true;
            if (swap) { String t = cats[a]; cats[a] = cats[b]; cats[b] = t; }
        }
    }

    for (int c = 0; c < ncats; c++) {
        // Section header (uppercase for style parity with FAVOURITES)
        String head = cats[c]; head.toUpperCase();
        add_section_header(g_list_widget, head.c_str(), 0x00E5FF);
        // Emit apps in this category, alphabetically by name.
        int idx[MAX_APPS]; int n = 0;
        for (int j = 0; j < g_app_count; j++) {
            if (favs_contains(g_apps[j].name)) continue;
            if (cat_lookup(g_apps[j].name).equalsIgnoreCase(cats[c])) idx[n++] = j;
        }
        for (int a = 0; a < n - 1; a++) {
            for (int b = a + 1; b < n; b++) {
                if (g_apps[idx[a]].name.compareTo(g_apps[idx[b]].name) > 0) {
                    int t = idx[a]; idx[a] = idx[b]; idx[b] = t;
                }
            }
        }
        for (int k = 0; k < n; k++) add_app_tile(g_list_widget, idx[k], false);
    }
}

static void build_screen_apps() {
    lv_obj_t *s = lv_obj_create(NULL);
    screens[SCREEN_APPS] = s;
    lv_obj_set_style_bg_color(s, lv_color_hex(0x000000), 0);
    lv_obj_set_style_bg_opa(s, LV_OPA_COVER, 0);
    lv_obj_clear_flag(s, LV_OBJ_FLAG_SCROLLABLE);

    if (g_launcher_style == LS_GRID) {
        apps_header_grid(s);
        lv_obj_set_style_bg_color(s, lv_color_hex(0x050A16), 0);
    } else if (g_launcher_style == LS_COVERFLOW) {
        apps_header_carousel(s);
        lv_obj_set_style_bg_color(s, lv_color_hex(0x040A14), 0);
    } else {
    // Title
    lv_obj_t *h1 = lv_label_create(s);
    lv_label_set_text(h1, "Apps");
    lv_obj_set_style_text_color(h1, lv_color_hex(0xFFFFFF), 0);
    lv_obj_set_style_text_font(h1, &lv_font_montserrat_28, 0);
    lv_obj_align(h1, LV_ALIGN_TOP_LEFT, 24, 22);

    // Counter chip on the right (e.g. "12 apps")
    lv_obj_t *chip = lv_obj_create(s);
    lv_obj_remove_style_all(chip);
    lv_obj_set_size(chip, 90, 26);
    lv_obj_align(chip, LV_ALIGN_TOP_RIGHT, -24, 28);
    lv_obj_set_style_radius(chip, 13, 0);
    lv_obj_set_style_bg_color(chip, lv_color_hex(0x141414), 0);
    lv_obj_set_style_bg_opa(chip, LV_OPA_COVER, 0);
    lv_obj_set_style_border_color(chip, lv_color_hex(theme_primary()), 0);
    lv_obj_set_style_border_width(chip, 1, 0);
    lv_obj_clear_flag(chip, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_t *chip_l = lv_label_create(chip);
    char cb[24]; snprintf(cb, sizeof(cb), "%d apps", g_app_count);
    lv_label_set_text(chip_l, cb);
    lv_obj_set_style_text_color(chip_l, lv_color_hex(theme_primary()), 0);
    lv_obj_set_style_text_font(chip_l, &lv_font_montserrat_14, 0);
    lv_obj_center(chip_l);

    // Subtitle
    lv_obj_t *h2 = lv_label_create(s);
    {
        String rl = recent_line();
        lv_label_set_text(h2, rl.length() ? rl.c_str() : "/WATCH/bin  ·  long-press to star");
    }
    lv_obj_set_style_text_color(h2, lv_color_hex(0x8A8A8A), 0);
    lv_obj_set_style_text_font(h2, &lv_font_montserrat_12, 0);
    lv_obj_align(h2, LV_ALIGN_TOP_LEFT, 24, 58);
    }

    // Scrollable single-column pill list (v6.3).
    // flex flow column + wrap-disabled so each pill is its own row;
    // pad_row = APP_PILL_GAP gives a comfortable vertical rhythm.
    // The favourites/divider/rest sequence still works the same way --
    // populate_app_list() emits favs, an LV_PCT(100) divider, then the
    // rest, and the column layout naturally stacks them top-to-bottom.
    g_list_widget = lv_obj_create(s);
    if (g_launcher_style == LS_GRID) {
        lv_obj_set_size(g_list_widget, LCD_WIDTH - 16, LCD_HEIGHT - 102);
        lv_obj_align(g_list_widget, LV_ALIGN_TOP_MID, 0, 98);
    } else if (g_launcher_style == LS_COVERFLOW) {
        lv_obj_set_size(g_list_widget, LCD_WIDTH, LCD_HEIGHT);
        lv_obj_align(g_list_widget, LV_ALIGN_TOP_MID, 0, 0);
    } else {
        lv_obj_set_size(g_list_widget, LCD_WIDTH - 30, LCD_HEIGHT - 130);
        lv_obj_align(g_list_widget, LV_ALIGN_TOP_MID, 0, 84);
    }
    lv_obj_set_style_bg_opa(g_list_widget, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(g_list_widget, 0, 0);
    lv_obj_set_style_pad_all(g_list_widget, 6, 0);
    lv_obj_set_style_pad_row(g_list_widget, APP_PILL_GAP, 0);
    lv_obj_set_style_pad_column(g_list_widget, 0, 0);
    lv_obj_set_flex_flow(g_list_widget, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(g_list_widget,
                          LV_FLEX_ALIGN_START,     // main axis (column top)
                          LV_FLEX_ALIGN_CENTER,    // cross axis (horizontal centre)
                          LV_FLEX_ALIGN_START);    // tracks
    lv_obj_set_scroll_dir(g_list_widget, LV_DIR_VER);
    lv_obj_set_scrollbar_mode(g_list_widget, LV_SCROLLBAR_MODE_AUTO);
    // Subtle scrollbar styling
    lv_obj_set_style_bg_color(g_list_widget, lv_color_hex(theme_primary()), LV_PART_SCROLLBAR);
    lv_obj_set_style_bg_opa(g_list_widget, 120, LV_PART_SCROLLBAR);
    lv_obj_set_style_radius(g_list_widget, 2, LV_PART_SCROLLBAR);
    lv_obj_set_style_width(g_list_widget, 3, LV_PART_SCROLLBAR);

    // v7.0: dispatch on active launcher style.  PILL preserves the base
    // categorised list (with Favourites + categories.txt bucketing).
    // COVERFLOW and GRID render a flat list of .bins.
    switch (g_launcher_style) {
        case LS_COVERFLOW:
            // Coverflow needs freeform positioning -- disable flex layout
            // and any scroll interception so absolute pos() calls stick.
            // LVGL 8.4 has no LV_LAYOUT_NONE enum; 0 == "no layout" and
            // clears the flex layout set on g_list_widget above so the
            // coverflow cards can be absolutely positioned by cf_layout().
            lv_obj_set_layout(g_list_widget, 0);
            lv_obj_set_style_pad_all(g_list_widget, 0, 0);
            lv_obj_set_style_border_width(g_list_widget, 0, 0);
            lv_obj_clear_flag(g_list_widget, LV_OBJ_FLAG_SCROLLABLE);
            lv_obj_clear_flag(g_list_widget, LV_OBJ_FLAG_CLICKABLE);
            lv_obj_set_scrollbar_mode(g_list_widget, LV_SCROLLBAR_MODE_OFF);
            populate_apps_coverflow(g_list_widget);
            break;
        case LS_GRID:
            lv_obj_set_flex_flow(g_list_widget, LV_FLEX_FLOW_ROW_WRAP);
            lv_obj_set_style_pad_all(g_list_widget, 6, 0);
            lv_obj_set_style_pad_row(g_list_widget, 10, 0);
            lv_obj_set_style_pad_column(g_list_widget, 10, 0);
            lv_obj_set_flex_align(g_list_widget,
                                  LV_FLEX_ALIGN_CENTER,
                                  LV_FLEX_ALIGN_START,
                                  LV_FLEX_ALIGN_START);
            populate_apps_grid(g_list_widget);
            break;
        case LS_PILL:
        default:
            populate_app_list();
            break;
    }

    // Footer hint (pill list only; grid and carousel use the full screen)
    if (g_launcher_style == LS_PILL) {
        lv_obj_t *foot = lv_label_create(s);
        lv_label_set_text(foot, LV_SYMBOL_LEFT "  face   ·   settings  " LV_SYMBOL_RIGHT);
        lv_obj_set_style_text_color(foot, lv_color_hex(0x7A7A7A), 0);
        lv_obj_set_style_text_font(foot, &lv_font_montserrat_12, 0);
        lv_obj_align(foot, LV_ALIGN_BOTTOM_MID, 0, -10);
    }
}

// ============================================================================
//  v6.4  SETTINGS SCREEN  --  storage summary + wallpaper picker.
//  ----------------------------------------------------------------------------
//  Swipe order:  FACE  <->  APPS  <->  SETTINGS  <->  BATTERY.
//    * Top row: "Settings" title + "wallpaper + storage" subtitle.
//    * Two summary cards side by side:  bin (N apps)  and  PHOTOS (N wp).
//    * "now: <filename>" line so the current wallpaper is unambiguous.
//    * Scrollable 2-column grid of wallpaper tiles.  Tapping a tile
//      loads that wallpaper immediately, persists it via save_wp_idx(),
//      and re-renders the grid so the star badge follows the selection.
//    * Footer swipe hint.
//  The picker writes the exact same NVS key ("wp_idx") that the old
//  long-press-on-face path used, so any app that reads it stays in sync
//  automatically.  No new preferences namespace, no new API.
// ============================================================================
static lv_obj_t *settings_wp_grid = nullptr;
static void settings_rebuild_wp_grid();      // fwd

#define WP_TILE_W        168
#define WP_TILE_H        96
#define WP_TILE_RADIUS   14
#define WP_TILE_GAP      12

static void settings_wp_tile_cb(lv_event_t *e) {
    if (millis() - lastSwipeMs < CLICK_AFTER_SWIPE_MS) return;   // post-swipe guard
    int idx = (int)(intptr_t)lv_event_get_user_data(e);
    if (idx < 0 || idx >= g_photo_count) return;
    if (idx == g_photo_idx) return;   // no-op tap on current
    g_photo_idx = idx;
    refresh_wallpaper();
    save_wp_idx();
    // Rebuild picker so the gold border + star badge follow the choice.
    // Cheaper than diffing which tiles need re-styling.
    settings_rebuild_wp_grid();
}

// Extract "sunset" from "/WATCH/PHOTOS/sunset.bin"
static String wp_display_name(int idx) {
    if (idx < 0 || idx >= g_photo_count) return String("");
    String p = g_photos[idx];
    int slash = p.lastIndexOf('/');
    String n = (slash >= 0) ? p.substring(slash + 1) : p;
    int dot = n.lastIndexOf('.');
    if (dot > 0) n = n.substring(0, dot);
    return n;
}

static void add_wp_tile(lv_obj_t *parent, int idx) {
    bool isCur = (idx == g_photo_idx);
    lv_obj_t *tile = lv_obj_create(parent);
    lv_obj_remove_style_all(tile);
    lv_obj_set_size(tile, WP_TILE_W, WP_TILE_H);
    lv_obj_set_style_bg_color(tile, lv_color_hex(isCur ? 0x1A1408 : 0x0E0E0E), 0);
    lv_obj_set_style_bg_opa(tile, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(tile, WP_TILE_RADIUS, 0);
    lv_obj_set_style_border_color(tile, lv_color_hex(isCur ? 0xFFB300 : 0x1C1C1C), 0);
    lv_obj_set_style_border_width(tile, isCur ? 2 : 1, 0);
    lv_obj_set_style_pad_all(tile, 10, 0);
    lv_obj_clear_flag(tile, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_style_bg_color(tile, lv_color_hex(isCur ? 0x2A1E10 : 0x1A1A1A), LV_STATE_PRESSED);
    lv_obj_set_style_transform_zoom(tile, 250, LV_STATE_PRESSED);

    // Left glyph -- picture symbol
    lv_obj_t *ic = lv_label_create(tile);
    lv_label_set_text(ic, LV_SYMBOL_IMAGE);
    lv_obj_set_style_text_color(ic, lv_color_hex(isCur ? 0xFFD060 : 0x00E5FF), 0);
    lv_obj_set_style_text_font(ic, &lv_font_montserrat_20, 0);
    lv_obj_align(ic, LV_ALIGN_TOP_LEFT, 0, 0);

    // Name label
    lv_obj_t *nm = lv_label_create(tile);
    lv_label_set_text(nm, wp_display_name(idx).c_str());
    lv_obj_set_style_text_color(nm, lv_color_hex(isCur ? 0xFFD060 : 0xFFFFFF), 0);
    lv_obj_set_style_text_font(nm, &lv_font_montserrat_16, 0);
    lv_obj_set_width(nm, WP_TILE_W - 24);
    lv_label_set_long_mode(nm, LV_LABEL_LONG_DOT);
    lv_obj_align(nm, LV_ALIGN_BOTTOM_LEFT, 0, 0);

    if (isCur) {
        lv_obj_t *star = lv_label_create(tile);
        lv_label_set_text(star, LV_SYMBOL_OK);
        lv_obj_set_style_text_color(star, lv_color_hex(theme_accent()), 0);
        lv_obj_set_style_text_font(star, &lv_font_montserrat_16, 0);
        lv_obj_align(star, LV_ALIGN_TOP_RIGHT, 0, 0);
    }

    lv_obj_add_flag(tile, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(tile, settings_wp_tile_cb, LV_EVENT_CLICKED,
                        (void*)(intptr_t)idx);
}

static void settings_rebuild_wp_grid() {
    if (!settings_wp_grid) return;
    lv_obj_clean(settings_wp_grid);

    if (!g_photo_count) {
        lv_obj_t *empty = lv_label_create(settings_wp_grid);
        lv_label_set_text(empty,
            "No wallpapers on card.\nDrop .bin files into /WATCH/PHOTOS/");
        lv_obj_set_style_text_align(empty, LV_TEXT_ALIGN_CENTER, 0);
        lv_obj_set_style_text_color(empty, lv_color_hex(0x8A8A8A), 0);
        lv_obj_set_style_text_font(empty, &lv_font_montserrat_14, 0);
        lv_obj_align(empty, LV_ALIGN_CENTER, 0, 0);
        return;
    }
    for (int i = 0; i < g_photo_count; i++) add_wp_tile(settings_wp_grid, i);
}

// ============================================================================
//  v7.0 -- CARD-BASED SETTINGS SCREEN (replaces v6.4 embedded picker).
//  Storage summary cards from v6.4 are kept at the top.  Below them
//  is a scrollable column of card rows.  The full-screen wallpaper
//  picker opens from the "Wallpaper" action card.
// ============================================================================
static void build_screen_settings() {
    settings_build();
}

// ============================================================================
//  BATTERY SCREEN  --  big % arc + remaining time + voltage
// ============================================================================
static lv_obj_t *batt_arc=nullptr, *batt_pct_lbl=nullptr;
static lv_obj_t *batt_state=nullptr, *batt_remain=nullptr;
static lv_obj_t *batt_volt=nullptr;
static lv_obj_t *batt_wifi_btn=nullptr, *batt_wifi_lbl=nullptr;
static lv_obj_t *batt_wifi_status=nullptr;
static volatile bool g_wifi_scan_busy = false;

// forward decl -- defined further down (after screen_off/screen_on)
static void deep_sleep_now();

static void update_battery_screen() {
    if (!batt_arc) return;
    if (!g_has_pmu || g_batt_pct < 0) {
        lv_label_set_text(batt_pct_lbl, "--%");
        lv_label_set_text(batt_state, "no PMU");
        lv_label_set_text(batt_remain, "");
        lv_label_set_text(batt_volt, "");
        return;
    }
    int pct = g_batt_pct; if (pct<0) pct=0; if (pct>100) pct=100;
    lv_arc_set_value(batt_arc, pct);
    char b[16]; snprintf(b, 16, "%d%%", pct);
    lv_label_set_text(batt_pct_lbl, b);

    lv_color_t col = pct<=15 ? lv_color_hex(theme_danger())
                   : pct<=30 ? lv_color_hex(theme_accent())
                             : lv_color_hex(0x00FF80);
    lv_obj_set_style_arc_color(batt_arc, col, LV_PART_INDICATOR);
    lv_obj_set_style_text_color(batt_pct_lbl, col, 0);

    if (g_charging) {
        lv_label_set_text(batt_state, LV_SYMBOL_CHARGE "  charging");
        lv_obj_set_style_text_color(batt_state, lv_color_hex(theme_primary()), 0);
        lv_label_set_text(batt_remain, "");
    } else {
        lv_label_set_text(batt_state, "on battery");
        lv_obj_set_style_text_color(batt_state, lv_color_hex(0xBBBBBB), 0);
        int mins = batt_minutes_left();
        if (mins < 0) lv_label_set_text(batt_remain, "");
        else {
            char r[48];
            int h = mins / 60, m = mins % 60;
            if (h > 0) snprintf(r, 48, "~ %d h %02d min remaining", h, m);
            else       snprintf(r, 48, "~ %d min remaining", m);
            lv_label_set_text(batt_remain, r);
        }
    }
    char v[32]; snprintf(v, 32, "%.2f V", g_batt_mv / 1000.0f);
    lv_label_set_text(batt_volt, v);
}

static void batt_wifi_set_status(const char *txt, uint32_t color = 0xBBBBBB) {
    if (!batt_wifi_status) return;
    lv_label_set_text(batt_wifi_status, txt);
    lv_obj_set_style_text_color(batt_wifi_status, lv_color_hex(color), 0);
    lv_timer_handler();   // force a paint so the user sees the update
}

// Try one (ssid, pass) with up to 2 attempts.  Returns true on success.
// Pumps LVGL on every tick so the UI doesn't freeze during the ~6s wait.
static bool batt_wifi_try_one(const char *ssid, const char *pass) {
    if (!ssid || !*ssid) return false;
    for (int attempt = 1; attempt <= 2; attempt++) {
        char line[96];
        snprintf(line, sizeof(line), "Trying %s  (%d/2)...", ssid, attempt);
        batt_wifi_set_status(line, 0x00E5FF);
        USBSerial.printf("[wifi-reconnect] %s\n", line);

        WiFi.disconnect(true, false);
        delay(50);
        WiFi.begin(ssid, pass);

        uint32_t deadline = millis() + 6000;
        while (millis() < deadline && WiFi.status() != WL_CONNECTED) {
            lv_timer_handler();
            delay(50);
        }
        if (WiFi.status() == WL_CONNECTED) return true;
    }
    return false;
}

// The button handler -- walks every known network (SD card list first, then
// the hardcoded fallback) with 2 tries each, then runs an NTP top-up on
// success.  Re-entrancy guarded by g_wifi_scan_busy.
static void batt_wifi_reconnect_all() {
    if (g_wifi_scan_busy) return;
    g_wifi_scan_busy = true;

    if (batt_wifi_btn) lv_obj_add_state(batt_wifi_btn, LV_STATE_DISABLED);
    if (batt_wifi_lbl) lv_label_set_text(batt_wifi_lbl, LV_SYMBOL_WIFI "  scanning...");

    g_wifi_connected = false;
    g_ntp_synced     = false;
    WiFi.mode(WIFI_STA);

    bool ok = false;

    // v2.1: every credential we have, in order -- saved, then config.txt, then
    // the hardcoded fallback.  No either/or: a saved network no longer hides
    // the networks in the file.
    String cs[WIFI_CAND_MAX], cp[WIFI_CAND_MAX];
    const int nc = wifi_candidates(cs, cp, WIFI_CAND_MAX);
    for (int i = 0; i < nc && !ok; i++)
        ok = batt_wifi_try_one(cs[i].c_str(), cp[i].c_str());

    g_wifi_connected = ok;

    if (ok) {
        time_apply_tz(g_gmt_offset_sec);   // pin the TZ string: the timezone is RAM-only and dies every reboot
        batt_wifi_set_status("Connected, syncing time...", 0x00FF80);
        ntp_sync_now();     // v2.12: waits for the reply before the radio drops
        char done[96];
        snprintf(done, sizeof(done),
                 g_ntp_synced ? "Connected: %s  (time OK)"
                              : "Connected: %s  (NTP failed)",
                 WiFi.SSID().c_str());
        batt_wifi_set_status(done, g_ntp_synced ? 0x00FF80 : 0xFFB300);
        if (g_ntp_synced) time_save_now("ntp ok (battery btn)");
    } else {
        batt_wifi_set_status("All networks failed", 0xFF4040);
    }

    if (batt_wifi_lbl) lv_label_set_text(batt_wifi_lbl, LV_SYMBOL_WIFI "  Reconnect");
    if (batt_wifi_btn) lv_obj_clear_state(batt_wifi_btn, LV_STATE_DISABLED);

    lastTouchMs = millis();   // pretend the user just touched -- prevent immediate sleep
    g_wifi_scan_busy = false;
}

static void build_screen_battery() {
    lv_obj_t *s = lv_obj_create(NULL);
    screens[SCREEN_BATTERY] = s;
    lv_obj_set_style_bg_color(s, lv_color_hex(0x000000), 0);
    lv_obj_set_style_bg_opa(s, LV_OPA_COVER, 0);
    lv_obj_clear_flag(s, LV_OBJ_FLAG_SCROLLABLE);

    lv_obj_t *title = lv_label_create(s);
    lv_label_set_text(title, "Battery");
    lv_obj_set_style_text_color(title, lv_color_hex(0xFFFFFF), 0);
    lv_obj_set_style_text_font(title, &lv_font_montserrat_20, 0);
    lv_obj_align(title, LV_ALIGN_TOP_LEFT, 24, 22);

    lv_obj_t *sub = lv_label_create(s);
    lv_label_set_text(sub, "AXP2101");
    lv_obj_set_style_text_color(sub, lv_color_hex(theme_primary()), 0);
    lv_obj_set_style_text_font(sub, &lv_font_montserrat_14, 0);
    lv_obj_align(sub, LV_ALIGN_TOP_LEFT, 24, 50);

    // Swipe down on this screen opens SOFTWARE UPDATE.
    lv_obj_t *uhint = lv_label_create(s);
    lv_label_set_text(uhint, LV_SYMBOL_DOWN "  update");
    lv_obj_set_style_text_color(uhint, lv_color_hex(0x666666), 0);
    lv_obj_set_style_text_font(uhint, &lv_font_montserrat_12, 0);
    lv_obj_align(uhint, LV_ALIGN_TOP_LEFT, 24, 72);

    // v1.4: the manual clock lives one swipe above this screen.  The hint is
    // dim so it never competes with the battery number, but it is the only
    // clue that the card exists.
    lv_obj_t *hint = lv_label_create(s);
    lv_label_set_text(hint, LV_SYMBOL_UP "  set time");
    lv_obj_set_style_text_color(hint, lv_color_hex(theme_primary()), 0);
    lv_obj_set_style_text_opa(hint, 140, 0);
    lv_obj_set_style_text_font(hint, &lv_font_montserrat_12, 0);
    lv_obj_align(hint, LV_ALIGN_TOP_RIGHT, -24, 32);

    // The big percent arc
    batt_arc = lv_arc_create(s);
    lv_obj_set_size(batt_arc, 280, 280);
    lv_obj_align(batt_arc, LV_ALIGN_CENTER, 0, -10);
    lv_arc_set_rotation(batt_arc, 135);
    lv_arc_set_bg_angles(batt_arc, 0, 270);
    lv_arc_set_range(batt_arc, 0, 100);
    lv_arc_set_value(batt_arc, 0);
    lv_obj_remove_style(batt_arc, NULL, LV_PART_KNOB);
    lv_obj_clear_flag(batt_arc, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_style_arc_color(batt_arc, lv_color_hex(0x141414), LV_PART_MAIN);
    lv_obj_set_style_arc_width(batt_arc, 14, LV_PART_MAIN);
    lv_obj_set_style_arc_color(batt_arc, lv_color_hex(0x00FF80), LV_PART_INDICATOR);
    lv_obj_set_style_arc_width(batt_arc, 14, LV_PART_INDICATOR);

    batt_pct_lbl = lv_label_create(s);
    lv_label_set_text(batt_pct_lbl, "--%");
    lv_obj_set_style_text_color(batt_pct_lbl, lv_color_hex(0xFFFFFF), 0);
    lv_obj_set_style_text_font(batt_pct_lbl, &FACE_TIME_FONT, 0);
    lv_obj_align(batt_pct_lbl, LV_ALIGN_CENTER, 0, -10);

    batt_state = lv_label_create(s);
    lv_label_set_text(batt_state, "");
    lv_obj_set_style_text_color(batt_state, lv_color_hex(0xBBBBBB), 0);
    lv_obj_set_style_text_font(batt_state, &lv_font_montserrat_18, 0);
    lv_obj_align(batt_state, LV_ALIGN_CENTER, 0, 90);

    batt_remain = lv_label_create(s);
    lv_label_set_text(batt_remain, "");
    lv_obj_set_style_text_color(batt_remain, lv_color_hex(0xFFFFFF), 0);
    lv_obj_set_style_text_font(batt_remain, &lv_font_montserrat_16, 0);
    lv_obj_align(batt_remain, LV_ALIGN_CENTER, 0, 125);

    batt_volt = lv_label_create(s);
    lv_label_set_text(batt_volt, "");
    lv_obj_set_style_text_color(batt_volt, lv_color_hex(0x8A8A8A), 0);
    lv_obj_set_style_text_font(batt_volt, &lv_font_montserrat_14, 0);
    lv_obj_align(batt_volt, LV_ALIGN_CENTER, 0, 160);

    // ---- WiFi reconnect button (left)  + Sleep Now button (right) ------
    // Both sit on the bottom row with a small status label above them.
    batt_wifi_status = lv_label_create(s);
    lv_label_set_text(batt_wifi_status, "");
    lv_obj_set_style_text_color(batt_wifi_status, lv_color_hex(0xBBBBBB), 0);
    lv_obj_set_style_text_font(batt_wifi_status, &lv_font_montserrat_12, 0);
    lv_obj_set_width(batt_wifi_status, LCD_WIDTH - 40);
    lv_obj_set_style_text_align(batt_wifi_status, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_align(batt_wifi_status, LV_ALIGN_BOTTOM_MID, 0, -95);

    // WiFi reconnect button (left)
    batt_wifi_btn = lv_btn_create(s);
    lv_obj_set_size(batt_wifi_btn, 175, 44);
    lv_obj_align(batt_wifi_btn, LV_ALIGN_BOTTOM_LEFT, 15, -40);
    lv_obj_set_style_radius(batt_wifi_btn, 22, 0);
    lv_obj_set_style_bg_color(batt_wifi_btn, lv_color_hex(0x141414), 0);
    lv_obj_set_style_border_color(batt_wifi_btn, lv_color_hex(0x00FF80), 0);
    lv_obj_set_style_border_width(batt_wifi_btn, 1, 0);
    lv_obj_add_event_cb(batt_wifi_btn,
        [](lv_event_t *){
            if (millis() - lastSwipeMs < CLICK_AFTER_SWIPE_MS) return;
            wifi_screen_open(SCREEN_BATTERY);      // v1.9: scan / password / sync
        },
        LV_EVENT_CLICKED, NULL);
    batt_wifi_lbl = lv_label_create(batt_wifi_btn);
    lv_label_set_text(batt_wifi_lbl, LV_SYMBOL_WIFI "  WiFi");
    lv_obj_set_style_text_color(batt_wifi_lbl, lv_color_hex(0x00FF80), 0);
    lv_obj_set_style_text_font(batt_wifi_lbl, &lv_font_montserrat_16, 0);
    lv_obj_center(batt_wifi_lbl);

    // ---- "Sleep Now" button (right) -- enters deep sleep (RTC kept alive)
    lv_obj_t *btn = lv_btn_create(s);
    lv_obj_set_size(btn, 175, 44);
    lv_obj_align(btn, LV_ALIGN_BOTTOM_RIGHT, -15, -40);
    lv_obj_set_style_radius(btn, 22, 0);
    lv_obj_set_style_bg_color(btn, lv_color_hex(0x141414), 0);
    lv_obj_set_style_border_color(btn, lv_color_hex(theme_primary()), 0);
    lv_obj_set_style_border_width(btn, 1, 0);
    lv_obj_add_event_cb(btn,
        [](lv_event_t *){
            if (millis() - lastSwipeMs < CLICK_AFTER_SWIPE_MS) return;
            deep_sleep_now();
        },
        LV_EVENT_CLICKED, NULL);
    lv_obj_t *bl = lv_label_create(btn);
    lv_label_set_text(bl, LV_SYMBOL_POWER "  Sleep Now");
    lv_obj_set_style_text_color(bl, lv_color_hex(theme_primary()), 0);
    lv_obj_set_style_text_font(bl, &lv_font_montserrat_16, 0);
    lv_obj_center(bl);

    lv_obj_t *foot = lv_label_create(s);
    lv_label_set_text(foot, "press POWER or BOOT to wake");
    lv_obj_set_style_text_color(foot, lv_color_hex(0x444444), 0);
    lv_obj_set_style_text_font(foot, &lv_font_montserrat_12, 0);
    lv_obj_align(foot, LV_ALIGN_BOTTOM_MID, 0, -10);
}

// ============================================================================
//  MANUAL CLOCK  --  swipe UP on the Battery screen
//  ----------------------------------------------------------------------------
//  WiFi/NTP is the normal source of the wall clock, but a watch with no
//  network -- or one whose internal RTC was wiped by a dead battery -- has no
//  way to be told the time at all.  This is that way: a card with hour and
//  minute steppers, opened by a swipe up on the Battery screen.
//
//  Save writes the clock to all three places it has to reach:
//    * the chip: settimeofday() sets the ESP32-S3's internal RTC, which is the
//      only clock this board has (there is no separate RTC chip on it) and
//      which keeps counting through deep sleep;
//    * NVS: time_publish(..., manual = true) stores t / gmt / man=1 in
//      "rtcsave", so time_decide() ADOPTS this clock on the next boot instead
//      of overwinding it with an older snapshot.  That is the "no wifi" case
//      surviving a reboot;
//    * the face: g_ntp_synced is set so the 1 Hz tick renders it immediately.
// ============================================================================
static lv_obj_t *g_tc_dim   = nullptr;   // full-screen scrim on lv_layer_top()
static lv_obj_t *g_tc_card  = nullptr;
static lv_obj_t *g_tc_big   = nullptr;
static lv_obj_t *g_tc_note  = nullptr;
static int       g_tc_h     = 12;
static int       g_tc_m     = 0;
// v2.10: the DATE is editable too, in the same card as the time.  It used to
// be taken from the running clock (or the firmware build date when there was
// no clock), which meant a watch with a wrong day could only be corrected by
// connecting to WiFi -- useless when the reason you are here is that WiFi will
// not connect.
static int       g_tc_d     = 1;      // day of month, 1..31
static int       g_tc_mo    = 0;      // month, 0..11
static int       g_tc_y     = 2026;   // full year
static lv_obj_t *g_tc_vd    = nullptr;   // "22"
static lv_obj_t *g_tc_vmo   = nullptr;   // "Oct"
static lv_obj_t *g_tc_vy    = nullptr;   // "2026"
static bool      g_tc_have_date = false; // the chip already holds a date
static bool      g_tc_open  = false;

static bool time_card_is_open() { return g_tc_open; }
// v1.1.1: the clock face has no Settings pill.  The face keeps only its two
// vertical swipes (up = Xander, down = Notifications) and the horizontal tab
// swipe; Settings is reached through Apps.

static const char kTcMon[] = "JanFebMarAprMayJunJulAugSepOctNovDec";

static void time_card_paint() {
    if (!g_tc_big) return;
    char b[16];
    if (g_time_24h) {
        snprintf(b, sizeof(b), "%02d:%02d", g_tc_h, g_tc_m);
    } else {
        int h12 = g_tc_h % 12; if (h12 == 0) h12 = 12;
        snprintf(b, sizeof(b), "%d:%02d", h12, g_tc_m);
    }
    lv_label_set_text(g_tc_big, b);
    if (g_tc_vd) {
        char d[8];
        snprintf(d, sizeof(d), "%d", g_tc_d);
        lv_label_set_text(g_tc_vd, d);
    }
    if (g_tc_vmo) {
        char mo[4];
        snprintf(mo, sizeof(mo), "%.3s", kTcMon + g_tc_mo * 3);
        lv_label_set_text(g_tc_vmo, mo);
    }
    if (g_tc_vy) {
        char y[8];
        snprintf(y, sizeof(y), "%04d", g_tc_y);
        lv_label_set_text(g_tc_vy, y);
    }
}

// One stepper button carries its unit (0 = hours, 1 = minutes) in bits 8+ and
// a signed step in the low byte, through LVGL's user_data pointer.
static void time_card_step_cb(lv_event_t *e) {
    if (millis() - lastSwipeMs < CLICK_AFTER_SWIPE_MS) return;
    int code = (int)(intptr_t)lv_event_get_user_data(e);
    const int unit = (code >> 8) & 0xFF;
    const int step = (int)(int8_t)(code & 0xFF);
    if (unit == 0) g_tc_h = (g_tc_h + step + 24) % 24;
    else           g_tc_m = (g_tc_m + step + 60) % 60;
    time_card_paint();
    lastTouchMs = millis();
}

static void time_card_mk_step(lv_obj_t *card, const char *sym, int x, int y,
                              int unit, int step) {
    lv_obj_t *b = lv_btn_create(card);
    lv_obj_set_size(b, 64, 46);
    lv_obj_align(b, LV_ALIGN_TOP_MID, x, y);
    lv_obj_set_style_radius(b, 12, 0);
    lv_obj_set_style_bg_color(b, lv_color_hex(0x0A0A0A), 0);
    lv_obj_set_style_border_color(b, lv_color_hex(theme_primary()), 0);
    lv_obj_set_style_border_width(b, 1, 0);
    lv_obj_t *l = lv_label_create(b);
    lv_label_set_text(l, sym);
    lv_obj_set_style_text_color(l, lv_color_hex(theme_primary()), 0);
    lv_obj_set_style_text_font(l, &lv_font_montserrat_20, 0);
    lv_obj_center(l);
    lv_obj_add_event_cb(b, time_card_step_cb, LV_EVENT_CLICKED,
                        (void *)(intptr_t)(((unit & 0xFF) << 8) | (step & 0xFF)));
}

// ---- v2.10 date steppers ---------------------------------------------------
// Units 2/3/4 = day / month / year, same (unit<<8 | step) encoding the hour and
// minute steppers use.  The day clamps to the length of the month it lands in,
// so 31 Jan -> next month on "Mon +" becomes 28/29 Feb instead of an
// impossible 31 February, and a leap year is handled by the same rule.
static int time_card_days_in(int y, int mo) {
    static const int dm[12] = {31,28,31,30,31,30,31,31,30,31,30,31};
    if (mo < 0 || mo > 11) return 31;
    if (mo == 1) {
        const bool leap = (y % 4 == 0 && y % 100 != 0) || (y % 400 == 0);
        return leap ? 29 : 28;
    }
    return dm[mo];
}

static void time_card_clamp_day() {
    const int dim = time_card_days_in(g_tc_y, g_tc_mo);
    if (g_tc_d > dim) g_tc_d = dim;
    if (g_tc_d < 1)   g_tc_d = 1;
}

static void time_card_date_step_cb(lv_event_t *e) {
    if (millis() - lastSwipeMs < CLICK_AFTER_SWIPE_MS) return;
    int code = (int)(intptr_t)lv_event_get_user_data(e);
    const int unit = (code >> 8) & 0xFF;
    const int step = (int)(int8_t)(code & 0xFF);
    if (unit == 2) {
        g_tc_d += step;
        const int dim = time_card_days_in(g_tc_y, g_tc_mo);
        while (g_tc_d > dim) g_tc_d -= dim;       // 31 -> 1 next month
        while (g_tc_d < 1)   g_tc_d += dim;       // 1 -> last day previous
    } else if (unit == 3) {
        g_tc_mo = (g_tc_mo + step + 12) % 12;
        time_card_clamp_day();
    } else {
        g_tc_y += step;
        if (g_tc_y < 2024) g_tc_y = 2024;
        if (g_tc_y > 2099) g_tc_y = 2099;
        time_card_clamp_day();
    }
    time_card_paint();
    lastTouchMs = millis();
}

static void time_card_mk_small(lv_obj_t *card, const char *sym, int x, int y,
                               int unit, int step) {
    lv_obj_t *b = lv_btn_create(card);
    lv_obj_set_size(b, 104, 34);
    lv_obj_align(b, LV_ALIGN_TOP_MID, x, y);
    lv_obj_set_style_radius(b, 10, 0);
    lv_obj_set_style_bg_color(b, lv_color_hex(0x0A0A0A), 0);
    lv_obj_set_style_border_color(b, lv_color_hex(theme_primary()), 0);
    lv_obj_set_style_border_width(b, 1, 0);
    lv_obj_t *l = lv_label_create(b);
    lv_label_set_text(l, sym);
    lv_obj_set_style_text_color(l, lv_color_hex(theme_primary()), 0);
    lv_obj_set_style_text_font(l, &lv_font_montserrat_16, 0);
    lv_obj_center(l);
    lv_obj_add_event_cb(b, time_card_date_step_cb, LV_EVENT_CLICKED,
                        (void *)(intptr_t)(((unit & 0xFF) << 8) | (step & 0xFF)));
}

// One date column: header, [up], value, [down].
static void time_card_date_col(lv_obj_t *card, const char *hdr, int x, int unit,
                               lv_obj_t **value_out) {
    lv_obj_t *h = lv_label_create(card);
    lv_label_set_text(h, hdr);
    lv_obj_set_width(h, 104);
    lv_obj_set_style_text_align(h, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_style_text_color(h, lv_color_hex(0x888888), 0);
    lv_obj_set_style_text_font(h, &lv_font_montserrat_12, 0);
    lv_obj_align(h, LV_ALIGN_TOP_MID, x, 178);

    time_card_mk_small(card, LV_SYMBOL_UP, x, 200, unit, 1);

    lv_obj_t *v = lv_label_create(card);
    lv_label_set_text(v, "--");
    lv_obj_set_width(v, 104);
    lv_obj_set_style_text_align(v, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_style_text_color(v, lv_color_hex(0xFFFFFF), 0);
    lv_obj_set_style_text_font(v, &lv_font_montserrat_20, 0);
    lv_obj_align(v, LV_ALIGN_TOP_MID, x, 236);
    *value_out = v;

    time_card_mk_small(card, LV_SYMBOL_DOWN, x, 266, unit, -1);
}

static void time_card_close(bool repaint) {
    g_tc_open = false;
    if (g_tc_dim) { lv_obj_del(g_tc_dim); g_tc_dim = nullptr; }
    g_tc_card = g_tc_big = g_tc_note = nullptr;
    g_tc_vd = g_tc_vmo = g_tc_vy = nullptr;   // v2.10: deleted with the card
    if (repaint) {
        update_face_time();
        if (batt_arc) update_battery_screen();
        lv_timer_handler();
    }
}

// %DATE% is "Mmm dd yyyy" ("Oct 22 2026").  Used only when the chip has no
// clock at all: better a firmware-build date the user can correct than 1970,
// which is below TIME_VALID_MIN and would refuse to be saved.
static bool time_card_build_date(struct tm &t) {
    static const char kMon[] = "JanFebMarAprMayJunJulAugSepOctNovDec";
    char mon[4] = {0};
    int  day = 0, year = 0;
    if (sscanf(__DATE__, "%3s %d %d", mon, &day, &year) != 3) return false;
    const char *p = strstr(kMon, mon);
    if (!p || day < 1 || day > 31) return false;
    memset(&t, 0, sizeof(t));
    t.tm_year  = year - 1900;
    t.tm_mon   = (int)((p - kMon) / 3);
    t.tm_mday  = day;
    t.tm_isdst = 0;
    return true;
}

static void time_card_apply() {
    // v2.10: every field comes from the card now, date included.  Nothing is
    // inherited from the running clock, so this works on a watch whose RTC was
    // wiped -- the case the card was built for.
    struct tm t;
    memset(&t, 0, sizeof(t));
    t.tm_year  = g_tc_y - 1900;
    t.tm_mon   = g_tc_mo;
    t.tm_mday  = g_tc_d;
    t.tm_hour  = g_tc_h;
    t.tm_min   = g_tc_m;
    t.tm_sec   = 0;
    t.tm_isdst = 0;

    time_apply_tz(g_tp_gmt);        // mktime() reads the offset out of TZ
    time_t epoch = mktime(&t);      // tm is LOCAL time -> epoch is UTC
    if (epoch < (time_t)TIME_VALID_MIN) {
        USBSerial.println("[time] manual set failed: computed epoch is implausible");
        time_card_close(false);
        return;
    }

    struct timeval tv = { epoch, 0 };
    settimeofday(&tv, nullptr);     // the chip RTC is now set
    g_ntp_synced = true;            // "there is a real clock", whatever its source
    g_tp_valid   = true;
    time_publish("manual set", true);       // NVS, man=1 -> adopted on next boot

    USBSerial.printf("[time] manual set %04d-%02d-%02d %02d:%02d local "
                     "(epoch %ld, gmt %+ld s)\n",
                     g_tc_y, g_tc_mo + 1, g_tc_d, g_tc_h, g_tc_m,
                     (long)epoch, (long)g_tp_gmt);
    time_card_close(true);
}

static void time_card_open() {
    if (g_tc_open || !screens[SCREEN_BATTERY]) return;

    struct tm t;
    memset(&t, 0, sizeof(t));
    g_tc_have_date = (time(nullptr) >= (time_t)TIME_VALID_MIN) && getLocalTime(&t, 5);
    if (!g_tc_have_date && !time_card_build_date(t)) {
        memset(&t, 0, sizeof(t));
        t.tm_year = 2026 - 1900; t.tm_mon = 0; t.tm_mday = 1;   // last resort
    }
    if (g_tc_have_date) { g_tc_h = t.tm_hour; g_tc_m = t.tm_min; }
    else                { g_tc_h = 12;        g_tc_m = 0; }
    g_tc_d  = t.tm_mday;
    g_tc_mo = t.tm_mon;
    g_tc_y  = t.tm_year + 1900;
    time_card_clamp_day();

    g_tc_dim = lv_obj_create(lv_layer_top());
    lv_obj_remove_style_all(g_tc_dim);
    lv_obj_set_size(g_tc_dim, LCD_WIDTH, LCD_HEIGHT);
    lv_obj_set_style_bg_color(g_tc_dim, lv_color_hex(0x000000), 0);
    lv_obj_set_style_bg_opa(g_tc_dim, 180, 0);
    lv_obj_clear_flag(g_tc_dim, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_flag(g_tc_dim, LV_OBJ_FLAG_CLICKABLE);   // the scrim eats stray taps

    g_tc_card = lv_obj_create(g_tc_dim);
    lv_obj_remove_style_all(g_tc_card);
    lv_obj_set_size(g_tc_card, 380, 430);   // v2.10: room for the date row
    lv_obj_center(g_tc_card);
    lv_obj_set_style_bg_color(g_tc_card, lv_color_hex(0x111111), 0);
    lv_obj_set_style_bg_opa(g_tc_card, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(g_tc_card, 24, 0);
    lv_obj_set_style_border_color(g_tc_card, lv_color_hex(theme_primary()), 0);
    lv_obj_set_style_border_width(g_tc_card, 1, 0);
    lv_obj_clear_flag(g_tc_card, LV_OBJ_FLAG_SCROLLABLE);

    lv_obj_t *eb = lv_label_create(g_tc_card);
    lv_label_set_text(eb, "SET TIME");
    lv_obj_set_style_text_color(eb, lv_color_hex(theme_primary()), 0);
    lv_obj_set_style_text_font(eb, &lv_font_montserrat_12, 0);
    lv_obj_align(eb, LV_ALIGN_TOP_MID, 0, 14);

    g_tc_big = lv_label_create(g_tc_card);
    lv_obj_set_style_text_color(g_tc_big, lv_color_hex(0xFFFFFF), 0);
    lv_obj_set_style_text_font(g_tc_big, &lv_font_montserrat_48, 0);
    lv_obj_align(g_tc_big, LV_ALIGN_TOP_MID, 0, 40);

    time_card_mk_step(g_tc_card, LV_SYMBOL_UP,   -120,  44, 0,  1);
    time_card_mk_step(g_tc_card, LV_SYMBOL_DOWN, -120, 100, 0, -1);
    time_card_mk_step(g_tc_card, LV_SYMBOL_UP,    120,  44, 1,  5);
    time_card_mk_step(g_tc_card, LV_SYMBOL_DOWN,  120, 100, 1, -5);

    lv_obj_t *ch = lv_label_create(g_tc_card);
    lv_label_set_text(ch, "HOUR");
    lv_obj_set_style_text_color(ch, lv_color_hex(0x888888), 0);
    lv_obj_set_style_text_font(ch, &lv_font_montserrat_12, 0);
    lv_obj_align(ch, LV_ALIGN_TOP_MID, -120, 154);

    lv_obj_t *cm = lv_label_create(g_tc_card);
    lv_label_set_text(cm, "MIN");
    lv_obj_set_style_text_color(cm, lv_color_hex(0x888888), 0);
    lv_obj_set_style_text_font(cm, &lv_font_montserrat_12, 0);
    lv_obj_align(cm, LV_ALIGN_TOP_MID, 120, 154);

    // v2.10: the date lives in the SAME card as the time.
    time_card_date_col(g_tc_card, "DAY",   -120, 2, &g_tc_vd);
    time_card_date_col(g_tc_card, "MONTH",    0, 3, &g_tc_vmo);
    time_card_date_col(g_tc_card, "YEAR",   120, 4, &g_tc_vy);

    g_tc_note = lv_label_create(g_tc_card);
    lv_label_set_text(g_tc_note, g_tc_have_date
        ? "Date + time save to the RTC and NVS."
        : "No clock yet - set the date and time here.");
    lv_obj_set_style_text_color(g_tc_note, lv_color_hex(0x777777), 0);
    lv_obj_set_style_text_font(g_tc_note, &lv_font_montserrat_12, 0);
    lv_obj_set_style_text_align(g_tc_note, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_width(g_tc_note, 340);
    lv_obj_align(g_tc_note, LV_ALIGN_TOP_MID, 0, 308);

    lv_obj_t *cancel = lv_btn_create(g_tc_card);
    lv_obj_set_size(cancel, 150, 46);
    lv_obj_align(cancel, LV_ALIGN_BOTTOM_LEFT, 20, -18);
    lv_obj_set_style_radius(cancel, 23, 0);
    lv_obj_set_style_bg_color(cancel, lv_color_hex(0x0A0A0A), 0);
    lv_obj_set_style_border_color(cancel, lv_color_hex(0x777777), 0);
    lv_obj_set_style_border_width(cancel, 1, 0);
    lv_obj_add_event_cb(cancel,
        [](lv_event_t *){
            if (millis() - lastSwipeMs < CLICK_AFTER_SWIPE_MS) return;
            time_card_close(true);
        }, LV_EVENT_CLICKED, NULL);
    lv_obj_t *cl = lv_label_create(cancel);
    lv_label_set_text(cl, "Cancel");
    lv_obj_set_style_text_color(cl, lv_color_hex(0xCCCCCC), 0);
    lv_obj_set_style_text_font(cl, &lv_font_montserrat_16, 0);
    lv_obj_center(cl);

    lv_obj_t *save = lv_btn_create(g_tc_card);
    lv_obj_set_size(save, 150, 46);
    lv_obj_align(save, LV_ALIGN_BOTTOM_RIGHT, -20, -18);
    lv_obj_set_style_radius(save, 23, 0);
    lv_obj_set_style_bg_color(save, lv_color_hex(0x0A0A0A), 0);
    lv_obj_set_style_border_color(save, lv_color_hex(0x00FF80), 0);
    lv_obj_set_style_border_width(save, 1, 0);
    lv_obj_add_event_cb(save,
        [](lv_event_t *){
            if (millis() - lastSwipeMs < CLICK_AFTER_SWIPE_MS) return;
            time_card_apply();
        }, LV_EVENT_CLICKED, NULL);
    lv_obj_t *sl = lv_label_create(save);
    lv_label_set_text(sl, "Save");
    lv_obj_set_style_text_color(sl, lv_color_hex(0x00FF80), 0);
    lv_obj_set_style_text_font(sl, &lv_font_montserrat_16, 0);
    lv_obj_center(sl);

    g_tc_open = true;
    lastTouchMs = millis();
    time_card_paint();
    lv_timer_handler();
}

// ============================================================================
//  Screen-off  --  smooth AMOLED brightness fade (v5.8)
//  Using setBrightness instead of displayOff/displayOn because the CO5300
//  sometimes comes back in a flaky state after a DISPOFF/DISPON cycle.
//
//  fade_brightness() ramps the panel in ~12 steps over `dur_ms` and pumps
//  LVGL between each step so any in-flight animation keeps rendering.
//  This is what removes the "snap to black / snap to bright" feel.
// ============================================================================
static void fade_brightness(uint8_t target, uint32_t dur_ms) {
    int from = g_cur_brightness;
    int to   = target;
    if (from == to) return;
    const int steps = 12;
    int step_ms = (int)dur_ms / steps;
    if (step_ms < 1) step_ms = 1;
    for (int i = 1; i <= steps; i++) {
        int b = from + ((to - from) * i) / steps;
        if (b < 0)   b = 0;
        if (b > 255) b = 255;
        static_cast<Arduino_CO5300 *>(gfx)->setBrightness((uint8_t)b);
        g_cur_brightness = (uint8_t)b;
        lv_timer_handler();                 // keep LVGL anims fluid mid-fade
        delay(step_ms);
    }
    static_cast<Arduino_CO5300 *>(gfx)->setBrightness(target);
    g_cur_brightness = target;
}

static void screen_off() {
    if (screenIsOff) return;
    screenIsOff = true;
    // Start the dark phase.  millis() is well past 0 by the time a timeout can
    // fire, so the "0 = no dark phase yet" sentinel in pm_auto_deep() is safe.
    g_pmDarkSince = millis();
    fade_brightness(0, 220);                // smooth ~220 ms ramp to black
    // Clear the sticky touch interrupt flag.  The FT3168 ISR sets this on
    // every TP_INT falling-edge but nothing clears it during normal swipes
    // (that was an intentional v5.2 fix).  If we don't drop it here, the
    // wake check in loop() sees a permanently-true flag and turns the
    // screen back on immediately -- the "5-second flash off" symptom.
    FT3168->IIC_Interrupt_Flag = false;
    sd_sleep("screen off");
}
static void screen_on() {
    if (!screenIsOff) return;
    screenIsOff = false;
    g_pmDarkSince = 0;                      // lit again: the dark phase is over
    // v2.1: back to the lit clock BEFORE anything is painted.  The screen-off
    // policy leaves the SoC at 80 MHz, and the repaint plus 200 ms fade below
    // both run on this core -- a wake that spent them at 80 MHz was the
    // choppiest moment in the whole UI.
#if POWER_SAVE
    if (pm_prof().cpu_active_mhz && getCpuFrequencyMhz() != pm_prof().cpu_active_mhz)
        setCpuFrequencyMhz(pm_prof().cpu_active_mhz);
#endif
    // v6.2: BEFORE we repaint + fade up, force the visible screen to
    // pull the CURRENT wall-clock value off the RTC.  The 1-second tick
    // in loop() only runs once a second, so without this push the user
    // sees the stale pre-sleep frame for up to a full second after wake
    // (which is the "time isn't being updated after sleep" report).
    if (current_screen == SCREEN_FACE) {
        update_face_time();
        update_face_battery();
    } else if (current_screen == SCREEN_BATTERY) {
        update_battery_screen();
    }
    // Repaint first, then fade UP -- otherwise the user sees the stale
    // pre-sleep frame brighten before the new one lands.
    lv_obj_invalidate(lv_scr_act());
    lv_timer_handler();
    // v1.6: restore the user's level, capped by whatever context is active
    // (night, low or critical battery) so a wake never flashes full brightness
    // in the dark and then ramps back down.
    fade_brightness(pm_wake_brightness(), 200);
    lastTouchMs = millis();
    lastWakeMs  = millis();                    // arm the 2 s post-wake grace
    // v2.13d: AFTER the fade, not before -- the panel is already showing the
    // repainted face, so the remount costs wake latency nothing the eye sees.
    sd_wake();
}

// ============================================================================
//  DEEP SLEEP  --  manual "Sleep Now" from the Battery card.
//  Powers down everything except the internal RTC (which keeps the wall
//  clock ticking) and the two wake inputs: BOOT (GPIO0) and the side POWER
//  button (GPIO10).  Either one wakes it.
//  Draw drops to ~150-300 uA (about 50 days on a 400 mAh pack).
// ============================================================================
static void deep_sleep_now() {
    USBSerial.println("[pm] entering deep sleep -- POWER or BOOT wakes");
    // v6.1: snapshot the wall clock so a full power loss while "asleep"
    // (battery yanked, contact lost, etc.) still leaves us with the time.
    time_save_now("entering deep sleep");
    // Quick visual confirmation before we go dark.
    gfx->fillScreen(RGB565_BLACK);
    gfx->setCursor(LCD_WIDTH/2 - 60, LCD_HEIGHT/2);
    gfx->setTextColor(0xFFFF);
    gfx->setTextSize(2);
    gfx->print("sleeping...");
    delay(280);
    fade_brightness(0, 260);                  // graceful fade-out into deep sleep
    // Make sure WiFi + BT are fully off so wake-from-deep-sleep is clean.
    WiFi.disconnect(true, true);
    WiFi.mode(WIFI_OFF);
    btStop();

    // -------------------------------------------------------------------
    // Keep the RTC alive across deep sleep so the wall clock keeps ticking.
    //
    // On Arduino-ESP32 core 3.x (IDF v5.x) the RTC slow/fast memory
    // domains are always retained automatically and the enums for them
    // were removed -- only RTC_PERIPH remains in esp_sleep_pd_config().
    // Pinning RTC_PERIPH ON guarantees the RTC main clock keeps running
    // so getLocalTime() returns the right time on wake without an NTP
    // round-trip.
    // -------------------------------------------------------------------
    esp_sleep_pd_config(ESP_PD_DOMAIN_RTC_PERIPH, ESP_PD_OPTION_ON);

    // BOOT (GPIO0) and the side POWER button (GPIO10, the AXP2101 IRQ line)
    // are both RTC-capable on the S3, so both can wake us -- that is the whole
    // point of PWR_WAKE_PIN.  Clear the PMU latch first: an IRQ still asserted
    // at this moment would be a LOW line in the mask, and the watch would wake
    // itself the instant it slept instead of when the button was pressed.
    if (g_has_pmu) { g_pmu.getIrqStatus(); g_pmu.clearIrqStatus(); }
    esp_sleep_enable_ext1_wakeup(wake_mask(), ESP_EXT1_WAKEUP_ANY_LOW);
    esp_deep_sleep_start();   // never returns
}

// ============================================================================
//  v1.6 POWER MANAGER  --  state machine, brightness, CPU, battery policy,
//                          profiles, night mode, diagnostics
//  ----------------------------------------------------------------------------
//  Everything here runs from loop() and is non-blocking except the existing
//  fade helpers it reuses.  No new task, timer or polling loop is created.
// ============================================================================

static const char *pm_state_name(PmState s) {
    switch (s) {
        case PM_ACTIVE:     return "ACTIVE";
        case PM_IDLE:       return "IDLE";
        case PM_NIGHT:      return "NIGHT";
        case PM_CHARGING:   return "CHARGING";
        case PM_LOW_BATT:   return "LOW_BATT";
        case PM_CRITICAL:   return "CRITICAL";
        case PM_SCREEN_OFF: return "SCREEN_OFF";
        default:            return "?";
    }
}

static const PmProfileDef &pm_prof() {
    if (g_pmProfileIdx >= PMP_COUNT) g_pmProfileIdx = PMP_BALANCED;
    return kPmProfiles[g_pmProfileIdx];
}
static int pm_profile_index() { return (int)g_pmProfileIdx; }

static int pm_timeout_index() {
    int best = 1;                       // 15 s default
    int bestDelta = 0x7FFFFFFF;
    for (int i = 0; i < PM_TIMEOUT_CHOICES; i++) {
        int d = abs((int)kPmTimeouts[i] - (int)g_pmTimeoutMs);
        if (d < bestDelta) { bestDelta = d; best = i; }
    }
    return best;
}

static void pm_set_timeout_ms(uint16_t ms, bool persist) {
    int best = 1;
    int bestDelta = 0x7FFFFFFF;
    for (int i = 0; i < PM_TIMEOUT_CHOICES; i++) {
        int d = abs((int)kPmTimeouts[i] - (int)ms);
        if (d < bestDelta) { bestDelta = d; best = i; }
    }
    g_pmTimeoutMs = kPmTimeouts[best];
    if (persist) {
        g_prefs.begin("pwr", false);
        g_prefs.putUShort("toff", g_pmTimeoutMs);
        g_prefs.end();
    }
}

// ---- persistence -----------------------------------------------------------
static void pm_save() {
    g_prefs.begin("pwr", false);
    g_prefs.putUChar("prof",    g_pmProfileIdx);
    g_prefs.putBool("night",    g_pmNightManual);
    g_prefs.putBool("nsched",   g_pmNightSched);
    g_prefs.putUShort("toff",   g_pmTimeoutMs);
    g_prefs.putBool("deep",     g_pmDeepOn);
    g_prefs.end();
}

static void pm_load() {
    g_prefs.begin("pwr", true);
    int  prof  = (int)g_prefs.getUChar("prof", PMP_BALANCED);
    bool night = g_prefs.getBool("night",  false);
    bool sched = g_prefs.getBool("nsched", true);
    bool deep  = g_prefs.getBool("deep",   true);
    int  toff  = (int)g_prefs.getUShort("toff", 15000);
    g_prefs.end();
    if (prof < 0 || prof >= PMP_COUNT) prof = PMP_BALANCED;
    g_pmProfileIdx  = (uint8_t)prof;
    g_pmNightManual = night;
    g_pmNightSched  = sched;
    g_pmDeepOn      = deep;
    pm_set_timeout_ms((uint16_t)toff, false);
}

// ---- night mode ------------------------------------------------------------
// The RTC is read with a zero timeout: on a watch with no sync this returns
// false immediately instead of blocking, and the schedule simply stays off.
static bool pm_clock_hour(int *hour) {
    if (!g_ntp_synced && !g_tp_valid) return false;   // no trustworthy wall clock
    struct tm t;
    if (!getLocalTime(&t, 0)) return false;
    if (t.tm_hour < 0 || t.tm_hour > 23) return false;
    *hour = t.tm_hour;
    return true;
}

static bool pm_night_scheduled() {
    if (!g_pmNightSched) return false;
    int h = 0;
    if (!pm_clock_hour(&h)) return false;
    if (PM_NIGHT_START_HOUR <= PM_NIGHT_END_HOUR)          // same-day window
        return (h >= PM_NIGHT_START_HOUR && h < PM_NIGHT_END_HOUR);
    return (h >= PM_NIGHT_START_HOUR || h < PM_NIGHT_END_HOUR);   // wraps midnight
}

static bool pm_night_active() {
    return g_pmNightManual || pm_night_scheduled();
}

// The level a wake fades up to.  Waking at night or on a flat pack must not
// flash the full user level and then dim it again, so screen_on() asks for
// this instead of g_brightness_target.  The user's own level is still the
// ceiling -- a watch dimmed to 60 wakes at 60, never brighter.
static uint8_t pm_wake_brightness() {
    uint8_t t   = g_brightness_target;
    uint8_t cap = 255;
    if (g_pmBattLatch == 2)      cap = 20;
    else if (g_pmBattLatch == 1) cap = pm_prof().low_bright;
    else if (pm_night_active())  cap = pm_prof().night_bright;
    return (t < cap) ? t : cap;
}

// ---- quiet face ------------------------------------------------------------
// v1.8: a dim state draws the clock on black instead of the wallpaper.  On an
// AMOLED every lit pixel is current, so at the same brightness a full-screen
// photo costs several times what a few glyphs do -- and black pixels cost
// nothing at all.  The user's wallpaper is untouched: this only decides
// whether it is drawn, and refresh_wallpaper() owns that decision.
//
// Never runs while the panel is dark -- there is nothing to save on a black
// screen, and toggling would force a repaint during the fade out.
static void pm_face_quiet(bool quiet) {
#if !PM_QUIET_FACE
    quiet = false;                               // PM_QUIET_FACE 0 keeps the wallpaper
#endif
    if (quiet == g_pmQuietFace) return;
    g_pmQuietFace = quiet;
    if (!face_bg_img) return;                    // face not built yet
    if (quiet) {
        lv_obj_add_flag(face_bg_img, LV_OBJ_FLAG_HIDDEN);
        if (face_bg_fill) lv_obj_add_flag(face_bg_fill, LV_OBJ_FLAG_HIDDEN);
        return;
    }
    if (g_pmWpDirty) {                           // wallpaper changed while dim
        g_pmWpDirty = false;
        refresh_wallpaper();
        return;
    }
    if (g_photo_count) {                         // reuse the loaded image
        lv_obj_clear_flag(face_bg_img, LV_OBJ_FLAG_HIDDEN);
        if (face_bg_fill) lv_obj_add_flag(face_bg_fill, LV_OBJ_FLAG_HIDDEN);
    } else if (face_bg_fill) {
        lv_obj_clear_flag(face_bg_fill, LV_OBJ_FLAG_HIDDEN);
    }
}

static void pm_face_policy() {
    if (screenIsOff) return;
    bool quiet = (g_pmState == PM_IDLE    || g_pmState == PM_NIGHT ||
                  g_pmState == PM_LOW_BATT || g_pmState == PM_CRITICAL);
    pm_face_quiet(quiet);
}

// ---- display ---------------------------------------------------------------
static uint8_t pm_effective_brightness() {
    uint8_t tgt = g_brightness_target;
    uint8_t cap = 255;
    switch (g_pmState) {
        case PM_SCREEN_OFF: cap = 0;                              break;
        case PM_CRITICAL:   cap = 20;                             break;
        case PM_LOW_BATT:   cap = pm_prof().low_bright;           break;
        case PM_NIGHT:      cap = pm_prof().night_bright;         break;
        case PM_IDLE:       cap = pm_prof().idle_bright;          break;
        default:            cap = 255;                            break;
    }
    return (tgt < cap) ? tgt : cap;
}

// Gradual, non-blocking ramp.  Dimming steps are larger than brightening ones
// so the panel settles quickly when you stop touching it, but a wake still
// reads as a fade rather than a flash.  Never touches g_brightness_target, so
// the user's slider level survives every state change.
static void pm_brightness_step(uint32_t now) {
    if (screenIsOff) return;
    uint8_t want = pm_effective_brightness();
    if (g_cur_brightness == want) return;
    if ((int32_t)(now - g_pmRampNext) < 0) return;
    g_pmRampNext = now + PM_RAMP_INTERVAL_MS;

    bool up  = (want > g_cur_brightness);
    int  step = up ? 12 : 8;
    int  v    = (int)g_cur_brightness + (up ? step : -step);
    if (up  && v > (int)want) v = (int)want;
    if (!up && v < (int)want) v = (int)want;
    if (v < 0)   v = 0;
    if (v > 255) v = 255;

    static_cast<Arduino_CO5300 *>(gfx)->setBrightness((uint8_t)v);
    g_cur_brightness = (uint8_t)v;
}

// ---- CPU -------------------------------------------------------------------
static uint16_t pm_cpu_for_state() {
    switch (g_pmState) {
        case PM_SCREEN_OFF: return pm_prof().cpu_off_mhz;
        case PM_IDLE:       return pm_prof().cpu_idle_mhz;
        default:            return pm_prof().cpu_active_mhz;
    }
}

// A running command may copy an app from the card into OTA (which already
// sets 240 MHz itself) or hold a WiFi round-trip; changing the clock in the
// middle of either is the one thing that can break them.
static bool pm_cpu_busy(uint32_t now) {
    if (screen_held(now)) return true;
    if (g_wifi_scan_busy) return true;
    if (g_pmMicBusy) return true;      // ESP-SR bring-up is running at 240
    return false;
}

static void pm_apply_cpu(uint32_t now) {
#if POWER_SAVE
    if (pm_cpu_busy(now)) return;
    uint16_t want = pm_cpu_for_state();
    if (!want) return;
    if (getCpuFrequencyMhz() == want) return;
    setCpuFrequencyMhz(want);
#endif
}

// Restores the clock for the CURRENT state.  Used where the old code hard-coded
// CPU_FREQ_IDLE_MHZ on the way out of a temporary boost (PTT bring-up).
static void pm_restore_cpu() {
#if POWER_SAVE
    uint16_t want = pm_cpu_for_state();
    if (want && getCpuFrequencyMhz() != want) setCpuFrequencyMhz(want);
#endif
}

// ---- notices ---------------------------------------------------------------
static lv_obj_t *g_pmNotice = nullptr;
static uint32_t  g_pmNoticeUntil = 0;

static void pm_notice(const char *msg, uint32_t hold_ms) {
    if (!g_pmNotice) {
        g_pmNotice = lv_label_create(lv_layer_top());
        lv_obj_set_style_bg_color(g_pmNotice, lv_color_hex(0x000000), 0);
        lv_obj_set_style_bg_opa(g_pmNotice, 220, 0);
        lv_obj_set_style_radius(g_pmNotice, 14, 0);
        lv_obj_set_style_pad_hor(g_pmNotice, 14, 0);
        lv_obj_set_style_pad_ver(g_pmNotice, 8, 0);
        lv_obj_set_style_border_color(g_pmNotice, lv_color_hex(theme_accent()), 0);
        lv_obj_set_style_border_width(g_pmNotice, 1, 0);
        lv_obj_set_style_text_color(g_pmNotice, lv_color_hex(0xFFFFFF), 0);
        lv_obj_set_style_text_font(g_pmNotice, &lv_font_montserrat_14, 0);
        lv_obj_clear_flag(g_pmNotice, LV_OBJ_FLAG_SCROLLABLE);
        lv_obj_clear_flag(g_pmNotice, LV_OBJ_FLAG_CLICKABLE);
    }
    lv_label_set_text(g_pmNotice, msg);
    lv_obj_clear_flag(g_pmNotice, LV_OBJ_FLAG_HIDDEN);
    lv_obj_align(g_pmNotice, LV_ALIGN_BOTTOM_MID, 0, -44);
    g_pmNoticeUntil = millis() + hold_ms;
}

static void pm_alert(const char *msg, bool wake) {
    if (screenIsOff) {
        if (!wake) {                // a dark panel is not worth lighting for a notice
            USBSerial.printf("[pm] notice (screen off): %s\n", msg);
            return;
        }
        screen_on();                // a threshold crossing is worth one wake
    }
    pm_notice(msg, PM_NOTICE_MS + 1200);
}

static void pm_notice_service(uint32_t now) {
    if (!g_pmNotice || !g_pmNoticeUntil) return;
    if ((int32_t)(now - g_pmNoticeUntil) < 0) return;
    lv_obj_add_flag(g_pmNotice, LV_OBJ_FLAG_HIDDEN);
    g_pmNoticeUntil = 0;
}

// ---- battery ---------------------------------------------------------------
// Attribute the charge that left the pack since the last reading to the state
// that was running during it.  Callers guarantee that only one state elapsed
// (pm_note_battery() is invoked from pm_enter() before the new state is set),
// so no proportional split is needed anywhere in here.
static void pm_energy_note(uint32_t now) {
    if (!g_has_pmu) return;
    if (g_batt_pct < 0 || g_batt_pct > 100) return;

    // While charging the pack is filling, so a delta is not drain.  Drop the
    // baseline and start again from the next reading on battery.
    if (g_charging) { g_pmEnLastPct = -1; return; }

    int pct = (int)g_batt_pct;
    if (g_pmEnLastPct < 0) {                       // first reading, or after a charge
        g_pmEnLastPct = pct;
        g_pmEnLastMs  = now;
        return;
    }

    uint32_t dt   = (uint32_t)(now - g_pmEnLastMs);
    int      dpct = g_pmEnLastPct - pct;           // positive == consumed

    if (dpct < 0 || dpct > PM_ENERGY_MAX_DPCT) {   // nonsense reading: resync, don't smear
        g_pmEnLastPct = pct;
        g_pmEnLastMs  = now;
        g_pmEnDropped++;
        return;
    }

    // Under 1 % the PMIC cannot tell us anything: 1 % of a 400 mAh pack is
    // 4 mAh, which is ~25 s of ACTIVE.  Short windows simply carry nothing and
    // the charge shows up in the next one -- the total telescopes, so no energy
    // is invented and none is lost.
    if (dpct == 0 || dt < 1000UL) {
        g_pmEnLastPct = pct;
        g_pmEnLastMs  = now;
        return;
    }

    float mah = (float)dpct * (float)BATT_CAPACITY_MAH / 100.0f;
    if (g_pmState < PM_STATE_COUNT) {
        g_pmEnMah[g_pmState]    += mah;
        g_pmEnMeasMs[g_pmState] += dt;
    }
    g_pmEnTotalMah += mah;
    g_pmEnSamples++;
    g_pmEnLastPct = pct;
    g_pmEnLastMs  = now;
}

static bool pm_batt_fresh(uint32_t now) {
    if (!g_has_pmu || !g_pmBattSampleMs) return false;
    return (now - g_pmBattSampleMs) < 60000UL;
}

static void pm_note_battery(uint32_t now) {
    if (!g_has_pmu) return;
    if (g_batt_pct < 0 || g_batt_pct > 100) return;    // keep the last valid stamp
    g_pmBattSampleMs = now;
    pm_energy_note(now);                               // v1.7: measured drain ledger
}

// Thresholds are latched with hysteresis so a pack that sags under AMOLED
// load cannot flip the watch between LOW and normal every few seconds.
static void pm_batt_policy(uint32_t now) {
    static uint32_t lastSample = 0;
    if (!pm_batt_fresh(now)) return;
    if (g_pmBattSampleMs == lastSample) return;        // no new reading yet
    lastSample = g_pmBattSampleMs;

    if (g_charging) {
        if (g_pmBattLatch) USBSerial.println("[pm] charging - battery limits cleared");
        g_pmBattLatch  = 0;
        g_pmOffStreak  = 0;
        return;
    }

    int pct = g_batt_pct;
    uint8_t before = g_pmBattLatch;
    if (pct <= PM_BATT_CRIT_PCT) {
        g_pmBattLatch = 2;
    } else if (g_pmBattLatch == 2) {
        if (pct > PM_BATT_CRIT_PCT + PM_BATT_HYST) g_pmBattLatch = 1;
    } else if (pct <= PM_BATT_LOW_PCT) {
        g_pmBattLatch = 1;
    } else if (g_pmBattLatch == 1 && pct > PM_BATT_LOW_PCT + PM_BATT_HYST) {
        g_pmBattLatch = 0;
    }

    if (g_pmBattLatch != before) {
        char b[48];
        if (g_pmBattLatch == 2) {
            snprintf(b, sizeof(b), "Battery %d%% - charge now", pct);
            pm_alert(b, true);          // 7 % is worth one wake
        } else if (g_pmBattLatch == 1) {
            snprintf(b, sizeof(b), "Battery %d%% - power saver", pct);
            pm_alert(b, false);         // 20 % can wait for the next glance
        } else if (!screenIsOff) {
            pm_notice("Battery OK - limits cleared", PM_NOTICE_MS);
        }
    }

    // Cell protection: two readings at or below PM_BATT_OFF_PCT, at least
    // PM_BATT_OFF_SETTLE_MS apart.  Never repeats, never fights a charger.
    if (pct <= PM_BATT_OFF_PCT) {
        if (!g_pmOffStreak) {
            g_pmOffStreak  = 1;
            g_pmOffFirstMs = now;
        } else if (g_pmOffStreak < 255) {
            g_pmOffStreak++;
        }
        if (!g_pmOffDone && g_pmOffStreak >= PM_BATT_OFF_CONFIRMS &&
            (uint32_t)(now - g_pmOffFirstMs) >= PM_BATT_OFF_SETTLE_MS &&
            !screen_held(now)) {          // never cut an app copy in half
            g_pmOffDone = true;
            USBSerial.printf("[pm] %d%% confirmed twice - protecting the cell\n", pct);
            pm_alert("Battery empty - sleeping", true);
            time_save_now("battery critical");
            delay(400);                        // let the notice paint
            deep_sleep_now();                  // saves the clock again, then sleeps
        }
    } else {
        g_pmOffStreak = 0;
    }
}

// ---- states ----------------------------------------------------------------
// The user's timeout is a ceiling, not a floor.  On a low pack the watch keeps
// the panel lit for at most PM_LOW_HOLD_MS (8 s) and at critical for
// PM_CRIT_HOLD_MS (5 s), whatever the Settings slider says -- a 60 s hold at
// 7 % is how a watch dies mid-evening.  Charging clears the latch, so this
// never fights a user who is plugged in.
static uint32_t pm_hold_ms() {
    uint32_t hold = g_pmTimeoutMs;
    if (g_pmBattLatch == 2) {
        if (hold > PM_CRIT_HOLD_MS) hold = PM_CRIT_HOLD_MS;
    } else if (g_pmBattLatch == 1) {
        if (hold > PM_LOW_HOLD_MS) hold = PM_LOW_HOLD_MS;
    }
    return hold;
}

// ---- auto deep sleep (v2.0) ------------------------------------------------
// The dark phase is two-stage, and the split is what makes the watch usable:
//
//   0 .. limit      LIGHT SLEEP.  The panel is dark, the SoC wakes every
//                   LIGHT_SLEEP_POLL_MS to watch TP_INT, so a tap puts the
//                   same interface back on screen instantly -- no boot, no
//                   splash, no lost screen, nothing re-initialised.
//   limit ..        DEEP SLEEP.  ~0.2 mA where light sleep still costs ~3 mA,
//                   at the price of a full reboot to answer, because only
//                   BOOT can wake it (TP_INT is GPIO38, not an RTC pad, so
//                   ext1 cannot see the touch controller and no code here
//                   changes that).
//
// The clock for that is g_pmDarkSince -- the moment the panel went dark -- and
// not the touch timer.  That distinction is the whole fix: "dark for ten
// minutes" is the promise made in Settings, and it has to survive a wake that
// was not a touch (a battery alert, a voice command holding the screen, the
// PWR button).  Any screen_on() zeroes it, so the ten minutes start over.
static void pm_auto_deep(uint32_t now) {
    if (!g_pmDeepOn) return;
    uint32_t limit = pm_prof().deep_after_ms;
    if (!limit) return;                        // this profile never auto-sleeps
    if (!g_pmReady || !screenIsOff) return;    // a lit panel is not idle
    if (!g_pmDarkSince) return;                // no dark phase has started yet
    // Signed: screen_off() stamps g_pmDarkSince from millis() a fraction AFTER
    // the `now` this pass was handed, so the unsigned form wrapped to ~49 days
    // and every screen-off crossed straight into deep sleep. That is why the tap
    // window never existed and the watch only ever came back with a full boot.
    if ((int32_t)(now - g_pmDarkSince) < (int32_t)limit) return;
    if (g_charging) return;                    // pointless, and hides the charge
    // On USB with the pack full the AXP2101 reports "not charging", so ask the
    // PMIC directly: a docked watch must not reboot itself every ten minutes.
    // One extra register read, only at the moment of the decision.
    if (g_has_pmu && g_pmu.isVbusIn()) return;
    if (pm_cpu_busy(now)) return;              // app copy, scan or mic bring-up
    if (g_pmVoiceArmed) return;                // the wake word would die with us

    USBSerial.printf("[pm] dark %lu min on %s -> deep sleep (POWER/BOOT wakes)\n",
                     (unsigned long)((now - g_pmDarkSince) / 60000UL), pm_prof().name);
    deep_sleep_now();                          // saves the clock, never returns
}

static PmState pm_desired_state(uint32_t now) {
    if (screenIsOff) return PM_SCREEN_OFF;

    bool charging = (g_has_pmu && g_charging);
    if (!charging && g_pmBattLatch == 2) return PM_CRITICAL;
    if (!charging && g_pmBattLatch == 1) return PM_LOW_BATT;
    // A command that holds the screen (voice phrase, app copy, update screen)
    // gets readable brightness even at night or when dimmed; releasing the
    // hold drops straight back into the profile.
    if (screen_held(now))                return PM_ACTIVE;
    if (pm_night_active())               return PM_NIGHT;
    if (charging)                        return PM_CHARGING;
    // No auto-dim: a lit panel keeps the user's brightness until the timeout
    // takes it to black.
    return PM_ACTIVE;
}

static void pm_enter(PmState s, uint32_t now) {
    if (s == g_pmState) return;

    // Close the energy window here, while g_pmState still names the outgoing
    // state.  One I2C read per transition is what lets every sample be
    // attributed to a single mode instead of a blend of two.
    if (g_has_pmu) {
        pmu_refresh();
        pm_note_battery(now);
    }

    PmState prev = g_pmState;
    if (g_pmStateSince) g_pmStateMs[prev] += (uint32_t)(now - g_pmStateSince);
    g_pmState      = s;
    g_pmStateSince = now;
    g_pmTransitions++;
    pm_apply_cpu(now);
    pm_face_policy();               // wallpaper only in the bright states

    // One line per transition, at most one per second, so an idle dim / wake
    // pair cannot flood the monitor at 80 MHz.
    static uint32_t lastPrint = 0;
    if ((uint32_t)(now - lastPrint) >= 1000) {
        lastPrint = now;
        USBSerial.printf("[pm] %s -> %s  cpu=%u MHz  bright=%u  batt=%d%%%s\n",
                         pm_state_name(prev), pm_state_name(s),
                         (unsigned)getCpuFrequencyMhz(),
                         (unsigned)pm_effective_brightness(),
                         (g_has_pmu ? g_batt_pct : -1),
                         (g_has_pmu && g_charging) ? " chg" : "");
    }
}

static void pm_service(uint32_t now) {
    if (!g_pmReady) return;

    // Same two keep-alive signals the pre-PM loop used: a finger on the panel,
    // the post-wake grace, and a command holding the screen.  Nothing else is
    // allowed to count as activity.
    bool in_wake_grace = (int32_t)(now - lastWakeMs) < (int32_t)WAKE_GRACE_MS;
    if (touchActive || in_wake_grace || screen_held(now)) lastTouchMs = now;

    if (screenIsOff && digitalRead(TP_INT) == LOW) {
        lastTouchMs = now;
        screen_on();                    // stamps lastWakeMs -> grace window
    }

    pm_batt_policy(now);

    // Signed for the same reason: screen_on() and pm_alert() stamp lastTouchMs
    // from millis(), which can be a few ms ahead of the `now` this pass carries.
    // Unsigned, that wrapped and fired screen_off() inside the very call that lit
    // the panel -- the "wake, then black a moment later" report.
    if (!screenIsOff && (int32_t)(now - lastTouchMs) >= (int32_t)pm_hold_ms()) {
        screen_off();                   // fades, clears the touch IRQ latch
        pm_enter(PM_SCREEN_OFF, now);
    } else {
        PmState want = pm_desired_state(now);
        if (want != g_pmState) pm_enter(want, now);
    }

    pm_brightness_step(now);
    pm_notice_service(now);
    pm_log(now);
    pm_auto_deep(now);              // last: everything above may have woken us
}

static void pm_activity(const char *why) {
    lastTouchMs = millis();
    USBSerial.printf("[pm] activity: %s\n", why ? why : "?");
}

static bool pm_wifi_allowed() {
    if (!g_wifi_toggle) return false;
    if (screenIsOff)    return false;
    if (!pm_prof().wifi_ok) return false;
    if (g_pmBattLatch >= 1 && !g_charging) return false;    // radio is optional
    if (screen_held(millis())) return false;
    return true;
}

// ---- diagnostics -----------------------------------------------------------
static uint32_t pm_dwell_ms(PmState s, uint32_t now) {
    uint32_t t = g_pmStateMs[s];
    if (s == g_pmState && g_pmStateSince) t += (uint32_t)(now - g_pmStateSince);
    return t;
}

// Measured mA for a state, or -1 when no window has landed in it yet.
static float pm_energy_ma(PmState s) {
    if (s >= PM_STATE_COUNT) return -1.0f;
    if (g_pmEnMeasMs[s] < 1000UL) return -1.0f;
    return g_pmEnMah[s] * 3600000.0f / (float)g_pmEnMeasMs[s];
}

// The per-mode table, from the pack itself.  One row per state that has been
// entered, plus the share of everything measured so far.
static void pm_energy_dump() {
    if (!g_has_pmu) {
        USBSerial.println("[pm] energy: no PMU on this board - nothing to measure");
        return;
    }
    if (!g_pmEnSamples) {
        USBSerial.println("[pm] energy: no drain measured yet (needs one full % step)");
        return;
    }

    float sum = 0.0f;
    for (int i = 0; i < PM_STATE_COUNT; i++) sum += g_pmEnMah[i];

    USBSerial.printf("[pm] energy: %lu windows, %.1f mAh measured, capacity %u mAh\n",
                     (unsigned long)g_pmEnSamples, sum, (unsigned)BATT_CAPACITY_MAH);

    uint32_t now = millis();
    for (int i = 0; i < PM_STATE_COUNT; i++) {
        uint32_t dwell = pm_dwell_ms((PmState)i, now);
        if (!dwell && !g_pmEnMah[i]) continue;
        float ma    = pm_energy_ma((PmState)i);
        float share = (sum > 0.0f) ? g_pmEnMah[i] * 100.0f / sum : 0.0f;
        if (ma < 0.0f) {
            USBSerial.printf("[pm]   %-11s %6.2fh %8.1fmAh      - %4.0f%%\n",
                             pm_state_name((PmState)i),
                             (float)dwell / 3600000.0f, g_pmEnMah[i], share);
        } else {
            USBSerial.printf("[pm]   %-11s %6.2fh %8.1fmAh %5.0fmA %4.0f%%\n",
                             pm_state_name((PmState)i),
                             (float)dwell / 3600000.0f, g_pmEnMah[i], ma, share);
        }
    }
    if (g_pmEnDropped) {
        USBSerial.printf("[pm]   %lu readings discarded as invalid\n",
                         (unsigned long)g_pmEnDropped);
    }
}

static void pm_log(uint32_t now) {
    if (!g_pmLogNext) { g_pmLogNext = now + PM_LOG_INTERVAL_MS; return; }
    if ((int32_t)(now - g_pmLogNext) < 0) return;
    g_pmLogNext = now + PM_LOG_INTERVAL_MS;

    uint32_t up = now - g_pmBootMs;
    USBSerial.printf("[pm] %s  batt=%d%% %dmV%s  cpu=%u MHz  bright=%u/%u  "
                     "awake=%lus off=%lus  xitions=%lu  heap=%uK\n",
                     pm_state_name(g_pmState),
                     g_has_pmu ? g_batt_pct : -1, g_batt_mv,
                     (g_has_pmu && g_charging) ? " chg" : "",
                     (unsigned)getCpuFrequencyMhz(),
                     (unsigned)g_cur_brightness, (unsigned)g_brightness_target,
                     (unsigned long)(pm_dwell_ms(PM_ACTIVE, now) / 1000UL),
                     (unsigned long)(pm_dwell_ms(PM_SCREEN_OFF, now) / 1000UL),
                     (unsigned long)g_pmTransitions,
                     (unsigned)(ESP.getFreeHeap() / 1024));
    if (up > 60000UL && g_has_pmu && g_batt_pct >= 0 && g_pmPctAtBoot) {
        int drop = (int)g_pmPctAtBoot - g_batt_pct;
        if (drop > 0) {
            USBSerial.printf("[pm] %d%% used in %lu min  (~%.2f %%/h)\n",
                             drop, (unsigned long)(up / 60000UL),
                             (float)drop * 3600000.0f / (float)up);
        }
    }

    // v1.7: the measured per-mode table, every 30 min.
    if (!g_pmEnDumpNext) {
        g_pmEnDumpNext = now + PM_ENERGY_DUMP_MS;
    } else if ((int32_t)(now - g_pmEnDumpNext) >= 0) {
        g_pmEnDumpNext = now + PM_ENERGY_DUMP_MS;
        pm_energy_dump();
    }
}

// ---- startup ---------------------------------------------------------------
static void pm_init() {
    g_pmBootMs      = millis();
    g_pmState       = PM_ACTIVE;
    g_pmStateSince  = g_pmBootMs;
    g_pmTransitions = 0;
    for (int i = 0; i < PM_STATE_COUNT; i++) {
        g_pmStateMs[i]  = 0;
        g_pmEnMah[i]    = 0.0f;
        g_pmEnMeasMs[i] = 0;
    }
    g_pmEnTotalMah = 0.0f;
    g_pmEnLastPct  = -1;
    g_pmEnLastMs   = 0;
    g_pmEnSamples  = 0;
    g_pmEnDropped  = 0;
    g_pmEnDumpNext = 0;
    g_pmPctAtBoot  = (g_has_pmu && g_batt_pct >= 0) ? (uint8_t)g_batt_pct : 0;
    g_pmBattLatch  = 0;
    g_pmOffStreak  = 0;
    g_pmOffDone    = false;
    g_pmNoticeUntil = 0;
    // A boot that starts with the panel already dark (a woke-from-sleep path
    // that came up black) begins its dark phase now; a lit boot begins it in
    // screen_off(), so the ten minutes are always measured from real darkness.
    g_pmDarkSince  = screenIsOff ? (g_pmBootMs ? g_pmBootMs : 1) : 0;
    if (g_has_pmu) pm_note_battery(g_pmBootMs);
    g_pmReady = true;

    pm_apply_cpu(g_pmBootMs);
    USBSerial.printf("[pm] profile %s | timeout %us | no auto-dim | night %s%s\n",
                     pm_prof().name, (unsigned)(g_pmTimeoutMs / 1000),
                     g_pmNightManual ? "manual" : "off",
                     (g_pmNightSched && !g_pmNightManual) ? " + schedule" : "");
    USBSerial.printf("[pm] cpu %u MHz  brightness %u/%u  batt %d%%%s\n",
                     (unsigned)getCpuFrequencyMhz(),
                     (unsigned)g_cur_brightness, (unsigned)g_brightness_target,
                     g_has_pmu ? g_batt_pct : -1,
                     (g_has_pmu && g_charging) ? " (charging)" : "");
    uint32_t dpark = g_pmDeepOn ? pm_prof().deep_after_ms : 0;
    if (dpark)
        USBSerial.printf("[pm] dark phase: tap wakes for %lu min, then deep sleep (POWER/BOOT wakes)\n",
                         (unsigned long)(dpark / 60000UL));
    else
        USBSerial.println("[pm] dark phase: light sleep only - never parks in deep sleep");
}

// ---- Settings rows ---------------------------------------------------------
static void cards_on_power_profile_cb(lv_event_t *e) {
    if (millis() - lastSwipeMs < CLICK_AFTER_SWIPE_MS) return;
    int sel = lv_dropdown_get_selected(lv_event_get_target(e));
    if (sel < 0 || sel >= PMP_COUNT) return;
    if (sel == (int)g_pmProfileIdx) return;
    g_pmProfileIdx = (uint8_t)sel;
    pm_save();
    USBSerial.printf("[pm] profile -> %s\n", kPmProfiles[sel].name);
    pm_apply_cpu(millis());                 // idle clock may change with the profile
}

static void cards_on_timeout_cb(lv_event_t *e) {
    if (millis() - lastSwipeMs < CLICK_AFTER_SWIPE_MS) return;
    int sel = lv_dropdown_get_selected(lv_event_get_target(e));
    if (sel < 0 || sel >= PM_TIMEOUT_CHOICES) return;
    pm_set_timeout_ms(kPmTimeouts[sel], true);
    USBSerial.printf("[pm] screen timeout -> %us\n", (unsigned)(g_pmTimeoutMs / 1000));
}

static void cards_on_night_cb(lv_event_t *e) {
    if (millis() - lastSwipeMs < CLICK_AFTER_SWIPE_MS) return;
    g_pmNightManual = lv_obj_has_state(lv_event_get_target(e), LV_STATE_CHECKED);
    pm_save();
    USBSerial.printf("[pm] night mode %s\n", g_pmNightManual ? "on" : "off");
}

static void cards_on_night_sched_cb(lv_event_t *e) {
    if (millis() - lastSwipeMs < CLICK_AFTER_SWIPE_MS) return;
    g_pmNightSched = lv_obj_has_state(lv_event_get_target(e), LV_STATE_CHECKED);
    pm_save();
    USBSerial.printf("[pm] night schedule %s\n", g_pmNightSched ? "on" : "off");
}

static void cards_on_deep_cb(lv_event_t *e) {
    if (millis() - lastSwipeMs < CLICK_AFTER_SWIPE_MS) return;
    g_pmDeepOn = lv_obj_has_state(lv_event_get_target(e), LV_STATE_CHECKED);
    pm_save();
    USBSerial.printf("[pm] auto deep sleep %s\n", g_pmDeepOn ? "on" : "off");
}

// ============================================================================
//  v7.0 ADDITIONS  --  persistence, screen rebuild, coverflow/grid apps,
//                      card-based Settings, factory reset, dev info,
//                      loader carousel ring.
// ============================================================================

// ---- Theme + launcher-style NVS persistence -------------------------------
static void theme_load_from_nvs() {
    Preferences p;
    p.begin("wctheme", true);
    int idx = p.getInt("idx", 0);
    p.end();
    if (idx < 0 || idx >= kThemeCount) idx = 0;
    g_theme_idx = idx;
    USBSerial.printf("[theme] loaded idx=%d (%s)\n", idx, theme_name_at(idx));
}
static void theme_save(int idx) {
    if (idx < 0 || idx >= kThemeCount) return;
    g_theme_idx = idx;
    Preferences p;
    p.begin("wctheme", false);
    p.putInt("idx", idx);
    p.end();
}
static void launcher_style_load_from_nvs() {
    g_prefs.begin("dcw", true);
    uint32_t v = g_prefs.getUInt("lstyle", LS_PILL);
    g_prefs.end();
    if (v > LS_GRID) v = LS_PILL;
    g_launcher_style = (LauncherStyle)v;
    USBSerial.printf("[style] loaded=%u\n", (unsigned)v);
}
static void launcher_style_save() {
    g_prefs.begin("dcw", false);
    g_prefs.putUInt("lstyle", (uint32_t)g_launcher_style);
    g_prefs.end();
}

// ---- Screen rebuild -------------------------------------------------------
// Called when the theme or launcher style changes.  We tear down and re-
// build every screen so the new palette / layout takes effect immediately.
// The FACE background is re-loaded from the current wallpaper.
static void build_screen_face();
static void build_screen_apps();
static void build_screen_settings();
static void build_screen_battery();
static void build_screen_faces();
static void build_screen_photos();

static void rebuild_all_screens_and_reload(int keep_current) {
    for (int i = 0; i < NUM_SCREENS; i++) {
        if (screens[i]) { lv_obj_del(screens[i]); screens[i] = nullptr; }
    }
    wf_free_custom();            // LVGL fonts from SD must outlive the old face only
    build_screen_face();
    build_screen_apps();
    build_screen_settings();
    build_screen_battery();
    build_screen_faces();
    // Restore the currently-visible screen without an animation blip.
    if (keep_current < 0 || keep_current >= NUM_SCREENS || !screens[keep_current]) keep_current = SCREEN_FACE;
    current_screen = keep_current;
    lv_scr_load_anim(screens[keep_current], LV_SCR_LOAD_ANIM_FADE_ON,
                     SCREEN_SWITCH_ANIM_MS, 0, false);
}

// ============================================================================
//  v7.0 -- COVERFLOW + GRID launcher styles (ported from LauncherOS1.ino).
//  These render into the same g_list_widget slot that populate_app_list()
//  uses for PILL style, so the swipe-guard + click-guard flow doesn't
//  change.
// ============================================================================
struct WcCarCard {
    lv_obj_t *root;
    lv_obj_t *art;
    lv_color_t *buf;
    int       app_idx;
    int       kind;
};
#define COVERFLOW_MAX 24
static WcCarCard g_cf_cards[COVERFLOW_MAX];
static int       g_cf_count = 0;
static int       g_cf_index = 0;
static lv_obj_t *g_cf_root  = nullptr;
static lv_obj_t *g_cf_dots[4] = { nullptr, nullptr, nullptr, nullptr };

// ---- v7.1 compact widget helpers (keeps the reworked loaders small) --------
#define LUI_CARD   0x0C1526
#define LUI_LINE   0x2C405E
#define LUI_CYAN   0x00E5FF
#define LUI_GREY   0x8494AB

static lv_obj_t *lui_box(lv_obj_t *p, int x, int y, int w, int h,
                         uint32_t bg, int opa, int r, uint32_t bd, int bw) {
    lv_obj_t *o = lv_obj_create(p);
    lv_obj_remove_style_all(o);
    lv_obj_set_pos(o, x, y);
    lv_obj_set_size(o, w, h);
    lv_obj_set_style_radius(o, r, 0);
    lv_obj_set_style_bg_color(o, lv_color_hex(bg), 0);
    lv_obj_set_style_bg_opa(o, (lv_opa_t)opa, 0);
    if (bw) {
        lv_obj_set_style_border_color(o, lv_color_hex(bd), 0);
        lv_obj_set_style_border_width(o, bw, 0);
    }
    lv_obj_clear_flag(o, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_clear_flag(o, LV_OBJ_FLAG_CLICKABLE);
    return o;
}

static lv_obj_t *lui_lbl(lv_obj_t *p, const char *t, uint32_t col,
                         const lv_font_t *f, int w) {
    lv_obj_t *l = lv_label_create(p);
    lv_label_set_text(l, t);
    lv_obj_set_style_text_color(l, lv_color_hex(col), 0);
    lv_obj_set_style_text_font(l, f, 0);
    if (w > 0) {
        lv_obj_set_width(l, w);
        lv_obj_set_style_text_align(l, LV_TEXT_ALIGN_CENTER, 0);
        lv_label_set_long_mode(l, LV_LABEL_LONG_DOT);
    }
    return l;
}

// ============================================================================
//  v7.3 NOTIFICATIONS -- last 10 phone notifications (RAM only, no SD/NVS).
//  Fed by "NOTIF|app|title|text|unix_time" lines on the BLE CTRL link
//  (see notif-protocol.md).  Open: swipe down on the clock face.
// ============================================================================
#define NOTIF_MAX        10
#define NOTIF_APP_N      24
#define NOTIF_TITLE_N    64
#define NOTIF_TEXT_N     120
struct NotifItem {
    char app[NOTIF_APP_N];
    char title[NOTIF_TITLE_N];
    char text[NOTIF_TEXT_N];
    uint32_t ts;
};
static NotifItem g_notif[NOTIF_MAX];
static int       g_notif_n = 0;
static bool      g_notif_dirty = false;
static bool      g_notif_open = false;
static lv_obj_t *g_notif_scr = nullptr;
static lv_obj_t *g_notif_list = nullptr;
static lv_obj_t *g_notif_clear = nullptr;

static inline uint32_t notif_bg()     { return g_theme_idx == 0 ? 0x050A16 : theme_bg(); }
static inline uint32_t notif_card()   { return g_theme_idx == 0 ? LUI_CARD : theme_fg(); }
static inline uint32_t notif_accent() { return g_theme_idx == 0 ? LUI_CYAN : theme_primary(); }
static inline uint32_t notif_line()   { return g_theme_idx == 0 ? LUI_LINE : theme_primary(); }
static inline uint32_t notif_press()  { return g_theme_idx == 0 ? 0x132B47 : theme_fg(); }

static void notif_copy(char *dst, size_t n, const char *src, size_t len) {
    if (len >= n) len = n - 1;
    memcpy(dst, src, len);
    dst[len] = 0;
}

static void notif_add_line(const char *line) {
    if (!line || strncmp(line, "NOTIF|", 6) != 0) return;
    const char *p  = line + 6;
    const char *p1 = strchr(p, '|');
    const char *p2 = p1 ? strchr(p1 + 1, '|') : nullptr;
    const char *pt = p2 ? strrchr(p2 + 1, '|') : nullptr;
    if (!pt) return;
    if (g_notif_n >= NOTIF_MAX) g_notif_n = NOTIF_MAX - 1;
    else g_notif_n++;
    for (int i = g_notif_n - 1; i > 0; i--) g_notif[i] = g_notif[i - 1];
    NotifItem &it = g_notif[0];
    notif_copy(it.app, sizeof(it.app), p, (size_t)(p1 - p));
    notif_copy(it.title, sizeof(it.title), p1 + 1, (size_t)(p2 - (p1 + 1)));
    notif_copy(it.text, sizeof(it.text), p2 + 1, (size_t)(pt - (p2 + 1)));
    it.ts = (uint32_t)strtoul(pt + 1, nullptr, 10);
    g_notif_dirty = true;
    USBSerial.printf("[notif] + %s: %s\n", it.app, it.title);
}

static void notif_on_disconnect() {
    if (g_notif_n) g_notif_dirty = true;
    g_notif_n = 0;
}

static void notif_remove(int idx) {
    if (idx < 0 || idx >= g_notif_n) return;
    for (int i = idx; i < g_notif_n - 1; i++) g_notif[i] = g_notif[i + 1];
    g_notif_n--;
    g_notif_dirty = true;
}

static void notif_clear_cb(lv_event_t *) {
    if (millis() - lastSwipeMs < CLICK_AFTER_SWIPE_MS) return;
    if (g_notif_n) { g_notif_n = 0; g_notif_dirty = true; }
}

static void notif_row_cb(lv_event_t *e) {
    if (millis() - lastSwipeMs < CLICK_AFTER_SWIPE_MS) return;
    notif_remove((int)(intptr_t)lv_event_get_user_data(e));
}

static void notif_close() {
    if (!g_notif_open) return;
    g_notif_open = false;
    g_notif_list = nullptr;
    g_notif_clear = nullptr;
    g_notif_scr = nullptr;
    lv_scr_load_anim(screens[current_screen], LV_SCR_LOAD_ANIM_FADE_ON,
                     SCREEN_SWITCH_ANIM_MS, 0, true);
}

static void notif_clock_cb(lv_event_t *) {
    if (millis() - lastSwipeMs < CLICK_AFTER_SWIPE_MS) return;
    notif_close();
}

static void notif_refresh() {
    g_notif_dirty = false;
    if (!g_notif_list) return;
    lv_obj_clean(g_notif_list);
    if (g_notif_n == 0) {
        lv_obj_t *e = lui_lbl(g_notif_list, "No notifications", 0xFFFFFF,
                              &lv_font_montserrat_20, LCD_WIDTH - 32);
        lv_obj_set_style_pad_top(e, 96, 0);
        lui_lbl(g_notif_list, wb_connected() ? "Phone alerts show here"
                                             : "Phone not connected",
                LUI_GREY, &lv_font_montserrat_14, LCD_WIDTH - 32);
        return;
    }
    for (int i = 0; i < g_notif_n; i++) {
        NotifItem &it = g_notif[i];
        lv_obj_t *r = lv_obj_create(g_notif_list);
        lv_obj_remove_style_all(r);
        lv_obj_set_size(r, LV_PCT(100), 78);
        lv_obj_set_style_radius(r, 16, 0);
        lv_obj_set_style_bg_color(r, lv_color_hex(notif_card()), 0);
        lv_obj_set_style_bg_opa(r, LV_OPA_COVER, 0);
        lv_obj_set_style_border_color(r, lv_color_hex(notif_line()), 0);
        lv_obj_set_style_border_width(r, 1, 0);
        lv_obj_set_style_pad_left(r, 14, 0);
        lv_obj_set_style_pad_right(r, 14, 0);
        lv_obj_set_style_pad_top(r, 0, 0);
        lv_obj_set_style_pad_bottom(r, 0, 0);
        lv_obj_set_style_bg_color(r, lv_color_hex(notif_press()), LV_STATE_PRESSED);
        lv_obj_set_style_border_color(r, lv_color_hex(notif_accent()), LV_STATE_PRESSED);
        lv_obj_set_style_border_width(r, 2, LV_STATE_PRESSED);
        lv_obj_clear_flag(r, LV_OBJ_FLAG_SCROLLABLE);
        lv_obj_add_flag(r, LV_OBJ_FLAG_CLICKABLE);
        lv_obj_add_event_cb(r, notif_row_cb, LV_EVENT_CLICKED, (void *)(intptr_t)i);

        const char *app = it.app[0] ? it.app : "Notification";
        lv_obj_t *al = lui_lbl(r, app, notif_accent(), &lv_font_montserrat_12, 0);
        lv_obj_set_pos(al, 0, 8);
        char tb[12] = "";
        if (it.ts >= 1600000000UL) {
            time_t now = time(nullptr);
            long d = (long)now - (long)it.ts;
            if (d < 0) d = 0;
            if (d < 60) snprintf(tb, sizeof(tb), "now");
            else if (d < 3600) snprintf(tb, sizeof(tb), "%ldm", d / 60);
            else if (d < 86400) snprintf(tb, sizeof(tb), "%ldh", d / 3600);
            else {
                struct tm tmv; time_t tt = (time_t)it.ts;
                localtime_r(&tt, &tmv);
                snprintf(tb, sizeof(tb), "%02d/%02d", tmv.tm_mday, tmv.tm_mon + 1);
            }
        }
        if (tb[0]) {
            lv_obj_t *tl = lui_lbl(r, tb, LUI_GREY, &lv_font_montserrat_12, 0);
            lv_obj_align(tl, LV_ALIGN_TOP_RIGHT, 0, 8);
        }
        lv_obj_t *ttl = lui_lbl(r, it.title[0] ? it.title : app, 0xFFFFFF,
                                &lv_font_montserrat_16, LCD_WIDTH - 62);
        lv_obj_set_pos(ttl, 0, 27);
        lv_obj_set_style_text_align(ttl, LV_TEXT_ALIGN_LEFT, 0);
        if (it.text[0]) {
            lv_obj_t *tx = lui_lbl(r, it.text, 0xB8C4D4, &lv_font_montserrat_12,
                                   LCD_WIDTH - 62);
            lv_obj_set_pos(tx, 0, 50);
            lv_obj_set_style_text_align(tx, LV_TEXT_ALIGN_LEFT, 0);
        }
    }
}

static void notif_open() {
    if (g_notif_open) return;
    if (!wb_connected() && g_notif_n) g_notif_n = 0;
    g_notif_dirty = true;
    lv_obj_t *s = lv_obj_create(NULL);
    g_notif_scr = s;
    lv_obj_set_style_bg_color(s, lv_color_hex(notif_bg()), 0);
    lv_obj_set_style_bg_opa(s, LV_OPA_COVER, 0);
    lv_obj_clear_flag(s, LV_OBJ_FLAG_SCROLLABLE);

    lv_obj_t *h1 = lui_lbl(s, "Notifications", 0xFFFFFF, &lv_font_montserrat_28, 0);
    lv_obj_set_pos(h1, 22, 18);
    lv_obj_t *h2 = lui_lbl(s, "tap one to clear", LUI_GREY, &lv_font_montserrat_12, 0);
    lv_obj_set_pos(h2, 24, 54);
    nav_pill(s, LV_SYMBOL_HOME "  Clock", LV_ALIGN_TOP_RIGHT, -14, 14, notif_clock_cb);

    lv_obj_t *list = lv_obj_create(s);
    g_notif_list = list;
    lv_obj_add_flag(list, LV_OBJ_FLAG_USER_1);      // vertical drag = scroll
    lv_obj_set_size(list, LCD_WIDTH - 16, LCD_HEIGHT - 92 - 74);
    lv_obj_align(list, LV_ALIGN_TOP_MID, 0, 92);
    lv_obj_set_style_bg_opa(list, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(list, 0, 0);
    lv_obj_set_style_pad_all(list, 8, 0);
    lv_obj_set_style_pad_row(list, 8, 0);
    lv_obj_set_flex_flow(list, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(list, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_START);
    lv_obj_set_scroll_dir(list, LV_DIR_VER);
    lv_obj_set_scrollbar_mode(list, LV_SCROLLBAR_MODE_AUTO);
    lv_obj_set_style_bg_color(list, lv_color_hex(notif_accent()), LV_PART_SCROLLBAR);
    lv_obj_set_style_bg_opa(list, 120, LV_PART_SCROLLBAR);
    lv_obj_set_style_width(list, 3, LV_PART_SCROLLBAR);

    lv_obj_t *cb = lv_btn_create(s);
    g_notif_clear = cb;
    lv_obj_remove_style_all(cb);
    lv_obj_set_size(cb, LCD_WIDTH - 32, 48);
    lv_obj_align(cb, LV_ALIGN_BOTTOM_MID, 0, -14);
    lv_obj_set_style_radius(cb, 24, 0);
    lv_obj_set_style_bg_color(cb, lv_color_hex(notif_card()), 0);
    lv_obj_set_style_bg_opa(cb, LV_OPA_COVER, 0);
    lv_obj_set_style_border_color(cb, lv_color_hex(notif_accent()), 0);
    lv_obj_set_style_border_width(cb, 1, 0);
    lv_obj_set_style_bg_color(cb, lv_color_hex(notif_press()), LV_STATE_PRESSED);
    lv_obj_t *cl = lv_label_create(cb);
    lv_label_set_text(cl, "Clear all");
    lv_obj_set_style_text_color(cl, lv_color_hex(0xFFFFFF), 0);
    lv_obj_set_style_text_font(cl, &lv_font_montserrat_18, 0);
    lv_obj_center(cl);
    lv_obj_add_event_cb(cb, notif_clear_cb, LV_EVENT_CLICKED, NULL);

    g_notif_open = true;
    lv_scr_load_anim(s, LV_SCR_LOAD_ANIM_FADE_ON, SCREEN_SWITCH_ANIM_MS, 0, false);
    notif_refresh();
}

static void notif_service() {
    if (g_notif_dirty && g_notif_open && g_notif_list) notif_refresh();
}

static void lui_crown(lv_obj_t *p, int x, int y) {
    static const lv_point_t pts[] = { {0,13}, {1,4}, {6,9}, {11,0}, {16,9}, {21,4}, {22,13}, {0,13} };
    lv_obj_t *l = lv_line_create(p);
    lv_line_set_points(l, pts, 8);
    lv_obj_set_pos(l, x, y);
    lv_obj_set_style_line_color(l, lv_color_hex(0xFFFFFF), 0);
    lv_obj_set_style_line_width(l, 2, 0);
    lv_obj_set_style_line_rounded(l, true, 0);
    lv_obj_clear_flag(l, LV_OBJ_FLAG_CLICKABLE);
}

// ---- painted night art (mountains, moon, aurora) into a TRUE_COLOR canvas --
static int lui_tri(int x, int per, int amp, int ph) {
    int p = (x + ph) % (per * 2);
    if (p < 0) p += per * 2;
    int d = p < per ? p : per * 2 - p;
    return (d * amp) / per;
}
static uint32_t lui_mix(uint32_t a, uint32_t b, int p) {
    if (p <= 0) return a;
    if (p >= 256) return b;
    uint32_t r  = (((a >> 16) & 255) * (256 - p) + ((b >> 16) & 255) * p) >> 8;
    uint32_t g  = (((a >> 8) & 255) * (256 - p) + ((b >> 8) & 255) * p) >> 8;
    uint32_t bl = ((a & 255) * (256 - p) + (b & 255) * p) >> 8;
    return (r << 16) | (g << 8) | bl;
}
// kind 0 grid header, 1 carousel bottom, 2 moon card, 3 purple card,
// 4 green card, 5 plain card.
static void lui_paint(lv_color_t *b, int w, int h, int kind) {
    uint32_t top = 0x050C1C, bot = 0x0C1A34, far = 0x142A4C, near = 0x081326;
    int mx = -99, my = 0, mr = 12;
    bool aur = false, glow = false;
    uint32_t acc = 0;
    if (kind == 0) { top = 0x071630; bot = 0x0B2146; far = 0x1C427E; near = 0x0D2140; mx = 250; my = 70; }
    else if (kind == 1) { top = 0x040A14; bot = 0x061024; far = 0x0E2A5C; near = 0x071226; glow = true; }
    else if (kind == 2) { top = 0x060D20; bot = 0x102446; far = 0x16325C; near = 0x0A1730; mx = 138; my = 54; mr = 17; }
    else if (kind == 3) { top = 0x160C30; bot = 0x321B5C; far = 0x241242; near = 0x120A24; aur = true; acc = 0xB06CFF; }
    else if (kind == 4) { top = 0x04201C; bot = 0x0B3A2E; far = 0x0C3328; near = 0x051713; aur = true; acc = 0x3BE8A5; }
    for (int y = 0; y < h; y++) {
        int ty = (y * 256) / h;
        for (int x = 0; x < w; x++) {
            uint32_t c = lui_mix(top, bot, ty);
            int y1, y2;
            if (kind == 1) { y1 = h - 34 - lui_tri(x, 84, 40, 10) - lui_tri(x, 33, 11, 4); y2 = h - 14 - lui_tri(x, 110, 24, 60); }
            else if (kind == 0 || kind == 5) { y1 = h - 22 - lui_tri(x, 78, 46, 15) - lui_tri(x, 29, 12, 6); y2 = h - 4 - lui_tri(x, 104, 24, 80); }
            else { y1 = h - 78 - lui_tri(x, 60, 44, 20) - lui_tri(x, 27, 12, 8); y2 = h - 36 - lui_tri(x, 88, 26, 50); }
            if (aur) {
                int d1 = abs(y - (44 + (int)(22 * sinf(x * 0.05f + (kind == 3 ? 0.4f : 2.1f)))));
                int d2 = abs(y - (96 + (int)(18 * sinf(x * 0.035f + (kind == 3 ? 2.8f : 0.9f)))));
                if (d1 < 38 && y < y1 - 4) c = lui_mix(c, acc, (38 - d1) * 3);
                if (d2 < 24 && y < y1 - 4) c = lui_mix(c, acc, (24 - d2) * 2);
            }
            if (glow) {
                int d = abs(y - 32);
                if (d < 34) c = lui_mix(c, 0x2F7BFF, (34 - d) * 4);
            }
            if (mx >= 0) {
                int dx = x - mx, dy = y - my, d2 = dx * dx + dy * dy;
                if (d2 <= mr * mr) c = 0xEFF6FF;
                else if (d2 <= (mr + 12) * (mr + 12))
                    c = lui_mix(c, 0x9CCBFF, 56 - ((int)sqrtf((float)d2) - mr) * 4);
            } else if (kind != 1 && ((x * 37 + y * 91) % 197) == 0 && y < y1 - 6) {
                c = 0xBFD9FF;
            }
            if (y >= y1) c = far;
            if (y >= y2) c = near;
            b[y * w + x] = lv_color_make((uint8_t)(c >> 16), (uint8_t)(c >> 8), (uint8_t)c);
        }
    }
}

static void lui_canvas_free(lv_event_t *e) {
    void *b = lv_event_get_user_data(e);
    if (b) heap_caps_free(b);
}

static lv_obj_t *lui_canvas(lv_obj_t *p, int x, int y, int w, int h, int kind) {
    size_t n = (size_t)w * h * sizeof(lv_color_t);
    lv_color_t *buf = (lv_color_t *)heap_caps_malloc(n, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!buf) buf = (lv_color_t *)heap_caps_malloc(n, MALLOC_CAP_8BIT);
    if (!buf) return nullptr;
    lv_obj_t *c = lv_canvas_create(p);
    lv_obj_set_pos(c, x, y);
    lv_canvas_set_buffer(c, buf, w, h, LV_IMG_CF_TRUE_COLOR);
    lv_obj_clear_flag(c, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_clear_flag(c, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_event_cb(c, lui_canvas_free, LV_EVENT_DELETE, buf);
    lui_paint(buf, w, h, kind);
    lv_obj_invalidate(c);
    return c;
}

// ---- reworked screen headers ----------------------------------------------
static void apps_header_grid(lv_obj_t *s) {
    lui_canvas(s, 0, 0, LCD_WIDTH, 120, 0);
    lui_crown(s, 24, 10);
    lv_obj_t *t = lui_lbl(s, "LauncherOS", 0xFFFFFF, &lv_font_montserrat_28, 0);
    lv_obj_set_pos(t, 22, 27);
    lv_obj_t *sub = lui_lbl(s, "BIN Files", LUI_GREY, &lv_font_montserrat_12, 0);
    lv_obj_set_pos(sub, 24, 66);

    lv_obj_t *chip = lui_box(s, 0, 0, 92, 30, 0x0A1628, 255, 15, LUI_CYAN, 1);
    lv_obj_align(chip, LV_ALIGN_TOP_RIGHT, -18, 30);
    lv_obj_t *ic = lui_lbl(chip, LV_SYMBOL_DIRECTORY, LUI_CYAN, &lv_font_montserrat_16, 0);
    lv_obj_align(ic, LV_ALIGN_LEFT_MID, 9, 0);
    char b[24]; snprintf(b, sizeof(b), "%d BINs", g_app_count);
    lv_obj_t *ct = lui_lbl(chip, b, 0xFFFFFF, &lv_font_montserrat_12, 0);
    lv_obj_align(ct, LV_ALIGN_LEFT_MID, 30, 0);

    lv_obj_t *gl = lui_box(s, 0, 0, 240, 3, 0x2F7BFF, 255, 2, 0, 0);
    lv_obj_set_style_shadow_color(gl, lv_color_hex(0x2F7BFF), 0);
    lv_obj_set_style_shadow_width(gl, 22, 0);
    lv_obj_set_style_shadow_opa(gl, 160, 0);
    lv_obj_align(gl, LV_ALIGN_BOTTOM_MID, 0, -8);
}

static void cf_hdr_face_cb(lv_event_t *) {
    if (millis() - lastSwipeMs < CLICK_AFTER_SWIPE_MS) return;
    goto_screen(SCREEN_FACE);
}
static void cf_hdr_settings_cb(lv_event_t *) {
    if (millis() - lastSwipeMs < CLICK_AFTER_SWIPE_MS) return;
    goto_screen(SCREEN_SETTINGS);
}
static lv_obj_t *cf_arrow_btn(lv_obj_t *s, const char *sym, lv_align_t al,
                              int x, lv_event_cb_t cb) {
    lv_obj_t *b = lui_box(s, 0, 0, 44, 44, 0x0C1526, 255, 22, LUI_CYAN, 1);
    lv_obj_align(b, al, x, 10);
    lv_obj_add_flag(b, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_t *l = lui_lbl(b, sym, 0xFFFFFF, &lv_font_montserrat_18, 0);
    lv_obj_center(l);
    lv_obj_add_event_cb(b, cb, LV_EVENT_CLICKED, NULL);
    return b;
}
static void apps_header_carousel(lv_obj_t *s) {
    cf_arrow_btn(s, LV_SYMBOL_LEFT, LV_ALIGN_TOP_LEFT, 14, cf_hdr_face_cb);
    cf_arrow_btn(s, LV_SYMBOL_RIGHT, LV_ALIGN_TOP_RIGHT, -14, cf_hdr_settings_cb);
    lui_crown(s, (LCD_WIDTH - 22) / 2, 8);
    lv_obj_t *t = lui_lbl(s, "LauncherOS", 0xFFFFFF, &lv_font_montserrat_28, 0);
    lv_obj_align(t, LV_ALIGN_TOP_MID, 0, 22);
    lv_obj_t *sub = lui_lbl(s, "BIN LAUNCHER", LUI_GREY, &lv_font_montserrat_12, 0);
    lv_obj_set_style_text_letter_space(sub, 3, 0);
    lv_obj_align(sub, LV_ALIGN_TOP_MID, 0, 62);
    for (int k = 0; k < 2; k++) {
        lv_obj_t *ln = lui_box(s, 0, 0, 16, 2, LUI_CYAN, 255, 1, 0, 0);
        lv_obj_align(ln, LV_ALIGN_TOP_MID, k ? 76 : -76, 69);
    }
}

static void lui_empty(lv_obj_t *parent) {
    lv_obj_t *lbl = lui_lbl(parent, "No apps.\nDrop .bin files into /WATCH/bin/", 0x8A8A8A, &lv_font_montserrat_14, 0);
    lv_obj_set_style_text_align(lbl, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_size(lbl, 300, 80);
    lv_obj_align(lbl, LV_ALIGN_TOP_MID, 0, 110);
}

// ---- reworked GRID view ----------------------------------------------------
static lv_obj_t *g_grid_tiles[MAX_APPS];
static int       g_grid_n = 0;
static int       g_grid_sel = 0;

static void grid_restyle() {
    for (int i = 0; i < g_grid_n; i++) {
        lv_obj_t *t = g_grid_tiles[i];
        if (!t) continue;
        bool sel = (i == g_grid_sel);
        bool fav = favs_contains(g_apps[i].name);
        lv_obj_set_style_border_color(t, lv_color_hex(sel ? LUI_CYAN : (fav ? 0xFFB300 : LUI_LINE)), 0);
        lv_obj_set_style_border_width(t, sel ? 2 : 1, 0);
        lv_obj_set_style_bg_color(t, lv_color_hex(sel ? 0x122A44 : LUI_CARD), 0);
        lv_obj_set_style_shadow_width(t, sel ? 18 : 0, 0);
    }
}

static void grid_tile_cb(lv_event_t *e) {
    if (millis() - lastSwipeMs < CLICK_AFTER_SWIPE_MS) return;
    int i = (int)(intptr_t)lv_event_get_user_data(e);
    if (i < 0 || i >= g_app_count) return;
    if (lv_event_get_code(e) == LV_EVENT_LONG_PRESSED) {
        favs_toggle(g_apps[i].name);
        grid_restyle();
    } else if (i == g_grid_sel) {
        show_launch_confirm(i);
    } else {
        g_grid_sel = i;
        grid_restyle();
    }
}

static void populate_apps_grid(lv_obj_t *parent) {
    g_grid_n = 0;
    if (!g_app_count) { lui_empty(parent); return; }
    g_grid_sel = (g_recent_n && g_recent[0] >= 0 && g_recent[0] < g_app_count) ? g_recent[0] : 0;
    for (int i = 0; i < g_app_count; i++) {
        lv_obj_t *t = lv_obj_create(parent);
        lv_obj_remove_style_all(t);
        lv_obj_set_size(t, 118, 110);
        lv_obj_set_style_radius(t, 16, 0);
        lv_obj_set_style_bg_color(t, lv_color_hex(LUI_CARD), 0);
        lv_obj_set_style_bg_opa(t, LV_OPA_COVER, 0);
        lv_obj_set_style_border_color(t, lv_color_hex(LUI_LINE), 0);
        lv_obj_set_style_border_width(t, 1, 0);
        lv_obj_set_style_shadow_color(t, lv_color_hex(LUI_CYAN), 0);
        lv_obj_set_style_shadow_opa(t, 140, 0);
        lv_obj_set_style_shadow_width(t, 0, 0);
        lv_obj_set_style_pad_all(t, 0, 0);
        lv_obj_clear_flag(t, LV_OBJ_FLAG_SCROLLABLE);
        lv_obj_add_flag(t, LV_OBJ_FLAG_CLICKABLE);
        lv_obj_set_style_transform_zoom(t, 248, LV_STATE_PRESSED);

        lv_obj_t *doc = lui_box(t, 0, 0, 34, 42, 0xFFFFFF, 255, 5, 0, 0);
        lv_obj_align(doc, LV_ALIGN_TOP_MID, 0, 12);
        lv_obj_t *db = lui_lbl(doc, ".bin", 0x0090B8, &lv_font_montserrat_12, 0);
        lv_obj_center(db);

        lv_obj_t *nm = lui_lbl(t, g_apps[i].name.c_str(), 0xFFFFFF, &lv_font_montserrat_12, 104);
        lv_obj_align(nm, LV_ALIGN_BOTTOM_MID, 0, -12);

        lv_obj_add_event_cb(t, grid_tile_cb, LV_EVENT_CLICKED, (void *)(intptr_t)i);
        lv_obj_add_event_cb(t, grid_tile_cb, LV_EVENT_LONG_PRESSED, (void *)(intptr_t)i);
        g_grid_tiles[g_grid_n++] = t;
    }
    grid_restyle();
}

// ---- reworked CAROUSEL view ------------------------------------------------
static void cf_goto(int i, bool animate);

static void cf_card_tap_cb(lv_event_t *e) {
    if (millis() - lastSwipeMs < CLICK_AFTER_SWIPE_MS) return;
    int ci = (int)(intptr_t)lv_event_get_user_data(e);
    if (ci < 0 || ci >= g_cf_count) return;
    if (ci == g_cf_index) show_launch_confirm(g_cf_cards[ci].app_idx);
    else cf_goto(ci, true);
}

static void cf_long_cb(lv_event_t *e) {
    if (millis() - lastSwipeMs < CLICK_AFTER_SWIPE_MS) return;
    int ci = (int)(intptr_t)lv_event_get_user_data(e);
    if (ci < 0 || ci >= g_cf_count) return;
    favs_toggle(g_apps[g_cf_cards[ci].app_idx].name);
}

static void cf_place(lv_obj_t *o, int cx, int cy, int zoom, int ang, int opa) {
    lv_obj_set_pos(o, cx - 95, cy - 115);
    lv_obj_set_style_transform_zoom(o, zoom, 0);
    lv_obj_set_style_transform_angle(o, ang, 0);
    lv_obj_set_style_opa(o, (lv_opa_t)opa, 0);
}

static void cf_layout(bool animate) {
    (void)animate;
    if (!g_cf_count) return;
    for (int i = 0; i < g_cf_count; i++) {
        WcCarCard &cc = g_cf_cards[i];
        if (!cc.root) continue;
        int d = i - g_cf_index;
        while (d >  g_cf_count / 2) d -= g_cf_count;
        while (d < -g_cf_count / 2) d += g_cf_count;
        if (d >= -2 && d <= 2) {
            int kind = d == 0 ? 2 : (d == -1 ? 3 : (d == 1 ? 4 : 5));
            if (cc.kind != kind && cc.buf) {
                lui_paint(cc.buf, 190, 230, kind);
                if (cc.art) lv_obj_invalidate(cc.art);
                cc.kind = kind;
            }
            bool centre = (d == 0);
            lv_obj_set_style_border_color(cc.root, lv_color_hex(centre ? LUI_CYAN : 0x3B4E6E), 0);
            lv_obj_set_style_border_width(cc.root, centre ? 2 : 1, 0);
            lv_obj_set_style_shadow_width(cc.root, centre ? 22 : 0, 0);
        }
        if (d == 0)       cf_place(cc.root, 205, 240, 256, 0, 255);
        else if (d == -1) cf_place(cc.root, 64, 247, 196, 80, 170);
        else if (d == 1)  cf_place(cc.root, 346, 247, 196, -80, 170);
        else if (d == -2) cf_place(cc.root, -22, 252, 140, 120, 70);
        else if (d == 2)  cf_place(cc.root, 432, 252, 140, -120, 70);
        else              cf_place(cc.root, d > 0 ? 800 : -800, 250, 120, 0, 0);
        if (d == 0) lv_obj_move_foreground(cc.root);
    }
    if (g_cf_dots[0]) {
        int act = g_cf_count > 1 ? (g_cf_index * 4) / g_cf_count : 0;
        if (act > 3) act = 3;
        for (int k = 0; k < 4; k++)
            lv_obj_set_style_bg_color(g_cf_dots[k], lv_color_hex(k == act ? LUI_CYAN : 0x33496A), 0);
    }
}

static void cf_goto(int i, bool animate) {
    if (g_cf_count <= 0) return;
    while (i < 0) i += g_cf_count;
    while (i >= g_cf_count) i -= g_cf_count;
    if (i == g_cf_index) return;
    g_cf_index = i;
    cf_layout(animate);
}

static void populate_apps_coverflow(lv_obj_t *parent) {
    g_cf_count = 0;
    g_cf_index = 0;
    g_cf_root  = parent;
    for (int k = 0; k < 4; k++) g_cf_dots[k] = nullptr;
    if (!g_app_count) { lui_empty(parent); return; }

    for (int i = 0; i < g_app_count && i < COVERFLOW_MAX; i++) {
        lv_obj_t *card = lv_obj_create(parent);
        lv_obj_remove_style_all(card);
        lv_obj_set_size(card, 190, 230);
        lv_obj_set_style_radius(card, 26, 0);
        lv_obj_set_style_bg_color(card, lv_color_hex(0x0A1224), 0);
        lv_obj_set_style_bg_opa(card, LV_OPA_COVER, 0);
        lv_obj_set_style_border_color(card, lv_color_hex(LUI_CYAN), 0);
        lv_obj_set_style_border_width(card, 2, 0);
        lv_obj_set_style_clip_corner(card, true, 0);
        lv_obj_set_style_pad_all(card, 0, 0);
        lv_obj_set_style_shadow_color(card, lv_color_hex(LUI_CYAN), 0);
        lv_obj_set_style_shadow_opa(card, 150, 0);
        lv_obj_set_style_shadow_width(card, 0, 0);
        lv_obj_set_style_transform_pivot_x(card, 95, 0);
        lv_obj_set_style_transform_pivot_y(card, 115, 0);
        lv_obj_clear_flag(card, LV_OBJ_FLAG_SCROLLABLE);
        lv_obj_add_flag(card, LV_OBJ_FLAG_CLICKABLE);

        size_t n = 190 * 230 * sizeof(lv_color_t);
        lv_color_t *buf = (lv_color_t *)heap_caps_malloc(n, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
        if (!buf) buf = (lv_color_t *)heap_caps_malloc(n, MALLOC_CAP_8BIT);
        lv_obj_t *art = nullptr;
        if (buf) {
            art = lv_canvas_create(card);
            lv_obj_set_pos(art, 0, 0);
            lv_canvas_set_buffer(art, buf, 190, 230, LV_IMG_CF_TRUE_COLOR);
            lv_obj_clear_flag(art, LV_OBJ_FLAG_CLICKABLE);
            lv_obj_add_event_cb(art, lui_canvas_free, LV_EVENT_DELETE, buf);
            lui_paint(buf, 190, 230, 5);
        }

        // white document icon with cyan BIN badge
        lv_obj_t *doc = lui_box(card, 0, 0, 54, 66, 0xFFFFFF, 255, 8, 0, 0);
        lv_obj_align(doc, LV_ALIGN_TOP_MID, 0, 52);
        lv_obj_t *fold = lui_box(doc, 0, 0, 18, 18, 0xD5E2F2, 255, 4, 0, 0);
        lv_obj_align(fold, LV_ALIGN_TOP_RIGHT, 0, 0);
        lv_obj_t *badge = lui_box(doc, 0, 0, 40, 18, LUI_CYAN, 255, 5, 0, 0);
        lv_obj_align(badge, LV_ALIGN_BOTTOM_MID, 0, -8);
        lv_obj_t *bl = lui_lbl(badge, "BIN", 0x04121F, &lv_font_montserrat_12, 0);
        lv_obj_center(bl);

        lv_obj_t *nm = lui_lbl(card, g_apps[i].name.c_str(), 0xFFFFFF, &lv_font_montserrat_18, 166);
        lv_obj_align(nm, LV_ALIGN_TOP_MID, 0, 144);

        char sb[24];
        size_t sz = g_apps[i].size;
        if (sz >= 1048576) snprintf(sb, sizeof(sb), "%.1f MB", sz / 1048576.0);
        else               snprintf(sb, sizeof(sb), "%.1f KB", sz / 1024.0);
        lv_obj_t *sl = lui_lbl(card, sb, 0xC7D2E2, &lv_font_montserrat_14, 0);
        lv_obj_align(sl, LV_ALIGN_TOP_MID, 0, 172);

        lv_obj_add_event_cb(card, cf_card_tap_cb, LV_EVENT_CLICKED, (void *)(intptr_t)g_cf_count);
        lv_obj_add_event_cb(card, cf_long_cb, LV_EVENT_LONG_PRESSED, (void *)(intptr_t)g_cf_count);
        g_cf_cards[g_cf_count].root = card;
        g_cf_cards[g_cf_count].art = art;
        g_cf_cards[g_cf_count].buf = buf;
        g_cf_cards[g_cf_count].app_idx = i;
        g_cf_cards[g_cf_count].kind = 5;
        g_cf_count++;
    }

    for (int k = 0; k < 4; k++) {
        g_cf_dots[k] = lui_box(parent, 0, 0, 7, 7, 0x33496A, 255, 4, 0, 0);
        lv_obj_align(g_cf_dots[k], LV_ALIGN_TOP_MID, k * 14 - 24, 368);
    }
    lui_canvas(parent, 0, LCD_HEIGHT - 100, LCD_WIDTH, 100, 1);
    cf_layout(false);
}

// ============================================================================
//  v7.0 -- 3D CAROUSEL LOADER RING
//  ----------------------------------------------------------------------------
//  A ring of card-shaped slices around the OTA progress %.  Subtle
//  rotation (per user pref).  If PSRAM/heap is tight the ring is skipped
//  and we fall back to the plain v6.4 progress bar.
// ============================================================================
#define LOADER_RING_COUNT   10
static lv_obj_t *g_loader_ring[LOADER_RING_COUNT] = { nullptr };
static bool      g_loader_ring_active = false;
static uint32_t  g_loader_ring_t0 = 0;
static lv_timer_t *g_loader_ring_timer = nullptr;

static void loader_ring_tick(lv_timer_t *) {
    if (!g_loader_ring_active) return;
    // Subtle rotation: full turn every ~6 s.
    uint32_t dt = millis() - g_loader_ring_t0;
    float base_deg = (dt * 360.0f) / 6000.0f;   // degrees
    const int cx = LCD_WIDTH / 2;
    const int cy = LCD_HEIGHT / 2;
    const int radius = 165;
    for (int i = 0; i < LOADER_RING_COUNT; i++) {
        if (!g_loader_ring[i]) continue;
        float ang = (base_deg + i * (360.0f / LOADER_RING_COUNT)) * (3.14159265f / 180.0f);
        int x = cx + (int)(cosf(ang) * radius) - 10;
        int y = cy + (int)(sinf(ang) * radius) - 24;
        lv_obj_set_pos(g_loader_ring[i], x, y);
        // Fade the slice closest to the "top" up brightest to give the
        // ring a sense of rotation without spinning too aggressively.
        float phase = (base_deg / 360.0f + (float)i / LOADER_RING_COUNT);
        while (phase > 1.0f) phase -= 1.0f;
        int opa = 90 + (int)(120 * (0.5f + 0.5f * sinf(phase * 6.283f)));
        if (opa > 255) opa = 255;
        lv_obj_set_style_bg_opa(g_loader_ring[i], (lv_opa_t)opa, 0);
    }
}

static bool loader_ring_start(lv_obj_t *scr) {
    // PSRAM/heap sanity check: each ring slice is a tiny LVGL obj, so
    // this is really only a safety net for extreme low-heap conditions.
    if (esp_get_free_heap_size() < 20000) return false;
    for (int i = 0; i < LOADER_RING_COUNT; i++) {
        lv_obj_t *slice = lv_obj_create(scr);
        lv_obj_remove_style_all(slice);
        lv_obj_set_size(slice, 20, 48);
        lv_obj_set_style_bg_color(slice,
            i == 0 ? lv_color_hex(theme_accent())
                   : lv_color_hex(theme_primary()), 0);
        lv_obj_set_style_bg_opa(slice, 120, 0);
        lv_obj_set_style_radius(slice, 6, 0);
        lv_obj_set_style_border_width(slice, 0, 0);
        lv_obj_clear_flag(slice, LV_OBJ_FLAG_SCROLLABLE);
        lv_obj_clear_flag(slice, LV_OBJ_FLAG_CLICKABLE);
        lv_obj_move_background(slice);
        g_loader_ring[i] = slice;
    }
    g_loader_ring_active = true;
    g_loader_ring_t0     = millis();
    g_loader_ring_timer  = lv_timer_create(loader_ring_tick, 40, nullptr);
    loader_ring_tick(nullptr);
    return true;
}

static void loader_ring_stop() {
    if (g_loader_ring_timer) {
        lv_timer_del(g_loader_ring_timer);
        g_loader_ring_timer = nullptr;
    }
    for (int i = 0; i < LOADER_RING_COUNT; i++) g_loader_ring[i] = nullptr;
    g_loader_ring_active = false;
}

// ============================================================================
//  v7.0 -- FACTORY RESET modal
// ============================================================================
static lv_obj_t *g_factory_modal = nullptr;

static void factory_cancel_cb(lv_event_t *) {
    if (g_factory_modal) { lv_obj_del(g_factory_modal); g_factory_modal = nullptr; }
}
static void factory_confirm_cb(lv_event_t *) {
    if (g_factory_modal) { lv_obj_del(g_factory_modal); g_factory_modal = nullptr; }
    USBSerial.println("[factory] wiping NVS...");
    { Preferences p; p.begin("dcw",      false); p.clear(); p.end(); }
    { Preferences p; p.begin("wctheme",  false); p.clear(); p.end(); }
    { Preferences p; p.begin("appcache", false); p.clear(); p.end(); }   // retired app-list cache
    { Preferences p; p.begin("rtcsave",  false); p.clear(); p.end(); }
    delay(120);
    esp_restart();
}

static void show_factory_reset_modal() {
    if (g_factory_modal) return;
    lv_obj_t *scr = lv_scr_act();
    g_factory_modal = lv_obj_create(scr);
    lv_obj_remove_style_all(g_factory_modal);
    lv_obj_set_size(g_factory_modal, LCD_WIDTH, LCD_HEIGHT);
    lv_obj_align(g_factory_modal, LV_ALIGN_TOP_LEFT, 0, 0);
    lv_obj_set_style_bg_color(g_factory_modal, lv_color_hex(0x000000), 0);
    lv_obj_set_style_bg_opa(g_factory_modal, 210, 0);
    lv_obj_clear_flag(g_factory_modal, LV_OBJ_FLAG_SCROLLABLE);

    lv_obj_t *card = lv_obj_create(g_factory_modal);
    lv_obj_set_size(card, LCD_WIDTH - 60, 280);
    lv_obj_align(card, LV_ALIGN_CENTER, 0, 0);
    lv_obj_set_style_bg_color(card, lv_color_hex(theme_fg()), 0);
    lv_obj_set_style_bg_opa(card, LV_OPA_COVER, 0);
    lv_obj_set_style_border_color(card, lv_color_hex(theme_danger()), 0);
    lv_obj_set_style_border_width(card, 1, 0);
    lv_obj_set_style_radius(card, 22, 0);
    lv_obj_set_style_pad_all(card, 20, 0);
    lv_obj_clear_flag(card, LV_OBJ_FLAG_SCROLLABLE);

    lv_obj_t *eb = lv_label_create(card);
    lv_label_set_text(eb, "FACTORY RESET");
    lv_obj_set_style_text_color(eb, lv_color_hex(theme_danger()), 0);
    lv_obj_set_style_text_font(eb, &lv_font_montserrat_14, 0);
    lv_obj_set_style_text_letter_space(eb, 3, 0);
    lv_obj_align(eb, LV_ALIGN_TOP_MID, 0, 4);

    lv_obj_t *msg = lv_label_create(card);
    lv_label_set_text(msg,
        "This wipes theme, wallpaper index,\n"
        "favourites, app cache, and RTC\n"
        "snapshot from NVS, then reboots.");
    lv_obj_set_style_text_align(msg, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_style_text_color(msg, lv_color_hex(0xFFFFFF), 0);
    lv_obj_set_style_text_font(msg, &lv_font_montserrat_14, 0);
    lv_obj_set_width(msg, LCD_WIDTH - 120);
    lv_obj_align(msg, LV_ALIGN_TOP_MID, 0, 44);

    lv_obj_t *cancel = lv_btn_create(card);
    lv_obj_set_size(cancel, 130, 50);
    lv_obj_align(cancel, LV_ALIGN_BOTTOM_LEFT, 0, 0);
    lv_obj_set_style_bg_color(cancel, lv_color_hex(0x222222), 0);
    lv_obj_set_style_border_width(cancel, 0, 0);
    lv_obj_set_style_radius(cancel, 25, 0);
    lv_obj_t *cl = lv_label_create(cancel);
    lv_label_set_text(cl, "Cancel");
    lv_obj_set_style_text_color(cl, lv_color_hex(0xCCCCCC), 0);
    lv_obj_set_style_text_font(cl, &lv_font_montserrat_16, 0);
    lv_obj_center(cl);
    lv_obj_add_event_cb(cancel, factory_cancel_cb, LV_EVENT_CLICKED, NULL);

    lv_obj_t *confirm = lv_btn_create(card);
    lv_obj_set_size(confirm, 130, 50);
    lv_obj_align(confirm, LV_ALIGN_BOTTOM_RIGHT, 0, 0);
    lv_obj_set_style_bg_color(confirm, lv_color_hex(theme_danger()), 0);
    lv_obj_set_style_border_width(confirm, 0, 0);
    lv_obj_set_style_radius(confirm, 25, 0);
    lv_obj_t *rl = lv_label_create(confirm);
    lv_label_set_text(rl, "Reset  " LV_SYMBOL_TRASH);
    lv_obj_set_style_text_color(rl, lv_color_hex(0x000000), 0);
    lv_obj_set_style_text_font(rl, &lv_font_montserrat_16, 0);
    lv_obj_center(rl);
    lv_obj_add_event_cb(confirm, factory_confirm_cb, LV_EVENT_CLICKED, NULL);
}

// ============================================================================
//  v7.0 -- DEVELOPER INFO subview  (own screen; back arrow to Settings)
// ============================================================================
static lv_obj_t *g_dev_screen = nullptr;

static void dev_back_cb(lv_event_t *) {
    if (millis() - lastSwipeMs < CLICK_AFTER_SWIPE_MS) return;
    lv_scr_load_anim(screens[SCREEN_SETTINGS], LV_SCR_LOAD_ANIM_FADE_ON,
                     SCREEN_SWITCH_ANIM_MS, 0, true);
    current_screen = SCREEN_SETTINGS;
    g_dev_screen = nullptr;
}

static void show_developer_info() {
    g_dev_screen = lv_obj_create(NULL);
    lv_obj_set_style_bg_color(g_dev_screen, lv_color_hex(0x050A16), 0);
    lv_obj_set_style_bg_opa(g_dev_screen, LV_OPA_COVER, 0);
    lv_obj_clear_flag(g_dev_screen, LV_OBJ_FLAG_SCROLLABLE);

    nav_pill(g_dev_screen, LV_SYMBOL_LEFT "  Settings", LV_ALIGN_TOP_LEFT, 14, 14, dev_back_cb);
    nav_pill(g_dev_screen, LV_SYMBOL_HOME "  Clock", LV_ALIGN_TOP_RIGHT, -14, 14, settings_clock_cb);

    lv_obj_t *title = lv_label_create(g_dev_screen);
    lv_label_set_text(title, "Developer");
    lv_obj_set_style_text_color(title, lv_color_hex(0xFFFFFF), 0);
    lv_obj_set_style_text_font(title, &lv_font_montserrat_20, 0);
    lv_obj_align(title, LV_ALIGN_TOP_MID, 0, 62);

    // v1.7: opening this screen is the on-demand trigger for the measured
    // per-mode drain table, so it can be pulled without waiting for the
    // 30-minute summary.
    pm_energy_dump();

    char clock_txt[48];
    {
        uint32_t up = millis(), ls = g_last_sync_ms;
        if (!ls) snprintf(clock_txt, sizeof(clock_txt), "never synced this boot");
        else {
            uint32_t mins = (up - ls) / 60000UL;
            if (mins < 1)       snprintf(clock_txt, sizeof(clock_txt), "synced just now");
            else if (mins < 90) snprintf(clock_txt, sizeof(clock_txt), "synced %lu min ago", (unsigned long)mins);
            else                snprintf(clock_txt, sizeof(clock_txt), "synced %lu h ago", (unsigned long)(mins / 60));
        }
    }
    // v2.10: which app slots exist, right on the screen -- this is the answer
    // to "is the factory table actually flashed?" without a serial monitor.
    char slot_txt[112];
    snprintf(slot_txt, sizeof(slot_txt), "%s home, %s scratch",
             swap_boot_name(bk_home()), swap_boot_name(bk_transit()));
    char buf[900];
    snprintf(buf, sizeof(buf),
        "Firmware:  LauncherOS v7.0\n"
        "Theme:     %s (#%d)\n"
        "Style:     %s\n\n"
        "Free heap:   %u KB\n"
        "Free PSRAM:  %u KB\n"
        "CPU freq:    %u MHz\n\n"
        "Apps found:      %d\n"
        "Wallpapers:      %d\n"
        "Favourites:      %d\n"
        "Categories file: %s\n\n"
        "Power:     %s (%s)\n"
        "Awake %lum  idle %lum  dark %lum\n"
        "Batt: %d%%  %dmV%s\n\n"
        "Clock:  %s\n"
        "Slots:  %s\n"
        "Last messages:\n%s",
        theme_name_at(g_theme_idx), g_theme_idx,
        g_launcher_style == LS_PILL      ? "Pill list" :
        g_launcher_style == LS_COVERFLOW ? "3D CoverFlow" : "Grid",
        (unsigned)(ESP.getFreeHeap() / 1024),
        (unsigned)(ESP.getFreePsram() / 1024),
        (unsigned)getCpuFrequencyMhz(),
        g_app_count, g_photo_count, g_fav_count,
        g_cat_file_present ? "yes" : "no",
        pm_state_name(g_pmState), pm_prof().name,
        (unsigned long)(pm_dwell_ms(PM_ACTIVE, millis()) / 60000UL),
        (unsigned long)(pm_dwell_ms(PM_IDLE,   millis()) / 60000UL),
        (unsigned long)(pm_dwell_ms(PM_SCREEN_OFF, millis()) / 60000UL),
        g_has_pmu ? g_batt_pct : -1, g_batt_mv,
        (g_has_pmu && g_charging) ? " charging" : "",
        clock_txt, slot_txt, log_tail().c_str());
    lv_obj_t *info = lv_label_create(g_dev_screen);
    lv_label_set_text(info, buf);
    lv_obj_set_style_text_color(info, lv_color_hex(0xBBBBBB), 0);
    lv_obj_set_style_text_font(info, &lv_font_montserrat_14, 0);
    lv_obj_set_style_text_line_space(info, 4, 0);
    lv_obj_align(info, LV_ALIGN_CENTER, 0, 30);

    lv_scr_load_anim(g_dev_screen, LV_SCR_LOAD_ANIM_FADE_ON,
                     SCREEN_SWITCH_ANIM_MS, 0, false);
}

// ============================================================================
//  v7.0 -- WALLPAPER PICKER subview (standalone screen; back arrow).
//  Reuses the v6.4 tile-grid code (settings_rebuild_wp_grid) but hosts
//  it on its own screen instead of embedded in Settings.
// ============================================================================
static lv_obj_t *g_wp_picker_screen = nullptr;

static void wp_picker_back_cb(lv_event_t *) {
    if (millis() - lastSwipeMs < CLICK_AFTER_SWIPE_MS) return;
    lv_scr_load_anim(screens[SCREEN_SETTINGS], LV_SCR_LOAD_ANIM_FADE_ON,
                     SCREEN_SWITCH_ANIM_MS, 0, true);
    current_screen = SCREEN_SETTINGS;
    g_wp_picker_screen = nullptr;
    settings_wp_grid   = nullptr;
}

static void show_wallpaper_picker() {
    g_wp_picker_screen = lv_obj_create(NULL);
    lv_obj_set_style_bg_color(g_wp_picker_screen, lv_color_hex(0x050A16), 0);
    lv_obj_set_style_bg_opa(g_wp_picker_screen, LV_OPA_COVER, 0);
    lv_obj_clear_flag(g_wp_picker_screen, LV_OBJ_FLAG_SCROLLABLE);

    nav_pill(g_wp_picker_screen, LV_SYMBOL_LEFT "  Settings", LV_ALIGN_TOP_LEFT, 14, 14, wp_picker_back_cb);
    nav_pill(g_wp_picker_screen, LV_SYMBOL_HOME "  Clock", LV_ALIGN_TOP_RIGHT, -14, 14, settings_clock_cb);

    lv_obj_t *title = lv_label_create(g_wp_picker_screen);
    lv_label_set_text(title, "Wallpaper");
    lv_obj_set_style_text_color(title, lv_color_hex(0xFFFFFF), 0);
    lv_obj_set_style_text_font(title, &lv_font_montserrat_20, 0);
    lv_obj_align(title, LV_ALIGN_TOP_MID, 0, 62);

    settings_wp_grid = lv_obj_create(g_wp_picker_screen);
    lv_obj_set_size(settings_wp_grid, LCD_WIDTH - 30, LCD_HEIGHT - 120);
    lv_obj_align(settings_wp_grid, LV_ALIGN_TOP_MID, 0, 110);
    lv_obj_set_style_bg_opa(settings_wp_grid, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(settings_wp_grid, 0, 0);
    lv_obj_set_style_pad_all(settings_wp_grid, 6, 0);
    lv_obj_set_style_pad_row(settings_wp_grid, WP_TILE_GAP, 0);
    lv_obj_set_style_pad_column(settings_wp_grid, WP_TILE_GAP, 0);
    lv_obj_set_flex_flow(settings_wp_grid, LV_FLEX_FLOW_ROW_WRAP);
    lv_obj_set_flex_align(settings_wp_grid,
                          LV_FLEX_ALIGN_CENTER,
                          LV_FLEX_ALIGN_START,
                          LV_FLEX_ALIGN_START);
    lv_obj_set_scroll_dir(settings_wp_grid, LV_DIR_VER);
    lv_obj_set_scrollbar_mode(settings_wp_grid, LV_SCROLLBAR_MODE_AUTO);

    settings_rebuild_wp_grid();

    lv_scr_load_anim(g_wp_picker_screen, LV_SCR_LOAD_ANIM_FADE_ON,
                     SCREEN_SWITCH_ANIM_MS, 0, false);
}

// ============================================================================
//  v7.0 -- CARD-BASED SETTINGS screen (replaces the v6.4 embedded picker).
//  Card rows: brightness slider, theme + launcher-style + quick-swap
//  wallpaper dropdowns, WiFi / BLE / Haptics toggles, action buttons for
//  Reconnect WiFi / Deep Sleep / Wallpaper Picker / Developer Info /
//  Factory Reset.  The v6.4 storage summary is kept at the top; the full
//  wallpaper picker opens as its own screen from a card action.
// ============================================================================
// State backing for toggle cards.  Wired to the real subsystems on change.
// (Actual definitions live near the top of the file alongside
// g_cur_brightness so build_screen_settings() -- which appears earlier in
// the translation unit -- can read them.)

// Deferred rebuild helpers -- lv_async_call'd from dropdown callbacks so
// we don't delete the screen (and the dropdown widget hosting the click)
// while its own event is still on the LVGL stack.
static void rebuild_async_settings(void *) {
    rebuild_all_screens_and_reload(SCREEN_SETTINGS);
}

static void cards_on_brightness_cb(lv_event_t *e) {
    if (millis() - lastSwipeMs < CLICK_AFTER_SWIPE_MS) return;
    int v = lv_slider_get_value(lv_event_get_target(e));
    if (v < 20)  v = 20;
    if (v > 255) v = 255;
    if (g_set_bright_lbl) {
        char pb[8]; snprintf(pb, sizeof(pb), "%d%%", (v * 100 + 127) / 255);
        lv_label_set_text(g_set_bright_lbl, pb);
    }
    static_cast<Arduino_CO5300 *>(gfx)->setBrightness((uint8_t)v);
    g_cur_brightness    = (uint8_t)v;
    g_brightness_target = (uint8_t)v;
    g_prefs.begin("dcw", false);
    g_prefs.putInt("bright", v);
    g_prefs.end();
}
static void cards_on_theme_cb(lv_event_t *e) {
    if (millis() - lastSwipeMs < CLICK_AFTER_SWIPE_MS) return;
    int sel = lv_dropdown_get_selected(lv_event_get_target(e));
    if (sel == g_theme_idx) return;
    theme_save(sel);
    USBSerial.printf("[theme] -> %d (%s)\n", sel, theme_name_at(sel));
    lv_async_call(rebuild_async_settings, nullptr);
}
static void cards_on_style_cb(lv_event_t *e) {
    if (millis() - lastSwipeMs < CLICK_AFTER_SWIPE_MS) return;
    int sel = lv_dropdown_get_selected(lv_event_get_target(e));
    if (sel < 0 || sel > LS_GRID) return;
    if ((LauncherStyle)sel == g_launcher_style) return;
    g_launcher_style = (LauncherStyle)sel;
    launcher_style_save();
    USBSerial.printf("[style] -> %d\n", sel);
    // Only the Apps screen needs to change, but rebuild all for simplicity
    // (keeps the theme-change codepath and the style-change codepath in sync).
    lv_async_call(rebuild_async_settings, nullptr);
}
static void cards_on_quick_wp_cb(lv_event_t *e) {
    if (millis() - lastSwipeMs < CLICK_AFTER_SWIPE_MS) return;
    int sel = lv_dropdown_get_selected(lv_event_get_target(e));
    if (sel < 0 || sel >= g_photo_count) return;
    g_photo_idx = sel;
    refresh_wallpaper();
    save_wp_idx();
}
static void cards_on_wifi_cb(lv_event_t *e) {
    if (millis() - lastSwipeMs < CLICK_AFTER_SWIPE_MS) return;
    bool on = lv_obj_has_state(lv_event_get_target(e), LV_STATE_CHECKED);
    g_wifi_toggle = on;
    if (!on) wifi_shutdown();
    // If turned back on, the 12 h resync loop will re-connect on schedule.
}
static void cards_on_ble_cb(lv_event_t *e) {
    if (millis() - lastSwipeMs < CLICK_AFTER_SWIPE_MS) return;
    g_ble_toggle = lv_obj_has_state(lv_event_get_target(e), LV_STATE_CHECKED);
    wb_request(g_ble_toggle);        // loop() starts/stops BLE; never block here
    wb_update_card(true);
}
static void cards_on_haptics_cb(lv_event_t *e) {
    if (millis() - lastSwipeMs < CLICK_AFTER_SWIPE_MS) return;
    g_haptics_toggle = lv_obj_has_state(lv_event_get_target(e), LV_STATE_CHECKED);
    // No physical vibe motor exposed on this board -- kept as a UI stub
    // so the setting is persistent-ready for future hardware.
}
static void cards_on_hints_cb(lv_event_t *e) {
    if (millis() - lastSwipeMs < CLICK_AFTER_SWIPE_MS) return;
    wb_hints_set(lv_obj_has_state(lv_event_get_target(e), LV_STATE_CHECKED));
}
static void cards_open_wallpaper_cb(lv_event_t *) {
    if (millis() - lastSwipeMs < CLICK_AFTER_SWIPE_MS) return;
    show_wallpaper_picker();
}
static void cards_open_faces_cb(lv_event_t *) {
    if (millis() - lastSwipeMs < CLICK_AFTER_SWIPE_MS) return;
    if (!screens[SCREEN_FACES]) build_screen_faces();
    goto_screen(SCREEN_FACES);
}
static void cards_open_photos_cb(lv_event_t *) {
    // Photos tab removed: Settings > Wallpaper picks the photo background.
}
static void cards_open_developer_cb(lv_event_t *) {
    if (millis() - lastSwipeMs < CLICK_AFTER_SWIPE_MS) return;
    show_developer_info();
}
static void cards_factory_reset_cb(lv_event_t *) {
    if (millis() - lastSwipeMs < CLICK_AFTER_SWIPE_MS) return;
    show_factory_reset_modal();
}
static void cards_deep_sleep_cb(lv_event_t *) {
    if (millis() - lastSwipeMs < CLICK_AFTER_SWIPE_MS) return;
    deep_sleep_now();
}
static void cards_reconnect_wifi_cb(lv_event_t *) {
    if (millis() - lastSwipeMs < CLICK_AFTER_SWIPE_MS) return;
    batt_wifi_reconnect_all();
}

// v2.8: remount the card at runtime.  Apps, categories, wallpapers and the
// WATCH/wifi/config.txt network list all come off the SD card, so a card that
// arrived after boot was invisible until a power cycle.  Unmount first --
// SD_MMC.begin() on a live mount is not re-entrant -- then run the same scans
// setup() runs, so the launcher state matches the card that is actually there.
static void cards_resync_sd_cb(lv_event_t *) {
    if (millis() - lastSwipeMs < CLICK_AFTER_SWIPE_MS) return;
    ptt_flash("SD: rescanning...", 1200);
    SD_MMC.end();
    g_sd_ok = false;
    delay(120);
    g_sd_ok = sd_mount();
    if (g_sd_ok) {
        scan_apps();
        load_categories_txt();
        scan_photos();
        wf_resync();                  // faces, active face, font/photo background
        parse_wifi_config();          // the network list may have changed too
        char sbuf[48];
        snprintf(sbuf, sizeof(sbuf), "SD ok: %d apps", g_app_count);
        ptt_flash(sbuf, 1600);
    } else {
        ptt_flash("SD: no card found", 2200);
    }
    // The app / wallpaper counts are printed on this screen, so rebuild it.
    lv_obj_t *old = screens[SCREEN_SETTINGS];
    build_screen_settings();
    if (current_screen == SCREEN_SETTINGS) lv_scr_load(screens[SCREEN_SETTINGS]);
    if (old) lv_obj_del(old);
}
static void cards_open_wifi_cb(lv_event_t *) {
    if (millis() - lastSwipeMs < CLICK_AFTER_SWIPE_MS) return;
    wifi_screen_open(SCREEN_SETTINGS);
}

// ---- Xander-only theme table (v1.1.5) --------------------------------------
// These three looks colour ONLY the Xander screens.  The launcher keeps its
// own kThemes row unchanged.  Theme 1 matches Image 2 (cool), theme 2 matches
// Image 1 (gold / Xander Watchorn); theme 0 stays the OG Ink & Brass look.
struct XanderPal {
    const char *name;
    uint32_t bg, ink, accent, oxblood, parchment, smoke, moss, dim, off, cool;
    uint32_t bg2, blue, purple, warm;
};
static const XanderPal kXPals[3] = {
    { "Ink & Brass (OG)", 0x0B0A0C, 0x0B0A0C, 0xFFC24B, 0x8E2A38,
      0xFFFFFF, 0xB39A72, 0x9CCB8C, 0x24201A, 0x1B5E8A, 0x00B4FF,
      0x0B0A0C, 0x00B4FF, 0x8E2A38, 0xB39A72 },
    { "Moonlit Blue (Image 2)", 0x05070D, 0x0A101C, 0xFFD27A, 0xFF5C7A,
      0xFFFFFF, 0x8FA3BF, 0x3BE8A5, 0x1C2638, 0x52637D, 0x22D3FF,
      0x160E2C, 0x3B82F6, 0x8B5CF6, 0xFFB45A },
    { "Watchorn Gold (Image 1)", 0x050403, 0x0B0805, 0xFFC94A, 0xC0392B,
      0xFFFFFF, 0xB89B62, 0xFFD98A, 0x2A1D0C, 0x6B5528, 0xFFC94A,
      0x140D05, 0xFFC94A, 0x9A6B22, 0xFFE08A },
};
static int g_x_theme = 0;
#define XPAL_FIELD(f) (kXPals[(g_x_theme >= 0 && g_x_theme < 3) ? g_x_theme : 0].f)
static inline uint32_t x_bg()        { return XPAL_FIELD(bg); }
static inline uint32_t x_ink()       { return XPAL_FIELD(ink); }
static inline uint32_t x_accent()    { return XPAL_FIELD(accent); }
static inline uint32_t x_oxblood()   { return XPAL_FIELD(oxblood); }
static inline uint32_t x_parchment() { return XPAL_FIELD(parchment); }
static inline uint32_t x_smoke()     { return XPAL_FIELD(smoke); }
static inline uint32_t x_moss()      { return XPAL_FIELD(moss); }
static inline uint32_t x_dim()       { return XPAL_FIELD(dim); }
static inline uint32_t x_off()       { return XPAL_FIELD(off); }
static inline uint32_t x_cool()      { return XPAL_FIELD(cool); }
static inline uint32_t x_bg2()       { return XPAL_FIELD(bg2); }
static inline uint32_t x_blue()      { return XPAL_FIELD(blue); }
static inline uint32_t x_purple()    { return XPAL_FIELD(purple); }
static inline uint32_t x_warm()      { return XPAL_FIELD(warm); }
static inline bool     x_og()        { return g_x_theme == 0; }
static inline bool     x_ext()       { return g_x_theme > 0; }
static inline bool     x_coolT()     { return g_x_theme == 1; }
static inline bool     x_goldT()     { return g_x_theme == 2; }

// ---- vector primitives, icons and painted hero art for the image themes ---
static bool x_back();
static void x_goto_top(int top);
static uint32_t x_mixc(uint32_t a, uint32_t b, int p) {
    if (p <= 0) return a;
    if (p >= 256) return b;
    return ((((a >> 16) & 255) * (256 - p) + ((b >> 16) & 255) * p) >> 8) << 16 |
           ((((a >> 8) & 255) * (256 - p) + ((b >> 8) & 255) * p) >> 8) << 8 |
           (((a & 255) * (256 - p) + (b & 255) * p) >> 8);
}
static inline void xt_px(lv_color_t *b, int w, int h, int x, int y, uint32_t c) {
    if (x >= 0 && x < w && y >= 0 && y < h)
        b[y * w + x] = lv_color_make((uint8_t)(c >> 16), (uint8_t)(c >> 8), (uint8_t)c);
}
static void xt_fill(lv_color_t *b, int w, int h, uint32_t c) {
    lv_color_t v = lv_color_make((uint8_t)(c >> 16), (uint8_t)(c >> 8), (uint8_t)c);
    for (int i = 0; i < w * h; i++) b[i] = v;
}
static void xt_line(lv_color_t *b, int w, int h, int x0, int y0, int x1, int y1, uint32_t c) {
    int dx = abs(x1 - x0), sx = x0 < x1 ? 1 : -1;
    int dy = -abs(y1 - y0), sy = y0 < y1 ? 1 : -1, err = dx + dy;
    for (;;) {
        xt_px(b, w, h, x0, y0, c);
        if (x0 == x1 && y0 == y1) break;
        int e2 = 2 * err;
        if (e2 >= dy) { err += dy; x0 += sx; }
        if (e2 <= dx) { err += dx; y0 += sy; }
    }
}
static void xt_circle(lv_color_t *b, int w, int h, int cx, int cy, int r, uint32_t c) {
    int x = r, y = 0, e = 1 - r;
    while (x >= y) {
        xt_px(b,w,h,cx+x,cy+y,c); xt_px(b,w,h,cx+y,cy+x,c);
        xt_px(b,w,h,cx-y,cy+x,c); xt_px(b,w,h,cx-x,cy+y,c);
        xt_px(b,w,h,cx-x,cy-y,c); xt_px(b,w,h,cx-y,cy-x,c);
        xt_px(b,w,h,cx+y,cy-x,c); xt_px(b,w,h,cx+x,cy-y,c);
        y++;
        if (e < 0) e += 2 * y + 1; else { x--; e += 2 * (y - x) + 1; }
    }
}
static void xt_disc(lv_color_t *b, int w, int h, int cx, int cy, int r, uint32_t c) {
    for (int y = -r; y <= r; y++) for (int x = -r; x <= r; x++)
        if (x * x + y * y <= r * r) xt_px(b, w, h, cx + x, cy + y, c);
}
static void xt_ellipse(lv_color_t *b, int w, int h, int cx, int cy, int rx, int ry, uint32_t c) {
    int px = cx + rx, py = cy;
    for (int i = 1; i <= 40; i++) {
        float a = (float)i * 0.1570796f;
        int nx = cx + (int)(cosf(a) * rx), ny = cy + (int)(sinf(a) * ry);
        xt_line(b, w, h, px, py, nx, ny, c);
        px = nx; py = ny;
    }
}
static lv_obj_t *xt_canvas(lv_obj_t *p, int x, int y, int w, int h, lv_color_t **out) {
    size_t n = (size_t)w * h * sizeof(lv_color_t);
    lv_color_t *buf = (lv_color_t *)heap_caps_malloc(n, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!buf) buf = (lv_color_t *)heap_caps_malloc(n, MALLOC_CAP_8BIT);
    if (!buf) return nullptr;
    lv_obj_t *c = lv_canvas_create(p);
    lv_obj_set_pos(c, x, y);
    lv_canvas_set_buffer(c, buf, w, h, LV_IMG_CF_TRUE_COLOR);
    lv_obj_clear_flag(c, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_clear_flag(c, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_event_cb(c, lui_canvas_free, LV_EVENT_DELETE, buf);
    *out = buf;
    return c;
}

static void xt_icon_paint(lv_color_t *b, int w, int h, int k, uint32_t c, uint32_t bg) {
    int cx = w / 2, cy = h / 2;
    switch (k) {
    case 0: // gamepad
        xt_line(b,w,h,5,10,9,8,c); xt_line(b,w,h,9,8,15,8,c); xt_line(b,w,h,15,8,19,10,c);
        xt_line(b,w,h,19,10,19,14,c); xt_line(b,w,h,19,14,17,16,c); xt_line(b,w,h,17,16,15,14,c);
        xt_line(b,w,h,15,14,9,14,c); xt_line(b,w,h,9,14,7,16,c); xt_line(b,w,h,7,16,5,14,c);
        xt_line(b,w,h,5,14,5,10,c); xt_line(b,w,h,7,11,11,11,c); xt_line(b,w,h,9,9,9,13,c);
        xt_disc(b,w,h,15,11,1,c); xt_disc(b,w,h,17,13,1,c); break;
    case 1: // sigma
        xt_line(b,w,h,6,5,18,5,c); xt_line(b,w,h,18,5,11,11,c);
        xt_line(b,w,h,11,11,18,19,c); xt_line(b,w,h,18,19,6,19,c); break;
    case 2: // flask
        xt_line(b,w,h,9,4,15,4,c); xt_line(b,w,h,10,4,10,10,c); xt_line(b,w,h,14,4,14,10,c);
        xt_line(b,w,h,10,10,5,19,c); xt_line(b,w,h,5,19,19,19,c); xt_line(b,w,h,19,19,14,10,c);
        xt_line(b,w,h,8,15,16,15,c); break;
    case 3: // atom
        xt_ellipse(b,w,h,cx,cy,9,4,c); xt_ellipse(b,w,h,cx,cy,4,9,c); xt_disc(b,w,h,cx,cy,1,c); break;
    case 4: // gear
        xt_circle(b,w,h,cx,cy,6,c); xt_circle(b,w,h,cx,cy,2,c);
        for (int i = 0; i < 8; i++) { float a = (float)i * 0.785398f;
            xt_line(b,w,h,cx+(int)(cosf(a)*6),cy+(int)(sinf(a)*6),
                          cx+(int)(cosf(a)*10),cy+(int)(sinf(a)*10),c); }
        break;
    case 5: // code < >
        xt_line(b,w,h,9,7,5,12,c); xt_line(b,w,h,5,12,9,17,c);
        xt_line(b,w,h,15,7,19,12,c); xt_line(b,w,h,19,12,15,17,c);
        xt_line(b,w,h,13,6,11,18,c); break;
    case 6: // key
        xt_circle(b,w,h,cx-4,cy,4,c); xt_line(b,w,h,cx,cy,cx+9,cy,c);
        xt_line(b,w,h,cx+6,cy,cx+6,cy+4,c); xt_line(b,w,h,cx+9,cy,cx+9,cy+4,c); break;
    case 7: // patterns
        xt_disc(b,w,h,7,7,2,c); xt_disc(b,w,h,17,7,2,c);
        xt_disc(b,w,h,7,17,2,c); xt_disc(b,w,h,17,17,2,c); break;
    case 8: // open book
        xt_line(b,w,h,3,7,11,9,c); xt_line(b,w,h,11,9,21,7,c); xt_line(b,w,h,3,7,3,18,c);
        xt_line(b,w,h,3,18,11,20,c); xt_line(b,w,h,21,7,21,18,c); xt_line(b,w,h,21,18,11,20,c);
        xt_line(b,w,h,11,9,11,20,c); break;
    case 9: // mic
        xt_ellipse(b,w,h,cx,8,3,5,c); xt_line(b,w,h,cx,15,cx,19,c);
        xt_line(b,w,h,cx-5,19,cx+5,19,c); xt_line(b,w,h,cx-5,12,cx-5,16,c);
        xt_line(b,w,h,cx+5,12,cx+5,16,c); break;
    case 10: // sparkles
        xt_line(b,w,h,cx,4,cx,18,c); xt_line(b,w,h,5,cx,19,cx,c);
        xt_line(b,w,h,cx-4,cy-4,cx+4,cy+4,c); xt_line(b,w,h,cx+4,cy-4,cx-4,cy+4,c); break;
    case 11: // layers
        xt_line(b,w,h,cx,4,4,9,c); xt_line(b,w,h,cx,4,20,9,c);
        xt_line(b,w,h,4,9,cx,14,c); xt_line(b,w,h,20,9,cx,14,c);
        xt_line(b,w,h,4,15,cx,20,c); xt_line(b,w,h,20,15,cx,20,c); break;
    case 12: // bars
        xt_line(b,w,h,6,18,6,12,c); xt_line(b,w,h,10,18,10,8,c);
        xt_line(b,w,h,14,18,14,11,c); xt_line(b,w,h,18,18,18,5,c);
        xt_line(b,w,h,4,20,20,20,c); break;
    case 13: // grid more
        xt_line(b,w,h,6,6,10,6,c); xt_line(b,w,h,6,6,6,10,c);
        xt_line(b,w,h,14,6,18,6,c); xt_line(b,w,h,18,6,18,10,c);
        xt_line(b,w,h,6,14,6,18,c); xt_line(b,w,h,6,18,10,18,c);
        xt_line(b,w,h,14,18,18,18,c); xt_line(b,w,h,18,14,18,18,c); break;
    case 14: // crescent
        xt_disc(b,w,h,cx,cy,9,c); xt_disc(b,w,h,cx+4,cy-2,9,bg); break;
    case 15: // X monogram
        xt_line(b,w,h,5,5,19,19,c); xt_line(b,w,h,19,5,5,19,c); break;
    case 16: // crown
        xt_line(b,w,h,5,17,5,10,c); xt_line(b,w,h,5,10,9,14,c); xt_line(b,w,h,9,14,12,7,c);
        xt_line(b,w,h,12,7,15,14,c); xt_line(b,w,h,15,14,19,10,c); xt_line(b,w,h,19,10,19,17,c);
        xt_line(b,w,h,5,17,19,17,c); break;
    case 17: // DNA
        for (int y = 4; y <= 19; y++) {
            int o = (int)(5 * sinf((float)(y - 4) * 0.6f));
            xt_px(b,w,h,cx + o, y, c); xt_px(b,w,h,cx - o, y, c);
        }
        xt_line(b,w,h,cx-4,7,cx+4,7,c); xt_line(b,w,h,cx-5,11,cx+5,11,c);
        xt_line(b,w,h,cx-4,15,cx+4,15,c); break;
    case 18: // terminal >_
        xt_line(b,w,h,7,7,15,12,c); xt_line(b,w,h,15,12,7,17,c);
        xt_line(b,w,h,12,18,19,18,c); break;
    default: break;
    }
}
static lv_obj_t *xt_icon(lv_obj_t *p, int x, int y, int kind, uint32_t col, uint32_t bg) {
    lv_color_t *b = nullptr;
    lv_obj_t *c = xt_canvas(p, x, y, 24, 24, &b);
    if (!c) return nullptr;
    xt_fill(b, 24, 24, bg);
    xt_icon_paint(b, 24, 24, kind, col, bg);
    lv_obj_invalidate(c);
    return c;
}

static void xt_art_paint(lv_color_t *b, int w, int h, int kind, uint32_t col) {
    uint32_t bg = x_ink();
    uint32_t dim = x_mixc(bg, col, 70);
    xt_fill(b, w, h, x_mixc(bg, col, 22));
    int cx = w / 2, cy = h / 2;
    switch (kind) {
    case 0: // cube
        xt_line(b,w,h,20,10,44,10,col); xt_line(b,w,h,44,10,52,16,col); xt_line(b,w,h,52,16,52,26,col);
        xt_line(b,w,h,52,26,44,32,col); xt_line(b,w,h,44,32,20,32,col); xt_line(b,w,h,20,32,12,26,col);
        xt_line(b,w,h,12,26,12,16,col); xt_line(b,w,h,12,16,20,10,col);
        xt_line(b,w,h,20,10,28,16,col); xt_line(b,w,h,28,16,52,16,col); xt_line(b,w,h,28,16,28,26,col);
        xt_line(b,w,h,28,26,12,26,col); xt_line(b,w,h,28,26,44,32,col); break;
    case 1: // curve on grid
        xt_line(b,w,h,10,30,54,30,dim); xt_line(b,w,h,10,30,10,8,dim);
        xt_line(b,w,h,22,8,22,30,dim); xt_line(b,w,h,34,8,34,30,dim); xt_line(b,w,h,46,8,46,30,dim);
        for (int x = 12; x < 54; x++) { int y = 26 - (int)(10 * sinf((float)(x - 12) * 0.16f)) - (x - 12) / 4;
            xt_px(b,w,h,x,y,col); xt_px(b,w,h,x,y+1,col); }
        break;
    case 2: // molecule
        { const int px[6] = {16,32,46,42,26,12}, py[6] = {12,8,16,28,32,24};
          for (int i = 0; i < 6; i++) { int j = (i + 1) % 6; xt_line(b,w,h,px[i],py[i],px[j],py[j],col);
            xt_circle(b,w,h,px[i],py[i],4,col); }
          xt_circle(b,w,h,29,20,3,col); } break;
    case 3: // galaxy spiral
        xt_ellipse(b,w,h,cx,cy,24,8,col); xt_ellipse(b,w,h,cx,cy,16,5,col);
        xt_ellipse(b,w,h,cx,cy,8,3,col); xt_disc(b,w,h,cx,cy,2,col); break;
    case 4: // gear
        xt_circle(b,w,h,cx,cy,13,col); xt_circle(b,w,h,cx,cy,6,col);
        for (int i = 0; i < 10; i++) { float a = (float)i * 0.628318f;
            xt_line(b,w,h,cx+(int)(cosf(a)*13),cy+(int)(sinf(a)*13),
                          cx+(int)(cosf(a)*18),cy+(int)(sinf(a)*18),col); }
        break;
    default: break;
    }
}
static lv_obj_t *xt_art(lv_obj_t *p, int x, int y, int kind, uint32_t col) {
    lv_color_t *b = nullptr;
    lv_obj_t *c = xt_canvas(p, x, y, 64, 38, &b);
    if (!c) return nullptr;
    xt_art_paint(b, 64, 38, kind, col);
    lv_obj_invalidate(c);
    return c;
}

static void xt_hero_paint(lv_color_t *b, int w, int h, int kind) {
    if (kind == 1 || kind == 2) {
        uint32_t top = kind == 1 ? 0x05060F : 0x130A24;
        uint32_t bot = kind == 1 ? 0x2A1A50 : 0x4A2436;
        for (int y = 0; y < h; y++) {
            int ty = y * 256 / h;
            uint32_t base = x_mixc(top, bot, ty);
            for (int x = 0; x < w; x++) {
                uint32_t c = base;
                if (((x * 37 + y * 91) % 211) == 0 && y < h - 28) c = 0xBFD4FF;
                if (kind == 1) {
                    int dx = x - 338, dy = y - 38, d2 = dx * dx + dy * dy;
                    if (d2 <= 19 * 19) c = 0xE8F1FF;
                    else if (d2 <= 32 * 32) { int g = 100 - (int)sqrtf((float)d2) * 2; if (g > 0) c = x_mixc(c, 0x7FA8FF, g); }
                } else {
                    int dx = x - 332, dy = y - (h - 46), d2 = dx * dx + dy * dy;
                    if (d2 <= 34 * 34) { int g = 120 - (int)sqrtf((float)d2) * 2; if (g > 0) c = x_mixc(c, 0xFF9B52, g); }
                    if (d2 <= 16 * 16) c = 0xFFD08A;
                }
                int y1, y2;
                if (kind == 1) {
                    y1 = h - 34 - lui_tri(x, 88, 44, 12) - lui_tri(x, 31, 12, 4);
                    y2 = h - 16 - lui_tri(x, 120, 28, 70) - lui_tri(x, 43, 11, 20);
                } else {
                    y1 = h - 44 - lui_tri(x, 82, 42, 22) - lui_tri(x, 29, 12, 8);
                    y2 = h - 20 - lui_tri(x, 112, 26, 55) - lui_tri(x, 39, 10, 17);
                }
                if (y >= y1) c = kind == 1 ? 0x2A2058 : 0x321C44;
                if (y >= y2) c = kind == 1 ? 0x100E24 : 0x160C20;
                xt_px(b, w, h, x, y, c);
            }
        }
        return;
    }
    for (int y = 0; y < h; y++) {
        for (int x = 0; x < w; x++) {
            uint32_t c = x_mixc(0x050302, 0x1A1006, y * 160 / h);
            if (kind == 3) {
                int dx = x - 205, dy = y - 40, d2 = dx * dx + dy * dy;
                if (d2 <= 30 * 30) {
                    c = x_mixc(0xE89B22, 0xFFE7A0, 128 + dy * 120 / 30);
                    if (((x * 13 + y * 7) % 37) == 0) c = 0xD8921E;
                } else if (d2 <= 52 * 52) {
                    int g = 100 - (int)sqrtf((float)d2) * 2;
                    if (g > 0) c = x_mixc(c, 0xFFB21C, g);
                }
                if ((y == 24 + (int)(4 * sinf(x * 0.04f)) || y == 52 + (int)(3 * sinf(x * 0.05f + 1.2f))) && (x < 170 || x > 240))
                    c = x_mixc(c, 0x8A5A16, 120);
                int fx = x - 205;
                bool cloak = (y > 44 && y < h - 4 && abs(fx) < (int)((y - 42) * 0.55f) && (y < 70 || fx < 18));
                bool head = (dx * dx + (y - 46) * (y - 46) <= 25);
                if (cloak || head) c = 0x050302;
                if (y > h - 10 - lui_tri(x, 60, 8, 10)) c = 0x080502;
            } else {
                if (x < 112 || x > 298) {
                    int sy = (y / 22) % 2;
                    if ((y % 22) == 0) c = 0x2A1C0A;
                    else {
                        int bx = (x < 112 ? x : x - 298) / 11;
                        c = (((bx * 7 + sy * 3) % 5) == 0) ? 0x1A1106 : 0x0B0703;
                    }
                }
                int dx = x - 205, dy = y - 42, d2 = dx * dx + dy * dy;
                if (d2 < 60 * 60 && x >= 112 && x <= 298) {
                    int g = 110 - (int)sqrtf((float)d2) * 2;
                    if (g > 0) c = x_mixc(c, 0xFFA51E, g);
                }
                if (y >= 48 && y <= 70) {
                    int t = y - 48, lx0 = 161 - t / 4, lx1 = 203 - t / 6;
                    int rx0 = 207 + t / 6, rx1 = 249 + t / 4;
                    if ((x >= lx0 && x <= lx1) || (x >= rx0 && x <= rx1)) {
                        c = (x == lx1 || x == rx0) ? 0xFFF0B8 : x_mixc(0xFFD060, 0xFFF5CE, t * 8);
                        if (y == 55 || y == 58 || y == 61) c = x_mixc(c, 0x8A5A16, 120);
                    }
                }
                if (y >= 71 && y <= 74 && x >= 157 && x <= 253) c = 0x5A3A10;
            }
            xt_px(b, w, h, x, y, c);
        }
    }
}
static lv_obj_t *xt_hero(lv_obj_t *p, int x, int y, int w, int h, int kind) {
    lv_color_t *b = nullptr;
    lv_obj_t *c = xt_canvas(p, x, y, w, h, &b);
    if (!c) return nullptr;
    xt_hero_paint(b, w, h, kind);
    lv_obj_invalidate(c);
    return c;
}

static lv_obj_t *xt_row(lv_obj_t *p, const char *txt, uint32_t border,
                        int icon, int art, uint32_t iconCol, uint32_t chevCol,
                        bool active, bool glow, bool gold,
                        lv_event_cb_t cb, intptr_t ud) {
    lv_obj_t *b = lv_btn_create(p);
    lv_obj_remove_style_all(b);
    lv_obj_clear_flag(b, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_width(b, LV_PCT(100));
    lv_obj_set_height(b, gold ? 46 : 50);
    lv_obj_set_style_bg_color(b, lv_color_hex(x_ink()), 0);
    lv_obj_set_style_bg_opa(b, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(b, gold ? 14 : 18, 0);
    lv_obj_set_style_border_color(b, lv_color_hex(border), 0);
    lv_obj_set_style_border_width(b, active ? 2 : 1, 0);
    if (glow) {
        lv_obj_set_style_shadow_color(b, lv_color_hex(border), 0);
        lv_obj_set_style_shadow_width(b, 12, 0);
        lv_obj_set_style_shadow_opa(b, 120, 0);
    }
    lv_obj_set_style_bg_opa(b, LV_OPA_60, LV_STATE_PRESSED);
    if (icon >= 0) xt_icon(b, 9, gold ? 11 : 13, icon, iconCol, x_ink());
    lv_obj_t *l = lv_label_create(b);
    lv_label_set_text(l, txt);
    lv_label_set_long_mode(l, LV_LABEL_LONG_DOT);
    lv_obj_set_width(l, art >= 0 ? 222 : (icon >= 0 ? LCD_WIDTH - 112 : LCD_WIDTH - 118));
    lv_obj_set_style_text_color(l, lv_color_hex(x_parchment()), 0);
    lv_obj_set_style_text_font(l, &lv_font_montserrat_18, 0);
    lv_obj_align(l, LV_ALIGN_LEFT_MID, icon >= 0 ? 38 : 14, 0);
    if (art >= 0) xt_art(b, 270, 6, art, iconCol);
    lv_obj_t *ch = lv_label_create(b);
    lv_label_set_text(ch, LV_SYMBOL_RIGHT);
    lv_obj_set_style_text_color(ch, lv_color_hex(chevCol), 0);
    lv_obj_set_style_text_font(ch, &lv_font_montserrat_14, 0);
    lv_obj_align(ch, LV_ALIGN_RIGHT_MID, -10, 0);
    if (cb) lv_obj_add_event_cb(b, cb, LV_EVENT_CLICKED, (void *)ud);
    return b;
}

static lv_obj_t *xt_chip(lv_obj_t *p, const char *txt, int w, uint32_t bd,
                         lv_event_cb_t cb, intptr_t ud) {
    lv_obj_t *b = lv_btn_create(p);
    lv_obj_remove_style_all(b);
    lv_obj_clear_flag(b, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_size(b, w, 30);
    lv_obj_set_style_bg_color(b, lv_color_hex(x_ink()), 0);
    lv_obj_set_style_bg_opa(b, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(b, 15, 0);
    lv_obj_set_style_border_color(b, lv_color_hex(bd), 0);
    lv_obj_set_style_border_width(b, 1, 0);
    lv_obj_t *l = lv_label_create(b);
    lv_label_set_text(l, txt);
    lv_obj_set_style_text_color(l, lv_color_hex(x_parchment()), 0);
    lv_obj_set_style_text_font(l, &lv_font_montserrat_12, 0);
    lv_obj_center(l);
    if (cb) lv_obj_add_event_cb(b, cb, LV_EVENT_CLICKED, (void *)ud);
    return b;
}
static lv_obj_t *xt_tile(lv_obj_t *p, const char *txt, int icon, uint32_t bd,
                         uint32_t iconCol, lv_event_cb_t cb, intptr_t ud) {
    lv_obj_t *b = lv_btn_create(p);
    lv_obj_remove_style_all(b);
    lv_obj_clear_flag(b, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_size(b, 86, 70);
    lv_obj_set_style_bg_color(b, lv_color_hex(x_ink()), 0);
    lv_obj_set_style_bg_opa(b, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(b, 14, 0);
    lv_obj_set_style_border_color(b, lv_color_hex(bd), 0);
    lv_obj_set_style_border_width(b, 1, 0);
    xt_icon(b, 31, 8, icon, iconCol, x_ink());
    lv_obj_t *l = lv_label_create(b);
    lv_label_set_text(l, txt);
    lv_obj_set_style_text_color(l, lv_color_hex(x_parchment()), 0);
    lv_obj_set_style_text_font(l, &lv_font_montserrat_12, 0);
    lv_obj_align(l, LV_ALIGN_BOTTOM_MID, 0, -8);
    if (cb) lv_obj_add_event_cb(b, cb, LV_EVENT_CLICKED, (void *)ud);
    return b;
}
static void xt_bars(lv_obj_t *p, int cx, int cy, uint32_t col, bool big) {
    static const uint8_t hb[5] = { 8, 16, 22, 12, 6 };
    static const uint8_t hp[7] = { 10, 18, 28, 16, 24, 12, 8 };
    int n = big ? 7 : 5, gap = big ? 5 : 4, bw = 3;
    int total = n * bw + (n - 1) * gap, x = cx - total / 2;
    for (int i = 0; i < n; i++) {
        int bh = big ? hp[i] : hb[i];
        lv_obj_t *b = lv_obj_create(p);
        lv_obj_remove_style_all(b);
        lv_obj_clear_flag(b, LV_OBJ_FLAG_CLICKABLE);
        lv_obj_clear_flag(b, LV_OBJ_FLAG_SCROLLABLE);
        lv_obj_set_size(b, bw, bh);
        lv_obj_set_pos(b, x + i * (bw + gap), cy - bh / 2);
        lv_obj_set_style_bg_color(b, lv_color_hex(col), 0);
        lv_obj_set_style_bg_opa(b, LV_OPA_COVER, 0);
        lv_obj_set_style_radius(b, 1, 0);
    }
}
static void xt_crescent(lv_obj_t *p, int x, int y, int d, uint32_t col) {
    lv_obj_t *o = lv_obj_create(p);
    lv_obj_remove_style_all(o);
    lv_obj_clear_flag(o, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_clear_flag(o, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_pos(o, x, y);
    lv_obj_set_size(o, d, d);
    lv_obj_set_style_radius(o, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_color(o, lv_color_hex(col), 0);
    lv_obj_set_style_bg_opa(o, LV_OPA_COVER, 0);
    lv_obj_set_style_shadow_color(o, lv_color_hex(col), 0);
    lv_obj_set_style_shadow_width(o, 10, 0);
    lv_obj_set_style_shadow_opa(o, 100, 0);
    lv_obj_t *i = lv_obj_create(p);
    lv_obj_remove_style_all(i);
    lv_obj_clear_flag(i, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_clear_flag(i, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_pos(i, x + d * 35 / 100, y - d * 8 / 100);
    lv_obj_set_size(i, d - 2, d - 2);
    lv_obj_set_style_radius(i, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_color(i, lv_color_hex(x_bg()), 0);
    lv_obj_set_style_bg_opa(i, LV_OPA_COVER, 0);
}
static void xt_mono(lv_obj_t *p, int cx, int y, int size, uint32_t col) {
    static const lv_point_t a18[] = { {0,0}, {16,16} }, b18[] = { {16,0}, {0,16} };
    static const lv_point_t a26[] = { {0,0}, {24,24} }, b26[] = { {24,0}, {0,24} };
    const lv_point_t *a = size > 18 ? a26 : a18;
    const lv_point_t *b = size > 18 ? b26 : b18;
    int n = size > 18 ? 2 : 2;
    for (int i = 0; i < 2; i++) {
        lv_obj_t *l = lv_line_create(p);
        lv_line_set_points(l, i ? b : a, n);
        lv_obj_set_pos(l, cx - size / 2, y);
        lv_obj_set_style_line_color(l, lv_color_hex(col), 0);
        lv_obj_set_style_line_width(l, 2, 0);
        lv_obj_set_style_line_rounded(l, true, 0);
        lv_obj_clear_flag(l, LV_OBJ_FLAG_CLICKABLE);
    }
}
static lv_point_t xt_orbit1[49], xt_orbit2[49], xt_wave1[33], xt_wave2[33];
static void xt_orbit(lv_obj_t *p, int cx, int cy, int rx, int ry, uint32_t col, int opa, bool second) {
    lv_point_t *pts = second ? xt_orbit2 : xt_orbit1;
    for (int i = 0; i < 49; i++) {
        float a = (float)i * 6.2831853f / 48.0f;
        pts[i].x = cx + (int)(cosf(a) * rx);
        pts[i].y = cy + (int)(sinf(a) * ry);
    }
    lv_obj_t *l = lv_line_create(p);
    lv_line_set_points(l, pts, 49);
    lv_obj_set_style_line_color(l, lv_color_hex(col), 0);
    lv_obj_set_style_line_width(l, 1, 0);
    lv_obj_set_style_line_opa(l, opa, 0);
    lv_obj_clear_flag(l, LV_OBJ_FLAG_CLICKABLE);
}
static void xt_wave(lv_obj_t *p, int cx, int baseY, int halfW, int amp, float ph, uint32_t col, int width, int opa, bool second) {
    lv_point_t *pts = second ? xt_wave2 : xt_wave1;
    for (int i = 0; i < 33; i++) {
        int x = cx - halfW + (2 * halfW * i) / 32;
        pts[i].x = x;
        pts[i].y = baseY + (int)(sinf((float)i * 0.42f + ph) * amp);
    }
    lv_obj_t *l = lv_line_create(p);
    lv_line_set_points(l, pts, 33);
    lv_obj_set_style_line_color(l, lv_color_hex(col), 0);
    lv_obj_set_style_line_width(l, width, 0);
    lv_obj_set_style_line_opa(l, opa, 0);
    lv_obj_clear_flag(l, LV_OBJ_FLAG_CLICKABLE);
}
static void xt_root_back_cb(lv_event_t *) {
    if (millis() - lastSwipeMs < CLICK_AFTER_SWIPE_MS) return;
    if (!x_back()) x_goto_top(1);
}
static void xt_back_btn(lv_obj_t *p) {
    lv_obj_t *b = lv_btn_create(p);
    lv_obj_remove_style_all(b);
    lv_obj_clear_flag(b, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_size(b, 44, 38);
    lv_obj_set_pos(b, 8, 6);
    lv_obj_set_style_bg_opa(b, LV_OPA_TRANSP, 0);
    lv_obj_t *l = lv_label_create(b);
    lv_label_set_text(l, LV_SYMBOL_LEFT);
    lv_obj_set_style_text_color(l, lv_color_hex(x_accent()), 0);
    lv_obj_set_style_text_font(l, &lv_font_montserrat_20, 0);
    lv_obj_center(l);
    lv_obj_add_event_cb(b, xt_root_back_cb, LV_EVENT_CLICKED, NULL);
}
static void xt_top_dots(lv_obj_t *p) {
    for (int i = 0; i < 3; i++) {
        lv_obj_t *d = lv_obj_create(p);
        lv_obj_remove_style_all(d);
        lv_obj_clear_flag(d, LV_OBJ_FLAG_CLICKABLE);
        lv_obj_clear_flag(d, LV_OBJ_FLAG_SCROLLABLE);
        lv_obj_set_pos(d, 362 + i * 9, 16);
        lv_obj_set_size(d, 4, 4);
        lv_obj_set_style_radius(d, LV_RADIUS_CIRCLE, 0);
        lv_obj_set_style_bg_color(d, lv_color_hex(x_smoke()), 0);
        lv_obj_set_style_bg_opa(d, LV_OPA_COVER, 0);
    }
}
static void xt_top_gamepad(lv_obj_t *p, uint32_t col) {
    lv_obj_t *b = lv_obj_create(p);
    lv_obj_remove_style_all(b);
    lv_obj_clear_flag(b, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_clear_flag(b, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_pos(b, 186, 8);
    lv_obj_set_size(b, 38, 24);
    lv_obj_set_style_radius(b, 12, 0);
    lv_obj_set_style_border_color(b, lv_color_hex(col), 0);
    lv_obj_set_style_border_width(b, 2, 0);
    lv_obj_set_style_shadow_color(b, lv_color_hex(col), 0);
    lv_obj_set_style_shadow_width(b, 10, 0);
    lv_obj_set_style_shadow_opa(b, 110, 0);
    lv_obj_set_style_bg_opa(b, LV_OPA_TRANSP, 0);
    lv_obj_t *h = lv_obj_create(b); lv_obj_remove_style_all(h); lv_obj_clear_flag(h, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_pos(h, 8, 10); lv_obj_set_size(h, 10, 2); lv_obj_set_style_bg_color(h, lv_color_hex(col), 0); lv_obj_set_style_bg_opa(h, LV_OPA_COVER, 0);
    lv_obj_t *v = lv_obj_create(b); lv_obj_remove_style_all(v); lv_obj_clear_flag(v, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_pos(v, 12, 6); lv_obj_set_size(v, 2, 10); lv_obj_set_style_bg_color(v, lv_color_hex(col), 0); lv_obj_set_style_bg_opa(v, LV_OPA_COVER, 0);
    for (int i = 0; i < 2; i++) {
        lv_obj_t *d = lv_obj_create(b); lv_obj_remove_style_all(d); lv_obj_clear_flag(d, LV_OBJ_FLAG_CLICKABLE);
        lv_obj_set_pos(d, 24 + i * 5, 7 + i * 5); lv_obj_set_size(d, 3, 3);
        lv_obj_set_style_radius(d, LV_RADIUS_CIRCLE, 0); lv_obj_set_style_bg_color(d, lv_color_hex(col), 0); lv_obj_set_style_bg_opa(d, LV_OPA_COVER, 0);
    }
}
static void xt_top_book(lv_obj_t *p, uint32_t col) {
    static const lv_point_t l1[] = { {0,2}, {9,4}, {9,20}, {0,18}, {0,2} };
    static const lv_point_t r1[] = { {10,4}, {19,2}, {19,18}, {10,20} };
    for (int i = 0; i < 2; i++) {
        lv_obj_t *l = lv_line_create(p);
        lv_line_set_points(l, i ? r1 : l1, i ? 4 : 5);
        lv_obj_set_pos(l, 190, 8);
        lv_obj_set_style_line_color(l, lv_color_hex(col), 0);
        lv_obj_set_style_line_width(l, 2, 0);
        lv_obj_set_style_line_rounded(l, true, 0);
        lv_obj_clear_flag(l, LV_OBJ_FLAG_CLICKABLE);
    }
}
static void xt_corners(lv_obj_t *p) {
    static const lv_point_t a[] = { {0,0}, {26,26} };
    static const lv_point_t b[] = { {0,26}, {26,0} };
    for (int i = 0; i < 2; i++) {
        lv_obj_t *l = lv_line_create(p);
        lv_line_set_points(l, i ? b : a, 2);
        lv_obj_set_pos(l, i ? LCD_WIDTH - 34 : 8, 450);
        lv_obj_set_style_line_color(l, lv_color_hex(x_accent()), 0);
        lv_obj_set_style_line_width(l, 2, 0);
        lv_obj_set_style_line_rounded(l, true, 0);
        lv_obj_clear_flag(l, LV_OBJ_FLAG_CLICKABLE);
    }
}
static int xt_lib_icon(const char *cat) {
    if (!strcmp(cat, "chemistry")) return 2;
    if (!strcmp(cat, "physics")) return 3;
    if (!strcmp(cat, "biology")) return 17;
    if (!strcmp(cat, "maths")) return 1;
    if (!strcmp(cat, "engineering") || !strcmp(cat, "robotics")) return 4;
    if (!strcmp(cat, "electronics") || !strcmp(cat, "programming")) return 5;
    if (!strcmp(cat, "astronomy")) return 3;
    if (!strcmp(cat, "health")) return 10;
    return 8;
}

// ---- Card row builders ----------------------------------------------------
static void card_row_base(lv_obj_t *parent, lv_obj_t **out_row) {
    lv_obj_t *row = lv_obj_create(parent);
    lv_obj_remove_style_all(row);
    lv_obj_set_size(row, LV_PCT(100), 72);
    // v1.1.3: Xander Setup cards follow the selected Xander-only theme.
    lv_obj_set_style_bg_color(row, lv_color_hex(x_ink()), 0);
    lv_obj_set_style_bg_opa(row, LV_OPA_COVER, 0);
    lv_obj_set_style_border_color(row, lv_color_hex(x_accent()), 0);
    lv_obj_set_style_border_width(row, 1, 0);
    lv_obj_set_style_border_opa(row, 60, 0);
    if (x_og()) {
        lv_obj_set_style_shadow_color(row, lv_color_hex(x_accent()), 0);
        lv_obj_set_style_shadow_width(row, 6, 0);
        lv_obj_set_style_shadow_opa(row, 70, 0);
    }
    lv_obj_set_style_radius(row, 14, 0);
    lv_obj_set_style_pad_left(row, 14, 0);
    lv_obj_set_style_pad_right(row, 14, 0);
    lv_obj_set_style_pad_top(row, 8, 0);
    lv_obj_set_style_pad_bottom(row, 8, 0);
    lv_obj_clear_flag(row, LV_OBJ_FLAG_SCROLLABLE);
    *out_row = row;
}

static void card_labels(lv_obj_t *row, const char *title, const char *subtitle) {
    lv_obj_t *t = lv_label_create(row);
    lv_label_set_text(t, title);
    lv_obj_set_style_text_color(t, lv_color_hex(x_parchment()), 0);
    lv_obj_set_style_text_font(t, &lv_font_montserrat_18, 0);
    lv_obj_align(t, LV_ALIGN_TOP_LEFT, 0, 0);
    if (subtitle && subtitle[0]) {
        lv_obj_t *s = lv_label_create(row);
        lv_label_set_text(s, subtitle);
        lv_obj_set_style_text_color(s, lv_color_hex(x_smoke()), 0);
        lv_obj_set_style_text_font(s, &lv_font_montserrat_12, 0);
        lv_obj_align(s, LV_ALIGN_BOTTOM_LEFT, 0, 0);
    }
}

static lv_obj_t *card_toggle(lv_obj_t *parent, const char *title,
                             const char *subtitle, bool initial,
                             lv_event_cb_t cb) {
    lv_obj_t *row; card_row_base(parent, &row);
    card_labels(row, title, subtitle);
    lv_obj_t *sw = lv_switch_create(row);
    lv_obj_align(sw, LV_ALIGN_RIGHT_MID, 0, 0);
    if (initial) lv_obj_add_state(sw, LV_STATE_CHECKED);
    // v1.1.3: switch track, knob and on-state follow the Xander theme.
    lv_obj_set_style_bg_color(sw, lv_color_hex(x_ink()), LV_PART_MAIN);
    lv_obj_set_style_border_color(sw, lv_color_hex(x_smoke()), LV_PART_MAIN);
    lv_obj_set_style_border_width(sw, 1, LV_PART_MAIN);
    lv_obj_set_style_bg_color(sw, lv_color_hex(x_parchment()), LV_PART_KNOB);
    lv_obj_set_style_bg_color(sw, lv_color_hex(x_ink()),
                              LV_PART_KNOB | LV_STATE_CHECKED);
    lv_obj_set_style_bg_color(sw, lv_color_hex(x_accent()),
                              LV_PART_INDICATOR | LV_STATE_CHECKED);
    lv_obj_add_event_cb(sw, cb, LV_EVENT_VALUE_CHANGED, NULL);
    return sw;
}

static void card_slider(lv_obj_t *parent, const char *title,
                        const char *subtitle, int lo, int hi, int val,
                        lv_event_cb_t cb) {
    lv_obj_t *row; card_row_base(parent, &row);
    lv_obj_set_style_pad_bottom(row, 18, 0);
    lv_obj_set_size(row, LV_PCT(100), 88);
    lv_obj_t *t = lv_label_create(row);
    lv_label_set_text(t, title);
    lv_obj_set_style_text_color(t, lv_color_hex(x_parchment()), 0);
    lv_obj_set_style_text_font(t, &lv_font_montserrat_18, 0);
    lv_obj_align(t, LV_ALIGN_TOP_LEFT, 0, 0);
    if (subtitle && subtitle[0]) {
        lv_obj_t *s = lv_label_create(row);
        lv_label_set_text(s, subtitle);
        lv_obj_set_style_text_color(s, lv_color_hex(x_smoke()), 0);
        lv_obj_set_style_text_font(s, &lv_font_montserrat_12, 0);
        lv_obj_align(s, LV_ALIGN_TOP_LEFT, 0, 24);
    }
    lv_obj_t *sl = lv_slider_create(row);
    lv_obj_set_width(sl, LCD_WIDTH - 100);
    lv_obj_align(sl, LV_ALIGN_BOTTOM_MID, 0, 4);
    lv_slider_set_range(sl, lo, hi);
    lv_slider_set_value(sl, val, LV_ANIM_OFF);
    lv_obj_set_style_bg_color(sl, lv_color_hex(x_dim()), LV_PART_MAIN);
    lv_obj_set_style_bg_color(sl, lv_color_hex(x_accent()),
                              LV_PART_INDICATOR);
    lv_obj_set_style_bg_color(sl, lv_color_hex(x_accent()),
                              LV_PART_KNOB);
    lv_obj_add_event_cb(sl, cb, LV_EVENT_VALUE_CHANGED, NULL);
}

static void card_dropdown(lv_obj_t *parent, const char *title,
                          const char *subtitle, const char *opts,
                          int selected, lv_event_cb_t cb) {
    lv_obj_t *row; card_row_base(parent, &row);
    card_labels(row, title, subtitle);
    lv_obj_t *dd = lv_dropdown_create(row);
    lv_dropdown_set_options(dd, opts ? opts : "");
    lv_dropdown_set_selected(dd, selected);
    lv_obj_set_width(dd, 190);
    lv_obj_align(dd, LV_ALIGN_RIGHT_MID, 0, 0);
    lv_obj_set_style_bg_color(dd, lv_color_hex(x_ink()), 0);
    lv_obj_set_style_border_color(dd, lv_color_hex(x_accent()), 0);
    lv_obj_set_style_text_color(dd, lv_color_hex(x_parchment()), 0);
    lv_obj_set_style_text_font(dd, &lv_font_montserrat_12, 0);
    lv_obj_t *lst = lv_dropdown_get_list(dd);
    if (lst) {
        lv_obj_set_style_bg_color(lst, lv_color_hex(x_ink()), 0);
        lv_obj_set_style_border_color(lst, lv_color_hex(x_accent()), 0);
        lv_obj_set_style_text_color(lst, lv_color_hex(x_parchment()), 0);
        lv_obj_set_style_text_font(lst, &lv_font_montserrat_12, 0);
    }
    lv_obj_add_event_cb(dd, cb, LV_EVENT_VALUE_CHANGED, NULL);
}

static void card_action(lv_obj_t *parent, const char *title,
                        const char *subtitle, const char *btn_text,
                        uint32_t accent, lv_event_cb_t cb) {
    lv_obj_t *row; card_row_base(parent, &row);
    card_labels(row, title, subtitle);
    lv_obj_t *btn = lv_btn_create(row);
    lv_obj_set_size(btn, 110, 44);
    lv_obj_align(btn, LV_ALIGN_RIGHT_MID, 0, 0);
    lv_obj_set_style_radius(btn, 22, 0);
    lv_obj_set_style_bg_color(btn, lv_color_hex(x_ink()), 0);
    lv_obj_set_style_border_color(btn, lv_color_hex(accent), 0);
    lv_obj_set_style_border_width(btn, 1, 0);
    lv_obj_t *bl = lv_label_create(btn);
    lv_label_set_text(bl, btn_text);
    lv_obj_set_style_text_color(bl, lv_color_hex(accent), 0);
    lv_obj_set_style_text_font(bl, &lv_font_montserrat_14, 0);
    lv_obj_center(bl);
    lv_obj_add_event_cb(btn, cb, LV_EVENT_CLICKED, NULL);
}

// ============================================================================
//  v7.2 -- SETTINGS: grouped, big-target list (dark navy / cyan / white).
//  Same callbacks and NVS keys as before; rows are 62 px or taller.
// ============================================================================
static lv_obj_t *srow(lv_obj_t *list, int h) {
    lv_obj_t *r = lv_obj_create(list);
    lv_obj_remove_style_all(r);
    lv_obj_set_size(r, LV_PCT(100), h);
    lv_obj_set_style_radius(r, 16, 0);
    lv_obj_set_style_bg_color(r, lv_color_hex(LUI_CARD), 0);
    lv_obj_set_style_bg_opa(r, LV_OPA_COVER, 0);
    lv_obj_set_style_border_color(r, lv_color_hex(LUI_LINE), 0);
    lv_obj_set_style_border_width(r, 1, 0);
    lv_obj_set_style_pad_left(r, 14, 0);
    lv_obj_set_style_pad_right(r, 14, 0);
    lv_obj_set_style_pad_top(r, 0, 0);
    lv_obj_set_style_pad_bottom(r, 0, 0);
    lv_obj_set_style_bg_color(r, lv_color_hex(0x132B47), LV_STATE_PRESSED);
    lv_obj_set_style_border_color(r, lv_color_hex(LUI_CYAN), LV_STATE_PRESSED);
    lv_obj_set_style_border_width(r, 2, LV_STATE_PRESSED);
    lv_obj_clear_flag(r, LV_OBJ_FLAG_SCROLLABLE);
    return r;
}

static void slabel(lv_obj_t *r, const char *title, const char *hint) {
    lv_obj_t *t = lui_lbl(r, title, 0xFFFFFF, &lv_font_montserrat_18, 0);
    lv_obj_set_pos(t, 0, (hint && hint[0]) ? 9 : 20);
    if (hint && hint[0]) {
        lv_obj_t *h = lui_lbl(r, hint, LUI_GREY, &lv_font_montserrat_12, 0);
        lv_obj_set_pos(h, 0, 34);
    }
}

static void shead(lv_obj_t *list, const char *txt) {
    lv_obj_t *l = lui_lbl(list, txt, LUI_CYAN, &lv_font_montserrat_12, 0);
    lv_obj_set_style_text_letter_space(l, 2, 0);
    lv_obj_set_style_translate_x(l, 12, 0);
}

static void s_toggle_row_cb(lv_event_t *e) {
    if (millis() - lastSwipeMs < CLICK_AFTER_SWIPE_MS) return;
    lv_obj_t *sw = (lv_obj_t *)lv_event_get_user_data(e);
    if (lv_obj_has_state(sw, LV_STATE_CHECKED)) lv_obj_clear_state(sw, LV_STATE_CHECKED);
    else lv_obj_add_state(sw, LV_STATE_CHECKED);
    lv_event_send(sw, LV_EVENT_VALUE_CHANGED, NULL);
}

static lv_obj_t *s_toggle(lv_obj_t *list, const char *title, const char *hint,
                          bool init, lv_event_cb_t cb) {
    lv_obj_t *r = srow(list, 62);
    slabel(r, title, hint);
    lv_obj_t *sw = lv_switch_create(r);
    lv_obj_align(sw, LV_ALIGN_RIGHT_MID, 0, 0);
    if (init) lv_obj_add_state(sw, LV_STATE_CHECKED);
    lv_obj_set_style_bg_color(sw, lv_color_hex(LUI_CYAN), LV_PART_INDICATOR | LV_STATE_CHECKED);
    lv_obj_add_event_cb(sw, cb, LV_EVENT_VALUE_CHANGED, NULL);
    lv_obj_add_flag(r, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(r, s_toggle_row_cb, LV_EVENT_CLICKED, sw);
    return sw;
}

static void s_action(lv_obj_t *list, const char *title, const char *hint,
                     const char *right, uint32_t col, lv_event_cb_t cb) {
    lv_obj_t *r = srow(list, 62);
    slabel(r, title, hint);
    lv_obj_t *rl = lui_lbl(r, right, col, &lv_font_montserrat_16, 0);
    lv_obj_align(rl, LV_ALIGN_RIGHT_MID, 0, 0);
    lv_obj_add_flag(r, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(r, cb, LV_EVENT_CLICKED, NULL);
}

static void s_dropdown(lv_obj_t *list, const char *title, const char *hint,
                       const char *opts, int sel, lv_event_cb_t cb) {
    lv_obj_t *r = srow(list, 62);
    slabel(r, title, hint);
    lv_obj_t *dd = lv_dropdown_create(r);
    lv_dropdown_set_options(dd, opts ? opts : "");
    lv_dropdown_set_selected(dd, sel);
    lv_obj_set_size(dd, 150, 36);
    lv_obj_align(dd, LV_ALIGN_RIGHT_MID, 0, 0);
    lv_obj_set_style_bg_color(dd, lv_color_hex(0x0A1628), 0);
    lv_obj_set_style_border_color(dd, lv_color_hex(LUI_CYAN), 0);
    lv_obj_set_style_text_color(dd, lv_color_hex(0xFFFFFF), 0);
    lv_obj_set_style_text_font(dd, &lv_font_montserrat_14, 0);
    lv_obj_add_event_cb(dd, cb, LV_EVENT_VALUE_CHANGED, NULL);
}

static void s_slider(lv_obj_t *list, const char *title, const char *hint,
                     int lo, int hi, int val, lv_event_cb_t cb) {
    lv_obj_t *r = srow(list, 84);
    slabel(r, title, hint);
    char b[8]; snprintf(b, sizeof(b), "%d%%", (val * 100 + 127) / 255);
    g_set_bright_lbl = lui_lbl(r, b, LUI_CYAN, &lv_font_montserrat_16, 0);
    lv_obj_align(g_set_bright_lbl, LV_ALIGN_TOP_RIGHT, 0, 9);
    lv_obj_t *sl = lv_slider_create(r);
    lv_obj_set_width(sl, LCD_WIDTH - 92);
    lv_obj_align(sl, LV_ALIGN_BOTTOM_MID, 0, -12);
    lv_slider_set_range(sl, lo, hi);
    lv_slider_set_value(sl, val, LV_ANIM_OFF);
    lv_obj_set_style_bg_color(sl, lv_color_hex(0x24344E), LV_PART_MAIN);
    lv_obj_set_style_bg_color(sl, lv_color_hex(LUI_CYAN), LV_PART_INDICATOR);
    lv_obj_set_style_bg_color(sl, lv_color_hex(0xFFFFFF), LV_PART_KNOB);
    lv_obj_set_ext_click_area(sl, 18);
    lv_obj_add_event_cb(sl, cb, LV_EVENT_VALUE_CHANGED, NULL);
}

static void settings_clock_cb(lv_event_t *e) {
    if (millis() - lastSwipeMs < CLICK_AFTER_SWIPE_MS) return;
    if (g_dev_screen || g_wp_picker_screen) {
        // Leaving a sub-screen directly: fade to the clock and free it.
        g_dev_screen = nullptr;
        g_wp_picker_screen = nullptr;
        settings_wp_grid = nullptr;
        current_screen = SCREEN_FACE;
        lv_scr_load_anim(screens[SCREEN_FACE], LV_SCR_LOAD_ANIM_FADE_ON,
                         SCREEN_SWITCH_ANIM_MS, 0, true);
        return;
    }
    goto_screen(SCREEN_FACE);
}

static void settings_left_cb(lv_event_t *) {
    if (millis() - lastSwipeMs < CLICK_AFTER_SWIPE_MS) return;
    goto_screen(SCREEN_APPS);
}
static void settings_right_cb(lv_event_t *) {
    if (millis() - lastSwipeMs < CLICK_AFTER_SWIPE_MS) return;
    goto_screen(SCREEN_BATTERY);
}
static void settings_build() {
    g_set_bright_lbl = nullptr;
    lv_obj_t *s = lv_obj_create(NULL);
    screens[SCREEN_SETTINGS] = s;
    lv_obj_set_style_bg_color(s, lv_color_hex(0x050A16), 0);
    lv_obj_set_style_bg_opa(s, LV_OPA_COVER, 0);
    lv_obj_clear_flag(s, LV_OBJ_FLAG_SCROLLABLE);

    lv_obj_t *h1 = lui_lbl(s, "Settings", 0xFFFFFF, &lv_font_montserrat_28, 0);
    lv_obj_set_pos(h1, 68, 18);
    lv_obj_t *h2 = lui_lbl(s, "tap a row to change", LUI_GREY, &lv_font_montserrat_12, 0);
    lv_obj_set_pos(h2, 70, 54);

    // v1.1.6: left = app list, right = battery card.  Same as a clear
    // horizontal swipe on this screen.
    {
        lv_obj_t *lb = lui_box(s, 0, 0, 44, 40, LUI_CARD, 255, 20, LUI_CYAN, 1);
        lv_obj_align(lb, LV_ALIGN_TOP_LEFT, 14, 24);
        lv_obj_add_flag(lb, LV_OBJ_FLAG_CLICKABLE);
        lv_obj_t *ll = lui_lbl(lb, LV_SYMBOL_LEFT, 0xFFFFFF, &lv_font_montserrat_18, 0);
        lv_obj_center(ll);
        lv_obj_add_event_cb(lb, settings_left_cb, LV_EVENT_CLICKED, NULL);

        lv_obj_t *rb = lui_box(s, 0, 0, 44, 40, LUI_CARD, 255, 20, LUI_CYAN, 1);
        lv_obj_align(rb, LV_ALIGN_TOP_RIGHT, -104, 24);
        lv_obj_add_flag(rb, LV_OBJ_FLAG_CLICKABLE);
        lv_obj_t *rl = lui_lbl(rb, LV_SYMBOL_RIGHT, 0xFFFFFF, &lv_font_montserrat_18, 0);
        lv_obj_center(rl);
        lv_obj_add_event_cb(rb, settings_right_cb, LV_EVENT_CLICKED, NULL);
    }

    lv_obj_t *clk = lui_box(s, 0, 0, 84, 36, LUI_CARD, 255, 18, LUI_CYAN, 1);
    lv_obj_align(clk, LV_ALIGN_TOP_RIGHT, -14, 26);
    lv_obj_add_flag(clk, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_t *cl = lui_lbl(clk, LV_SYMBOL_HOME " Clock", 0xFFFFFF, &lv_font_montserrat_12, 0);
    lv_obj_center(cl);
    lv_obj_add_event_cb(clk, settings_clock_cb, LV_EVENT_CLICKED, NULL);

    lv_obj_t *list = lv_obj_create(s);
    // v1.1.1: a vertical drag here scrolls the Settings list, it does not
    // navigate.  Without this flag a scroll was classified as an up/down swipe
    // and threw the user out to the Apps screen.
    lv_obj_add_flag(list, LV_OBJ_FLAG_USER_1);
    lv_obj_set_size(list, LCD_WIDTH - 16, LCD_HEIGHT - 100);
    lv_obj_align(list, LV_ALIGN_TOP_MID, 0, 92);
    lv_obj_set_style_bg_opa(list, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(list, 0, 0);
    lv_obj_set_style_pad_all(list, 8, 0);
    lv_obj_set_style_pad_row(list, 8, 0);
    lv_obj_set_flex_flow(list, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(list, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_START);
    lv_obj_set_scroll_dir(list, LV_DIR_VER);
    lv_obj_set_scrollbar_mode(list, LV_SCROLLBAR_MODE_AUTO);
    lv_obj_set_style_bg_color(list, lv_color_hex(LUI_CYAN), LV_PART_SCROLLBAR);
    lv_obj_set_style_bg_opa(list, 120, LV_PART_SCROLLBAR);
    lv_obj_set_style_width(list, 3, LV_PART_SCROLLBAR);

    // ---- QUICK: the most used settings, at the top -------------------------
    shead(list, "QUICK");
    s_slider(list, "Brightness", "drag to dim or brighten",
             20, 255, g_cur_brightness, cards_on_brightness_cb);
    s_action(list, "Watch face", "switch or delete SD faces",
             "Open", LUI_CYAN, cards_open_faces_cb);
    s_dropdown(list, "Launcher Style", "how apps are shown",
               "Pill list\n3D CoverFlow\nGrid", (int)g_launcher_style, cards_on_style_cb);
    s_toggle(list, "Wi-Fi radio", "resyncs clock every 12 h",
             g_wifi_toggle, cards_on_wifi_cb);

    // ---- DISPLAY -----------------------------------------------------------
    shead(list, "DISPLAY");
    s_dropdown(list, "Screen timeout", "idle seconds before dark",
               "10 s\n15 s\n30 s\n60 s", pm_timeout_index(), cards_on_timeout_cb);
    s_toggle(list, "Night mode", "dim now until switched off",
             g_pmNightManual, cards_on_night_cb);
    s_toggle(list, "Night schedule", "22:00 - 07:00 auto dim",
             g_pmNightSched, cards_on_night_sched_cb);
    s_toggle(list, "Auto sleep", "10 min dark = deep sleep",
             g_pmDeepOn, cards_on_deep_cb);
    {
        static String theme_opts;
        theme_opts = "";
        for (int i = 0; i < theme_count(); i++) {
            if (i) theme_opts += "\n";
            theme_opts += theme_name_at(i);
        }
        s_dropdown(list, "Theme", "color palette",
                   theme_opts.c_str(), g_theme_idx, cards_on_theme_cb);
    }
    s_dropdown(list, "Power profile", "battery use mode",
               "Power Saver\nBalanced\nPerformance",
               pm_profile_index(), cards_on_power_profile_cb);

    // ---- LOOK --------------------------------------------------------------
    shead(list, "LOOK");
    if (g_photo_count > 0) {
        static String wp_opts;
        wp_opts = "";
        for (int i = 0; i < g_photo_count; i++) {
            if (i) wp_opts += "\n";
            wp_opts += wp_display_name(i);
        }
        s_dropdown(list, "Quick wallpaper", "swap without opening picker",
                   wp_opts.c_str(), g_photo_idx, cards_on_quick_wp_cb);
    }
    s_action(list, "Wallpaper", "browse all wallpapers",
             "Open", LUI_CYAN, cards_open_wallpaper_cb);

    // ---- NETWORK -----------------------------------------------------------
    shead(list, "NETWORK");
    s_action(list, "Join a network", "scan, password, sync time",
             "Open", LUI_CYAN, cards_open_wifi_cb);
    s_action(list, "Reconnect", "uses networks already saved",
             "Run", LUI_CYAN, cards_reconnect_wifi_cb);
    g_ble_switch = s_toggle(list, "Bluetooth", "companion link; off saves power",
                            g_ble_toggle, cards_on_ble_cb);
    wb_add_settings_card(list);
    s_toggle(list, "App switch hints", "phone may open other OS",
             wb_hints_get(), cards_on_hints_cb);

    // ---- UPDATE ------------------------------------------------------------
    shead(list, "UPDATE");
    s_action(list, "Update Now", "Stable or Experimental over WiFi",
             "Open", LUI_CYAN, cards_open_update_cb);
    s_toggle(list, "Night updates", "03:00 on charger, screen dark",
             upd_night_on(), cards_on_night_upd_cb);
    s_dropdown(list, "Check days", "night check minimum gap",
               "1 day\n7 days\n14 days\n20 days\n30 days\n60 days",
               upd_days_index(), cards_on_upd_days_cb);

    // ---- SYSTEM ------------------------------------------------------------
    shead(list, "SYSTEM");
    s_action(list, "Xander", "offline companion",
             "Open", LUI_CYAN, xander_open_home_cb);
    s_action(list, "Xander Setup", "voice, always-on, stats",
             "Setup", LUI_CYAN, xander_open_settings_cb);
    s_action(list, "Resync SD card", "remount + rescan apps",
             "Run", LUI_CYAN, cards_resync_sd_cb);
    s_action(list, "Developer Info", "heap / build / counts",
             "View", LUI_CYAN, cards_open_developer_cb);
    s_action(list, "Deep sleep", "POWER or BOOT wakes it",
             "Sleep", LUI_CYAN, cards_deep_sleep_cb);
    s_action(list, "Factory Reset", "wipes NVS + reboots",
             "Reset", 0xFF6B6B, cards_factory_reset_cb);
}

// ============================================================================
//  SETUP
// ============================================================================
// ############################################################################
// #                                                                          #
// #   XANDER v1.0  --  offline, launcher-integrated companion                #
// #   ----------------------------------------------------------------       #
// #   A hidden layer beneath the clock face.  No AI, no radio dependency.    #
// #   Intelligence = command parsing + structured databases + watch state.   #
// #                                                                          #
// #     NAV:   FACE --swipe up--> XANDER HOME                                #
// #            HOME --swipe left--> PUZZLES   --swipe right--> HOME           #
// #            HOME --swipe right--> KNOWLEDGE --swipe left--> HOME           #
// #            (anywhere) --swipe down--> back to the clock face             #
// #                                                                          #
// #   Command entry: on-screen keyboard (typed intents) + tappable chips.    #
// #   Actions call the launcher's own functions (load_app_from_sd, WiFi/BLE).#
// #                                                                          #
// #   NOTE: needs LV_USE_KEYBOARD and LV_USE_TEXTAREA enabled in lv_conf.h   #
// #         (both are ON in the stock LVGL 8.x config).                      #
// ############################################################################

// ---- v1.9 identity: one colour, one dial, one voice -----------------------
// v1.1.3: Xander's palette comes from kXPals[] (Ink & Brass, Amber, Neon).
// The launcher's kThemes row is not touched.
#define X_ACCENT    (x_accent())
#define X_INK       (x_ink())
#define X_BRASS     (x_accent())
#define X_OXBLOOD   (x_oxblood())
#define X_PARCHMENT (x_parchment())
#define X_SMOKE     (x_smoke())
#define X_MOSS      (x_moss())
#define X_DIM       (x_dim())
#define X_OFF       (x_off())
#define X_COOL      (x_cool())
#define X_NBANK(a) ((int)(sizeof(a) / sizeof((a)[0])))

// Charm: 0 Dry (the plainest line only), 1 Charming, 2 Full Xander.  Persisted,
// and deliberately in the settings card: a personality with no volume control
// stops being charming in week two.
static int    g_x_charm = 1;
static String g_x_nick  = "";          // his name for you, earned from your habits

// ---- response library ------------------------------------------------------
//  The plainest line sits first because Charm = Dry returns bank[0] and
//  nothing else.  Anything that can land in the voice pill should stay under
//  ~60 characters -- the pill holds 1.1 s + 32 ms per character, and a long
//  punchline is five seconds of reading at arm's length.
static const char *X_R_OK[]       = { "Done.",
                                   "Consider the door open.",
                                   "Handled. You are welcome.",
                                   "Done. Barely had to cheat.",
                                   "Ask me for something harder." };
static const char *X_R_ALREADY[]  = { "Already there.",
                                        "Already done. You are slipping.",
                                        "That door was open before you knocked.",
                                        "I got there first. It is a habit." };
static const char *X_R_ERR[]      = { "That did not work.",
                                    "Well. That went badly.",
                                    "Something is in the way. Give me a second.",
                                    "A locked door. Give me a minute and a hairpin." };
static const char *X_R_UNK[]      = { "I do not know that one yet.",
                                    "You found a door I have not opened.",
                                    "Not in my playbook. Yet.",
                                    "I would be guessing, and I do not guess.",
                                    "Ask me something I can win." };
static const char *X_R_GREET[]    = { "What shall we investigate?",
                                      "Back again? Good.",
                                      "Pick a door. I will not say which.",
                                      "Another game, then.",
                                      "The house is quiet. Let us fix that.",
                                      "Ready when you are. I usually am." };
static const char *X_R_RIGHT[]    = { "Correct.",
                                      "Got it in one.",
                                      "One door down.",
                                      "Correct. Obviously.",
                                      "There it is. Keep moving.",
                                      "You are getting dangerous." };
static const char *X_R_SASS[]     = { "Wrong. But bold.",
                                     "Not quite. I would have had it.",
                                     "Wrong. The old man would have laughed.",
                                     "Hm. Try the other door.",
                                     "No. But I like that you tried.",
                                     "Wrong. Do not make it a habit." };
static const char *X_R_GIVE[]     = { "Here is one for you.",
                                     "Try this one.",
                                     "Fresh trial. No keys.",
                                     "One door. One way through. Go.",
                                     "A trial, then. No borrowing." };
static const char *X_R_JOKE[]     = { "I would tell a joke about doors. You would walk into it.",
                                     "My family hid a fortune in puzzles. I got the sarcasm.",
                                     "I have a photographic memory. Mostly of locked doors.",
                                     "Patience is a virtue. I lost the key to it.",
                                     "Two riddles walk into a bar. I had solved both.",
                                     "I am not always right. I just keep score." };

// ---- secrets (typed only) ---------------------------------------------------
//  The spoken vocabulary is frozen by srmodels.bin (30 MultiNet phrases), so
//  this is the one place new words can live.  Matched against the lower-cased
//  input, so "are you real?" lands on the same entry as "are you real".
struct XSecret { const char *key; const char *say; };
static const XSecret kSecrets[] = {
  { "hawthorne",          "Four brothers, one fortune, and a house full of doors that do not open the way you think." },
  { "hawthorne house",    "Doors that open the wrong way. Hallways that should not exist. Ask me again when nobody is listening." },
  { "old man",            "The old man built the house. The house keeps the game. I keep score." },
  { "four brothers",      "Four of us. One fortune. Absolutely no patience for a boring answer." },
  { "secret passage",     "Thirteen, if you count the one behind the library. I count it." },
  { "the foundation",     "Their money, my games. The distinction matters more to me than to them." },
  { "grayson",            "The responsible one. Do not tell him he is my favourite." },
  { "jameson",            "He jumps first. I am already at the bottom, taking notes." },
  { "nash",               "He sees everything and says a third of it. The third is usually the useful part." },
  { "tobias",             "Grandfather left puzzles instead of letters. I took the hint." },
  { "who are you",        "The youngest. The loudest. The one who reads the rules and then bends them." },
  { "the stakes",         "Everything, eventually. Start with a streak and work up." },
  { "behind the door",    "Another door. That is the whole trick, and you fell for it beautifully." },
  { "make a bet",         "You are on. I take riddles, you take physics, and we both pretend it is fair." },
  { "bored",              "Then pick a trial. Boredom is a puzzle you have not found yet." },
  { "do you like me",     "I like anyone who keeps score. You keep score." },
  { "the will",           "Left as a game. Everything my family has, it won or lost by answering a question." },
  { "riddle me this",     "I am the thing you solve with nothing but time. Ask me for a trial instead." },
  { "what are you hiding","A second door. You already know about it - you built it." },
  { "whose watch is this","Yours. I just live in it." },
  { "tell me a secret",   "The trials get harder on purpose. So do I." },
  { "are you real",       "Real enough to keep score." },
};
#define X_NSECRET X_NBANK(kSecrets)

static const char *x_say(const char *const *a, int n) {
    if (!a || n <= 0) return "";
    if (g_x_charm <= 0) return a[0];                  // Dry: one line, no theatre
    // v2.5: the dial was saved, drawn and ignored above Dry -- Charming and
    // Full Xander returned the same rotation.  Charming now stays inside the
    // first three lines of a bank (the polite ones); Full Xander reaches the
    // whole bank, which is where the sharp lines live.
    int top = (g_x_charm >= 2) ? n : (n < 3 ? n : 3);
    int k = (int)((millis() >> 3) % (uint32_t)top);
    if (k < 0) k = 0;
    return a[k];
}
static const char *xrand(const char *const *a, int n) { return a[(int)(millis() % (uint32_t)n)]; }

// ---- puzzle database -------------------------------------------------------
struct XPuzzle { int id; const char *category; uint8_t difficulty;
                 const char *question; const char *hint; const char *answer; };
static const XPuzzle kPuzzles[] = {
  {  1, "logic",       3, "Three switches downstairs control three bulbs upstairs. You may flip them freely but climb the stairs only once. How do you tell which switch controls which bulb?", "A bulb gives off more than light.", "Turn switch 1 on a few minutes then off, turn switch 2 on, go up. Lit = 2, warm = 1, cold = 3." },
  {  2, "math",        2, "I am a two-digit number. My tens digit is twice my units digit, and my digits add to 9. What am I?", "Tens = 2 x units, and they sum to 9.", "63" },
  {  3, "riddles",     2, "The more you take, the more you leave behind. What am I?", "Think about walking.", "Footsteps." },
  {  4, "physics",     3, "A feather and a hammer are dropped together on the Moon. Which lands first?", "There is no air up there.", "They land together - no atmosphere means no drag." },
  {  5, "chemistry",   3, "During the electrolysis of water, what gas is produced at the cathode?", "Reduction happens at the cathode.", "Hydrogen." },
  {  6, "coding",      3, "What is the time complexity of binary search on a sorted array of n items?", "You halve the search space each step.", "O(log n)." },
  {  7, "engineering", 3, "A 10-tooth gear drives a 30-tooth gear. If the small gear spins at 300 rpm, how fast does the large one turn?", "The tooth ratio is 1:3.", "100 rpm." },
  {  8, "patterns",    2, "What comes next: 1, 1, 2, 3, 5, 8, ?", "Each term is a sum of two others.", "13 - the Fibonacci sequence." },
  {  9, "logic",       4, "You have 8 identical-looking balls; one is slightly heavier. Using a balance scale, what is the fewest weighings that always finds it?", "Try splitting into three groups.", "2 weighings." },
  { 10, "math",        4, "What is the sum of all whole numbers from 1 to 100?", "Pair the ends: 1+100, 2+99...", "5050." },
  { 11, "riddles",     3, "I speak without a mouth and hear without ears. I have no body, but I come alive with the wind. What am I?", "You might hear me in the mountains.", "An echo." },
  { 12, "physics",     4, "If you double the voltage across a fixed resistor, what happens to the power it dissipates?", "Remember P = V squared over R.", "It quadruples - four times the power." },
  { 13, "coding",      4, "In binary, what is 1011 + 0110?", "Carry the ones just like decimal.", "10001 - which is 17 in decimal." },
  { 14, "engineering", 3, "Why does PWM let a digital pin dim an LED even though it can only output HIGH or LOW?", "It is about time, not voltage.", "It switches fast; the average on-time (duty cycle) sets the perceived brightness." },
  { 15, "chemistry",   2, "What is the chemical symbol and atomic number of the element iron?", "It rusts.", "Fe, atomic number 26." },
  { 16, "logic",       6, "A logician says: 'This statement is false.' Is that statement true or false?", "It refers to itself.", "Neither - it is the liar paradox; it cannot consistently be true or false." },
};
#define X_NPUZ ((int)(sizeof(kPuzzles)/sizeof(kPuzzles[0])))
static const char *X_PCATS[] = { "logic","math","chemistry","physics","engineering","coding","riddles","patterns" };
#define X_NPCAT ((int)(sizeof(X_PCATS)/sizeof(X_PCATS[0])))

// ---- v2.12: multiple choice ------------------------------------------------
//  A 502 px watch with a 196 px keyboard was the wrong place to ask someone to
//  type "They land together".  Each trial now shows three doors on its card.
//  Kept as a PARALLEL table so the 16 trial rows above stay readable, with a
//  compile-time check that keeps the two tables the same length -- a trial
//  added without options is a build error, not a blank button.
//  `right` is the index of the true door; it is spread across 0/1/2 so the
//  answer is not always the first row.
struct XPuzOpts { const char *o[3]; uint8_t right; };
static const XPuzOpts kPuzOpts[] = {
    { { "Warm = 1, lit = 2, cold = 3", "Lit = 1, warm = 2, cold = 3", "All three feel the same" }, 0 },
    { { "36", "63", "54" }, 1 },
    { { "Shadows", "Memories", "Footsteps" }, 2 },
    { { "They land together", "The hammer", "The feather" }, 0 },
    { { "Oxygen", "Hydrogen", "Nitrogen" }, 1 },
    { { "O(n)", "O(n log n)", "O(log n)" }, 2 },
    { { "100 rpm", "300 rpm", "900 rpm" }, 0 },
    { { "11", "13", "16" }, 1 },
    { { "4 weighings", "3 weighings", "2 weighings" }, 2 },
    { { "5000", "5050", "5100" }, 1 },
    { { "An echo", "The wind", "A bell" }, 0 },
    { { "It doubles", "It quadruples", "It stays the same" }, 1 },
    { { "10001 (17)", "10101 (21)", "11001 (25)" }, 0 },
    { { "Duty cycle sets brightness", "It lowers the voltage", "It stores charge" }, 0 },
    { { "Ir, 77", "In, 49", "Fe, 26" }, 2 },
    { { "True", "Neither - it is a paradox", "False" }, 1 },
};
static_assert(sizeof(kPuzOpts) / sizeof(kPuzOpts[0]) == (size_t)X_NPUZ,
              "kPuzOpts needs exactly one row per trial in kPuzzles");

// ---- knowledge database ----------------------------------------------------
struct XArticle { const char *id; const char *category; const char *title;
                  const char *summary; const char *details;
                  const char *terms; };   // v2.2: spoken-language synonyms
// v2.2: the library, 19 -> 55 articles.  Every entry carries a `terms` string -
// the words a person actually says ("how do gears work", "why is the sky blue")
// - because retrieval is the whole trick: an article nobody can reach is not
// knowledge, it is a filing cabinet.  x_find_article() weights a terms hit
// above a title word so "batteries" lands on Batteries and not on Redox.
static const XArticle kArticles[] = {
  { "chem_001","chemistry","Electrolysis","Electrolysis uses electrical energy to drive a chemical reaction that would not happen on its own.","A direct current is passed through an electrolyte. Positive ions travel to the cathode (reduction), negative ions to the anode (oxidation). Splitting water gives hydrogen at the cathode and oxygen at the anode.","electrolysis electrolyte cathode anode splitting water hydrogen oxygen electric current ions" },
  { "chem_002","chemistry","Redox Reactions","Redox reactions transfer electrons: one species is oxidised (loses electrons) while another is reduced (gains them).","A handy memory aid is OIL RIG - Oxidation Is Loss, Reduction Is Gain. Rusting, combustion and batteries are all redox processes.","redox oxidation reduction electrons oil rig rusting combustion battery corrosion" },
  { "phys_001","physics","Ohm's Law","Ohm's law links voltage, current and resistance in a circuit: V = I x R.","Voltage (volts) equals current (amps) times resistance (ohms). Rearranged, I = V/R and R = V/I. It only holds for ohmic components at constant temperature.","ohm voltage current resistance volts amps ohms circuit resistor formula" },
  { "phys_002","physics","Newton's Laws","Newton's three laws describe how forces change the motion of objects.","1) An object stays at rest or moves steadily unless a force acts. 2) F = m x a. 3) Every action has an equal and opposite reaction.","newton force motion inertia acceleration action reaction mass gravity push pull" },
  { "bio_001","biology","DNA","DNA stores the genetic instructions used to build and run living things.","It is a double helix of nucleotides using four bases: A, T, C and G. A pairs with T, C pairs with G. The order of bases spells out genes.","dna genes genetic helix nucleotides bases chromosome heredity inherit code" },
  { "bio_002","biology","The Cell","The cell is the smallest unit of life; all organisms are made of one or more cells.","Animal cells have a nucleus, mitochondria, cytoplasm and a membrane. Plant cells add a cell wall and chloroplasts for photosynthesis.","cell nucleus mitochondria membrane cytoplasm organelle plant animal biology tissue" },
  { "math_001","maths","Pi","Pi is the ratio of a circle's circumference to its diameter, about 3.14159.","Pi is irrational - its decimals never repeat or end. Circumference = 2 x pi x r, and area = pi x r squared.","pi circle circumference diameter radius area irrational 3.14 round" },
  { "math_002","maths","Prime Numbers","A prime number is a whole number greater than 1 whose only divisors are 1 and itself.","2, 3, 5, 7, 11, 13... 2 is the only even prime. Every whole number above 1 factorises into primes in exactly one way.","prime number factor divisor composite factorisation sieve whole" },
  { "eng_001","engineering","Torque","Torque is a twisting force - how strongly something is turned about a pivot.","Torque = force x distance from the pivot. A longer lever means more torque for the same push, which is why long wrenches loosen tight bolts.","torque lever wrench bolt force distance pivot rotation twist spanner" },
  { "elec_001","electronics","The Transistor","A transistor is a tiny switch or amplifier that controls a large current with a small one.","In digital logic it acts as an on/off switch; billions of them make up a CPU. The two common families are BJT and MOSFET.","transistor switch amplifier mosfet bjt cpu chip semiconductor logic gate" },
  { "elec_002","electronics","I2C Bus","I2C is a two-wire serial bus that lets a controller talk to many chips.","It uses SDA (data) and SCL (clock). Each device has an address, so a sensor, a touch panel and a power chip can all share the same pair of wires - exactly how this watch works.","i2c sda scl bus address sensor touch panel wire serial chips watch" },
  { "robo_001","robotics","PID Control","A PID controller keeps a system on target by reacting to error in three ways.","Proportional reacts to the current error, Integral to accumulated past error, Derivative to how fast the error is changing. Tuning the three gains gives smooth, stable control.","pid controller proportional integral derivative gain tuning error motor drone stable" },
  { "robo_002","robotics","Servo Motors","A servo is a motor that moves to and holds a precise angle you command.","A control pulse tells the servo the target position; internal feedback drives it there and holds it. Hobby servos usually cover about 180 degrees.","servo motor angle pulse pwm feedback hobby 180 degrees robot arm position" },
  { "prog_001","programming","Recursion","Recursion is when a function solves a problem by calling itself on a smaller version of it.","Every recursion needs a base case to stop, or it runs forever. Factorials, tree walks and divide-and-conquer algorithms are natural fits.","recursion recursive function base case factorial tree stack overflow calls itself" },
  { "prog_002","programming","Big-O Notation","Big-O describes how an algorithm's cost grows as the input grows.","O(1) is constant, O(log n) halves each step, O(n) is linear, O(n squared) is nested loops. It ignores constants and focuses on the trend at scale.","big o complexity algorithm runtime grows linear log quadratic performance speed" },
  { "astro_001","astronomy","Black Holes","A black hole is a region where gravity is so strong that not even light can escape.","They form when massive stars collapse. The event horizon is the point of no return; the singularity lies at the centre. We spot them by their effect on nearby matter and light.","black hole gravity event horizon singularity collapse star space light escape" },
  { "astro_002","astronomy","Light-Year","A light-year is the distance light travels in one year - about 9.46 trillion km.","It is a measure of distance, not time. Because light takes years to reach us, looking far into space is also looking back in time.","light year distance speed of light trillion km space time telescope look back" },
  { "geo_001","geography","Plate Tectonics","Earth's crust is broken into slabs that drift on the mantle, shaping continents.","Where plates pull apart, spread, or grind past one another you get ridges, volcanoes, mountains and earthquakes. They move a few centimetres a year.","plate tectonics earthquake volcano mountain crust mantle continental drift fault" },
  { "gen_001","general","The Greenhouse Effect","Certain gases trap heat in the atmosphere, keeping the planet warm enough for life.","Sunlight warms the surface; the surface re-emits infrared, which gases like CO2 and water vapour absorb and re-radiate. Too much of these gases warms the planet further.","greenhouse effect co2 carbon dioxide climate warming atmosphere infrared heat planet" },
  { "chem_003","chemistry","The Periodic Table","The periodic table arranges every element by its number of protons, and the columns share behaviour.","Rows are called periods, columns are groups. Elements in a group have the same number of outer electrons, which is why they react alike. Hydrogen sits alone at the top left.","periodic table element group period atomic number protons mendeleev rows columns metal" },
  { "chem_004","chemistry","Acids and Bases","An acid gives up hydrogen ions and a base takes them; the pH scale from 0 to 14 measures which you have.","Below 7 is acidic, 7 is neutral, above 7 is basic. Mixing an acid with a base neutralises both, leaving water and a salt. Lemon juice is about pH 2, soap about 10.","acid base ph litmus neutralisation salt alkali hydrogen ions sour soap lemon" },
  { "phys_003","physics","Friction","Friction is the force that resists one surface sliding over another, and it always turns motion into heat.","Static friction holds a still object and is stronger than kinetic friction once it slides. It comes from microscopic roughness gripping. Without it you could not walk, brake or hold a pencil.","friction static kinetic surface heat rubbing grip traction brakes slide rough" },
  { "phys_004","physics","Pressure","Pressure is force spread over an area, measured in pascals - one newton per square metre.","The same force on a smaller area gives more pressure, which is why a sharp knife cuts and snowshoes float. In a fluid pressure rises with depth: every 10 m of water adds about one atmosphere.","pressure force area pascal fluid depth atmospheric bar knife snowshoe tyre" },
  { "phys_005","physics","Energy and Work","Energy is the capacity to do work, measured in joules; work is a force moving something through a distance.","Kinetic energy is motion (half m v squared), potential energy is stored height or strain. Energy is never made or destroyed, only converted - and some always ends up as low-grade heat.","energy work joule kinetic potential conservation power watt stored motion heat" },
  { "phys_006","physics","Sound Waves","Sound is a travelling pressure wave, and its frequency is what you hear as pitch.","It needs a medium, so it cannot cross a vacuum. In air it moves about 343 m/s - roughly a kilometre every three seconds, which is why thunder arrives after the lightning. Loudness is amplitude, in decibels.","sound wave frequency pitch decibel echo speed air vibration thunder loud medium" },
  { "bio_003","biology","Photosynthesis","Plants use sunlight to turn carbon dioxide and water into sugar, releasing oxygen as waste.","Chlorophyll in the leaves absorbs red and blue light and reflects green, which is why plants look green. The sugar feeds the plant; the oxygen is what we breathe.","photosynthesis chlorophyll sunlight glucose oxygen leaves plant carbon dioxide green" },
  { "bio_004","biology","The Heart","The heart is a muscular pump with four chambers that pushes blood around the body.","The right side sends blood to the lungs for oxygen; the left side drives it out to the body, which is why the left wall is thicker. A resting adult beats 60-100 times a minute, moving about five litres every minute.","heart blood pump chambers oxygen lungs veins arteries circulation pulse beat" },
  { "bio_005","biology","Evolution","Evolution is the change in the inherited features of a population over many generations.","Individuals vary, more young are born than can survive, and those with helpful variations leave more offspring. Repeat that for thousands of generations and species change shape. It is selection, not effort.","evolution natural selection darwin adaptation species mutation generations survival fittest" },
  { "math_003","maths","The Fibonacci Sequence","Each Fibonacci number is the sum of the two before it: 1, 1, 2, 3, 5, 8, 13, 21...","The ratio of neighbouring terms closes in on the golden ratio, about 1.618. Petal counts, pinecone spirals and sunflower seeds often land on these numbers because that spacing packs most efficiently.","fibonacci sequence golden ratio spiral sunflower pinecone rabbit 1 2 3 5 8 13" },
  { "math_004","maths","Probability","Probability measures how likely an event is, on a scale from 0 (never) to 1 (certain).","For equally likely outcomes it is favourable outcomes over total outcomes, so a die shows a three one time in six. Independent events multiply: two heads in a row is a half times a half.","probability chance odds coin dice random independent expected likely percent" },
  { "math_005","maths","Pythagoras' Theorem","In a right-angled triangle the square of the longest side equals the sum of the squares of the other two.","That is a squared plus b squared equals c squared, where c is the hypotenuse. The 3-4-5 triangle is the simplest whole-number example, and builders still use it to square a corner.","pythagoras triangle right angle hypotenuse square theorem 3 4 5 diagonal geometry" },
  { "eng_002","engineering","Gears","Gears trade speed for turning force: a small gear driving a big one turns slower but with more torque.","The ratio of teeth sets the trade. Two gears in mesh turn in opposite directions; a chain or belt lets them turn the same way. Bicycle gears are the everyday version of this.","gear ratio teeth torque speed rotation bicycle chain transmission cog mesh" },
  { "eng_003","engineering","Bridges","Bridges carry loads to the ground using compression, tension, or a balance of both.","A beam bridge is simplest and sags under load; an arch turns the load into compression along its curve; a suspension bridge hangs the deck from cables in tension. Longer spans need the stronger shapes.","bridge beam arch suspension compression tension span load cable structure" },
  { "elec_003","electronics","Batteries","A battery turns chemical energy into electrical energy, one cell at a time.","Each cell has an anode, a cathode and an electrolyte, and gives a fixed voltage set by its chemistry - about 3.7 V for lithium. Cells in series add voltage, in parallel add capacity, measured in mAh.","battery cell voltage lithium anode cathode electrolyte charge mah series parallel" },
  { "elec_004","electronics","PWM","Pulse-width modulation switches a signal on and off fast so the average looks like a value between the rails.","The fraction of time it is on is the duty cycle, so 50 percent gives half power. It dims LEDs and controls motor speed without wasting the energy a resistor would burn as heat.","pwm duty cycle dim led motor speed average pulse width modulation brightness" },
  { "elec_005","electronics","Resistors","A resistor limits current, and its value in ohms is printed as coloured bands.","In series, resistances add. In parallel, the total is smaller than the smallest one - two equal resistors give half the value. A voltage divider uses two of them to scale a signal down.","resistor ohm colour code bands series parallel divider current limit value" },
  { "prog_003","programming","Arrays","An array is a numbered row of values of the same type, reached by index.","Indexes start at 0, so the first element is a[0] and the last is a[n-1]. Writing past the end does not stop - it corrupts whatever is next in memory, which is where a lot of crashes come from.","array index list elements zero based memory length out of bounds" },
  { "prog_004","programming","Boolean Logic","Boolean logic works with two values, true and false, combined by AND, OR and NOT.","AND is true only if both inputs are; OR if either is; NOT flips one. Every chip in a computer is built from these, wired as gates. A truth table lists every combination so you can check the result.","boolean logic and or not true false gate truth table bit binary" },
  { "prog_005","programming","Version Control","Version control records every change to a set of files so you can see what changed, when, and undo it.","Git stores snapshots called commits, each pointing at the one before, forming a history. Branches let you try something risky and merge it back only if it works. The commit message is a note to your future self.","git version control commit branch repository diff history undo merge" },
  { "robo_003","robotics","Sensors","A sensor turns something physical - motion, light, pressure, magnetism - into a signal a computer can read.","An accelerometer measures acceleration, including gravity, so it also tells you which way is down. A gyroscope measures rotation; a magnetometer measures magnetic fields, so it acts as a compass. This watch combines the first two.","sensor accelerometer gyroscope magnetometer imu tilt step compass motion watch" },
  { "astro_003","astronomy","The Solar System","Eight planets orbit the Sun, held by gravity, all in roughly the same flat plane.","In order: Mercury, Venus, Earth, Mars, Jupiter, Saturn, Uranus, Neptune. The inner four are small and rocky, the outer four are giants of gas and ice. Sunlight takes about eight minutes to reach us.","solar system planets mercury venus earth mars jupiter saturn uranus neptune orbit sun" },
  { "astro_004","astronomy","The Moon","The Moon is Earth's only natural satellite, about 384,000 km away, and it is tidally locked to us.","That lock is why we always see the same face. Its gravity pulls the oceans into two tides a day. It drifts away about 3.8 cm a year, and probably formed from debris of a giant impact.","moon tides phases lunar orbit eclipse gravity crater 384000 face satellite" },
  { "astro_005","astronomy","Stars","A star is a ball of gas so massive that its core fuses hydrogen into helium and shines.","The outward push of that fusion balances gravity, which keeps it steady for billions of years. When the hydrogen runs out, a sun-like star swells and sheds its layers; a heavy one can collapse and explode as a supernova.","star fusion hydrogen helium supernova main sequence sun brightness core nova" },
  { "geo_002","geography","The Water Cycle","Water evaporates, condenses into clouds, falls as rain, and runs back to the sea - endlessly.","The Sun supplies the energy and gravity does the return trip. Only about 0.3 percent of Earth's water is fresh liquid on the surface, which is why rivers and aquifers matter so much.","water cycle evaporation condensation precipitation rain cloud river groundwater fresh" },
  { "geo_003","geography","Mountains","Mountains form where the crust is pushed up, folded or erupted, and they erode almost as fast as they rise.","Fold mountains like the Himalayas rise where continents collide; volcanic ones build from erupted rock. Everest is 8,849 m. Air thins with height, so the summit has about a third of sea-level pressure.","mountain everest fold volcanic range altitude summit himalaya erosion peak" },
  { "gen_002","general","Mains Electricity","Mains power is alternating current at a fixed voltage and frequency - 230 V at 50 Hz in Australia.","It alternates because AC is easy to transform up for transport and back down for use. The frequency sets the hum you hear near transformers. Never open a mains plug: the current that can stop a heart is far smaller than the one that trips a breaker.","mains electricity volts ac dc frequency 50 hz plug socket safety shock transformer" },
  { "gen_003","general","How Touchscreens Work","A capacitive touchscreen senses the tiny charge your fingertip steals from a grid inside the glass.","The panel carries an invisible lattice of electrodes; a finger changes the capacitance at one point and the controller reports the coordinates. It needs a conductive touch, which is why a gloved finger or a plastic stylus does nothing.","touchscreen capacitive glass finger charge sensor panel display grid stylus glove" },
  { "hist_001","history","The Printing Press","Moveable metal type, refined by Gutenberg around 1440, made books cheap enough for ideas to spread.","Before it a book was copied by hand over months. Within fifty years millions of volumes existed, and literacy, science and religion were all reshaped by it. It is the ancestor of every copy and paste.","printing press gutenberg 1440 books movable type invention copy spread literacy" },
  { "hist_002","history","The Industrial Revolution","From the 1760s, steam power and factories moved production out of homes and into cities.","Coal, iron and the steam engine let machines outwork muscle for the first time. Output soared and cities swelled, and working conditions were often brutal - which is where modern labour law came from.","industrial revolution steam engine factory coal iron britain 1760 machinery cities" },
  { "hist_003","history","The Space Race","The Soviet Union and the United States raced to space between 1957 and 1975.","Sputnik, the first satellite, went up in 1957; Gagarin orbited in 1961; Apollo 11 landed two people on the Moon in 1969. The race gave us weather satellites, global communication and a great deal of spin-off technology.","space race sputnik apollo 11 moon landing 1969 nasa soviet gagarin satellite cold war" },
  { "hlth_001","health","Sleep","Sleep runs in cycles of about ninety minutes, alternating deep sleep and dreaming REM sleep.","Deep sleep repairs the body, and memory consolidates largely in REM. Teenagers need eight to ten hours. Losing sleep degrades judgement before you notice it, which is why it feels fine while it is going wrong.","sleep stages rem deep memory rest hours bedtime brain tired nap" },
  { "hlth_002","health","Water in the Body","About 60 percent of an adult body is water, and it carries everything the body moves.","Blood, digestion and temperature control all depend on it. Thirst arrives late, so dark urine is the more reliable sign. You lose water breathing, sweating and simply existing, so it needs replacing steadily rather than in one go.","water hydration body dehydration thirst urine drink percent sweat temperature" },
  { "hlth_003","health","The Immune System","The immune system recognises what belongs to you and attacks what does not.","White blood cells patrol and engulf invaders; others manufacture antibodies that lock onto one specific shape. A vaccine shows the body that shape in a harmless form so the response is ready in advance. Fever is the body raising its own temperature to slow invaders.","immune system white blood cells antibodies vaccine infection fever defence germ" },
  { "lang_001","language","Where English Comes From","English is a Germanic language that absorbed a huge amount of French, Latin and Greek.","The Anglo-Saxon core gives everyday words like house and eat; the Norman conquest of 1066 layered French over it, which is why a cow in a field becomes beef on a plate. Greek and Latin supply most scientific vocabulary.","english language latin greek norman french germanic root word origin etymology history" },
  { "lang_002","language","Mnemonics","A mnemonic is a hook that makes a list stick - a rhyme, an acronym, or a vivid image.","Chunking works the same way: seven digits is easier as 04 12 987 than as one long run. It works because memory is better at patterns and pictures than at raw sequence. OIL RIG and Every Good Boy Deserves Fudge are old examples.","mnemonic memory chunking acronym remember study technique rhyme list forget" },
};
#define X_NART ((int)(sizeof(kArticles)/sizeof(kArticles[0])))
// ---- v2.6: knowledge on the card -------------------------------------------
//  /WATCH/Xander/know.txt, one article per line:
//      id|category|title|summary|details|terms
//  Loaded into RAM at entry, eight at most (the read mask is 64 bits and the
//  compiled table already owns 55 of them).  No card, no file, or a broken line
//  simply means the built-in library -- the flash articles always work.
#define X_SD_MAX 8
static const int X_NART_FIXED = (int)(sizeof(kArticles) / sizeof(kArticles[0]));
static XArticle g_xsd[X_SD_MAX];
static char     g_xsd_buf[X_SD_MAX][6][56];
static int      g_xsd_n = 0;
static int x_nart() { return X_NART_FIXED + g_xsd_n; }
static const XArticle &x_art(int i) {
    static const XArticle none = { "", "", "?", "?", "?", "" };
    if (i >= 0 && i < X_NART_FIXED) return kArticles[i];
    if (i >= X_NART_FIXED && i < x_nart()) return g_xsd[i - X_NART_FIXED];
    return none;
}
static void x_sd_load() {
    g_xsd_n = 0;
    if (!g_sd_ok) return;
    File f = SD_MMC.open("/WATCH/Xander/know.txt", FILE_READ);
    if (!f) return;
    while (f.available() && g_xsd_n < X_SD_MAX) {
        String line = f.readStringUntil('\n');
        line.trim();
        if (!line.length() || line[0] == '#') continue;
        String parts[6];
        int from = 0, got = 0;
        while (got < 5) {
            int bar = line.indexOf('|', from);
            if (bar < 0) break;
            parts[got++] = line.substring(from, bar);
            from = bar + 1;
        }
        if (got < 5) continue;
        parts[5] = line.substring(from);
        for (int k = 0; k < 6; k++) {
            parts[k].trim();
            if (parts[k].length() > 55) parts[k] = parts[k].substring(0, 55);
            strncpy(g_xsd_buf[g_xsd_n][k], parts[k].c_str(), 55);
            g_xsd_buf[g_xsd_n][k][55] = 0;
        }
        if (!strlen(g_xsd_buf[g_xsd_n][2])) continue;
        g_xsd[g_xsd_n].id       = g_xsd_buf[g_xsd_n][0];
        g_xsd[g_xsd_n].category = g_xsd_buf[g_xsd_n][1];
        g_xsd[g_xsd_n].title    = g_xsd_buf[g_xsd_n][2];
        g_xsd[g_xsd_n].summary  = g_xsd_buf[g_xsd_n][3];
        g_xsd[g_xsd_n].details  = g_xsd_buf[g_xsd_n][4];
        g_xsd[g_xsd_n].terms    = g_xsd_buf[g_xsd_n][5];
        g_xsd_n++;
    }
    f.close();
}
static_assert(X_NART + X_SD_MAX <= 64, "read mask is 64 bits wide");

static_assert(X_NART <= 64, "x_read_mask is 64 bits wide");
static const char *X_KCATS[] = { "chemistry","physics","biology","maths","engineering",
    "electronics","robotics","programming","astronomy","geography","history","health",
    "language","general" };
#define X_NKCAT ((int)(sizeof(X_KCATS)/sizeof(X_KCATS[0])))

// ---- command template table (chips + keyword intents) ----------------------
enum XIntent {
  XI_UNKNOWN=0, XI_HELP, XI_HOME_EXIT,
  XI_OPEN_PUZZLES, XI_OPEN_KNOWLEDGE, XI_OPEN_STORIES, XI_RESET_ALL, XI_GIVE_PUZZLE, XI_TEACH,
  XI_WIFI_ON, XI_WIFI_OFF, XI_BLE_ON, XI_BLE_OFF,
  XI_GPS_ON, XI_GPS_OFF, XI_BEACON_ON, XI_BEACON_OFF,
  XI_SHOW_BATTERY, XI_SHOW_STATUS,
  // v1.1 -- clock / display / system intents (phrase table below)
  XI_SYNC_TIME, XI_SYNC_DATE, XI_TIME_STATUS, XI_GET_TIME, XI_GET_DATE, XI_GET_DAY,
  XI_OPEN_CLOCK_SETTINGS, XI_TIME_12H, XI_TIME_24H,
  XI_BRIGHT_UP, XI_BRIGHT_DOWN, XI_BRIGHT_MAX, XI_BRIGHT_MIN, XI_BRIGHT_50,
  XI_RESTART, XI_SHUTDOWN,
  XI_GET_MEMORY, XI_GET_FREE_RAM, XI_GET_FLASH_STORAGE, XI_GET_SD_STATUS,
  XI_GET_FREE_STORAGE, XI_GET_SYSTEM_STATUS, XI_JOKE,
  XI_SWAP_SLOT, XI_SWAP_CANCEL,     // v1.7.1: DualBoot slot swap + its abort
  XI_SWAP_BACK                      // boot the DualBoot image already in ota_0
};
struct XTmpl { const char *label; const char *keys; int intent; };
static const XTmpl kTmpl[] = {
  { "Give me a puzzle",   "puzzle riddle challenge quiz",        XI_GIVE_PUZZLE },
  { "Teach me something", "teach learn lesson knowledge",        XI_TEACH },
  { "Open puzzles",       "puzzles",                             XI_OPEN_PUZZLES },
  { "Open knowledge",     "knowledge library browse",            XI_OPEN_KNOWLEDGE },
  { "Open stories",       "stories story tale night",             XI_OPEN_STORIES },
  { "Show battery",       "battery power charge percent level",  XI_SHOW_BATTERY },
  { "Show status",        "status connection state system",      XI_SHOW_STATUS },
  { "WiFi on",            "wifi wireless on enable",             XI_WIFI_ON },
  { "WiFi off",           "wifi wireless off disable",           XI_WIFI_OFF },
  { "Bluetooth on",       "bluetooth ble on enable",             XI_BLE_ON },
  { "Bluetooth off",      "bluetooth ble off disable",           XI_BLE_OFF },
  { "GPS on",             "gps location on enable",              XI_GPS_ON },
  { "GPS off",            "gps location off disable",            XI_GPS_OFF },
  { "Beacon on",          "beacon on enable",                    XI_BEACON_ON },
  { "Beacon off",         "beacon off disable",                  XI_BEACON_OFF },
  { "Help",               "help commands",                       XI_HELP },
  { "Return home",        "home clock exit return face watch",   XI_HOME_EXIT },
};
#define X_NTMPL ((int)(sizeof(kTmpl)/sizeof(kTmpl[0])))

// ============================================================================
//  v1.1  PHRASE TABLE  --  the fixed spoken commands
//  ----------------------------------------------------------------------------
//  Every entry is matched against the utterance AFTER it has been lower-cased
//  and reduced to alphanumeric words.  Matching is on the WORD SEQUENCE, with
//  filler ("xander", "please", "the", "now", ...) ignored, so the same table
//  serves the on-screen keyboard today and a speech recogniser later without a
//  rewrite.  Longer phrases win, which is what separates "sync time" from
//  "check time status".
//
//  Keep entries in the shape a recogniser returns them: plain words, no
//  punctuation, no case tricks, no hyphenated "Wi-Fi" (the normaliser folds
//  "wi fi" -> "wifi" and "blue tooth" -> "bluetooth" before matching).
// ============================================================================
struct XPhrase { const char *words; uint8_t intent; };
static const XPhrase kPhrase[] = {
    // ---- v1.7.1 slot swap (DualBoot) -------------------------------------
    // Voice goes through kPtt below; these make the same four phrases work when
    // typed into Xander's console.
    { "dual boot",                       XI_SWAP_SLOT   },
    { "dual",                            XI_SWAP_SLOT   },
    { "hero time",                       XI_SWAP_SLOT   },
    { "hero",                            XI_SWAP_SLOT   },
    { "cancel",                          XI_SWAP_CANCEL },
    // "back to dual" is deliberately absent: the way back is voice-only (kPtt
    // below).  Xander is a hidden layer, so a slot change should not be reachable
    // by typing into its console -- a stray line of text must not relink the
    // bootloader.  The Dual Boot install stays typed as well as spoken.
    // ---- clock -----------------------------------------------------------
    { "sync time",                       XI_SYNC_TIME },
    { "sync clock",                      XI_SYNC_TIME },
    { "update the time",                 XI_SYNC_TIME },
    { "update time",                     XI_SYNC_TIME },
    { "sync date",                       XI_SYNC_DATE },
    { "check time status",               XI_TIME_STATUS },
    { "time status",                     XI_TIME_STATUS },
    { "what time is it",                 XI_GET_TIME },
    { "what is the time",                XI_GET_TIME },
    { "what s the time",                 XI_GET_TIME },
    { "whats the time",                  XI_GET_TIME },
    { "what time",                       XI_GET_TIME },
    { "what s today s date",             XI_GET_DATE },
    { "whats today s date",              XI_GET_DATE },
    { "what is today s date",            XI_GET_DATE },
    { "what is the date",                XI_GET_DATE },
    { "what s the date",                 XI_GET_DATE },
    { "whats the date",                  XI_GET_DATE },
    { "what day is it",                  XI_GET_DAY },
    { "what s the day",                  XI_GET_DAY },
    { "whats the day",                   XI_GET_DAY },
    // bare one-word asks (safe: "sync time" leaves "sync" over, not filler)
    { "time",                            XI_GET_TIME },
    { "date",                            XI_GET_DATE },
    { "day",                             XI_GET_DAY },
    { "open clock settings",             XI_OPEN_CLOCK_SETTINGS },
    { "clock settings",                  XI_OPEN_CLOCK_SETTINGS },
    { "use twelve hour time",            XI_TIME_12H },
    { "twelve hour time",                XI_TIME_12H },
    { "12 hour time",                    XI_TIME_12H },
    { "use twenty four hour time",       XI_TIME_24H },
    { "twenty four hour time",           XI_TIME_24H },
    { "24 hour time",                    XI_TIME_24H },
    // ---- display ----------------------------------------------------------
    { "brightness up",                   XI_BRIGHT_UP },
    { "brighter",                        XI_BRIGHT_UP },
    { "brightness down",                 XI_BRIGHT_DOWN },
    { "dimmer",                          XI_BRIGHT_DOWN },
    { "maximum brightness",              XI_BRIGHT_MAX },
    { "max brightness",                  XI_BRIGHT_MAX },
    { "minimum brightness",              XI_BRIGHT_MIN },
    { "min brightness",                  XI_BRIGHT_MIN },
    { "set brightness to fifty percent", XI_BRIGHT_50 },
    { "brightness fifty percent",        XI_BRIGHT_50 },
    // ---- radios ------------------------------------------------------------
    { "turn wifi on",                    XI_WIFI_ON },
    { "wifi on",                         XI_WIFI_ON },
    { "enable wifi",                     XI_WIFI_ON },
    { "turn wifi off",                   XI_WIFI_OFF },
    { "wifi off",                        XI_WIFI_OFF },
    { "disable wifi",                    XI_WIFI_OFF },
    { "turn bluetooth on",               XI_BLE_ON },
    { "bluetooth on",                    XI_BLE_ON },
    { "enable bluetooth",                XI_BLE_ON },
    { "turn bluetooth off",              XI_BLE_OFF },
    { "bluetooth off",                   XI_BLE_OFF },
    { "disable bluetooth",               XI_BLE_OFF },
    // ---- power / system ----------------------------------------------------
    { "restart the watch",               XI_RESTART },
    { "restart watch",                   XI_RESTART },
    { "reboot the watch",                XI_RESTART },
    { "shut down the watch",             XI_SHUTDOWN },
    { "shutdown the watch",              XI_SHUTDOWN },
    { "power off the watch",             XI_SHUTDOWN },
    { "battery status",                  XI_SHOW_BATTERY },
    { "how much battery is left",        XI_SHOW_BATTERY },
    { "battery left",                    XI_SHOW_BATTERY },
    { "show memory usage",               XI_GET_MEMORY },
    { "memory usage",                    XI_GET_MEMORY },
    { "how much ram is free",            XI_GET_FREE_RAM },
    { "free ram",                        XI_GET_FREE_RAM },
    { "show flash storage",              XI_GET_FLASH_STORAGE },
    { "flash storage",                   XI_GET_FLASH_STORAGE },
    { "show sd card status",             XI_GET_SD_STATUS },
    { "sd card status",                  XI_GET_SD_STATUS },
    { "how much storage is left",        XI_GET_FREE_STORAGE },
    { "free storage",                    XI_GET_FREE_STORAGE },
    { "system status",                   XI_GET_SYSTEM_STATUS },
    { "tell me a joke",                  XI_JOKE },
    { "joke",                            XI_JOKE },
    { "something funny",                 XI_JOKE },
    { "make me laugh",                   XI_JOKE },
};
#define X_NPHASE ((int)(sizeof(kPhrase)/sizeof(kPhrase[0])))

// ---- tall on-screen command chips (short labels, same intents) -------------
struct XChip { const char *label; uint8_t intent; };
static const XChip kChips[] = {
    { "What time is it?", XI_GET_TIME },
    { "Sync time",        XI_SYNC_TIME },
    { "Brightness up",    XI_BRIGHT_UP },
    { "Brightness down",  XI_BRIGHT_DOWN },
    { "System status",    XI_GET_SYSTEM_STATUS },
    { "Start over",       XI_RESET_ALL },
    { "Shut down",        XI_SHUTDOWN },
};
#define X_NCHIP ((int)(sizeof(kChips)/sizeof(kChips[0])))

// ============================================================================
//  v1.1  OS LAUNCHER  --  spoken name OR mood -> the .bin the card holds
//  ----------------------------------------------------------------------------
//  Keys are lower-case with NO spaces: the matcher joins the spoken tokens
//  ("astro" + "os" -> "astroos", "it's go time" -> "itsgotime") before looking
//  one up, which is also what an ASR result looks like.  Multi-word entries are
//  the natural-language handles (mood, intent) for the same app; a key of 6+
//  characters stands on its own, while short keys like "music" still need a
//  launch verb or an otherwise-empty sentence so "music status" cannot yank
//  you into SpotifyOS.
//
//  The .bin name is resolved against g_apps (scanned from /WATCH/bin at boot),
//  NOT hard-coded, so a missing app gets an honest "not on the card" answer
//  instead of a dead tap or a bad flash.
// ============================================================================
struct XOsAlias { const char *say; const char *bin; };
static const XOsAlias kOs[] = {
    // ---- WidgetOS / FusionOS (v1.7) --------------------------------------
    // "Widget" is the command-widget OS and its image is MiniOS.bin; both names
    // resolve to the .bin the card holds.  load_app_from_sd() writes it into the
    // NEXT OTA slot (esp_ota_get_next_update_partition), so the slot the
    // launcher is running from is never the one being overwritten.  Longest key
    // first: the matcher is a substring test on the joined tokens.
    { "widgetos",   "MiniOS"     },
    { "widget",     "MiniOS"     },
    { "minios",     "MiniOS"     },
    { "fusionos",   "FusionOS"   },
    { "fusion",     "FusionOS"   },
    // ---- by name ---------------------------------------------------------
    { "astroos",    "AstroOS"    },
    { "spotifyos",  "SpotifyOS"  },
    { "tkdos",      "TKDOS"      },
    { "sportos",    "SportOS"    },
    { "gameos",     "GameOS"     },
    { "exploreros", "ExplorerOS" },
    { "tacticalos", "TacticalOS" },
    { "bookos",     "BookOS"     },
    { "waypointos", "WaypointOS" },
    { "duallink",   "Dual_Link"  },
    // ---- short names (people drop the "OS" when talking) -----------------
    { "astro",      "AstroOS"    },
    { "spotify",    "SpotifyOS"  },
    { "tkd",        "TKDOS"      },
    { "sport",      "SportOS"    },
    { "game",       "GameOS"     },
    { "explorer",   "ExplorerOS" },
    { "tactical",   "TacticalOS" },
    { "book",       "BookOS"     },
    { "waypoint",   "WaypointOS" },
    // v1.7.1: bare "dual" now arms the DualBoot slot swap (see kPhrase/kPtt);
    // Dual_Link keeps the unambiguous "dual link" / "duallink" names above.
    // { "dual",    "Dual_Link"  },
    // ---- moods and intents (the fun part) --------------------------------
    { "itsgotime",          "SportOS"    },   // "it's go time"
    { "gymtime",            "SportOS"    },
    { "workouttime",        "SportOS"    },
    { "letstrain",          "SportOS"    },
    { "letssweat",          "SportOS"    },
    { "workout",            "SportOS"    },
    { "exercise",           "SportOS"    },
    { "imbored",            "GameOS"     },   // "I'm bored"
    { "iwanttoplay",        "GameOS"     },
    { "playagame",          "GameOS"     },
    { "gametime",           "GameOS"     },
    { "havesomefun",        "GameOS"     },
    { "killtime",           "GameOS"     },
    { "bored",              "GameOS"     },
    { "bootsometunes",      "SpotifyOS"  },   // "boot some tunes"
    { "bootuptunes",        "SpotifyOS"  },
    { "playmusic",          "SpotifyOS"  },
    { "listentomusic",      "SpotifyOS"  },   // "listen to music"
    { "spotifytime",        "SpotifyOS"  },
    { "tunein",             "SpotifyOS"  },
    { "tunes",              "SpotifyOS"  },
    { "tune",               "SpotifyOS"  },
    { "songs",              "SpotifyOS"  },
    { "song",               "SpotifyOS"  },
    { "music",              "SpotifyOS"  },
    { "takemetothestars",   "AstroOS"    },
    { "stargazing",         "AstroOS"    },
    { "spacestuff",         "AstroOS"    },
    { "astronomytime",      "AstroOS"    },
    { "lookatthesky",       "AstroOS"    },
    { "stars",              "AstroOS"    },
    { "dosometkd",          "TKDOS"      },
    { "taekwondo",          "TKDOS"      },
    { "tkdtraining",        "TKDOS"      },
    { "practicemartialarts","TKDOS"      },
    { "martialarts",        "TKDOS"      },
    { "letsexplore",        "ExplorerOS" },
    { "goexploring",        "ExplorerOS" },
    { "adventuretime",      "ExplorerOS" },
    { "takeawalk",          "ExplorerOS" },
    { "getoutside",         "ExplorerOS" },
    { "explore",            "ExplorerOS" },
    { "hike",               "ExplorerOS" },
    { "fieldmode",          "TacticalOS" },
    { "tacticalmode",       "TacticalOS" },
    { "godark",             "TacticalOS" },
    { "missiontime",        "TacticalOS" },
    { "whatstheplan",       "TacticalOS" },
    { "lockitin",           "TacticalOS" },
    { "iwanttoread",        "BookOS"     },
    { "readabook",          "BookOS"     },
    { "readingtime",        "BookOS"     },
    { "booktime",           "BookOS"     },
    { "readmeastory",       "BookOS"     },
    { "read",               "BookOS"     },
    { "whereami",           "WaypointOS" },   // "where am I"
    { "markthisspot",       "WaypointOS" },
    { "setawaypoint",       "WaypointOS" },
    { "ineeddirections",    "WaypointOS" },
    { "howdoigetthere",     "WaypointOS" },
    { "navigate",           "WaypointOS" },
    { "linkup",             "Dual_Link"  },
    { "pairwithmyphone",    "Dual_Link"  },
    { "connecttomyphone",   "Dual_Link"  },
    { "syncwithmyphone",    "Dual_Link"  },
    { "connectmyphone",     "Dual_Link"  },
};
#define X_NOS ((int)(sizeof(kOs)/sizeof(kOs[0])))

// ---- state -----------------------------------------------------------------
static bool       g_xander_active = false;
static lv_obj_t  *g_x_scr      = nullptr;
static lv_obj_t  *g_x_resp_lbl = nullptr;
static int        g_x_top      = 1;      // 0 = puzzles, 1 = home, 2 = knowledge, 3 = stories
// ---- v2.14: the stories, and where you left each one ----------------------
//  Declared up here because x_depth() and x_back() are defined a hundred lines
//  before the story tables, and a fourth page that back does not know about is
//  a page you cannot leave.
#define X_NST 3
static int        g_x_st_view = 0;      // 0 shelf, 1 reading
static int        g_x_st_id   = 0;
static int        g_x_st_node = 0;      // absolute node index
static int        g_xst_pos[X_NST] = { 0, 6, 12 };
static uint8_t    g_xst_done  = 0;      // bit per story, 1 = reached an ending
// v2.15: a story has TWO endings, and the finished bit threw the second one
// away -- replaying for the other door still just read "finished".  One bit per
// (story, ending), so the shelf can say "1 of 2 doors" and mean it.
static uint8_t    g_xst_ends  = 0;
// v2.15: the layer is alive while it is open.
static lv_obj_t  *g_x_strip    = nullptr;   // the header's clock/mic/battery label
static uint32_t   g_x_strip_ms = 0;
static uint32_t   g_x_read_ms  = 0;         // a deep page is open (screen hold)
static String     g_x_greet    = "";        // the line the home bubble is showing
static uint32_t   g_x_greet_ms = 0;
#define X_READ_HOLD_MS 180000UL             // longest a reading page keeps the panel lit
static uint8_t    g_xst_hist[X_NST][8];      // v2.15: the pages a night came through
static uint8_t    g_xst_hn[X_NST];
static uint32_t   g_x_kill_arm = 0;          // v2.15: first tap on Shut down
static bool       g_x_save_done = false;     // v2.15: card import attempted
static int        g_x_st_last  = -1;         // v2.16: the night you were last in
static uint32_t   g_x_reset_arm = 0;         // v2.16: first tap on Start over
static bool       g_x_console  = false;
static int        g_x_orb      = 0;      // 0 idle, 1 success, 2 error
static String     g_x_last     = "";
// puzzle sub-state
static int        g_x_puz_view = 0;      // 0 categories, 1 puzzle card
static bool       g_x_ans_mode = false; // v2.6: the console is taking an answer
static int        g_x_puz_id   = 0;      // index into kPuzzles
static bool       g_x_puz_hint = false, g_x_puz_reveal = false;
// knowledge sub-state
static int        g_x_kn_view  = 0;      // 0 categories, 1 article list, 2 detail
static String     g_x_kn_cat   = "";
static int        g_x_kn_art   = 0;      // index into kArticles
static int        g_x_kn_last  = -1;     // v2.13: the bookmark (last page opened)
static bool       g_x_kn_more  = false;
// virtual hardware flags (no GPS/beacon silicon wired -> tracked in software)
static bool       g_x_gps = false, g_x_beacon = false;
// persisted stats + settings
static Preferences g_xprefs;
static bool       g_x_loaded = false;
static long       g_xs_solved=0, g_xs_correct=0, g_xs_hints=0, g_xs_streak=0, g_xs_best=0, g_xs_hard=0;
static long       g_xs_bits  = 0;      // v2.6: the currency hints are bought with
static bool       g_x_voice=false, g_x_alwayson=false;
// v1.6: BOOT-to-talk is a setting, not a given.  Off means the physical button
// is left alone entirely -- no mic, no window, no overlay -- for anyone who
// bumps that corner of the watch (it sits right where a thumb rests) or who
// would rather the only way in is the always-on wake word.
static bool       g_x_bootmic=true;
static int        g_x_battlim=1;
// v1.9: the scoreboard.  A mask per trial and per article means "never hand the
// same one back", which is the difference between a gamesmaster and a shuffle.
static long       g_xs_shen        = 0;      // things he found funny
static uint32_t   g_xsolved_mask   = 0;      // bit per kPuzzles index
static uint64_t   g_xread_mask     = 0;      // bit per kArticles index (x_nart() <= 64)
static String     g_x_echo         = "";     // the line you typed, echoed back
static lv_obj_t  *g_x_orb_obj      = nullptr;
static int        g_x_hint_run     = 0;      // consecutive hints taken

// ---- v1.8 interface state ---------------------------------------------------
// The console's "did you mean" chips.  A miss used to end at a random apology;
// the two best near-matches out of the tables above are kept here instead, so a
// typo or a half-remembered name is one tap from the command it meant.
struct XSugg { String label; int intent; String bin; };   // intent < 0 -> launch bin
static XSugg      g_x_sugg[2];
static int        g_x_sugg_sc[2] = { 0, 0 };
static int        g_x_sugg_n = 0;
static bool       g_x_kb = true;            // console: software keyboard is up
static bool       g_x_voice_show = false;   // console: the spoken-phrase list is open
// ---- v7.4 conversation state (last 5 messages, RAM only) -------------------
#define X_HIST_N 5
#define X_HIST_L 200
static char       g_x_hist[X_HIST_N][X_HIST_L];
static uint8_t    g_x_hist_who[X_HIST_N];    // 1 = you, 2 = Xander
static int        g_x_hist_n = 0;
static int        g_x_hist_view = 0;         // 0 = live, 1..n = older message
static String     g_x_ask = "";              // ask that leads to the next reply
static bool       g_x_thinking = false;      // quick ask: THINKING state first
static int        g_x_qintent = 0;
static uint32_t   g_x_qat = 0;

// ---- module forward declarations -------------------------------------------
static void xander_enter();
static void xander_exit();
static void xander_handle_swipe(SwipeEvent ev);
static void x_render();
static void x_process(String raw);
static void x_do(int intent);
// ---- v1.7.1 slot swap ("Dual Boot" / "Hero Time") --------------------------
// The state lives up here because x_do() and x_process() consult it long before
// the swap machinery itself, which is placed just above setup() so it can use
// the flash and overlay helpers without forward declarations of its own.
static uint32_t    g_swapArmMs   = 0;      // non-zero while the cancel window runs
static const char *g_swapImgPath = nullptr;
static bool        g_swapBack    = false;    // the window is for the way back
static void swap_arm();
static void swap_arm_back();
static bool swap_abort(const char *why);
static void swap_service();
static void boot_resolve();
static bool bk_prepare_image(const char *path, uint8_t kind);
static bool dualboot_switch_install(const char *img);
static bool swap_back_to_dualboot(const char *bin_on_card, const char **why);
static void x_open_article(int i);
static void x_puz_grade(int correct);
static void x_launch_app(int i);
static void show_xander_settings();
static void xander_service();                    // deferred UI worker (runs in loop, never inside an LVGL event)
static void xander_free_launcher_screens();
static void xander_rebuild_launcher_screens();

// ---- v1.8: one back path, and the "did you mean" chips ----------------------
// x_back() is the single pop used by the header chevron, the knowledge back
// button and the right-swipe.  Before this, three separate copies of the "which
// sub-view is open" logic could disagree about where back went.
static String x_cap(const char *s);                 // text helpers, further down
static void   x_finish_info();
static int    x_voice_count();                      // push-to-talk module, further down
static const char *x_voice_label(int i);
static bool   x_voice_run(int i);
static bool   x_voice_tappable(int i);

static bool x_depth() {
    return g_x_console || (g_x_top == 0 && g_x_puz_view > 0) ||
           (g_x_top == 2 && g_x_kn_view > 0) ||
           (g_x_top == 3 && g_x_st_view > 0);
}
static bool x_back() {
    if (g_x_console) {
        // The console nests three levels: the phrase list, the keyboard, then
        // the console itself, so back peels one layer at a time.
        if (g_x_voice_show)      g_x_voice_show = false;
        else if (g_x_kb)         g_x_kb = false;
        else                   { g_x_console = false; g_x_kb = true; }
        x_render();
        return true;
    }
    if (g_x_top == 0 && g_x_puz_view > 0) { g_x_puz_view = 0; x_render(); return true; }
    if (g_x_top == 3 && g_x_st_view > 0) { g_x_st_view = 0; x_render(); return true; }
    if (g_x_top == 2 && g_x_kn_view > 0) {
        if (g_x_kn_view == 2) { if (g_x_kn_more) g_x_kn_more = false; else g_x_kn_view = 1; }
        else                    g_x_kn_view = 0;
        x_render();
        return true;
    }
    return false;
}
static void x_back_cb(lv_event_t *) {
    if (millis() - lastSwipeMs < CLICK_AFTER_SWIPE_MS) return;
 x_back(); }

static void x_sugg_clear() {
    g_x_sugg_n = 0;
    for (int i = 0; i < 2; i++) {
        g_x_sugg[i].label = ""; g_x_sugg[i].bin = ""; g_x_sugg[i].intent = -99;
        g_x_sugg_sc[i] = 0;
    }
}
// Lower-case, alphanumeric only -- the same shape the phrase tables use, so a
// typed "what time is it?" and the chip label "What time is it?" compare equal.
static String x_key_of(const char *s) {
    String r;
    for (const char *c = s; c && *c; c++) {
        char ch = *c;
        if (ch >= 'A' && ch <= 'Z') ch = (char)(ch - 'A' + 'a');
        if ((ch >= 'a' && ch <= 'z') || (ch >= '0' && ch <= '9')) r += ch;
    }
    return r;
}
// exact > contained ("open astro" holds "astro") > prefix ("spot" -> "spotify")
// > a shared opening run of 3+ characters.
static int x_sugg_score(const String &q, const String &key) {
    if (key.length() < 3 || q.length() < 2) return 0;
    if (q == key)            return (int)key.length() + 10;
    if (q.indexOf(key) >= 0) return (int)key.length() + 3;
    if (key.indexOf(q) >= 0) return (int)q.length() + 2;
    int m = q.length() < key.length() ? (int)q.length() : (int)key.length();
    int i = 0; while (i < m && q[i] == key[i]) i++;
    if (i >= 3) return i;
    // v2.15: a transposed pair ("whta time is it") scored zero and suggested
    // nothing -- the commonest typo there is.  One edit in the opening run.
    if (m >= 4) {
        int diff = 0;
        for (int k = 0; k < m && diff < 2; ) {
            if (q[k] == key[k]) { k++; continue; }
            if (k + 1 < m && q[k] == key[k + 1] && q[k + 1] == key[k]) { diff++; k += 2; }
            else { diff++; k++; }
        }
        if (diff <= 1) return m;
    }
    return 0;
}
static void x_sugg_add(const String &q, const String &key, const String &label,
                       int intent, const String &bin) {
    const int sc = x_sugg_score(q, key);
    if (sc < 4 || !label.length()) return;
    for (int j = 0; j < g_x_sugg_n; j++) if (g_x_sugg[j].label == label) return;
    int slot;
    if      (g_x_sugg_n < 2)      slot = g_x_sugg_n;
    else if (sc > g_x_sugg_sc[1]) slot = 1;
    else                          return;
    g_x_sugg[slot].label = label; g_x_sugg[slot].intent = intent; g_x_sugg[slot].bin = bin;
    g_x_sugg_sc[slot] = sc;
    if (g_x_sugg_n <= slot) g_x_sugg_n = slot + 1;
    if (g_x_sugg_n == 2 && g_x_sugg_sc[1] > g_x_sugg_sc[0]) {   // keep [0] the best
        XSugg t = g_x_sugg[0]; g_x_sugg[0] = g_x_sugg[1]; g_x_sugg[1] = t;
        int  ts = g_x_sugg_sc[0]; g_x_sugg_sc[0] = g_x_sugg_sc[1]; g_x_sugg_sc[1] = ts;
    }
}
static void x_sugg_from(const String &raw) {
    x_sugg_clear();
    const String q = x_key_of(raw.c_str());
    if (q.length() < 2) return;
    for (int i = 0; i < X_NTMPL; i++)
        x_sugg_add(q, x_key_of(kTmpl[i].label), kTmpl[i].label, kTmpl[i].intent, "");
    for (int i = 0; i < X_NCHIP; i++)
        x_sugg_add(q, x_key_of(kChips[i].label), kChips[i].label, kChips[i].intent, "");
    for (int i = 0; i < X_NOS; i++)   // keys are already joined and lower-case
        x_sugg_add(q, kOs[i].say, String("Open ") + kOs[i].bin, -1, kOs[i].bin);
    // v2.15: the layer's own pages were not suggestable at all, so a near miss
    // for "stories" offered a radio command instead of the door.
    x_sugg_add(q, "stories", "Stories", XI_OPEN_STORIES,   "");
    x_sugg_add(q, "trials",  "Trials",  XI_OPEN_PUZZLES,   "");
    x_sugg_add(q, "library", "Library", XI_OPEN_KNOWLEDGE, "");
}
static void x_sugg_cb(lv_event_t *e) {
    if (millis() - lastSwipeMs < CLICK_AFTER_SWIPE_MS) return;
    const int i = (int)(intptr_t)lv_event_get_user_data(e);
    if (i < 0 || i >= g_x_sugg_n) return;
    const XSugg sg = g_x_sugg[i];
    x_sugg_clear();
    if (sg.intent >= 0) { x_do(sg.intent); return; }
    const int idx = app_resolve(sg.bin.c_str());
    if (idx >= 0) { x_launch_app(idx); return; }
    g_x_last = sg.bin + " is not on the card."; g_x_orb = 2; x_finish_info();
}

// Deferred Xander UI actions.  Xander (re)builds its screen OUTSIDE any LVGL
// event callback for two reasons:
//   1. so we never free the very widget that is currently handling a click
//      (the puzzle / knowledge / console buttons all trigger a re-render), and
//   2. so we can free the heavy launcher screens BEFORE building Xander's
//      views -- which stops the LVGL object pool from running dry (the old
//      "only the XANDER title paints, then the whole UI freezes" bug).
enum XAction { XA_NONE = 0, XA_ENTER, XA_RENDER, XA_EXIT };
static volatile XAction g_x_action = XA_NONE;
// v1.1: OPEN_CLOCK_SETTINGS leaves Xander and lands on the Settings screen
// instead of the clock face.  Handled in the deferred worker, never inline.
static bool              g_x_goto_settings = false;
// v1.1: an NTP round-trip blocks for up to ~10 s.  Commands only ARM it here
// (g_x_sync_at = deadline); xander_service() runs it from loop() one paint
// later, so "Syncing..." is actually on screen first and we never call into
// LVGL recursively from an event callback.
static uint32_t          g_x_sync_at = 0;
static bool              g_x_sync_date = false;
static uint32_t          g_x_free_at = 0;        // delayed 2nd free pass (0 = idle)

// ---- persistence -----------------------------------------------------------
static void x_stats_load() {
    if (g_x_loaded) return;
    g_xprefs.begin("xander", true);
    g_xs_solved  = g_xprefs.getLong("solved", 0);
    g_xs_correct = g_xprefs.getLong("correct", 0);
    g_xs_hints   = g_xprefs.getLong("hints", 0);
    g_xs_streak  = g_xprefs.getLong("streak", 0);
    g_xs_best    = g_xprefs.getLong("best", 0);
    g_xs_hard    = g_xprefs.getLong("hard", 0);
    g_xs_bits    = g_xprefs.getLong("bits", 10);
    g_xs_shen    = g_xprefs.getLong("shen", 0);
    g_xsolved_mask = (uint32_t)g_xprefs.getULong("smask", 0);
    g_xread_mask   = (uint64_t)(uint32_t)g_xprefs.getULong("rmask", 0) |
                     ((uint64_t)(uint32_t)g_xprefs.getULong("rmask_hi", 0) << 32);
    g_x_kn_last    = (int)g_xprefs.getInt("last", -1);   // v2.13: bookmark
    g_x_charm      = g_xprefs.getInt("charm", 1);
    g_x_nick       = g_xprefs.getString("nick", "");
    g_x_st_last    = g_xprefs.getInt("stcur", -1);   // v2.16: the Resume row
    // v2.14: the stories remember the page, not just the score.  Packed one byte
    // per story because a node index never exceeds 255 in a table this size.
    {
        const uint32_t sp = g_xprefs.getULong("stpos", 0);
        g_xst_done = (uint8_t)g_xprefs.getULong("stdone", 0);
        g_xst_ends = (uint8_t)(g_xprefs.getULong("stend", 0) & 0x3F);
        for (int i = 0; i < X_NST; i++)
            g_xst_pos[i] = (int)((sp >> (8 * i)) & 0xFFu);
        // Deliberately NOT range-checked here: the story table is declared far
        // below this point, and naming it up here is a compile error.  A never-
        // opened story reads back as 0, which is only page one of story one, so
        // every place that reads a bookmark clamps it against its own story
        // and writes the fixed value back.
    }
    g_x_voice    = g_xprefs.getBool("voice", false);
    g_x_alwayson = g_xprefs.getBool("aon", false);
    g_x_bootmic  = g_xprefs.getBool("bootmic", true);   // default: on
    g_x_battlim  = g_xprefs.getInt("blim", 1);
    g_x_theme    = g_xprefs.getInt("theme", 0);
    if (g_x_theme < 0 || g_x_theme > 2) g_x_theme = 0;
    g_xprefs.end();
    g_x_loaded = true;
    // v2.15: only when NVS looks untouched.  A watch with real progress never
    // has the card file read over it.
    if (!g_x_save_done) {
        g_x_save_done = true;
        if (g_xs_solved == 0 && g_xs_correct == 0 && g_xread_mask == 0) x_stats_import();
    }
}
static void x_stats_save() {
    g_xprefs.begin("xander", false);
    g_xprefs.putLong("solved", g_xs_solved);
    g_xprefs.putLong("correct", g_xs_correct);
    g_xprefs.putLong("hints", g_xs_hints);
    g_xprefs.putLong("streak", g_xs_streak);
    g_xprefs.putLong("best", g_xs_best);
    g_xprefs.putLong("hard", g_xs_hard);
    g_xprefs.putLong("bits", g_xs_bits);
    g_xprefs.putLong("shen", g_xs_shen);
    g_xprefs.putULong("smask", (uint32_t)g_xsolved_mask);
    g_xprefs.putULong("rmask",    (uint32_t)(g_xread_mask & 0xFFFFFFFFull));
    g_xprefs.putULong("rmask_hi", (uint32_t)(g_xread_mask >> 32));
    g_xprefs.putInt("last", g_x_kn_last);        // v2.13: bookmark survives reboot
    g_xprefs.end();
}

// ---- v2.15: progress lives on the card too --------------------------------
// NVS survives a normal Upload but not Tools -> Erase All Flash, which this
// sketch's own notes name as the thing that eats the model partition.  One
// key=value per line, written when you leave the layer and read back only when
// NVS looks untouched -- so a wipe costs a reflash, not every door opened.
#define X_SAVE_PATH "/WATCH/Xander/save.txt"
static void x_stats_export() {
    if (!g_sd_ok) return;
    File f = SD_MMC.open(X_SAVE_PATH, FILE_WRITE);
    if (!f) { USBSerial.println("[xander] save.txt not writable"); return; }
    f.printf("v=1\nsolved=%ld\ncorrect=%ld\nhints=%ld\nstreak=%ld\nbest=%ld\n"
             "hard=%ld\nbits=%ld\nshen=%ld\nsmask=%lu\nrmask=%lu\nrmask_hi=%lu\n"
             "last=%d\nstpos=%lu\nstdone=%lu\nstend=%lu\n",
             g_xs_solved, g_xs_correct, g_xs_hints, g_xs_streak, g_xs_best, g_xs_hard,
             g_xs_bits, g_xs_shen,
             (unsigned long)g_xsolved_mask,
             (unsigned long)(uint32_t)(g_xread_mask & 0xFFFFFFFFull),
             (unsigned long)(uint32_t)(g_xread_mask >> 32),
             g_x_kn_last,
             (unsigned long)x_st_pack_pos(),
             (unsigned long)g_xst_done, (unsigned long)g_xst_ends);
    f.close();
    USBSerial.printf("[xander] progress -> %s\n", X_SAVE_PATH);
}
static void x_stats_import() {
    if (!g_sd_ok) return;
    File f = SD_MMC.open(X_SAVE_PATH, FILE_READ);
    if (!f) return;
    int applied = 0;
    while (f.available()) {
        String line = f.readStringUntil('\n');
        line.trim();
        const int eq = line.indexOf('=');
        if (eq <= 0) continue;
        const String k = line.substring(0, eq);
        const long   v = line.substring(eq + 1).toInt();
        if      (k == "solved")   { g_xs_solved  = v; applied++; }
        else if (k == "correct")  { g_xs_correct = v; applied++; }
        else if (k == "hints")    { g_xs_hints   = v; applied++; }
        else if (k == "streak")   { g_xs_streak  = v; applied++; }
        else if (k == "best")     { g_xs_best    = v; applied++; }
        else if (k == "hard")     { g_xs_hard    = v; applied++; }
        else if (k == "bits")     { g_xs_bits    = v; applied++; }
        else if (k == "shen")     { g_xs_shen    = v; applied++; }
        else if (k == "smask")    { g_xsolved_mask = (uint32_t)v; applied++; }
        else if (k == "rmask")    { g_xread_mask = (g_xread_mask & 0xFFFFFFFF00000000ull) |
                                                    (uint64_t)(uint32_t)v; applied++; }
        else if (k == "rmask_hi") { g_xread_mask = (g_xread_mask & 0xFFFFFFFFull) |
                                                    ((uint64_t)(uint32_t)v << 32); applied++; }
        else if (k == "last")     { g_x_kn_last = (int)v; applied++; }
        else if (k == "stpos")    { for (int i = 0; i < X_NST; i++)
                                        g_xst_pos[i] = (int)((v >> (8 * i)) & 0xFF); applied++; }
        else if (k == "stdone")   { g_xst_done = (uint8_t)v; applied++; }
        else if (k == "stend")    { g_xst_ends = (uint8_t)(v & 0x3F); applied++; }
    }
    f.close();
    if (!applied) { USBSerial.println("[xander] save.txt held nothing usable"); return; }
    x_stats_save();
    x_st_save();
    USBSerial.printf("[xander] restored %d field(s) from the card\n", applied);
}
static void x_settings_save() {
    g_xprefs.begin("xander", false);
    g_xprefs.putBool("voice", g_x_voice);
    g_xprefs.putBool("aon", g_x_alwayson);
    g_xprefs.putBool("bootmic", g_x_bootmic);
    g_xprefs.putInt("blim", g_x_battlim);
    g_xprefs.putInt("charm", g_x_charm);
    g_xprefs.putInt("theme", g_x_theme);
    g_xprefs.end();
}

// ---- v1.9: scoreboard, nickname, greeting, secrets -------------------------
static bool x_solved_bit(int i) { return ((g_xsolved_mask >> (i & 31)) & 1u) != 0; }
// v2.2: the article mask is 64 bits wide, so stop folding the index with & 31 -
// that made article 33 alias article 1.
static bool x_read_bit(int i) { return i >= 0 && i < 64 && ((g_xread_mask >> i) & 1ull) != 0; }
static int  x_vault_count() {
    int c = 0;
    for (int i = 0; i < X_NPUZ; i++) if (x_solved_bit(i)) c++;
    return c;
}
static int x_pick_unsolved(int prefer) {
    for (int k = 0; k < X_NPUZ; k++) {
        int j = (prefer + k) % X_NPUZ;
        if (!x_solved_bit(j)) return j;
    }
    return (int)(millis() % (uint32_t)X_NPUZ);
}
static int x_pick_unread(int prefer) {
    for (int k = 0; k < x_nart(); k++) {
        int j = (prefer + k) % x_nart();
        if (!x_read_bit(j)) return j;
    }
    return (int)(millis() % (uint32_t)x_nart());
}
// ---- v2.3: he names you by what you have actually done, and the name grows ----
//  The first version of this picked a title once, on first entry, then returned
//  early forever -- so whatever you were after three articles you stayed.  The
//  ladder is monotone (reads and solves never go down), so it is safe to re-rank
//  on every entry and only write NVS when the rung actually changed.
static int x_read_count() {
    int n = 0;
    for (int i = 0; i < x_nart(); i++) if (x_read_bit(i)) n++;
    return n;
}
static int x_solved_count() {
    int n = 0;
    for (int i = 0; i < X_NPUZ; i++) if (x_solved_bit(i)) n++;
    return n;
}
static void x_nick_pick() {
    const int rd = x_read_count(), sv = x_solved_count();
    const char *n = "Captain";                  // walked in the door
    if      (g_xs_hints > 6)      n = "Riddler";     // asks for the hint
    if      (g_xs_correct >= 8)   n = "Ace";         // gets them right
    if      (sv >= 10)            n = "Owl";
    if      (rd >= 10)            n = "Scholar";
    if      (rd >= 25)            n = "Archivist";
    if      (rd >= 40)            n = "Oracle";
    if      (rd >= x_nart() && sv >= X_NPUZ) n = "The Mentalist";   // the whole library, every trial
    // String on the left: Arduino's String defines operator==(const char*),
    // not the other way round, so "const char* == String" does not compile.
    if (g_x_nick == n) return;
    g_x_nick = n;
    g_xprefs.begin("xander", false);
    g_xprefs.putString("nick", g_x_nick);
    g_xprefs.end();
}
// Time, battery, your name, then his line -- the same shape a person uses.
static String x_greet_line() {
    String s;
    struct tm t;
    if (getLocalTime(&t, 5)) {
        if      (t.tm_hour < 5)  s = "Late. Very late.";
        else if (t.tm_hour < 12) s = "Morning.";
        else if (t.tm_hour < 18) s = "Afternoon.";
        else                     s = "Evening.";
    } else s = "The clock is not set.";
    if (g_x_nick.length()) { s += " "; s += g_x_nick; s += "."; }
    if (g_batt_pct >= 0)   { s += " "; s += g_batt_pct; s += "%."; }
    s += " ";
    s += x_say(X_R_GREET, X_NBANK(X_R_GREET));
    return s;
}
// A miss is not a dead end: the closest command he just worked out gets named.
static String x_miss_line() {
    String s = x_say(X_R_UNK, X_NBANK(X_R_UNK));
    if (g_x_sugg_n > 0 && g_x_sugg[0].label.length()) {
        s += " My money is on \"";
        s += g_x_sugg[0].label;
        s += "\".";
    }
    return s;
}
static bool x_secret(const String &in) {
    for (int i = 0; i < X_NSECRET; i++) {
        if (in.indexOf(kSecrets[i].key) >= 0) {
            g_x_last = kSecrets[i].say;
            g_x_orb  = 4;                       // the wink
            g_xs_shen++;
            x_stats_save();
            x_finish_info();
            return true;
        }
    }
    return false;
}

// ---- small helpers ---------------------------------------------------------
static String x_cap(const char *s) {
    String r = s;
    if (r.length()) r.setCharAt(0, (char)toupper(r[0]));
    return r;
}
static String x_diff(int d) {
    if (d >= 6) return String("HAWTHORNE");
    String s = "Difficulty "; s += d; s += "/5"; return s;
}
static void x_set_resp(const char *s) {
    g_x_last = s;
    if (g_x_resp_lbl) lv_label_set_text(g_x_resp_lbl, s);
}
static void x_hist_push(uint8_t who, const String &s) {
    if (g_x_hist_n >= X_HIST_N) {
        for (int i = 0; i < X_HIST_N - 1; i++) {
            memcpy(g_x_hist[i], g_x_hist[i + 1], X_HIST_L);
            g_x_hist_who[i] = g_x_hist_who[i + 1];
        }
        g_x_hist_n = X_HIST_N - 1;
    }
    size_t n = s.length(); if (n > X_HIST_L - 1) n = X_HIST_L - 1;
    memcpy(g_x_hist[g_x_hist_n], s.c_str(), n);
    g_x_hist[g_x_hist_n][n] = 0;
    g_x_hist_who[g_x_hist_n] = who;
    g_x_hist_n++;
    g_x_hist_view = 0;
}
static void x_finish_info() {   // reflect g_x_last after a non-navigating command
    if (g_x_last.length()) {
        if (g_x_ask.length()) { x_hist_push(1, g_x_ask); g_x_ask = ""; }
        x_hist_push(2, g_x_last);
    }
    g_x_hist_view = 0;
    if (g_x_console) { if (g_x_resp_lbl) lv_label_set_text(g_x_resp_lbl, g_x_last.c_str()); }
    else             { x_render(); }
}
// tokeniser: lowercases already-lowercased input into alnum words
static int x_tokenize(const String &in, String *out, int maxn) {
    int n = 0; String cur = "";
    for (size_t i = 0; i <= in.length(); i++) {
        char c = (i < in.length()) ? in[i] : ' ';
        if ((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9')) cur += c;
        else if (cur.length()) { if (n < maxn) out[n++] = cur; cur = ""; }
    }
    return n;
}
static bool x_tok_has(String *t, int n, const char *w) {
    for (int i = 0; i < n; i++) if (t[i] == w) return true;
    return false;
}
static bool x_is_stop(const String &w) {
    static const char *S[] = { "launch","open","start","run","go","to","the",
                               "mode","os","me","my","please","xander","a","an","show","get" };
    for (unsigned i = 0; i < sizeof(S)/sizeof(S[0]); i++) if (w == S[i]) return true;
    return false;
}

// ---- v1.1 phrase/alias matcher helpers -------------------------------------
// Words a speaker (or a recogniser) sprinkles around a command.  They are
// ignored when deciding whether the utterance was ONLY "sync time" etc.
static bool x_is_filler(const String &w) {
    static const char *F[] = { "xander","hey","ok","okay","please","now","for",
                               "me","the","a","an","to","just","can","you","i",
                               "want","and","my","is","it","what","whats","s",
                               // v1.1 moods: "i am bored", "do some tkd",
                               // "put on some music", "tune in"
                               "am","some","on","up","in","do" };
    for (unsigned i = 0; i < sizeof(F)/sizeof(F[0]); i++) if (w == F[i]) return true;
    return false;
}
// Token equality with a forgiving prefix rule, so "todays"/"today" and
// "astro"/"astroos" still line up without opening the door to 2-letter noise.
static bool x_tok_eq(const String &a, const String &b) {
    if (a == b) return true;
    int m = a.length() < b.length() ? a.length() : b.length();
    if (m < 4) return false;
    return a.substring(0, m) == b.substring(0, m);
}
// Lower-case, alphanumeric-only tokeniser with the word splits a recogniser
// loves to produce folded back into one token.
static int x_norm_tokens(const String &in, String *out, int maxn) {
    String s;
    s.reserve(in.length() + 8);
    for (size_t i = 0; i < in.length(); i++) {
        char c = (char)tolower((unsigned char)in[i]);
        bool alnum = (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9');
        s += alnum ? c : ' ';
    }
    // Pad so the phrase rewrites below can require word boundaries.  The
    // apostrophe folds are what let "I'm bored" and "It's go time" reach the
    // single-token mood keys -- but "what's" is NOT folded, because the clock
    // phrases are written "what s ..." and must keep matching.
    s = " " + s + " ";
    s.replace(" i m ",        " im ");
    s.replace(" it s ",       " its ");
    s.replace(" let s ",      " lets ");
    s.replace(" wi fi ",      " wifi ");
    s.replace(" blue tooth ", " bluetooth ");
    s.replace(" dual link ",  " duallink ");
    return x_tokenize(s, out, maxn);
}
// Longest full phrase present in the utterance, IN ORDER, skipping filler
// words between its own words -- that is what makes "hey xander, sync the
// time please" hit "sync time" without needing an entry for every polite
// insertion.  Words outside the match must be filler too, otherwise a stray
// "time" phrase could be stolen by an unrelated command.
static bool x_phrase_match(const String *t, int n, int &outIntent) {
    int bestLen = 0;
    outIntent = -1;
    String pt[8];
    for (int p = 0; p < X_NPHASE; p++) {
        int pn = x_tokenize(String(kPhrase[p].words), pt, 8);
        if (pn == 0 || pn > n) continue;
        for (int start = 0; start < n; start++) {
            int k = 0, i = start;
            while (i < n && k < pn) {
                if (x_tok_eq(t[i], pt[k])) { k++; i++; }
                else if (x_is_filler(t[i])) { i++; }
                else break;
            }
            if (k < pn) continue;
            bool fillerOnly = true;
            for (int j = 0; j < n && fillerOnly; j++) {
                if (j >= start && j < i) continue;
                if (!x_is_filler(t[j])) fillerOnly = false;
            }
            if (!fillerOnly) continue;
            if (pn > bestLen) { bestLen = pn; outIntent = kPhrase[p].intent; }
        }
    }
    return outIntent >= 0;
}
// "open AstroOS" / "spotifyos" / "go to dual link" -> real .bin on the card.
// Returns true when it owned the utterance (including the honest "not on the
// card" reply), false to let the other matchers run.
static bool x_try_launch_os(String *t, int n) {
    bool verb = x_tok_has(t, n, "open")  || x_tok_has(t, n, "launch") ||
                x_tok_has(t, n, "start") || x_tok_has(t, n, "run")    ||
                x_tok_has(t, n, "boot")  || x_tok_has(t, n, "go")     ||
                x_tok_has(t, n, "play")  || x_tok_has(t, n, "put");
    String join;
    for (int i = 0; i < n; i++) join += t[i];
    // v1.7.1: an utterance that IS the name ("music", "song", "stars") launches
    // outright.  The substring pass below makes short keys require a verb to
    // stop "music status" yanking you into SpotifyOS, so a bare "music" only
    // worked because it happened to be the whole sentence.  Say so explicitly.
    for (int i = 0; i < X_NOS; i++) {
        if (join != kOs[i].say) continue;
        int eidx = app_resolve(kOs[i].bin);
        if (eidx < 0) {
            g_x_last = String(kOs[i].bin) + " is not on the card.";
            g_x_orb = 2; x_finish_info(); return true;
        }
        USBSerial.printf("[XANDER] exact launch -> %s (%s)\n",
                         kOs[i].bin, g_apps[eidx].path.c_str());
        x_launch_app(eidx);
        return true;
    }
    for (int i = 0; i < X_NOS; i++) {
        if (join.indexOf(kOs[i].say) < 0) continue;
        // A multi-word mood key ("itsgotime", "imbored", "bootsometunes") is
        // specific enough to stand alone; a short key ("music", "read",
        // "stars") still needs a verb or an otherwise-empty sentence, so
        // "music status" cannot yank you into SpotifyOS.
        if (!verb && strlen(kOs[i].say) < 6) {
            // No verb: the utterance must be the name itself ("astro os").
            bool pure = true;
            String kt[4]; int kn = x_tokenize(String(kOs[i].say), kt, 4);
            for (int a = 0; a < n && pure; a++) {
                if (x_is_filler(t[a])) continue;
                bool part = false;
                for (int b = 0; b < kn && !part; b++) part = x_tok_eq(t[a], kt[b]);
                if (!part) pure = false;
            }
            if (!pure) continue;
        }
        int idx = app_resolve(kOs[i].bin);
        if (idx < 0) {
            g_x_last = String(kOs[i].bin) + " is not on the card.";
            g_x_orb = 2;
            x_finish_info();
            return true;
        }
        USBSerial.printf("[XANDER] voice launch -> %s (%s)\n",
                         kOs[i].bin, g_apps[idx].path.c_str());
        x_launch_app(idx);          // OTA-copies the .bin and reboots
        return true;
    }
    return false;
}
static int x_best_tmpl(String *t, int n, int &outIdx) {
    int best = 0; outIdx = -1;
    for (int i = 0; i < X_NTMPL; i++) {
        String kt[8]; int kn = x_tokenize(String(kTmpl[i].keys), kt, 8);
        int s = 0;
        for (int k = 0; k < kn; k++) if (x_tok_has(t, n, kt[k].c_str())) s++;
        if (s > best) { best = s; outIdx = i; }
    }
    return best;
}
static int x_find_app_tok(String *t, int n, int &outIdx) {
    int best = 0; outIdx = -1;
    for (int i = 0; i < g_app_count; i++) {
        String nm = g_apps[i].name; nm.toLowerCase();
        int s = 0;
        for (int k = 0; k < n; k++)
            if (t[k].length() >= 3 && !x_is_stop(t[k]) && nm.indexOf(t[k]) >= 0) s += 2;
        if (s > best) { best = s; outIdx = i; }
    }
    return best;
}
static int x_find_article(const String &q) {
    String t[12]; int n = x_tokenize(q, t, 12);
    int best = 0, bi = -1;
    for (int i = 0; i < x_nart(); i++) {
        String hay = String(x_art(i).title) + " " + x_art(i).id + " " +
                     x_art(i).category + " " + x_art(i).summary;
        String kw  = String(x_art(i).terms);
        hay.toLowerCase(); kw.toLowerCase();
        int s = 0;
        for (int k = 0; k < n; k++) {
            if (t[k].length() < 3 || x_is_stop(t[k])) continue;
            if (hay.indexOf(t[k]) >= 0) s += 2;
            // v2.2: a written synonym is the surer sign this is the article meant,
            // so it outscores an incidental word in a title.
            else if (kw.indexOf(t[k]) >= 0) s += 3;
        }
        if (s > best) { best = s; bi = i; }
    }
    return best > 0 ? bi : -1;
}

// ---- UI builders -----------------------------------------------------------
// v2.15: this label was painted once per render, so the clock on all four
// Xander pages read the time you arrived.  Refreshing the text in place is one
// label write -- no rebuild, no fade, no object-pool cost -- and it is the only
// clock the layer has, so it should not lie.
static void x_strip_refresh() {
    if (!g_x_strip) return;
    char clock[16];
    struct tm now_tm;
    if (getLocalTime(&now_tm, 5)) {
        if (g_time_24h) snprintf(clock, sizeof(clock), "%02d:%02d",
                                 now_tm.tm_hour, now_tm.tm_min);
        else {
            int h12 = now_tm.tm_hour % 12; if (!h12) h12 = 12;
            snprintf(clock, sizeof(clock), "%d:%02d%s", h12, now_tm.tm_min,
                     now_tm.tm_hour < 12 ? "a" : "p");
        }
    } else snprintf(clock, sizeof(clock), "--:--");
    const bool mic_on = g_x_alwayson || g_x_bootmic;
    char strip[40];
    snprintf(strip, sizeof(strip), "%s %s %d%%", clock,
             mic_on ? LV_SYMBOL_AUDIO : LV_SYMBOL_MUTE,
             g_batt_pct < 0 ? 0 : g_batt_pct);
    lv_label_set_text(g_x_strip, strip);
    lv_obj_set_style_text_color(g_x_strip, lv_color_hex(g_x_alwayson ? X_MOSS : X_SMOKE), 0);
    lv_obj_set_style_text_font(g_x_strip, &lv_font_montserrat_12, 0);
}

static void x_header_ext(const char *title, const char *sub) {
    if (x_depth()) xt_back_btn(g_x_scr);
    if (x_goldT()) {
        xt_mono(g_x_scr, 205, 9, 18, x_accent());
        xt_top_dots(g_x_scr);
    }
    lv_obj_t *t = lv_label_create(g_x_scr);
    lv_label_set_text(t, title);
    lv_label_set_long_mode(t, LV_LABEL_LONG_DOT);
    lv_obj_set_width(t, LCD_WIDTH - 92);
    lv_obj_set_style_text_align(t, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_style_text_color(t, lv_color_hex(x_parchment()), 0);
    lv_obj_set_style_text_font(t, &lv_font_montserrat_20, 0);
    lv_obj_set_style_text_letter_space(t, 3, 0);
    lv_obj_align(t, LV_ALIGN_TOP_MID, 0, x_goldT() ? 34 : 14);
    if (sub) {
        lv_obj_t *s = lv_label_create(g_x_scr);
        lv_label_set_text(s, sub);
        lv_label_set_long_mode(s, LV_LABEL_LONG_DOT);
        lv_obj_set_width(s, LCD_WIDTH - 92);
        lv_obj_set_style_text_align(s, LV_TEXT_ALIGN_CENTER, 0);
        lv_obj_set_style_text_color(s, lv_color_hex(x_smoke()), 0);
        lv_obj_set_style_text_font(s, &lv_font_montserrat_12, 0);
        lv_obj_set_style_text_letter_space(s, 2, 0);
        lv_obj_align(s, LV_ALIGN_TOP_MID, 0, x_goldT() ? 58 : 40);
    }
}
static void xt_hero_header(const char *title, const char *sub, int artKind, int topIcon) {
    if (x_coolT()) {
        xt_hero(g_x_scr, 0, 0, LCD_WIDTH, 124, artKind);
        if (topIcon == 18) xt_top_gamepad(g_x_scr, 0x5FE4FF);
        else xt_top_book(g_x_scr, x_parchment());
        lv_obj_t *t = lv_label_create(g_x_scr);
        lv_label_set_text(t, title);
        lv_obj_set_style_text_color(t, lv_color_hex(x_parchment()), 0);
        lv_obj_set_style_text_font(t, &lv_font_montserrat_20, 0);
        lv_obj_set_style_text_letter_space(t, 3, 0);
        lv_obj_align(t, LV_ALIGN_TOP_MID, 0, 42);
        lv_obj_t *s = lv_label_create(g_x_scr);
        lv_label_set_text(s, sub);
        lv_obj_set_style_text_color(s, lv_color_hex(x_smoke()), 0);
        lv_obj_set_style_text_font(s, &lv_font_montserrat_12, 0);
        lv_obj_set_style_text_letter_space(s, 2, 0);
        lv_obj_align(s, LV_ALIGN_TOP_MID, 0, 68);
    } else {
        xt_back_btn(g_x_scr);
        xt_mono(g_x_scr, 205, 9, 18, x_accent());
        xt_top_dots(g_x_scr);
        lv_obj_t *t = lv_label_create(g_x_scr);
        lv_label_set_text(t, title);
        lv_obj_set_style_text_color(t, lv_color_hex(x_parchment()), 0);
        lv_obj_set_style_text_font(t, &lv_font_montserrat_20, 0);
        lv_obj_set_style_text_letter_space(t, 3, 0);
        lv_obj_align(t, LV_ALIGN_TOP_MID, 0, 32);
        lv_obj_t *s = lv_label_create(g_x_scr);
        lv_label_set_text(s, sub);
        lv_obj_set_style_text_color(s, lv_color_hex(x_smoke()), 0);
        lv_obj_set_style_text_font(s, &lv_font_montserrat_12, 0);
        lv_obj_set_style_text_letter_space(s, 2, 0);
        lv_obj_align(s, LV_ALIGN_TOP_MID, 0, 56);
        xt_hero(g_x_scr, 0, 72, LCD_WIDTH, 78, artKind);
        xt_corners(g_x_scr);
    }
}

static void x_header(const char *title, const char *sub) {
    if (x_ext()) { x_header_ext(title, sub); return; }
    // v1.8: any screen with a sub-view behind it gets a real back target.  The
    // puzzle card used to be the only one, with its own button in the same
    // corner; this is the single affordance every depth now shares.
    if (x_depth()) {
        lv_obj_t *bk = lv_btn_create(g_x_scr);
        lv_obj_remove_style_all(bk);
        lv_obj_clear_flag(bk, LV_OBJ_FLAG_SCROLLABLE);
        lv_obj_set_size(bk, 46, 40);
        lv_obj_align(bk, LV_ALIGN_TOP_LEFT, 8, 8);
        lv_obj_set_style_bg_opa(bk, LV_OPA_TRANSP, 0);
        lv_obj_t *bl = lv_label_create(bk);
        lv_label_set_text(bl, LV_SYMBOL_LEFT);
        lv_obj_set_style_text_color(bl, lv_color_hex(X_ACCENT), 0);
        lv_obj_set_style_text_font(bl, &lv_font_montserrat_16, 0);
        lv_obj_center(bl);
        lv_obj_add_event_cb(bk, x_back_cb, LV_EVENT_CLICKED, NULL);
    }
    // v2.13j: the Hawthorne crest, at 34 px, in the corner the back chevron
    // uses on sub-screens -- so the home pages carry a mark and the deep pages
    // carry a way out, never both fighting for the same square.
    if (!x_depth()) {
        lv_obj_t *cr = lv_obj_create(g_x_scr);
        lv_obj_remove_style_all(cr);
        lv_obj_clear_flag(cr, LV_OBJ_FLAG_SCROLLABLE);
        lv_obj_set_size(cr, 34, 34);
        lv_obj_align(cr, LV_ALIGN_TOP_LEFT, 12, 8);
        lv_obj_set_style_radius(cr, LV_RADIUS_CIRCLE, 0);
        lv_obj_set_style_bg_color(cr, lv_color_hex(X_INK), 0);
        lv_obj_set_style_bg_opa(cr, LV_OPA_COVER, 0);
        lv_obj_set_style_border_color(cr, lv_color_hex(X_BRASS), 0);
        lv_obj_set_style_border_width(cr, 1, 0);
        lv_obj_t *mono = lv_label_create(cr);
        lv_label_set_text(mono, "X");
        lv_obj_set_style_text_color(mono, lv_color_hex(X_BRASS), 0);
        lv_obj_set_style_text_font(mono, &lv_font_montserrat_16, 0);
        lv_obj_center(mono);
        // an inner hairline: engraved, not printed
        lv_obj_t *gring = lv_obj_create(cr);
        lv_obj_remove_style_all(gring);
        lv_obj_clear_flag(gring, LV_OBJ_FLAG_SCROLLABLE);
        lv_obj_set_size(gring, 26, 26);
        lv_obj_center(gring);
        lv_obj_set_style_radius(gring, LV_RADIUS_CIRCLE, 0);
        lv_obj_set_style_border_color(gring, lv_color_hex(X_BRASS), 0);
        lv_obj_set_style_border_opa(gring, 60, 0);
        lv_obj_set_style_border_width(gring, 1, 0);
        lv_obj_set_style_bg_opa(gring, LV_OPA_TRANSP, 0);
    }
    lv_obj_t *t = lv_label_create(g_x_scr);
    lv_label_set_text(t, title);
    lv_obj_set_style_text_color(t, lv_color_hex(X_ACCENT), 0);
    lv_obj_set_style_text_font(t, &lv_font_montserrat_20, 0);
    lv_obj_set_style_text_letter_space(t, 2, 0);   // wordmark tracking
    lv_obj_align(t, LV_ALIGN_TOP_MID, 0, 14);
    // v1.9: a masthead, not a label.  A hairline rule under the wordmark and the
    // subtitle promoted to the same microcaps the section headers use, so all
    // four pages share one typographic voice.
    lv_obj_t *rule = lv_obj_create(g_x_scr);
    lv_obj_remove_style_all(rule);
    lv_obj_clear_flag(rule, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_size(rule, 76, 2);
    lv_obj_set_style_bg_color(rule, lv_color_hex(X_ACCENT), 0);
    lv_obj_set_style_bg_opa(rule, 200, 0);
    lv_obj_set_style_radius(rule, 1, 0);
    lv_obj_align(rule, LV_ALIGN_TOP_MID, 0, 38);
    if (sub) {
        lv_obj_t *s2 = lv_label_create(g_x_scr);
        lv_label_set_text(s2, sub);
        lv_obj_set_style_text_color(s2, lv_color_hex(X_SMOKE), 0);
        lv_obj_set_style_text_font(s2, &lv_font_montserrat_12, 0);
        lv_obj_set_style_text_letter_space(s2, 2, 0);
        lv_obj_align(s2, LV_ALIGN_TOP_MID, 0, 44);
    }
    // v2.15: one formatter, one label, kept current by xander_service().
    g_x_strip = lv_label_create(g_x_scr);
    x_strip_refresh();
    lv_obj_align(g_x_strip, LV_ALIGN_TOP_RIGHT, -14, 18);
}

// v2.13c: the parent is a parameter, not an assumption.  The WiFi screen is a
// separate lv_obj loaded over the launcher, so a list built with g_x_scr as its
// parent was painted onto the screen *behind* the modal: the message and the
// Scan button showed, the rows did not, and nothing could be tapped.
static lv_obj_t *x_list_in(lv_obj_t *parent, int y, int h) {
    lv_obj_t *l = lv_obj_create(parent);
    // v2.14.3: mark it for point_on_scroll_list() -- a vertical drag that starts
    // here scrolls the list and must not also navigate.
    lv_obj_add_flag(l, LV_OBJ_FLAG_USER_1);
    lv_obj_set_size(l, LCD_WIDTH - 30, h);
    lv_obj_align(l, LV_ALIGN_TOP_MID, 0, y);
    lv_obj_set_style_bg_opa(l, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(l, 0, 0);
    lv_obj_set_style_pad_all(l, x_ext() ? 4 : 6, 0);
    lv_obj_set_style_pad_row(l, x_ext() ? 4 : 10, 0);
    lv_obj_set_style_pad_right(l, 2, 0);
    // A hairline accent scrollbar instead of the default grey slab: the list is
    // the main surface on three of the four Xander screens.
    lv_obj_set_style_width(l, 3, LV_PART_SCROLLBAR);
    lv_obj_set_style_radius(l, 2, LV_PART_SCROLLBAR);
    lv_obj_set_style_bg_color(l, lv_color_hex(X_COOL), LV_PART_SCROLLBAR);
    lv_obj_set_style_bg_opa(l, LV_OPA_70, LV_PART_SCROLLBAR);
    lv_obj_set_flex_flow(l, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(l, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_START);
    lv_obj_set_scroll_dir(l, LV_DIR_VER);
    lv_obj_set_scrollbar_mode(l, LV_SCROLLBAR_MODE_AUTO);
    return l;
}
static lv_obj_t *x_list(int y, int h) { return x_list_in(g_x_scr, y, h); }
static lv_obj_t *x_row_btn(lv_obj_t *p, const char *txt, uint32_t border,
                           lv_event_cb_t cb, intptr_t ud) {
    if (x_ext()) return xt_row(p, txt, border, -1, -1, X_ACCENT, X_ACCENT,
                               false, false, x_goldT(), cb, ud);
    lv_obj_t *b = lv_btn_create(p);
    lv_obj_remove_style_all(b);
    lv_obj_set_width(b, LV_PCT(100));
    lv_obj_set_height(b, 52);
    // v1.7.1: a gradient plus a chevron makes a row read as a row instead of a
    // flat bordered rectangle, and the fixed-height label ellipsises so a long
    // app or article title stops running under the arrow.
    lv_obj_set_style_bg_color(b, lv_color_hex(X_INK), 0);
    lv_obj_set_style_bg_grad_color(b, lv_color_hex((X_INK & 0xFEFEFE) >> 1), 0);
    lv_obj_set_style_bg_grad_dir(b, LV_GRAD_DIR_VER, 0);
    lv_obj_set_style_bg_opa(b, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(b, 14, 0);
    lv_obj_set_style_border_color(b, lv_color_hex(border), 0);
    lv_obj_set_style_border_width(b, 1, 0);
    if (x_og()) {
        lv_obj_set_style_shadow_color(b, lv_color_hex(X_ACCENT), 0);
        lv_obj_set_style_shadow_width(b, 8, 0);
        lv_obj_set_style_shadow_opa(b, 85, 0);
    }
    lv_obj_set_style_pad_hor(b, 14, 0);
    lv_obj_set_style_pad_ver(b, 12, 0);
    lv_obj_set_style_bg_opa(b, LV_OPA_60, LV_STATE_PRESSED);
    lv_obj_t *l = lv_label_create(b);
    lv_label_set_text(l, txt);
    lv_label_set_long_mode(l, LV_LABEL_LONG_DOT);
    lv_obj_set_width(l, LCD_WIDTH - 92);
    lv_obj_set_style_text_color(l, lv_color_hex(X_PARCHMENT), 0);
    lv_obj_set_style_text_font(l, x_og() ? &lv_font_montserrat_18 : &lv_font_montserrat_16, 0);
    lv_obj_align(l, LV_ALIGN_LEFT_MID, 0, 0);
    lv_obj_t *ch = lv_label_create(b);
    lv_label_set_text(ch, LV_SYMBOL_RIGHT);
    lv_obj_set_style_text_color(ch, lv_color_hex(X_SMOKE), 0);
    lv_obj_set_style_text_font(ch, &lv_font_montserrat_14, 0);
    lv_obj_align(ch, LV_ALIGN_RIGHT_MID, 0, 0);
    if (cb) lv_obj_add_event_cb(b, cb, LV_EVENT_CLICKED, (void *)ud);
    return b;
}
static lv_obj_t *x_cbtn(lv_obj_t *parent, const char *txt, int w, uint32_t border,
                        lv_event_cb_t cb, intptr_t ud) {
    lv_obj_t *b = lv_btn_create(parent);
    lv_obj_remove_style_all(b);
    lv_obj_set_size(b, w, 50);
    lv_obj_set_style_bg_color(b, lv_color_hex(X_INK), 0);
    lv_obj_set_style_bg_opa(b, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(b, 14, 0);
    lv_obj_set_style_border_color(b, lv_color_hex(border), 0);
    lv_obj_set_style_border_width(b, 2, 0);
    if (x_og()) {
        lv_obj_set_style_shadow_color(b, lv_color_hex(X_ACCENT), 0);
        lv_obj_set_style_shadow_width(b, 8, 0);
        lv_obj_set_style_shadow_opa(b, 85, 0);
    }
    lv_obj_t *l = lv_label_create(b);
    lv_label_set_text(l, txt);
    lv_obj_set_style_text_color(l, lv_color_hex(X_PARCHMENT), 0);
    lv_obj_set_style_text_font(l, &lv_font_montserrat_16, 0);
    lv_obj_center(l);
    if (cb) lv_obj_add_event_cb(b, cb, LV_EVENT_CLICKED, (void *)ud);
    return b;
}
static lv_obj_t *x_wraplbl(lv_obj_t *parent, const char *txt, int w, uint32_t color,
                           const lv_font_t *font) {
    lv_obj_t *l = lv_label_create(parent);
    lv_label_set_long_mode(l, LV_LABEL_LONG_WRAP);
    lv_obj_set_width(l, w);
    lv_label_set_text(l, txt);
    lv_obj_set_style_text_color(l, lv_color_hex(color), 0);
    lv_obj_set_style_text_font(l, font, 0);
    return l;
}

// ---- navigation pips (v1.7) ------------------------------------------------
// The three-page ring was documented by a text footer that was wrong on two of
// the three pages, and swipe was the only way to move.  These are tappable: a
// pip jumps to that page, the down-arrow leaves Xander.  Drawn only at the top
// of each page, because the puzzle/knowledge detail views own that strip with
// their own action bars.
static void x_goto_top(int top) {
    g_x_top = top;
    g_x_thinking = false; g_x_qat = 0; g_x_hist_view = 0;
    if (top == 0) { g_x_puz_view = 0; g_x_puz_hint = false; g_x_puz_reveal = false; }
    if (top == 2) { g_x_kn_view = 0; g_x_kn_cat = ""; }
    if (top == 3) { g_x_st_view = 0; }
    g_x_orb = 0; g_x_last = "";
    x_render();
}
static void x_pip_cb(lv_event_t *e) {
    if (millis() - lastSwipeMs < CLICK_AFTER_SWIPE_MS) return;
    int t = (int)(intptr_t)lv_event_get_user_data(e);
    if (t == g_x_top) return;
    // v2.15: this forced the keyboard back on for every pip jump, so the
    // console you returned to was never the one you left -- and hiding it is
    // what gives the list fifteen rows instead of three.
    g_x_console = false; g_x_voice_show = false;
    x_goto_top(t);
}
static void x_pager_exit_cb(lv_event_t *) {
    if (millis() - lastSwipeMs < CLICK_AFTER_SWIPE_MS) return;
    xander_exit();
}
static void x_pager() {
    if (g_x_top == 0 && g_x_puz_view != 0) return;
    if (g_x_top == 2 && g_x_kn_view != 0) return;
    if (g_x_top == 3 && g_x_st_view != 0) return;
    if (x_ext()) {
        lv_obj_t *bar = lv_obj_create(g_x_scr);
        lv_obj_remove_style_all(bar);
        lv_obj_clear_flag(bar, LV_OBJ_FLAG_SCROLLABLE);
        lv_obj_set_size(bar, LCD_WIDTH - 16, 42);
        lv_obj_align(bar, LV_ALIGN_BOTTOM_MID, 0, -2);
        lv_obj_set_flex_flow(bar, LV_FLEX_FLOW_ROW);
        lv_obj_set_flex_align(bar, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
        lv_obj_set_style_pad_column(bar, 2, 0);
        uint32_t act = (x_coolT() && g_x_top == 0) ? X_COOL : X_ACCENT;
        for (int i = 0; i < 4; i++) {
            lv_obj_t *hit = lv_btn_create(bar);
            lv_obj_remove_style_all(hit);
            lv_obj_clear_flag(hit, LV_OBJ_FLAG_SCROLLABLE);
            lv_obj_set_size(hit, 54, 40);
            lv_obj_set_style_bg_opa(hit, LV_OPA_TRANSP, 0);
            lv_obj_t *dot = lv_obj_create(hit);
            lv_obj_remove_style_all(dot);
            lv_obj_clear_flag(dot, LV_OBJ_FLAG_CLICKABLE);
            lv_obj_clear_flag(dot, LV_OBJ_FLAG_SCROLLABLE);
            bool on = (i == g_x_top);
            bool pill = on && x_coolT() && g_x_top == 1;
            int dw = on ? (pill ? 20 : 9) : 6;
            int dh = on ? (pill ? 7 : 9) : 6;
            lv_obj_set_size(dot, dw, dh);
            lv_obj_set_style_radius(dot, 4, 0);
            lv_obj_set_style_bg_color(dot, lv_color_hex(on ? act : X_OFF), 0);
            lv_obj_set_style_bg_opa(dot, LV_OPA_COVER, 0);
            if (on && x_goldT()) {
                lv_obj_set_style_shadow_color(dot, lv_color_hex(act), 0);
                lv_obj_set_style_shadow_width(dot, 8, 0);
                lv_obj_set_style_shadow_opa(dot, 110, 0);
            }
            lv_obj_center(dot);
            lv_obj_add_event_cb(hit, x_pip_cb, LV_EVENT_CLICKED, (void *)(intptr_t)i);
        }
        lv_obj_t *ex = lv_btn_create(bar);
        lv_obj_remove_style_all(ex);
        lv_obj_clear_flag(ex, LV_OBJ_FLAG_SCROLLABLE);
        lv_obj_set_size(ex, 86, 40);
        lv_obj_set_style_bg_opa(ex, LV_OPA_TRANSP, 0);
        lv_obj_t *el = lv_label_create(ex);
        lv_label_set_text(el, LV_SYMBOL_OK "  Exit");
        lv_obj_set_style_text_color(el, lv_color_hex(x_parchment()), 0);
        lv_obj_set_style_text_font(el, &lv_font_montserrat_12, 0);
        lv_obj_center(el);
        lv_obj_add_event_cb(ex, x_pager_exit_cb, LV_EVENT_CLICKED, NULL);
        return;
    }
    lv_obj_t *bar = lv_obj_create(g_x_scr);
    lv_obj_remove_style_all(bar);
    lv_obj_clear_flag(bar, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_size(bar, 360, 44);
    lv_obj_align(bar, LV_ALIGN_BOTTOM_MID, 0, -2);
    lv_obj_set_flex_flow(bar, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(bar, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    for (int i = 0; i < 4; i++) {
        lv_obj_t *hit = lv_btn_create(bar);
        lv_obj_remove_style_all(hit);
        lv_obj_clear_flag(hit, LV_OBJ_FLAG_SCROLLABLE);
        lv_obj_set_size(hit, 60, 44);
        lv_obj_set_style_bg_opa(hit, LV_OPA_TRANSP, 0);
        lv_obj_set_style_border_width(hit, 0, 0);
        lv_obj_t *dot = lv_obj_create(hit);
        lv_obj_remove_style_all(dot);
        lv_obj_clear_flag(dot, LV_OBJ_FLAG_SCROLLABLE);
        lv_obj_set_size(dot, i == g_x_top ? 24 : 8, 8);
        lv_obj_set_style_radius(dot, 4, 0);
        lv_obj_set_style_bg_color(dot, lv_color_hex(i == g_x_top ? X_ACCENT : X_OFF), 0);
        lv_obj_set_style_bg_opa(dot, LV_OPA_COVER, 0);
        lv_obj_center(dot);
        lv_obj_add_event_cb(hit, x_pip_cb, LV_EVENT_CLICKED, (void *)(intptr_t)i);
    }
    lv_obj_t *ex = lv_btn_create(bar);
    lv_obj_remove_style_all(ex);
    lv_obj_clear_flag(ex, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_size(ex, 70, 44);
    lv_obj_set_style_bg_opa(ex, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(ex, 0, 0);
    lv_obj_t *el = lv_label_create(ex);
    lv_label_set_text(el, LV_SYMBOL_DOWN "  exit");
    lv_obj_set_style_text_color(el, lv_color_hex(X_PARCHMENT), 0);
    lv_obj_set_style_text_font(el, &lv_font_montserrat_12, 0);
    lv_obj_center(el);
    lv_obj_add_event_cb(ex, x_pager_exit_cb, LV_EVENT_CLICKED, NULL);
}

// ---- callbacks -------------------------------------------------------------
static void x_cmd_open_cb(lv_event_t *) {
    if (millis() - lastSwipeMs < CLICK_AFTER_SWIPE_MS) return;
 g_x_console = true; g_x_last = ""; x_render(); }

static void x_kb_cb(lv_event_t *e) {
    lv_event_code_t code = lv_event_get_code(e);
    lv_obj_t *ta = (lv_obj_t *)lv_event_get_user_data(e);
    if (code == LV_EVENT_READY) {
        String txt = lv_textarea_get_text(ta);
        g_x_echo = txt;
        x_process(txt);
        if (g_x_console && ta) lv_textarea_set_text(ta, "");   // still in console -> clear
    } else if (code == LV_EVENT_CANCEL) {
        g_x_console = false; x_render();
    }
}
static void x_chip_cb(lv_event_t *e) {
    if (millis() - lastSwipeMs < CLICK_AFTER_SWIPE_MS) return;
    // <1000: legacy template chip | 1000..1999: app | >=2000: v1.1 command chip
    g_x_echo = "";                     // a tapped chip is not something you said
    intptr_t ud = (intptr_t)lv_event_get_user_data(e);
    if (ud >= 2000) {
        const uint8_t it = kChips[ud - 2000].intent;
        // v2.15: "Shut down" sat one row under "System status" and fired on the
        // first tap.  Everything else that throws state away is behind the
        // settings card; this one asks once, four seconds to answer.
        if (it == XI_SHUTDOWN && (!g_x_kill_arm || millis() - g_x_kill_arm > 4000UL)) {
            g_x_kill_arm = millis() ? millis() : 1;
            g_x_last = "Tap Shut down again to power off.";
            g_x_orb  = 0;
            x_render();
            return;
        }
        g_x_kill_arm = 0;
        // v2.16: the one chip whose damage tapping again cannot undo.
        if (it == XI_RESET_ALL && (!g_x_reset_arm || millis() - g_x_reset_arm > 4000UL)) {
            g_x_reset_arm = millis() ? millis() : 1;
            g_x_last = "Tap Start over again to erase all progress.";
            g_x_orb  = 2;
            x_render();
            return;
        }
        g_x_reset_arm = 0;
        g_x_ask = kChips[ud - 2000].label;
        x_do(it);
    }
    else if (ud >= 1000) x_launch_app((int)(ud - 1000));
    else                 { g_x_ask = kTmpl[ud].label; x_do(kTmpl[ud].intent); }
}
// puzzle
static void x_puz_cat_cb(lv_event_t *e) {
    if (millis() - lastSwipeMs < CLICK_AFTER_SWIPE_MS) return;
    int ci = (int)(intptr_t)lv_event_get_user_data(e);
    const char *cat = X_PCATS[ci];
    for (int i = 0; i < X_NPUZ; i++) if (String(kPuzzles[i].category) == cat) { g_x_puz_id = i; break; }
    g_x_puz_view = 1; g_x_puz_hint = false; g_x_puz_reveal = false; x_render();
}
static void x_puz_think_cb(lv_event_t *) {
    if (millis() - lastSwipeMs < CLICK_AFTER_SWIPE_MS) return;
 g_x_puz_reveal = !g_x_puz_reveal; x_render(); }
// v2.6: the way into an honest trial -- type the answer and let him judge it.
static void x_puz_type_cb(lv_event_t *) {
    g_x_ans_mode = true;
    g_x_console  = true;
    g_x_kb       = true;
    g_x_echo     = "";
    g_x_last     = "Type it. I will know.";
    x_render();
}
// v2.6: a key costs bits, and the second key is a different key.  Before this,
// Hint was free and re-tapping it re-showed the same sentence.
static const char *x_hint_text(const XPuzzle &p) {
    static char buf[96];
    if (g_x_hint_run <= 1) return p.hint;
    String a = String(p.answer);
    a.trim();
    int k = 0;
    while (k < (int)a.length() && !isalnum((unsigned char)a[k])) k++;
    char c = (k < (int)a.length()) ? a[k] : '?';
    if (g_x_hint_run == 2) {
        snprintf(buf, sizeof(buf), "Starts with \"%c\". %d characters, start to finish.",
                 c, (int)a.length());
    } else {
        String head6 = a.substring(0, a.length() < 6 ? a.length() : 6);
        snprintf(buf, sizeof(buf), "It opens: \"%s...\"", head6.c_str());
    }
    return buf;
}
static void x_puz_hint_cb(lv_event_t *)  {
    if (millis() - lastSwipeMs < CLICK_AFTER_SWIPE_MS) return;
    if (g_xs_bits < 5) {
        g_x_last = String("Not enough bits: ") + g_xs_bits +
                   ". A key costs 5 - clear a trial to earn some.";
        x_render();
        return;
    }
    g_xs_bits -= 5;
    g_xs_hints++;
    g_x_hint_run++;
    g_x_puz_hint = true;
    if (g_x_hint_run == 3)
        g_x_last = "Third key. I am starting to think you like me better than the puzzle.";
    x_stats_save();
    x_render();
}
// Never hands back a trial you already cleared.  Local category first, so a
// run through "logic" stays in logic until that door is empty.
static int x_puz_next_unsolved(int from, const char *cat) {
    for (int k = 1; k <= X_NPUZ; k++) {
        int j = (from + k) % X_NPUZ;
        if (x_solved_bit(j)) continue;
        if (cat && String(kPuzzles[j].category) != cat) continue;
        return j;
    }
    return -1;
}
static void x_puz_next_cb(lv_event_t *) {
    int j = x_puz_next_unsolved(g_x_puz_id, kPuzzles[g_x_puz_id].category);
    if (j < 0) j = x_puz_next_unsolved(g_x_puz_id, nullptr);
    if (j < 0) {
        g_x_last = "Every trial is cleared. Show off.";
        g_x_orb  = 4;
        x_render();
        return;
    }
    g_x_puz_id   = j;
    g_x_puz_hint = false; g_x_puz_reveal = false;
    g_x_last = "";
    x_render();
}
static void x_puz_got_cb(lv_event_t *e) {
    if (millis() - lastSwipeMs < CLICK_AFTER_SWIPE_MS) return;
    x_puz_grade((int)(intptr_t)lv_event_get_user_data(e) != 0);
}
static void x_puz_grade(int correct) {
    // v2.15: revealing the answer counts as assisted too.  It did not, so
    // Answer -> "I got it" was six taps to a full streak, +4 bits and a vault
    // tick -- with the answer printed on the card at the time.
    const bool assisted = g_x_puz_hint || g_x_puz_reveal;
    String msg;
    int orb;
    if (correct) {
        g_xs_correct++;
        g_xs_solved++;                      // v2.5: moved in here - a miss used to count
        g_xsolved_mask |= (1u << (g_x_puz_id & 31));
        if (!assisted) {
            g_xs_streak++;
            if (g_xs_streak > g_xs_best) g_xs_best = g_xs_streak;
        }
        if (kPuzzles[g_x_puz_id].difficulty > g_xs_hard)
            g_xs_hard = kPuzzles[g_x_puz_id].difficulty;
        g_xs_bits += assisted ? 2 : 4;       // v2.6: a hint costs 5, so keys pay for themselves
        orb = 4;                              // the wink
        msg = assisted ? String("You took the key. It counts as assisted.")
                       : String(x_say(X_R_RIGHT, X_NBANK(X_R_RIGHT)));
    } else {
        g_xs_streak = 0;
        orb = 2;
        msg = String(x_say(X_R_SASS, X_NBANK(X_R_SASS)));
    }
    g_x_hint_run = 0;
    x_stats_save();
    x_puz_next_cb(nullptr);
    // x_puz_next_cb clears the line on its way to the next card, so restore it
    // afterwards -- before this, "Correct. Nicely done." was wiped a line later
    // and never actually reached the screen.
    g_x_last = msg;
    g_x_orb  = orb;
}
// v2.12: a door on the trial card -- letter badge, option, accent hairline.
// 14 px text (not 16) so a full option sentence still fits inside 294 px, and
// LV_LABEL_LONG_DOT ellipsises anything that does not.
static lv_obj_t *x_opt_btn(lv_obj_t *p, const char *tag, const char *txt,
                           uint32_t border, lv_event_cb_t cb, intptr_t ud) {
    lv_obj_t *b = lv_btn_create(p);
    lv_obj_remove_style_all(b);
    lv_obj_clear_flag(b, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_width(b, LV_PCT(100));
    lv_obj_set_height(b, 46);
    lv_obj_set_style_bg_color(b, lv_color_hex(X_INK), 0);
    lv_obj_set_style_bg_opa(b, x_ext() ? LV_OPA_COVER : LV_OPA_70, 0);
    lv_obj_set_style_radius(b, x_ext() ? 16 : 12, 0);
    lv_obj_set_style_border_color(b, lv_color_hex(border), 0);
    lv_obj_set_style_border_width(b, x_ext() ? 2 : 1, 0);
    if (x_og()) {
        lv_obj_set_style_shadow_color(b, lv_color_hex(X_ACCENT), 0);
        lv_obj_set_style_shadow_width(b, 8, 0);
        lv_obj_set_style_shadow_opa(b, 85, 0);
    }
    lv_obj_set_style_pad_hor(b, 10, 0);
    lv_obj_set_style_bg_opa(b, LV_OPA_COVER, LV_STATE_PRESSED);
    lv_obj_t *t = lv_label_create(b);
    lv_label_set_text(t, tag);
    lv_obj_set_style_text_color(t, lv_color_hex(X_ACCENT), 0);
    lv_obj_set_style_text_font(t, &lv_font_montserrat_14, 0);
    lv_obj_align(t, LV_ALIGN_LEFT_MID, 0, 0);
    lv_obj_t *l = lv_label_create(b);
    lv_label_set_text(l, txt);
    lv_label_set_long_mode(l, LV_LABEL_LONG_DOT);
    lv_obj_set_width(l, LCD_WIDTH - 118);
    lv_obj_set_style_text_color(l, lv_color_hex(X_PARCHMENT), 0);
    lv_obj_set_style_text_font(l, &lv_font_montserrat_14, 0);
    lv_obj_align(l, LV_ALIGN_LEFT_MID, 24, 0);
    if (cb) lv_obj_add_event_cb(b, cb, LV_EVENT_CLICKED, (void *)ud);
    return b;
}
// The option index and the trial index travel in one pointer: (puzzle << 2) | door.
static void x_puz_pick_cb(lv_event_t *e) {
    if (millis() - lastSwipeMs < CLICK_AFTER_SWIPE_MS) return;
    const int code = (int)(intptr_t)lv_event_get_user_data(e);
    const int pi   = code >> 2;
    const int door = code & 3;
    if (pi < 0 || pi >= X_NPUZ || door > 2) return;
    if (pi != g_x_puz_id) return;                 // card changed under the tap
    const bool hit = (door == (int)kPuzOpts[pi].right);
    x_puz_grade(hit ? 1 : 0);
    if (!hit) {
        // Same shape as the typed path: he says his line, then the answer.
        g_x_last = String(x_say(X_R_SASS, X_NBANK(X_R_SASS))) +
                   " It was: " + kPuzzles[pi].answer;
        g_x_orb  = 2;
    }
    x_render();
}
// knowledge
static void x_kn_cat_cb(lv_event_t *e) {
    if (millis() - lastSwipeMs < CLICK_AFTER_SWIPE_MS) return;
    int ci = (int)(intptr_t)lv_event_get_user_data(e);
    g_x_kn_cat = X_KCATS[ci]; g_x_kn_view = 1; x_render();
}
static void x_kn_art_cb(lv_event_t *e) {
    if (millis() - lastSwipeMs < CLICK_AFTER_SWIPE_MS) return;
    g_x_kn_art = (int)(intptr_t)lv_event_get_user_data(e);
    g_x_kn_view = 2; g_x_kn_more = false; x_render();
}
static void x_kn_more_cb(lv_event_t *) {
    if (millis() - lastSwipeMs < CLICK_AFTER_SWIPE_MS) return;
 g_x_kn_more = !g_x_kn_more; x_render(); }

// ---- v2.13: a library, not a file drawer ----------------------------------
//  A bookcase tells you three things a list does not: what is on each shelf,
//  how much of it you have read, and where you last were.  So the field list
//  became SHELVES with a read count per shelf and a BOOKMARK row on top, the
//  pages on a shelf sort alphabetically instead of in table order, an unread
//  page keeps the accent spine while a read one goes quiet grey, and the page
//  itself can be put back as unread for the ones worth finding again.
static int x_cat_read(const char *key) {
    int c = 0;
    for (int i = 0; i < x_nart(); i++)
        if (String(x_art(i).category) == key && x_read_bit(i)) c++;
    return c;
}
// Own comparator: strcasecmp lives in <strings.h>, which this sketch does not
// include, and a C++ implicit declaration is a hard error rather than a warning.
static int x_title_cmp(const char *a, const char *b) {
    while (*a && *b) {
        const int ca = tolower((unsigned char)*a);
        const int cb = tolower((unsigned char)*b);
        if (ca != cb) return ca - cb;
        a++; b++;
    }
    return (int)(unsigned char)*a - (int)(unsigned char)*b;
}
static void x_kn_resume_cb(lv_event_t *e) {
    if (millis() - lastSwipeMs < CLICK_AFTER_SWIPE_MS) return;
    const int i = (int)(intptr_t)lv_event_get_user_data(e);
    if (i < 0 || i >= x_nart()) return;
    x_open_article(i);                 // marks read again, opens the page
}
static void x_kn_search_cb(lv_event_t *) {
    if (millis() - lastSwipeMs < CLICK_AFTER_SWIPE_MS) return;
    g_x_echo     = "";
    g_x_ans_mode = false;
    g_x_console  = true;
    g_x_kb       = true;
    g_x_last     = "Name a thing. I will find the shelf.";
    x_render();
}
static void x_kn_toggle_cb(lv_event_t *) {
    if (millis() - lastSwipeMs < CLICK_AFTER_SWIPE_MS) return;
    if (g_x_kn_art < 0 || g_x_kn_art >= x_nart()) return;
    g_xread_mask ^= (1ull << (g_x_kn_art & 63));
    x_stats_save();
    x_render();
}
static void x_kn_back_cb(lv_event_t *)  {
    if (millis() - lastSwipeMs < CLICK_AFTER_SWIPE_MS) return;
    // One back path for the whole layer (v1.8): this button, the header chevron
    // and the right-swipe all call x_back(), so they cannot drift apart.
    x_back();
}

// ---- v1.9: the orb breathes while it works --------------------------------
static void x_orb_shadow_cb(void *obj, int32_t v) {
    lv_obj_set_style_shadow_width((lv_obj_t *)obj, v, 0);
}
static void x_orb_anim_stop() {
    if (!g_x_orb_obj) return;
    lv_anim_del(g_x_orb_obj, x_orb_shadow_cb);
    g_x_orb_obj = nullptr;
}
static void x_orb_breathe() {
    if (!g_x_orb_obj) return;
    lv_anim_t a;
    lv_anim_init(&a);
    lv_anim_set_var(&a, g_x_orb_obj);
    lv_anim_set_exec_cb(&a, x_orb_shadow_cb);
    lv_anim_set_values(&a, 10, 26);
    lv_anim_set_time(&a, 900);
    lv_anim_set_playback_time(&a, 900);
    lv_anim_set_repeat_count(&a, LV_ANIM_REPEAT_INFINITE);
    lv_anim_set_path_cb(&a, lv_anim_path_ease_in_out);
    lv_anim_start(&a);
}
// The home caption is a fixed 112 px box with LONG_DOT and "system status" is
// ~170 characters, so its tail was unreachable.  A tap shows the whole line in
// the pill, which already wraps and scales its hold with the text.
static void x_caption_cb(lv_event_t *) {
    if (millis() - lastSwipeMs < CLICK_AFTER_SWIPE_MS) return;
    if (g_x_last.length()) ptt_flash(g_x_last, 6500);
}

// ---- v2.14: THE STORIES ----------------------------------------------------
//  The estate in those books is a set of games with a family inside them, and a
//  layer that only offers trials and articles has the furniture but not the
//  evening.  A story is six pages: an opening, two ways in, a hinge where the
//  two ways meet, and two endings.  Which way you went is remembered per story
//  in NVS, so leaving the page is not the same as leaving the story.
//
//  One flat node table with ABSOLUTE jump targets: a story is a range in it
//  (first .. first+pages-1) and a choice is simply a node index.  Nothing is
//  allocated or parsed at runtime, a bad index falls back to page one instead of
//  crashing, and the prose lives in flash.  An ending is the node with no
//  choices (n == 0) -- that is the whole format.
struct XStoryNode { const char *text; const char *a[3]; uint8_t to[3]; uint8_t n; };
static const XStoryNode kStory[] = {
    // ---- 1. The Brass Key (nodes 0-5) --------------------------------------
    { "The east corridor, 2 a.m. A brass key on the hall table and a card in his handwriting: "
      "One of these doors is honest. The other three are only locked. You have until the clocks disagree.",
      { "The door with scratched paint", "The door with new varnish", "" }, { 1, 2, 0 }, 2 },
    { "Scratched paint, dozens of times over, by someone who kept trying. The key turns. Inside: "
      "a chair facing a mirror, and a second key on the seat. Whoever sat here was watching the "
      "door you just came through.",
      { "Take the second key", "", "" }, { 3, 0, 0 }, 1 },
    { "The varnish is an hour old and the door is warm. There is no lock on this side at all, only "
      "a bolt, and it has been drawn from the corridor. Someone wanted this room shut from the "
      "outside.",
      { "Draw the bolt anyway", "", "" }, { 3, 0, 0 }, 1 },
    { "Both keys are the same key. The mirror room and the warm room share one wall, and the wall "
      "has a door painted to match the paper. His voice, from the corridor: so you found the honest "
      "one. Now decide what it was honest about.",
      { "Open the painted door", "Leave it shut", "" }, { 4, 5, 0 }, 2 },
    { "Behind it: the study, the desk, and a third key, worn smooth where a thumb has turned it a "
      "thousand times. He is not here. He is never here. But the game is still running, and now you "
      "know which doors answer.",
      { "", "", "" }, { 0, 0, 0 }, 0 },
    { "You leave it shut, and the corridor lights go out one by one behind you, politely, like a "
      "house saying goodnight. In the morning the key is back on the table. Some doors wait better "
      "than people do.",
      { "", "", "" }, { 0, 0, 0 }, 0 },
    // ---- 2. Four Minutes Late (nodes 6-11) ---------------------------------
    { "The hall clock is four minutes fast. Every clock in the house is four minutes fast except the "
      "one in the kitchen, which is right. He used to say a house should keep its own time. The note "
      "under the clock says: correct me.",
      { "Set the hall clock back", "Leave it, and watch", "" }, { 7, 8, 0 }, 2 },
    { "You set it back four minutes. The house answers: a bell rings in a room that has no bell, and "
      "the kitchen clock, the honest one, jumps forward four minutes to match the hall.",
      { "Set the kitchen clock back instead", "", "" }, { 9, 0, 0 }, 1 },
    { "You wait. At exactly four minutes past the hour the clock ticks twice in one second, as if "
      "catching up to something. Nothing else happens. Nothing else has to.",
      { "Follow the sound", "", "" }, { 9, 0, 0 }, 1 },
    { "The tick came from the panelling, not the clock. Inside: a folded page dated the day he died, "
      "one line in his hand. Time is the only thing in this house I never learned to give away.",
      { "Keep the page", "Put it back", "" }, { 10, 11, 0 }, 2 },
    { "You keep it. The clocks stay four minutes fast and you stop correcting them, because now you "
      "know they are not wrong. They are early for something, and they have been for years.",
      { "", "", "" }, { 0, 0, 0 }, 0 },
    { "You put it back and close the panelling. The clocks keep their four minutes. In a house like "
      "this, being early is the same as being warned.",
      { "", "", "" }, { 0, 0, 0 }, 0 },
    // ---- 3. The Fifth Door (nodes 12-17) -----------------------------------
    { "The floor plan on the landing shows four doors on the west wing. Standing in the west wing you "
      "count five. The fifth is narrow, waist-high, and has no handle, only a slot the size of a coin.",
      { "Try the brass key", "Look through the slot", "" }, { 13, 14, 0 }, 2 },
    { "The key goes in to the hilt and stops. Something inside turns it back out, politely, and the "
      "door does not move. It is not locked. It is occupied.",
      { "Knock", "", "" }, { 15, 0, 0 }, 1 },
    { "Through the slot: a corridor, longer than the wing allows, with a light at the end that is not "
      "on the plan either. Someone is standing in it, facing away, exactly your height.",
      { "Say his name", "", "" }, { 15, 0, 0 }, 1 },
    { "Whatever answers does not use words. Three taps, the pattern the brothers used on each other's "
      "doors as children. Then silence, and the sound of a chair being pulled out. Yours to decide "
      "whether that was an invitation.",
      { "Tap back", "Walk away", "" }, { 16, 17, 0 }, 2 },
    { "You tap three times. The door opens on a room that is your own room, furnished a year from "
      "now, and the chair is already warm. The fifth door was never a secret. It was a rehearsal.",
      { "", "", "" }, { 0, 0, 0 }, 0 },
    { "You walk away. In the morning the plan on the landing shows five doors, printed cleanly, as if "
      "it always had. Nobody will believe you, and the house is not asking you to be believed.",
      { "", "", "" }, { 0, 0, 0 }, 0 },
};
#define X_NNODE ((int)(sizeof(kStory) / sizeof(kStory[0])))
struct XStory { const char *title; uint8_t first; uint8_t pages; };
static const XStory kStories[] = {
    { "The Brass Key",     0,  6 },
    { "Four Minutes Late", 6,  6 },
    { "The Fifth Door",   12,  6 },
};
static_assert(sizeof(kStories) / sizeof(kStories[0]) == (size_t)X_NST,
              "kStories and the story state arrays must agree or a shelf row has no pages");
// Every jump target must land inside the table.  A typo in a `to` column is a
// dead button rather than a crash: the click is dropped and the page stays.
static inline bool x_st_target_ok(int n) { return n >= 0 && n < X_NNODE; }

static uint32_t x_st_pack_pos() {
    uint32_t packed = 0;
    for (int i = 0; i < X_NST; i++)
        packed |= ((uint32_t)(g_xst_pos[i] & 0xFF)) << (8 * i);
    return packed;
}
static void x_st_save() {
    const uint32_t packed = x_st_pack_pos();
    g_xprefs.begin("xander", false);
    g_xprefs.putULong("stpos",   packed);
    g_xprefs.putULong("stdone", (uint32_t)g_xst_done);
    g_xprefs.putULong("stend",  (uint32_t)g_xst_ends);
    g_xprefs.putInt("stcur", g_x_st_last);
    g_xprefs.end();
    x_st_save_trail();
}
// v2.16: the trail lived only in RAM, so a night resumed after a reboot had a
// page but no way back.  One tiny string per story: "12,7,3".
static void x_st_save_trail() {
    if (g_x_st_id < 0 || g_x_st_id >= X_NST) return;
    char key[8], buf[48];
    snprintf(key, sizeof(key), "tr%d", g_x_st_id);
    int n = 0;
    for (int k = 0; k < g_xst_hn[g_x_st_id] && n < (int)sizeof(buf) - 5; k++)
        n += snprintf(buf + n, sizeof(buf) - n, k ? ",%u" : "%u",
                      (unsigned)g_xst_hist[g_x_st_id][k]);
    buf[n] = 0;
    g_xprefs.begin("xander", false);
    g_xprefs.putString(key, buf);
    g_xprefs.end();
}
static void x_st_load_trail(int i) {
    if (i < 0 || i >= X_NST) return;
    char key[8];
    snprintf(key, sizeof(key), "tr%d", i);
    g_xprefs.begin("xander", false);
    const String v = g_xprefs.getString(key, "");
    g_xprefs.end();
    g_xst_hn[i] = 0;
    for (int k = 0; k < (int)v.length() && g_xst_hn[i] < 8; ) {
        int e = v.indexOf(',', k);
        if (e < 0) e = (int)v.length();
        const int n = v.substring(k, e).toInt();
        if (x_st_target_ok(n)) g_xst_hist[i][g_xst_hn[i]++] = (uint8_t)n;
        k = e + 1;
    }
}
// v2.16: nothing on the watch could erase progress -- the only way to start over
// was a serial command.  "Start over" clears the whole namespace and puts the
// settings (and the nickname) back, so only progress is gone.
static void x_stats_wipe() {
    const String keep_nick = g_x_nick;
    g_xs_solved = g_xs_correct = g_xs_hints = g_xs_streak = g_xs_best = 0;
    g_xs_hard = 0; g_xs_bits = 0; g_xs_shen = 0;
    g_xsolved_mask = 0; g_xread_mask = 0; g_x_kn_last = 0;
    g_xst_done = 0; g_xst_ends = 0; g_x_st_last = 0;
    for (int i = 0; i < X_NST; i++) {
        g_xst_pos[i] = (int)kStories[i].first;
        g_xst_hn[i]  = 0;
    }
    g_x_st_id = 0; g_x_st_node = 0; g_x_st_view = 0;
    g_xprefs.begin("xander", false);
    g_xprefs.clear();
    g_xprefs.end();
    g_x_nick = keep_nick;
    x_settings_save();
    g_xprefs.begin("xander", false);
    g_xprefs.putString("nick", g_x_nick);
    g_xprefs.end();
    x_st_save();                       // bookmarks back to the first page
    if (g_sd_ok && SD_MMC.exists(X_SAVE_PATH)) SD_MMC.remove(X_SAVE_PATH);
}
static int x_st_first(int i) { return (int)kStories[i].first; }
// v2.15: two endings per story, in table order.  These three walk the story's
// own range rather than a second table, so adding pages cannot desync them.
static int x_st_end_count(int i) {
    const int first = (int)kStories[i].first, last = first + (int)kStories[i].pages - 1;
    int n = 0;
    for (int k = first; k <= last && k < X_NNODE; k++) if (kStory[k].n == 0) n++;
    return n;
}
static int x_st_end_slot(int i, int node) {          // which ending, or -1
    const int first = (int)kStories[i].first, last = first + (int)kStories[i].pages - 1;
    int slot = 0;
    for (int k = first; k <= last && k < X_NNODE; k++) {
        if (kStory[k].n != 0) continue;
        if (k == node) return slot;
        slot++;
    }
    return -1;
}
// v2.16: the ledger knew which door you took and would not say it.
static int x_st_door_letter(int i) {
    const int total = x_st_end_count(i);
    if (total < 2 || x_st_ends_seen(i) != 1) return 0;
    for (int s = 0; s < total && s < 2; s++)
        if (g_xst_ends & (1u << (i * 2 + s))) return 'A' + s;
    return 0;
}
static int x_st_ends_seen(int i) {
    const int total = x_st_end_count(i);
    int n = 0;
    for (int s = 0; s < total && s < 2; s++)
        if (g_xst_ends & (1u << (i * 2 + s))) n++;
    return n;
}
// Reaching an ending is the only thing a story can "finish".  It rewinds the
// bookmark to page one so the shelf offers the story again, and keeps the
// finished mark so the shelf admits you have been.
static void x_st_choice_cb(lv_event_t *e) {
    if (millis() - lastSwipeMs < CLICK_AFTER_SWIPE_MS) return;
    const int which = (int)(intptr_t)lv_event_get_user_data(e);
    if (g_x_st_node < 0 || g_x_st_node >= X_NNODE) return;
    const XStoryNode &nd = kStory[g_x_st_node];
    if (which < 0 || which >= (int)nd.n) return;
    const int nx = (int)nd.to[which];
    if (!x_st_target_ok(nx)) return;
    // v2.15: choices are absolute jumps and nothing recorded the way in, so a
    // mis-tap committed you for the rest of the night.
    if (g_xst_hn[g_x_st_id] < 8)
        g_xst_hist[g_x_st_id][g_xst_hn[g_x_st_id]++] = (uint8_t)g_x_st_node;
    g_x_st_node = nx;
    if (kStory[nx].n == 0) {
        g_xst_done |= (uint8_t)(1u << g_x_st_id);
        const int slot = x_st_end_slot(g_x_st_id, nx);   // v2.15: which door this was
        if (slot >= 0 && slot < 2) g_xst_ends |= (uint8_t)(1u << (g_x_st_id * 2 + slot));
    }
    g_xst_pos[g_x_st_id] = g_x_st_node;
    x_st_save();
    // v2.16: the card copy used to be as old as your last exit, so a flat
    // battery could cost you the ending you had just reached.
    if (kStory[nx].n == 0) x_stats_export();
    x_render();
}
static void x_st_pick_cb(lv_event_t *e) {
    if (millis() - lastSwipeMs < CLICK_AFTER_SWIPE_MS) return;
    const int i = (int)(intptr_t)lv_event_get_user_data(e);
    if (i < 0 || i >= X_NST) return;
    g_x_st_id = i;
    g_x_st_last = i;
    x_st_load_trail(i);
    int p = g_xst_pos[i];
    const int first = x_st_first(i), last = first + (int)kStories[i].pages - 1;
    if (p < first || p > last) p = first;
    g_x_st_node = p;
    g_x_st_view = 1;
    g_x_console = false; g_x_top = 3;
    g_x_orb = 1; x_render();
}
// v2.15: one page back, from the trail the choices leave behind.
static void x_st_back_cb(lv_event_t *) {
    if (millis() - lastSwipeMs < CLICK_AFTER_SWIPE_MS) return;
    if (g_x_st_id < 0 || g_x_st_id >= X_NST || !g_xst_hn[g_x_st_id]) return;
    g_x_st_node = (int)g_xst_hist[g_x_st_id][--g_xst_hn[g_x_st_id]];
    g_xst_pos[g_x_st_id] = g_x_st_node;
    x_st_save();
    x_render();
}
// v2.16: every story has two doors and the trail's first page is the first
// choice, so a finished night can offer the way not taken.
static void x_st_other_cb(lv_event_t *) {
    if (millis() - lastSwipeMs < CLICK_AFTER_SWIPE_MS) return;
    if (g_x_st_id < 0 || g_x_st_id >= X_NST || !g_xst_hn[g_x_st_id]) return;
    g_x_st_node = (int)g_xst_hist[g_x_st_id][0];
    g_xst_pos[g_x_st_id] = g_x_st_node;
    x_st_save();
    g_x_orb = 1;
    x_render();
}
static void x_st_shelf_cb(lv_event_t *) {
    if (millis() - lastSwipeMs < CLICK_AFTER_SWIPE_MS) return;
    // Leaving an ending rewinds that story, so tapping it again starts the night
    // over instead of dropping you back on "The end".
    if (g_x_st_id >= 0 && g_x_st_id < X_NST && g_x_st_node >= 0 &&
        g_x_st_node < X_NNODE && kStory[g_x_st_node].n == 0) {
        g_xst_pos[g_x_st_id] = (int)kStories[g_x_st_id].first;
        g_xst_hn[g_x_st_id] = 0;                 // a rewound night forgets the path
        x_st_save();
    }
    g_x_st_view = 0;
    x_render();
}
static void x_render_stories() {
    if (g_x_st_view == 0) {
        int done = 0, doors = 0, allDoors = 0;
        for (int i = 0; i < X_NST; i++) {
            const int h = x_st_ends_seen(i), a = x_st_end_count(i);
            doors += h; allDoors += a;
            if (a > 0 && h >= a) done++;
        }
        char sub[64];
        snprintf(sub, sizeof(sub), "%d of %d nights - %d of %d doors", done, X_NST,
                 doors, allDoors);
        x_header("THE STORIES", sub);
        lv_obj_t *list = x_list(72, LCD_HEIGHT - 130);
        x_group_hdr(list, "PICK ONE");
        // v2.16: the shelf made you find your own place again every time.
        if (g_x_st_last >= 0 && g_x_st_last < X_NST) {
            char cl[72];
            snprintf(cl, sizeof(cl), "Resume: %s", kStories[g_x_st_last].title);
            x_row_btn(list, cl, X_PARCHMENT, x_st_pick_cb, (intptr_t)g_x_st_last);
        }
        for (int i = 0; i < X_NST; i++) {
            const int first = x_st_first(i);
            const int last  = first + (int)kStories[i].pages - 1;
            int pos = g_xst_pos[i];
            if (pos < first || pos > last) { pos = first; g_xst_pos[i] = pos; }
            const int page = pos - first + 1;
            const bool fin  = (g_xst_done & (1u << i)) != 0;
            char lbl[72];
            const int have = x_st_ends_seen(i), all = x_st_end_count(i);
            const int door = x_st_door_letter(i);        // v2.16: A, B, or 0
            const bool both = (all > 0 && have >= all);
            if (both)      snprintf(lbl, sizeof(lbl), "%s  -  finished, both doors",
                                    kStories[i].title);
            else if (have && door) snprintf(lbl, sizeof(lbl), "%s  -  door %c of %d",
                                    kStories[i].title, door, all);
            else if (have) snprintf(lbl, sizeof(lbl), "%s  -  %d of %d doors",
                                    kStories[i].title, have, all);
            else           snprintf(lbl, sizeof(lbl), "%s  -  page %d/%d",
                                    kStories[i].title, page, kStories[i].pages);
            x_row_btn(list, lbl, both ? X_SMOKE : X_ACCENT, x_st_pick_cb, (intptr_t)i);
            (void)fin;
        }
        x_pager();
        return;
    }
    const XStory &st = kStories[g_x_st_id];
    const int first = (int)st.first, last = first + (int)st.pages - 1;
    if (g_x_st_node < first || g_x_st_node > last) g_x_st_node = first;
    const XStoryNode &nd = kStory[g_x_st_node];
    const bool end = (nd.n == 0);
    char sub[48];
    if (end) snprintf(sub, sizeof(sub), "the end");
    else     snprintf(sub, sizeof(sub), "page %d of %d", g_x_st_node - first + 1, (int)st.pages);
    x_header(st.title, sub);
    // The page is a card, not a label on bare glass: the story reads as something
    // handed to you.  56 .. 286, then the choices start at 296.
    lv_obj_t *box = lv_obj_create(g_x_scr);
    lv_obj_remove_style_all(box);
    lv_obj_set_size(box, LCD_WIDTH - 24, 230);
    lv_obj_align(box, LV_ALIGN_TOP_MID, 0, 56);
    lv_obj_set_style_bg_color(box, lv_color_hex(X_INK), 0);
    lv_obj_set_style_bg_grad_color(box, lv_color_hex((X_INK & 0xFEFEFE) >> 1), 0);
    lv_obj_set_style_bg_grad_dir(box, LV_GRAD_DIR_VER, 0);
    lv_obj_set_style_bg_opa(box, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(box, 16, 0);
    lv_obj_set_style_border_color(box, lv_color_hex(X_ACCENT), 0);
    lv_obj_set_style_border_width(box, 1, 0);
    lv_obj_set_style_pad_all(box, 12, 0);
    // v2.15: 16 pt was the same size as a button caption.  The longest page is
    // 225 characters -- seven lines at 18 pt, about 168 of the card's 206 px.
    x_wraplbl(box, nd.text, LCD_WIDTH - 52, X_PARCHMENT, &lv_font_montserrat_18);
    if (end) {
        lv_obj_t *b = x_cbtn(g_x_scr, "Back to the shelf", LCD_WIDTH - 32, X_ACCENT,
                             x_st_shelf_cb, 0);
        lv_obj_set_height(b, 46);
        lv_obj_align(b, LV_ALIGN_TOP_MID, 0, 296);
        if (g_xst_hn[g_x_st_id] > 0) {
            lv_obj_t *o = x_cbtn(g_x_scr, "the other way", LCD_WIDTH - 32, X_SMOKE,
                                 x_st_other_cb, 0);
            lv_obj_set_height(o, 44);
            lv_obj_align(o, LV_ALIGN_TOP_MID, 0, 352);
        }
    } else {
        for (int i = 0; i < (int)nd.n && i < 3; i++) {
            lv_obj_t *b = x_cbtn(g_x_scr, nd.a[i], LCD_WIDTH - 32, X_ACCENT,
                                 x_st_choice_cb, (intptr_t)i);
            lv_obj_set_height(b, 46);
            lv_obj_align(b, LV_ALIGN_TOP_MID, 0, 296 + i * 50);
        }
        // The choices end at 442; the strip below them is free on this page.
        if (g_xst_hn[g_x_st_id] > 0) {
            lv_obj_t *bb = x_cbtn(g_x_scr, LV_SYMBOL_LEFT "  back a page",
                                  LCD_WIDTH - 32, X_SMOKE, x_st_back_cb, 0);
            lv_obj_set_height(bb, 40);
            lv_obj_align(bb, LV_ALIGN_BOTTOM_MID, 0, -8);
        }
    }
}

// ---- view: HOME ------------------------------------------------------------
// v2.5: home shortcuts.  These call the same intents the console does, so the
// chips and the spoken commands can never drift apart.
static void x_qa_cb(lv_event_t *e) {
    if (millis() - lastSwipeMs < CLICK_AFTER_SWIPE_MS) return;
    int which = (int)(intptr_t)lv_event_get_user_data(e);
    if (which == 0) { x_do(XI_TEACH); return; }
    if (which == 1) { x_do(XI_GIVE_PUZZLE); return; }
    if (which == 3) {
        g_x_console = false; g_x_top = 3; g_x_st_view = 0; g_x_orb = 1; x_render();
        return;
    }
    g_x_console = false; g_x_top = 2; g_x_kn_view = 0; g_x_kn_cat = ""; g_x_orb = 1; x_render();
}
// The orb picks for you: an unread article while any are left, then an unsolved
// trial, and only when both are finished does it admit there is nothing left.
static void x_orb_tap_cb(lv_event_t *) {
    if (millis() - lastSwipeMs < CLICK_AFTER_SWIPE_MS) return;
    for (int i = 0; i < x_nart(); i++) if (!x_read_bit(i)) { x_do(XI_TEACH); return; }
    for (int i = 0; i < X_NPUZ; i++) if (!x_solved_bit(i)) { x_do(XI_GIVE_PUZZLE); return; }
    g_x_last = "Every door is open. You did that.";
    g_x_orb  = 4;
    x_finish_info();
}

// ---- v7.4: quick ask row, reply scroll, three-state conversation screen -----
static void x_quick_cb(lv_event_t *e) {
    if (millis() - lastSwipeMs < CLICK_AFTER_SWIPE_MS) return;
    if (g_x_thinking) return;
    int which = (int)(intptr_t)lv_event_get_user_data(e);
    g_x_ask = which == 0 ? "Time" : which == 1 ? "Battery" : "Funny";
    g_x_qintent = which == 0 ? XI_GET_TIME : which == 1 ? XI_SHOW_BATTERY : XI_JOKE;
    g_x_thinking = true;
    g_x_last = "";
    g_x_hist_view = 0;
    g_x_orb = 3;
    g_x_qat = millis() + 650UL;      // hold THINKING briefly, then answer
    x_render();
}
static void x_reply_scroll_cb(void *obj, int32_t v) {
    lv_obj_set_y((lv_obj_t *)obj, (lv_coord_t)v);
}
static void x_render_home_ext() {
    const bool thinking = g_x_thinking || g_x_orb == 3;
    const bool hist = (g_x_hist_view > 0 && g_x_hist_view <= g_x_hist_n);
    int state = 0;
    const char *txt = "";
    if (hist) {
        int i = g_x_hist_n - g_x_hist_view;
        state = (g_x_hist_who[i] == 1) ? 3 : 2;
        txt = g_x_hist[i];
    } else if (thinking) {
        state = 1; txt = "Thinking...";
    } else if (g_x_last.length()) {
        state = 2; txt = g_x_last.c_str();
    } else {
        txt = g_x_greet.length() ? g_x_greet.c_str() : "Ask me anything.";
    }
    uint32_t sc = state == 0 ? X_SMOKE
                : (state == 2 && g_x_orb == 2) ? X_OXBLOOD
                : (state == 2 && g_x_orb == 1) ? X_MOSS : X_ACCENT;
    uint32_t ringCol = (state == 0) ? X_ACCENT : sc;

    // Top strip: crescent, wordmark, waveform.
    xt_crescent(g_x_scr, 18, 12, 22, X_ACCENT);
    if (x_goldT()) {
        xt_mono(g_x_scr, 205, 8, 18, X_ACCENT);
        lv_obj_t *t = lv_label_create(g_x_scr);
        lv_label_set_text(t, "XANDER");
        lv_obj_set_style_text_color(t, lv_color_hex(X_PARCHMENT), 0);
        lv_obj_set_style_text_font(t, &lv_font_montserrat_20, 0);
        lv_obj_set_style_text_letter_space(t, 3, 0);
        lv_obj_align(t, LV_ALIGN_TOP_MID, 0, 32);
        lv_obj_t *s = lv_label_create(g_x_scr);
        lv_label_set_text(s, "WATCHORN");
        lv_obj_set_style_text_color(s, lv_color_hex(X_ACCENT), 0);
        lv_obj_set_style_text_font(s, &lv_font_montserrat_12, 0);
        lv_obj_set_style_text_letter_space(s, 2, 0);
        lv_obj_align(s, LV_ALIGN_TOP_MID, 0, 56);
    } else {
        lv_obj_t *t = lv_label_create(g_x_scr);
        lv_label_set_text(t, "XANDER");
        lv_obj_set_style_text_color(t, lv_color_hex(X_PARCHMENT), 0);
        lv_obj_set_style_text_font(t, &lv_font_montserrat_20, 0);
        lv_obj_set_style_text_letter_space(t, 3, 0);
        lv_obj_align(t, LV_ALIGN_TOP_MID, 0, 28);
        lv_obj_t *s = lv_label_create(g_x_scr);
        lv_label_set_text(s, "AI ASSISTANT");
        lv_obj_set_style_text_color(s, lv_color_hex(X_SMOKE), 0);
        lv_obj_set_style_text_font(s, &lv_font_montserrat_12, 0);
        lv_obj_set_style_text_letter_space(s, 2, 0);
        lv_obj_align(s, LV_ALIGN_TOP_MID, 0, 52);
    }
    xt_bars(g_x_scr, 368, 30, x_coolT() ? X_SMOKE : X_ACCENT, false);

    // Ring: gold rim, glow, inner glyph; gold theme adds orbit rings.
    if (x_goldT()) {
        xt_orbit(g_x_scr, 205, 130, 122, 36, X_ACCENT, 130, false);
        xt_orbit(g_x_scr, 205, 130, 98, 28, X_ACCENT, 80, true);
    }
    lv_obj_t *ring = lv_obj_create(g_x_scr);
    lv_obj_remove_style_all(ring);
    lv_obj_clear_flag(ring, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_size(ring, 88, 88);
    lv_obj_align(ring, LV_ALIGN_TOP_MID, 0, 86);
    lv_obj_set_style_radius(ring, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_color(ring, lv_color_hex(x_bg()), 0);
    lv_obj_set_style_bg_opa(ring, LV_OPA_COVER, 0);
    lv_obj_set_style_border_color(ring, lv_color_hex(ringCol), 0);
    lv_obj_set_style_border_width(ring, 2, 0);
    lv_obj_set_style_shadow_color(ring, lv_color_hex(ringCol), 0);
    lv_obj_set_style_shadow_width(ring, 18, 0);
    lv_obj_set_style_shadow_opa(ring, 115, 0);
    lv_obj_add_flag(ring, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(ring, x_orb_tap_cb, LV_EVENT_CLICKED, NULL);
    g_x_orb_obj = ring;
    lv_obj_t *hair = lv_obj_create(ring);
    lv_obj_remove_style_all(hair);
    lv_obj_clear_flag(hair, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_clear_flag(hair, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_size(hair, 70, 70);
    lv_obj_center(hair);
    lv_obj_set_style_radius(hair, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_border_color(hair, lv_color_hex(ringCol), 0);
    lv_obj_set_style_border_opa(hair, 80, 0);
    lv_obj_set_style_border_width(hair, 1, 0);
    lv_obj_set_style_bg_opa(hair, LV_OPA_TRANSP, 0);
    if (x_goldT()) xt_mono(ring, 44, 31, 26, ringCol);
    else            lui_crown(ring, 33, 35);
    if (x_coolT()) {
        xt_wave(g_x_scr, 205, 183, 168, 10, 0.2f, X_ACCENT, 2, 220, false);
        xt_wave(g_x_scr, 205, 188, 130, 6, 1.4f, X_ACCENT, 1, 130, true);
    }

    // Reply bubble: thin outline, gold left edge.
    lv_obj_t *box = lv_obj_create(g_x_scr);
    lv_obj_remove_style_all(box);
    lv_obj_clear_flag(box, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_size(box, LCD_WIDTH - 52, 92);
    lv_obj_align(box, LV_ALIGN_TOP_MID, 0, 198);
    lv_obj_set_style_bg_color(box, lv_color_hex(X_INK), 0);
    lv_obj_set_style_bg_opa(box, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(box, 16, 0);
    lv_obj_set_style_border_color(box, lv_color_hex(x_coolT() ? 0x3A4658 : 0x4A3A1E), 0);
    lv_obj_set_style_border_width(box, 1, 0);
    lv_obj_t *edge = lv_obj_create(box);
    lv_obj_remove_style_all(edge);
    lv_obj_clear_flag(edge, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_clear_flag(edge, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_pos(edge, 0, 10);
    lv_obj_set_size(edge, 4, 72);
    lv_obj_set_style_radius(edge, 2, 0);
    lv_obj_set_style_bg_color(edge, lv_color_hex(X_ACCENT), 0);
    lv_obj_set_style_bg_opa(edge, LV_OPA_COVER, 0);
    lv_obj_t *r = x_wraplbl(box, txt, g_x_hist_n ? 302 : 326, X_PARCHMENT, &lv_font_montserrat_16);
    lv_obj_set_pos(r, 14, 8);
    lv_obj_set_size(r, g_x_hist_n ? 302 : 326, 78);
    lv_label_set_long_mode(r, LV_LABEL_LONG_DOT);
    if (state == 0) lv_obj_set_style_text_opa(r, 190, 0);
    lv_obj_add_flag(r, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(r, x_caption_cb, LV_EVENT_CLICKED, NULL);
    g_x_resp_lbl = r;
    if (g_x_hist_n) {
        char hb[12]; snprintf(hb, sizeof(hb), "%d/%d", g_x_hist_view, g_x_hist_n);
        lv_obj_t *hl = lv_label_create(box);
        lv_label_set_text(hl, hb);
        lv_obj_set_style_text_color(hl, lv_color_hex(X_SMOKE), 0);
        lv_obj_set_style_text_font(hl, &lv_font_montserrat_12, 0);
        lv_obj_align(hl, LV_ALIGN_TOP_RIGHT, -10, 6);
    }

    uint32_t line = x_coolT() ? 0x33415C : 0x5A421C;
    lv_obj_t *chips = lv_obj_create(g_x_scr);
    lv_obj_remove_style_all(chips);
    lv_obj_clear_flag(chips, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_size(chips, LCD_WIDTH - 40, 30);
    lv_obj_align(chips, LV_ALIGN_TOP_MID, 0, 298);
    lv_obj_set_flex_flow(chips, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(chips, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    if (x_coolT()) {
        xt_chip(chips, "SYSTEM", 86, line, x_quick_cb, 0);
        xt_chip(chips, "APPS", 86, line, x_quick_cb, 1);
        xt_chip(chips, "FILES", 86, line, x_quick_cb, 2);
        xt_chip(chips, "INFO", 86, line, x_qa_cb, 0);
    } else {
        xt_chip(chips, "System", 86, line, x_quick_cb, 0);
        xt_chip(chips, "Apps", 86, line, x_cmd_open_cb, 0);
        xt_chip(chips, "Library", 86, line, x_qa_cb, 2);
        xt_chip(chips, "Status", 86, line, x_quick_cb, 1);
    }

    lv_obj_t *tiles = lv_obj_create(g_x_scr);
    lv_obj_remove_style_all(tiles);
    lv_obj_clear_flag(tiles, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_size(tiles, LCD_WIDTH - 40, 70);
    lv_obj_align(tiles, LV_ALIGN_TOP_MID, 0, 336);
    lv_obj_set_flex_flow(tiles, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(tiles, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    uint32_t ic = x_coolT() ? 0xE8F0FF : X_ACCENT;
    if (x_coolT()) {
        xt_tile(tiles, "Talk", 9, line, ic, x_cmd_open_cb, 0);
        xt_tile(tiles, "Cmds", 10, line, ic, x_cmd_open_cb, 0);
        xt_tile(tiles, "Library", 11, line, ic, x_qa_cb, 2);
        xt_tile(tiles, "Status", 12, line, ic, x_quick_cb, 1);
    } else {
        xt_tile(tiles, "Talk", 9, line, ic, x_cmd_open_cb, 0);
        xt_tile(tiles, "Cmds", 18, line, ic, x_cmd_open_cb, 0);
        xt_tile(tiles, "Modules", 11, line, ic, x_qa_cb, 3);
        xt_tile(tiles, "More", 13, line, ic, x_qa_cb, 0);
    }

    lv_obj_t *cmd = lv_btn_create(g_x_scr);
    lv_obj_remove_style_all(cmd);
    lv_obj_clear_flag(cmd, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_size(cmd, LCD_WIDTH - 48, 42);
    lv_obj_align(cmd, LV_ALIGN_TOP_MID, 0, 414);
    lv_obj_set_style_bg_color(cmd, lv_color_hex(X_INK), 0);
    lv_obj_set_style_bg_opa(cmd, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(cmd, 21, 0);
    lv_obj_set_style_border_color(cmd, lv_color_hex(X_ACCENT), 0);
    lv_obj_set_style_border_width(cmd, 2, 0);
    lv_obj_set_style_shadow_color(cmd, lv_color_hex(X_ACCENT), 0);
    lv_obj_set_style_shadow_width(cmd, 16, 0);
    lv_obj_set_style_shadow_opa(cmd, 100, 0);
    xt_bars(cmd, LCD_WIDTH / 2 - 24, 21, X_ACCENT, true);
    lv_obj_add_event_cb(cmd, x_cmd_open_cb, LV_EVENT_CLICKED, NULL);
    if (thinking) x_orb_breathe();
    x_pager();
}
static void x_render_home() {
    if (x_ext()) { x_render_home_ext(); return; }
    x_header("XANDER", NULL);
    const bool thinking = g_x_thinking || g_x_orb == 3;
    const bool hist = (g_x_hist_view > 0 && g_x_hist_view <= g_x_hist_n);
    int state = 0;                    // 0 idle, 1 thinking, 2 reply, 3 you
    const char *txt = "";
    if (hist) {
        int i = g_x_hist_n - g_x_hist_view;
        state = (g_x_hist_who[i] == 1) ? 3 : 2;
        txt = g_x_hist[i];
    } else if (thinking) {
        state = 1; txt = "Thinking...";
    } else if (g_x_last.length()) {
        state = 2; txt = g_x_last.c_str();
    } else {
        txt = g_x_greet.length() ? g_x_greet.c_str() : "Ask me anything.";
    }
    static const char *kState[4] = { "IDLE", "THINKING", "REPLY", "YOU" };
    // v1.1.2: Hawthorne state colours.  Smoke for IDLE, brass for THINKING and
    // YOU, moss for a good REPLY and the oxblood seal for a failed REPLY.
    uint32_t sc = state == 0 ? X_SMOKE
                : (state == 2 && g_x_orb == 2) ? X_OXBLOOD
                : (state == 2 && g_x_orb == 1) ? X_MOSS : X_ACCENT;

    // Conversation card: state row + big reply text (auto-scroll if too tall).
    lv_obj_t *box = lv_obj_create(g_x_scr);
    lv_obj_remove_style_all(box);
    lv_obj_clear_flag(box, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_size(box, LCD_WIDTH - 24, 236);
    lv_obj_align(box, LV_ALIGN_TOP_MID, 0, 60);
    lv_obj_set_style_bg_color(box, lv_color_hex(X_INK), 0);
    lv_obj_set_style_bg_grad_color(box, lv_color_hex((X_INK & 0xFEFEFE) >> 1), 0);
    lv_obj_set_style_bg_grad_dir(box, LV_GRAD_DIR_VER, 0);
    lv_obj_set_style_bg_opa(box, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(box, 16, 0);
    lv_obj_set_style_border_color(box, lv_color_hex(X_ACCENT), 0);
    lv_obj_set_style_border_width(box, 1, 0);
    if (x_og()) {
        lv_obj_set_style_shadow_color(box, lv_color_hex(X_ACCENT), 0);
        lv_obj_set_style_shadow_width(box, 14, 0);
        lv_obj_set_style_shadow_opa(box, 90, 0);
    }
    lv_obj_set_style_pad_all(box, 10, 0);

    // v1.1.2: the sketch orb -- ink paper, coloured ring, glow and glyph --
    // kept inside the new state card so the IDLE/THINKING/REPLY states remain.
    lv_obj_t *orb = lv_obj_create(box);
    lv_obj_remove_style_all(orb);
    lv_obj_clear_flag(orb, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_size(orb, 24, 24);
    lv_obj_set_style_radius(orb, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_color(orb, lv_color_hex(X_INK), 0);
    lv_obj_set_style_bg_opa(orb, LV_OPA_COVER, 0);
    lv_obj_set_style_border_color(orb, lv_color_hex(sc), 0);
    lv_obj_set_style_border_width(orb, 2, 0);
    lv_obj_set_style_shadow_color(orb, lv_color_hex(sc), 0);
    lv_obj_set_style_shadow_width(orb, 12, 0);
    lv_obj_set_style_shadow_opa(orb, 110, 0);
    g_x_orb_obj = orb;
    lv_obj_t *ring = lv_obj_create(orb);
    lv_obj_remove_style_all(ring);
    lv_obj_clear_flag(ring, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_size(ring, 14, 14);
    lv_obj_center(ring);
    lv_obj_set_style_radius(ring, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_border_color(ring, lv_color_hex(sc), 0);
    lv_obj_set_style_border_opa(ring, 70, 0);
    lv_obj_set_style_border_width(ring, 1, 0);
    lv_obj_set_style_bg_opa(ring, LV_OPA_TRANSP, 0);
    const char *glyph = (g_x_orb == 1) ? LV_SYMBOL_OK
                      : (g_x_orb == 2) ? LV_SYMBOL_WARNING
                      : (g_x_orb == 3) ? LV_SYMBOL_REFRESH
                      : (g_x_orb == 4) ? LV_SYMBOL_EYE_CLOSE : LV_SYMBOL_EYE_OPEN;
    lv_obj_t *og = lv_label_create(orb);
    lv_label_set_text(og, glyph);
    lv_obj_set_style_text_color(og, lv_color_hex(sc), 0);
    lv_obj_set_style_text_font(og, &lv_font_montserrat_12, 0);
    lv_obj_center(og);
    lv_obj_t *st = lv_label_create(box);
    lv_label_set_text(st, kState[state]);
    lv_obj_set_style_text_color(st, lv_color_hex(sc), 0);
    lv_obj_set_style_text_font(st, &lv_font_montserrat_12, 0);
    lv_obj_set_style_text_letter_space(st, 2, 0);
    lv_obj_align(st, LV_ALIGN_TOP_LEFT, 36, 6);
    if (g_x_hist_n) {
        char hb[12]; snprintf(hb, sizeof(hb), "%d/%d", g_x_hist_view, g_x_hist_n);
        lv_obj_t *hl = lv_label_create(box);
        lv_label_set_text(hl, hb);
        lv_obj_set_style_text_color(hl, lv_color_hex(X_SMOKE), 0);
        lv_obj_set_style_text_font(hl, &lv_font_montserrat_12, 0);
        lv_obj_align(hl, LV_ALIGN_TOP_RIGHT, 0, 5);
    }

    lv_obj_t *clip = lv_obj_create(box);
    lv_obj_remove_style_all(clip);
    lv_obj_clear_flag(clip, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_size(clip, LCD_WIDTH - 48, 172);
    lv_obj_align(clip, LV_ALIGN_TOP_LEFT, 0, 34);
    // v1.1.6: OG home reply text is 22 px again, as before 1.1.5.
    lv_obj_t *r = x_wraplbl(clip, txt, LCD_WIDTH - 48, X_PARCHMENT, &lv_font_montserrat_22);
    lv_obj_set_pos(r, 0, 0);
    if (state == 0) lv_obj_set_style_text_opa(r, 160, 0);
    lv_obj_add_flag(r, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(r, x_caption_cb, LV_EVENT_CLICKED, NULL);
    g_x_resp_lbl = r;
    // Auto-scroll a long answer once (down, hold, back) -- no idle animation.
    lv_obj_update_layout(clip);
    int ch = lv_obj_get_height(clip), th = lv_obj_get_height(r);
    if (th > ch) {
        lv_anim_t a;
        lv_anim_init(&a);
        lv_anim_set_var(&a, r);
        lv_anim_set_exec_cb(&a, x_reply_scroll_cb);
        lv_anim_set_values(&a, 0, -(th - ch));
        uint32_t dur = 700UL + (uint32_t)(th - ch) * 16UL;
        lv_anim_set_time(&a, dur);
        lv_anim_set_playback_delay(&a, 1200);
        lv_anim_set_playback_time(&a, dur);
        lv_anim_start(&a);
    }

    // Quick asks: three taps for the common ones.
    lv_obj_t *qa = lv_obj_create(g_x_scr);
    lv_obj_remove_style_all(qa);
    lv_obj_clear_flag(qa, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_size(qa, LCD_WIDTH - 24, 48);
    lv_obj_align(qa, LV_ALIGN_TOP_MID, 0, 302);
    lv_obj_set_flex_flow(qa, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(qa, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    static const char *kQ[3] = { "Time", "Battery", "Funny" };
    for (int i = 0; i < 3; i++) {
        lv_obj_t *b = x_cbtn(qa, kQ[i], 122, X_ACCENT, x_quick_cb, i);
        lv_obj_set_height(b, 48);
    }

    // Doors, ASK button and pager stay as before.
    lv_obj_t *dr = lv_obj_create(g_x_scr);
    lv_obj_remove_style_all(dr);
    lv_obj_clear_flag(dr, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_size(dr, LCD_WIDTH - 16, 44);
    lv_obj_align(dr, LV_ALIGN_TOP_MID, 0, 356);
    lv_obj_set_flex_flow(dr, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(dr, LV_FLEX_ALIGN_SPACE_EVENLY, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    const int qw = (LCD_WIDTH - 16 - 18) / 4;
    lv_obj_set_style_pad_top(dr, 0, 0);
    lv_obj_t *d0 = x_cbtn(dr, "Teach", qw, X_ACCENT, x_qa_cb, 0); lv_obj_set_height(d0, 48);
    lv_obj_t *d1 = x_cbtn(dr, "Trial", qw, X_ACCENT, x_qa_cb, 1); lv_obj_set_height(d1, 48);
    lv_obj_t *d2 = x_cbtn(dr, "Library", qw, X_ACCENT, x_qa_cb, 2); lv_obj_set_height(d2, 48);
    lv_obj_t *d3 = x_cbtn(dr, "Stories", qw, X_ACCENT, x_qa_cb, 3); lv_obj_set_height(d3, 48);

    lv_obj_t *cmd = lv_btn_create(g_x_scr);
    lv_obj_remove_style_all(cmd);
    lv_obj_clear_flag(cmd, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_size(cmd, LCD_WIDTH - 32, 48);
    lv_obj_align(cmd, LV_ALIGN_TOP_MID, 0, 406);
    lv_obj_set_style_bg_opa(cmd, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(cmd, 18, 0);
    lv_obj_set_style_shadow_color(cmd, lv_color_hex(X_ACCENT), 0);
    if (x_og()) {
        lv_obj_set_style_bg_color(cmd, lv_color_hex(X_INK), 0);
        lv_obj_set_style_border_color(cmd, lv_color_hex(X_ACCENT), 0);
        lv_obj_set_style_border_width(cmd, 2, 0);
        lv_obj_set_style_shadow_width(cmd, 14, 0);
        lv_obj_set_style_shadow_opa(cmd, 90, 0);
    } else {
        lv_obj_set_style_bg_color(cmd, lv_color_hex(X_ACCENT), 0);
        lv_obj_set_style_shadow_width(cmd, 22, 0);
        lv_obj_set_style_shadow_opa(cmd, 70, 0);
    }
    lv_obj_t *cl = lv_label_create(cmd);
    lv_label_set_text(cl, LV_SYMBOL_KEYBOARD "  ASK ME SOMETHING");
    lv_obj_set_style_text_color(cl, lv_color_hex(x_og() ? X_ACCENT : 0x141414), 0);
    lv_obj_set_style_text_font(cl, &lv_font_montserrat_16, 0);
    lv_obj_center(cl);
    lv_obj_add_event_cb(cmd, x_cmd_open_cb, LV_EVENT_CLICKED, NULL);
    if (thinking) x_orb_breathe();
    x_pager();
}

// ---- view: CONSOLE (keyboard + tappable command chips) ---------------------
// v1.7: the textarea's pointer is kept so the RUN button can submit it.  The
// keyboard's enter key used to be the only way to run what you typed, which is
// the least discoverable control on a watch keyboard.
// ---- v2.6: he judges the answer --------------------------------------------
//  Trials used to be self-graded: reveal the answer, then tap "I got it".  Now
//  Type opens the console, your line is compared with the stored answer, and he
//  says whether it lands.  Tolerant on purpose: case, punctuation and phrasing
//  should not lose a right answer.
static long x_first_num(const String &t, bool *ok) {
    long v = 0; bool got = false;
    for (int i = 0; i < (int)t.length(); i++) {
        char c = t[i];
        if (c >= '0' && c <= '9') { got = true; v = v * 10 + (c - '0'); }
        else if (got) break;
    }
    if (ok) *ok = got;
    return v;
}
static bool x_ans_match(const String &input, const String &answer) {
    String a = input, b = answer;
    a.toLowerCase(); b.toLowerCase();
    const char *junk[] = { "?", ".", ",", "!", "\"", "'", "-", "(", ")", ":", ";" };
    for (unsigned i = 0; i < sizeof(junk) / sizeof(junk[0]); i++) {
        a.replace(junk[i], " ");
        b.replace(junk[i], " ");
    }
    a.trim(); b.trim();
    if (!a.length()) return false;
    if (a == b) return true;
    if (a.length() >= 3 && b.indexOf(a) >= 0) return true;
    bool na = false, nb = false;
    long va = x_first_num(a, &na), vb = x_first_num(b, &nb);
    if (na && nb && va == vb) return true;
    if (nb) return false;                 // the answer is a number: nothing else counts
    int start = 0;
    while (start < (int)b.length()) {
        int sp = b.indexOf(' ', start);
        if (sp < 0) sp = b.length();
        String w = b.substring(start, sp);
        if (w.length() >= 4 && a.indexOf(w) >= 0) return true;
        start = sp + 1;
    }
    return false;
}
static void x_check_answer(const String &txt) {
    String ans = String(kPuzzles[g_x_puz_id].answer);
    bool hit = x_ans_match(txt, ans);
    g_x_echo     = txt;
    g_x_ans_mode = false;
    g_x_console  = false;
    g_x_puz_view = 1;
    x_puz_grade(hit ? 1 : 0);
    if (!hit) g_x_last = String(x_say(X_R_SASS, X_NBANK(X_R_SASS))) + " It was: " + ans;
    x_render();
}
static lv_obj_t *g_x_ta = nullptr;
static void x_run_cb(lv_event_t *) {
    if (millis() - lastSwipeMs < CLICK_AFTER_SWIPE_MS) return;
    if (!g_x_ta) return;
    String txt = lv_textarea_get_text(g_x_ta);
    lv_textarea_set_text(g_x_ta, "");
    g_x_echo = txt;                    // v1.9: the bubble names the exchange
    if (!txt.length()) return;
    if (g_x_ans_mode) { x_check_answer(txt); return; }   // v2.6: a trial answer
    x_process(txt);
}
static void x_kb_toggle_cb(lv_event_t *)    {
    if (millis() - lastSwipeMs < CLICK_AFTER_SWIPE_MS) return;
 g_x_kb = !g_x_kb; x_render(); }
static void x_voice_toggle_cb(lv_event_t *) { g_x_voice_show = !g_x_voice_show; x_render(); }
static void x_voice_pick_cb(lv_event_t *e) {
    const int i = (int)(intptr_t)lv_event_get_user_data(e);
    if (x_voice_run(i)) return;                       // an app row reboots
    g_x_last = "That one is voice only."; g_x_orb = 2; x_finish_info();
}
static void x_group_hdr_col(lv_obj_t *list, const char *txt, uint32_t col) {
    lv_obj_t *l = lv_label_create(list);
    lv_label_set_text(l, txt);
    lv_obj_set_style_text_color(l, lv_color_hex(col), 0);
    lv_obj_set_style_text_font(l, &lv_font_montserrat_12, 0);
    lv_obj_set_style_text_letter_space(l, 2, 0);
    lv_obj_set_style_pad_top(l, x_ext() ? 4 : 8, 0);
}
static void x_group_hdr(lv_obj_t *list, const char *txt) {
    if (x_ext()) {
        x_group_hdr_col(list, txt, g_x_top == 0 ? X_SMOKE : X_ACCENT);
        return;
    }
    x_group_hdr_col(list, txt, x_og() ? X_ACCENT : X_SMOKE);
}
static void x_render_console() {
    x_header("XANDER", g_x_voice_show ? "what the mic accepts" : "type, tap, or say");
    // v1.9: a bubble, not a system notice -- same gradient / 14-radius language
    // as x_row_btn with the accent hairline, so the eye knows this is him
    // talking.  "YOU -> XANDER" appears whenever a typed line was echoed.
    lv_obj_t *box = lv_obj_create(g_x_scr);
    lv_obj_remove_style_all(box);
    lv_obj_clear_flag(box, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_size(box, LCD_WIDTH - 30, 84);
    lv_obj_align(box, LV_ALIGN_TOP_MID, 0, 52);
    lv_obj_set_style_bg_color(box, lv_color_hex(X_INK), 0);
    lv_obj_set_style_bg_grad_color(box, lv_color_hex((X_INK & 0xFEFEFE) >> 1), 0);
    lv_obj_set_style_bg_grad_dir(box, LV_GRAD_DIR_VER, 0);
    lv_obj_set_style_bg_opa(box, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(box, 14, 0);
    lv_obj_set_style_border_color(box, lv_color_hex(x_ext() ? (x_coolT() ? 0x3A4658 : 0x4A3A1E) : X_ACCENT), 0);
    lv_obj_set_style_border_width(box, 1, 0);
    if (x_ext()) {
        lv_obj_t *edge = lv_obj_create(box);
        lv_obj_remove_style_all(edge);
        lv_obj_clear_flag(edge, LV_OBJ_FLAG_CLICKABLE);
        lv_obj_clear_flag(edge, LV_OBJ_FLAG_SCROLLABLE);
        lv_obj_set_pos(edge, 0, 10);
        lv_obj_set_size(edge, 4, 64);
        lv_obj_set_style_radius(edge, 2, 0);
        lv_obj_set_style_bg_color(edge, lv_color_hex(X_ACCENT), 0);
        lv_obj_set_style_bg_opa(edge, LV_OPA_COVER, 0);
    }
    if (x_og()) {
        lv_obj_set_style_shadow_color(box, lv_color_hex(X_ACCENT), 0);
        lv_obj_set_style_shadow_width(box, 14, 0);
        lv_obj_set_style_shadow_opa(box, 90, 0);
    }
    lv_obj_set_style_pad_all(box, 10, 0);
    lv_obj_t *who = lv_label_create(box);
    lv_label_set_text(who, g_x_echo.length() ? "YOU  ->  XANDER" : "XANDER");
    lv_obj_set_style_text_color(who, lv_color_hex(X_ACCENT), 0);
    lv_obj_set_style_text_font(who, &lv_font_montserrat_12, 0);
    lv_obj_set_style_text_letter_space(who, 2, 0);
    lv_obj_align(who, LV_ALIGN_TOP_LEFT, 0, 0);
    lv_obj_t *r = x_wraplbl(box, g_x_last.length() ? g_x_last.c_str() : "Ask me something.",
                            LCD_WIDTH - 56, X_PARCHMENT, &lv_font_montserrat_14);
    // v2.15: the bubble is 84 px and children are clipped to their parent, so a
    // long answer ("system status") was cut mid-sentence with nothing to say so.
    // Three lines, a dotted tail, and a tap for the whole thing -- the same
    // treatment the home caption has had since v2.13g.
    lv_label_set_long_mode(r, LV_LABEL_LONG_DOT);
    lv_obj_add_flag(r, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(r, x_caption_cb, LV_EVENT_CLICKED, NULL);
    lv_obj_align(r, LV_ALIGN_TOP_LEFT, 0, 20);
    g_x_resp_lbl = r;

    if (g_x_voice_show) {
        // The phrase list owns the screen: a keyboard under it would cover half
        // of what you are reading, and a spoken phrase cannot be typed anyway.
        g_x_kb = false;
    } else {
        lv_obj_t *ta = lv_textarea_create(g_x_scr);
        lv_textarea_set_one_line(ta, true);
        lv_textarea_set_placeholder_text(ta, "e.g. give me a puzzle");
        lv_obj_set_width(ta, LCD_WIDTH - 176);
        lv_obj_set_style_text_font(ta, &lv_font_montserrat_16, 0);
        lv_obj_set_style_bg_color(ta, lv_color_hex(X_INK), 0);
        lv_obj_set_style_bg_opa(ta, LV_OPA_COVER, 0);
        lv_obj_set_style_border_color(ta, lv_color_hex(X_SMOKE), 0);
        lv_obj_set_style_border_width(ta, 1, 0);
        lv_obj_set_style_radius(ta, 12, 0);
        lv_obj_set_style_text_color(ta, lv_color_hex(X_PARCHMENT), 0);
        lv_obj_set_style_text_color(ta, lv_color_hex(X_SMOKE),
                                    LV_PART_TEXTAREA_PLACEHOLDER);
        lv_obj_align(ta, LV_ALIGN_TOP_LEFT, 20, 82);
        g_x_ta = ta;
        // v1.8: the keyboard is a toggle, not furniture.  It used to eat 196 of
        // 502 px all the time, leaving ~3 commands visible on a screen where
        // typing is the rare path -- voice and the chips are the normal ones.
        lv_obj_t *kbt = x_cbtn(g_x_scr, LV_SYMBOL_KEYBOARD, 52, X_ACCENT, x_kb_toggle_cb, 0);
        lv_obj_set_style_bg_opa(kbt, LV_OPA_TRANSP, 0);
        lv_obj_set_style_border_width(kbt, 0, 0);
        lv_obj_set_style_text_color(lv_obj_get_child(kbt, 0),
                                    lv_color_hex(g_x_kb ? X_ACCENT : X_SMOKE), 0);
        lv_obj_align(kbt, LV_ALIGN_TOP_RIGHT, -92, 80);
        // Filled, not outlined: RUN is the primary action on this screen and
        // should not look like the outlined COMMAND button on the home page.
        lv_obj_t *run = x_cbtn(g_x_scr, LV_SYMBOL_PLAY, 64, X_ACCENT, x_run_cb, 0);
        if (x_og()) {
            lv_obj_set_style_text_color(lv_obj_get_child(run, 0), lv_color_hex(X_ACCENT), 0);
        } else {
            lv_obj_set_style_bg_color(run, lv_color_hex(X_ACCENT), 0);
            lv_obj_set_style_border_width(run, 0, 0);
            lv_obj_set_style_text_color(lv_obj_get_child(run, 0), lv_color_hex(0x000000), 0);
        }
        lv_obj_align(run, LV_ALIGN_TOP_RIGHT, -20, 80);
    }

    // v1.9: the spoken list is the coolest thing in the layer and it used to be
    // the last row of a thirty-row scroll.  It gets the band under the bubble.
    if (!g_x_kb) {
        char sl[64];
        snprintf(sl, sizeof(sl), LV_SYMBOL_AUDIO "  SAY IT - %d PHRASES", x_voice_count());
        lv_obj_t *sb = x_cbtn(g_x_scr, sl, LCD_WIDTH - 40, X_ACCENT, x_voice_toggle_cb, 0);
        lv_obj_align(sb, LV_ALIGN_TOP_MID, 0, 144);
    }
    // With the keyboard up the list keeps its old window; without it the list
    // owns everything down to the pager.
    lv_obj_t *list = x_list(g_x_kb ? 138 : 204, g_x_kb ? 160 : (LCD_HEIGHT - 260));

    // A miss is no longer a dead end: the two closest commands sit at the top.
    if (g_x_sugg_n) {
        x_group_hdr(list, "DID YOU MEAN");
        for (int i = 0; i < g_x_sugg_n; i++)
            x_row_btn(list, g_x_sugg[i].label.c_str(), X_ACCENT, x_sugg_cb, (intptr_t)i);
    }

    if (g_x_voice_show) {
        x_group_hdr(list, "SAY ONE OF THESE");
        for (int i = 0; i < x_voice_count(); i++) {
            if (!x_voice_tappable(i)) continue;       // wake gate + slot swap stay voice-only
            x_row_btn(list, x_cap(x_voice_label(i)).c_str(), X_ACCENT,
                      x_voice_pick_cb, (intptr_t)i);
        }
    } else {
        x_group_hdr(list, "SHORTCUTS");
        for (int i = 0; i < X_NTMPL; i++)
            x_row_btn(list, kTmpl[i].label, X_ACCENT, x_chip_cb, (intptr_t)i);
        x_group_hdr(list, "COMMANDS");
        for (int i = 0; i < X_NCHIP; i++)
            x_row_btn(list, kChips[i].label, X_ACCENT, x_chip_cb, (intptr_t)(2000 + i));
        if (g_app_count) x_group_hdr(list, "APPS");
        int nApp = g_app_count < 12 ? g_app_count : 12;
        for (int j = 0; j < nApp; j++) {
            String lbl = String(LV_SYMBOL_PLAY "  Launch ") + g_apps[j].name;
            x_row_btn(list, lbl.c_str(), X_ACCENT, x_chip_cb, (intptr_t)(1000 + j));
        }
    }

    if (g_x_kb) {
        lv_obj_t *kb = lv_keyboard_create(g_x_scr);
        lv_obj_set_size(kb, LCD_WIDTH, 196);
        lv_obj_align(kb, LV_ALIGN_BOTTOM_MID, 0, 0);
        lv_keyboard_set_textarea(kb, g_x_ta);
        lv_obj_add_event_cb(kb, x_kb_cb, LV_EVENT_ALL, (void *)g_x_ta);
    } else {
        // v1.8: the console was the one surface with no visible way out -- it
        // drew no pips and no exit target.  They come with the list now.
        x_pager();
    }
}

// ---- view: PUZZLES ---------------------------------------------------------
static void x_render_puzzles() {
    if (g_x_puz_view == 0) {
        if (x_ext()) {
            xt_hero_header("THE GAMES", "16 TITLES - NONE REPEATED", x_coolT() ? 1 : 3, 18);
            int ly = x_coolT() ? 124 : 150;
            lv_obj_t *list = x_list(ly, x_coolT() ? (LCD_HEIGHT - ly - 46) : 258);
            if (x_coolT()) x_group_hdr(list, "PICK A GAME");
            static const uint32_t gc[5] = { 0x22D3FF, 0x6D84A8, 0x9B6CFF, 0x5B8CFF, 0x2FA8D8 };
            static const uint32_t gi[5] = { 0x5FE4FF, 0xA9C2E8, 0xC7A8FF, 0x7FA6FF, 0x5FD4FF };
            for (int i = 0; i < X_NPCAT; i++) {
                char lbl[32];
                snprintf(lbl, sizeof(lbl), "%s", x_cap(X_PCATS[i]).c_str());
                int ic = i < 5 ? i : i % 5;
                if (x_coolT()) {
                    uint32_t col = gc[ic];
                    xt_row(list, lbl, col, ic, i < 5 ? i : -1, gi[ic],
                           i == 0 ? col : X_SMOKE, i == 0, i == 0, false,
                           x_puz_cat_cb, (intptr_t)i);
                } else {
                    xt_row(list, lbl, i == 0 ? X_ACCENT : 0x5A421C, ic, -1,
                           X_ACCENT, X_ACCENT, i == 0, i == 0, true,
                           x_puz_cat_cb, (intptr_t)i);
                }
            }
            x_pager();
            return;
        }
        x_header("THE GAMES", "16 trials - none repeated");
        lv_obj_t *list = x_list(72, LCD_HEIGHT - 130);
        x_group_hdr(list, "PICK A DOOR");
        for (int i = 0; i < X_NPCAT; i++)
            x_row_btn(list, x_cap(X_PCATS[i]).c_str(), X_ACCENT, x_puz_cat_cb, (intptr_t)i);
        x_pager();
        return;
    }
    const XPuzzle &p = kPuzzles[g_x_puz_id];
    char sub[64]; snprintf(sub, sizeof(sub), "trial %02d of %d  -  %s",
                           p.id, X_NPUZ, x_cap(p.category).c_str());
    x_header("THE GAMES", sub);
    lv_obj_t *list = x_list(70, LCD_HEIGHT - 200);
    // v1.9: difficulty as five pips instead of a sentence -- the same pip
    // language as the pager, so the layer has one visual grammar, not two.
    lv_obj_t *drow = lv_obj_create(list);
    lv_obj_remove_style_all(drow);
    lv_obj_clear_flag(drow, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_width(drow, LV_PCT(100));
    lv_obj_set_height(drow, 16);
    lv_obj_set_flex_flow(drow, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(drow, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_START);
    lv_obj_set_style_pad_column(drow, 6, 0);
    for (int k = 0; k < 5; k++) {
        lv_obj_t *d = lv_obj_create(drow);
        lv_obj_remove_style_all(d);
        lv_obj_clear_flag(d, LV_OBJ_FLAG_SCROLLABLE);
        lv_obj_set_size(d, 10, 10);
        lv_obj_set_style_radius(d, 5, 0);
        lv_obj_set_style_bg_color(d, lv_color_hex(k < p.difficulty ? X_ACCENT : X_DIM), 0);
        lv_obj_set_style_bg_opa(d, LV_OPA_COVER, 0);
    }
    if (p.difficulty >= 6) {
        lv_obj_t *hd = lv_label_create(drow);
        lv_label_set_text(hd, "HAWTHORNE");
        lv_obj_set_style_text_color(hd, lv_color_hex(X_ACCENT), 0);
        lv_obj_set_style_text_font(hd, &lv_font_montserrat_12, 0);
        lv_obj_set_style_text_letter_space(hd, 2, 0);
    }
    x_wraplbl(list, p.question, LCD_WIDTH - 54, X_PARCHMENT, &lv_font_montserrat_18);
    // v2.12: A / B / C.  Tapping one grades the trial exactly like a typed
    // answer does (same bits, same streak rule, same "it was:" line).
    for (int c = 0; c < 3; c++) {
        char tag[2] = { (char)('A' + c), 0 };
        // Answer paints the true door green: the right option is written under
        // the question (and again in the "Answer:" line below the doors).
        const bool isright = (c == (int)kPuzOpts[g_x_puz_id].right);
        const uint32_t bord = (g_x_puz_reveal && isright) ? X_MOSS : X_ACCENT;
        x_opt_btn(list, tag, kPuzOpts[g_x_puz_id].o[c], bord,
                  x_puz_pick_cb, (intptr_t)(g_x_puz_id * 4 + c));
    }
    if (g_x_puz_hint) {
        lv_obj_t *h = x_wraplbl(list, (String("Hint: ") + x_hint_text(p)).c_str(),
                                LCD_WIDTH - 54, X_ACCENT, &lv_font_montserrat_16);
        (void)h;
    }
    if (g_x_puz_reveal) {
        x_wraplbl(list, (String("Answer: ") + p.answer).c_str(),
                  LCD_WIDTH - 54, X_MOSS, &lv_font_montserrat_16);
        lv_obj_t *row = lv_obj_create(list);
        lv_obj_remove_style_all(row);
        lv_obj_set_width(row, LV_PCT(100));
        lv_obj_set_height(row, 54);
        lv_obj_set_flex_flow(row, LV_FLEX_FLOW_ROW);
        lv_obj_set_style_pad_column(row, 8, 0);
        x_cbtn(row, "I got it", (LCD_WIDTH - 70) / 2, X_MOSS, x_puz_got_cb, 1);
        x_cbtn(row, "Missed it", (LCD_WIDTH - 70) / 2, X_OXBLOOD, x_puz_got_cb, 0);
    }
    if (g_x_last.length()) {
        lv_obj_t *m = x_wraplbl(list, g_x_last.c_str(), LCD_WIDTH - 54, X_ACCENT,
                                &lv_font_montserrat_14);
        (void)m;
    }
    // action bar
    lv_obj_t *bar = lv_obj_create(g_x_scr);
    lv_obj_remove_style_all(bar);
    lv_obj_set_size(bar, LCD_WIDTH - 20, 50);
    lv_obj_align(bar, LV_ALIGN_BOTTOM_MID, 0, -34);
    lv_obj_set_flex_flow(bar, LV_FLEX_FLOW_ROW);
    lv_obj_set_style_pad_column(bar, 6, 0);
    int bw = (LCD_WIDTH - 20 - 24) / 4;
    x_cbtn(bar, g_x_puz_reveal ? "Hide" : "Answer", bw, X_ACCENT, x_puz_think_cb, 0);
    x_cbtn(bar, "Hint 5", bw, X_ACCENT, x_puz_hint_cb, 0);
    x_cbtn(bar, "Type", bw, X_ACCENT, x_puz_type_cb, 0);
    x_cbtn(bar, "Next", bw, X_ACCENT, x_puz_next_cb, 0);
    char sf[80];
    snprintf(sf, sizeof(sf), "Solved %ld  Streak %ld  Best %ld  Bits %ld", g_xs_solved, g_xs_streak, g_xs_best, g_xs_bits);
    lv_obj_t *st = lv_label_create(g_x_scr);
    lv_label_set_text(st, sf);
    lv_obj_set_style_text_color(st, lv_color_hex(X_SMOKE), 0);
    lv_obj_set_style_text_font(st, &lv_font_montserrat_12, 0);
    lv_obj_align(st, LV_ALIGN_BOTTOM_MID, 0, -8);
    // v1.8: the back target is the header chevron (x_header draws it whenever
    // there is a sub-view behind), so the card no longer duplicates it here.
}

// ---- view: KNOWLEDGE -------------------------------------------------------
static int x_cat_count(const char *key) {
    int c = 0; for (int i = 0; i < x_nart(); i++) if (String(x_art(i).category) == key) c++;
    return c;
}
static void x_render_knowledge() {
    if (g_x_kn_view == 0) {
        if (x_ext()) {
            char sub[48];
            snprintf(sub, sizeof(sub), "%d VOLUMES - %d READ", x_nart(), x_read_count());
            xt_hero_header("LIBRARY", sub, x_coolT() ? 2 : 4, 19);
            int ly = x_coolT() ? 124 : 150;
            lv_obj_t *list = x_list(ly, LCD_HEIGHT - ly - 46);
            static const uint32_t lc[6] = { 0xFFC86B, 0xFFD8A0, 0xFFB65A, 0xE8C58A, 0xFFCE7A, 0xD9A45B };
            if (g_x_kn_last >= 0 && g_x_kn_last < x_nart()) {
                char cl[80];
                snprintf(cl, sizeof(cl), "Continue: %s", x_art(g_x_kn_last).title);
                x_group_hdr(list, "BOOKMARK");
                xt_row(list, cl, X_ACCENT, 8, -1, X_ACCENT, X_ACCENT,
                       true, true, x_goldT(), x_kn_resume_cb, (intptr_t)g_x_kn_last);
            }
            x_group_hdr(list, "SHELVES");
            for (int i = 0; i < X_NKCAT; i++) {
                const int n = x_cat_count(X_KCATS[i]);
                if (!n) continue;
                char lbl[64];
                const int rc = x_cat_read(X_KCATS[i]);
                if (rc) snprintf(lbl, sizeof(lbl), "%s  (%d)   %d read",
                                 x_cap(X_KCATS[i]).c_str(), n, rc);
                else   snprintf(lbl, sizeof(lbl), "%s  (%d)",
                                 x_cap(X_KCATS[i]).c_str(), n);
                int ic = xt_lib_icon(X_KCATS[i]);
                if (x_coolT()) {
                    uint32_t col = lc[i % 6];
                    xt_row(list, lbl, col, ic, -1, col, col, false, false, false,
                           x_kn_cat_cb, (intptr_t)i);
                } else {
                    xt_row(list, lbl, 0x5A421C, ic, -1, X_ACCENT, X_ACCENT,
                           false, false, true, x_kn_cat_cb, (intptr_t)i);
                }
            }
            if (x_coolT())
                xt_row(list, "Search the stacks", lc[0], 11, -1, lc[0], lc[0],
                       false, false, false, x_kn_search_cb, 0);
            else
                xt_row(list, "Search the stacks", 0x5A421C, 11, -1, X_ACCENT, X_ACCENT,
                       false, false, true, x_kn_search_cb, 0);
            x_pager();
            return;
        }
        char sub[48];
        snprintf(sub, sizeof(sub), "%d volumes - %d read", x_nart(), x_read_count());
        x_header("LIBRARY", sub);
        lv_obj_t *list = x_list(72, LCD_HEIGHT - 130);
        if (g_x_kn_last >= 0 && g_x_kn_last < x_nart()) {
            char cl[80];
            snprintf(cl, sizeof(cl), "Continue: %s", x_art(g_x_kn_last).title);
            x_group_hdr(list, "BOOKMARK");
            x_row_btn(list, cl, x_og() ? X_COOL : X_MOSS, x_kn_resume_cb, (intptr_t)g_x_kn_last);
        }
        x_group_hdr(list, "SHELVES");
        for (int i = 0; i < X_NKCAT; i++) {
            const int n = x_cat_count(X_KCATS[i]);
            if (!n) continue;
            char lbl[64];
            const int r = x_cat_read(X_KCATS[i]);
            if (r) snprintf(lbl, sizeof(lbl), "%s  (%d)   %d read",
                            x_cap(X_KCATS[i]).c_str(), n, r);
            else   snprintf(lbl, sizeof(lbl), "%s  (%d)",
                            x_cap(X_KCATS[i]).c_str(), n);
            x_row_btn(list, lbl, X_ACCENT, x_kn_cat_cb, (intptr_t)i);
        }
        x_row_btn(list, "Search the stacks", X_ACCENT, x_kn_search_cb, 0);
        x_pager();
        return;
    }
    if (g_x_kn_view == 1) {
        // A shelf reads A-Z, not in the order the table happens to be typed.
        static int idx[64];                 // x_nart() <= 64 (x_read_mask is 64 bits)
        int n = 0;
        for (int i = 0; i < x_nart() && n < 64; i++)
            if (g_x_kn_cat == x_art(i).category) idx[n++] = i;
        for (int a = 1; a < n; a++) {        // insertion sort: a shelf is small
            const int key = idx[a];
            int b = a - 1;
            while (b >= 0 && x_title_cmp(x_art(idx[b]).title, x_art(key).title) > 0) {
                idx[b + 1] = idx[b];
                b--;
            }
            idx[b + 1] = key;
        }
        char sub[56];
        snprintf(sub, sizeof(sub), "%d on this shelf - %d read",
                 n, x_cat_read(g_x_kn_cat.c_str()));
        x_header(x_cap(g_x_kn_cat.c_str()).c_str(), sub);
        lv_obj_t *list = x_list(72, LCD_HEIGHT - 130);
        for (int k = 0; k < n; k++) {
            const int i = idx[k];
            // An unread spine keeps the accent hairline; a read one goes quiet.
            x_row_btn(list, x_art(i).title, x_read_bit(i) ? X_SMOKE : X_ACCENT,
                      x_kn_art_cb, (intptr_t)i);
        }
        lv_obj_t *kback = x_cbtn(g_x_scr, LV_SYMBOL_LEFT "  shelves", 150, X_ACCENT, x_kn_back_cb, 0);
        lv_obj_align(kback, LV_ALIGN_BOTTOM_MID, 0, -10);
        return;
    }
    const XArticle &a = x_art(g_x_kn_art);
    x_header(a.title, x_cap(a.category).c_str());
    lv_obj_t *list = x_list(72, LCD_HEIGHT - 200);
    x_wraplbl(list, a.summary, LCD_WIDTH - 54, X_PARCHMENT, &lv_font_montserrat_18);
    if (g_x_kn_more)
        x_wraplbl(list, a.details, LCD_WIDTH - 54, X_PARCHMENT, &lv_font_montserrat_16);
    lv_obj_t *bar = lv_obj_create(g_x_scr);
    lv_obj_remove_style_all(bar);
    lv_obj_set_size(bar, LCD_WIDTH - 20, 50);
    lv_obj_align(bar, LV_ALIGN_BOTTOM_MID, 0, -12);
    lv_obj_set_flex_flow(bar, LV_FLEX_FLOW_ROW);
    lv_obj_set_style_pad_column(bar, 8, 0);
    const int bw3 = (LCD_WIDTH - 20 - 16) / 3;
    x_cbtn(bar, LV_SYMBOL_LEFT "  Back", bw3, X_ACCENT, x_kn_back_cb, 0);
    x_cbtn(bar, x_read_bit(g_x_kn_art) ? "Unread" : "Read it", bw3,
           X_ACCENT, x_kn_toggle_cb, 0);
    x_cbtn(bar, g_x_kn_more ? "Less" : "More", bw3, X_ACCENT, x_kn_more_cb, 0);
}

// ---- render dispatch -------------------------------------------------------
// Each render builds a FRESH screen and swaps to it with a short fade, letting
// LVGL auto-delete the previous Xander screen *after* the animation completes.
// This is the same deferred-deletion pattern the launcher uses, and it is the
// key reason a re-render triggered from a button's own click handler is safe:
// the screen the button lives on is not freed until the current event returns.
static void x_build_into(lv_obj_t *scr) {
    g_x_resp_lbl = nullptr;
    g_x_ta       = nullptr;   // the old textarea is freed with the screen below
    g_x_strip    = nullptr;   // ...and so is the header strip
    if (g_x_console)            x_render_console();
    else if (g_x_top == 0)      x_render_puzzles();
    else if (g_x_top == 2)      x_render_knowledge();
    else if (g_x_top == 3)      x_render_stories();
    else                        x_render_home();
    (void)scr;
}
static lv_obj_t *x_new_screen() {
    lv_obj_t *s = lv_obj_create(NULL);
    // v1.1.1: Xander's own warm ink ground, whatever launcher theme is active.
    lv_obj_set_style_bg_color(s, lv_color_hex(x_bg()), 0);
    lv_obj_set_style_bg_opa(s, LV_OPA_COVER, 0);
    lv_obj_set_style_pad_all(s, 0, 0);
    lv_obj_set_style_border_width(s, 0, 0);
    lv_obj_clear_flag(s, LV_OBJ_FLAG_SCROLLABLE);
    return s;
}
// x_render() may be called from inside an LVGL button/keyboard event.  It only
// REQUESTS a rebuild -- the actual lv_obj_clean + rebuild happens in loop() via
// xander_service(), safely outside the event that asked for it.
static void x_render() {
    if (!g_xander_active) return;
    g_x_action = XA_RENDER;
}

// ---- command execution -----------------------------------------------------
static void x_launch_app(int i) {
    if (i < 0 || i >= g_app_count) { g_x_last = xrand(X_R_ERR, 3); g_x_orb = 2; x_finish_info(); return; }
    // Real DualCore launch: OTA-copy the .bin and reboot into it.
    load_app_from_sd(g_apps[i]);   // does not return (esp_restart)
}
static void x_open_article(int i) {
    if (i < 0 || i >= x_nart()) return;
    // v2.2: the missing half of v1.9.  The mask was declared and persisted,
    // but nothing ever set a bit, so x_pick_unread() returned the same
    // article forever and "teach me something" never moved on.
    if (!x_read_bit(i)) {
        g_xread_mask |= (1ull << i);
        g_xs_bits += 1;              // v2.15: the library feeds the purse
        x_stats_save();
    }
    g_x_console = false; g_x_top = 2;
    g_x_kn_cat = x_art(i).category; g_x_kn_view = 2; g_x_kn_art = i; g_x_kn_more = false;
    // v2.13: a library remembers where you were.
    if (g_x_kn_last != i) { g_x_kn_last = i; x_stats_save(); }
    g_x_orb = 1; x_render();
}
static void x_open_puzzle(int i) {
    g_x_console = false; g_x_top = 0;
    g_x_puz_view = 1; g_x_puz_id = i; g_x_puz_hint = false; g_x_puz_reveal = false;
    g_x_ans_mode = false;
    g_x_orb = 1; x_render();
}
// v1.1: one place that changes the panel level so voice, the Settings slider
// and the persisted wake target can never disagree.
static void x_bright_apply(int v) {
    if (v < 20)  v = 20;
    if (v > 255) v = 255;
    if (screenIsOff) screen_on();         // never adjust an invisible panel
    g_brightness_target = (uint8_t)v;
    // Direct set, NOT fade_brightness(): this runs inside an LVGL event and
    // the fade helper pumps lv_timer_handler, which must never be re-entered
    // from an event.  The Settings slider behaves identically.
    static_cast<Arduino_CO5300 *>(gfx)->setBrightness((uint8_t)v);
    g_cur_brightness = (uint8_t)v;
    g_prefs.begin("dcw", false);
    g_prefs.putInt("bright", v);
    g_prefs.end();
}
static String x_bright_msg(uint8_t v) {
    char b[48];
    snprintf(b, sizeof(b), "Brightness %d%%.", (int)(((int)v * 100) / 255));
    return String(b);
}

static void x_do(int intent) {
    // A recognised command is user activity (v1.6): it must not be treated as
    // an idle period just because the input came from voice or a chip.
    pm_activity("xander command");
    x_sugg_clear();          // a real command retires the "did you mean" chips
    // Cancelling is always the safe direction, so a different command during the
    // swap's cancel window means "not now".
    if (intent != XI_SWAP_SLOT && intent != XI_SWAP_CANCEL &&
        intent != XI_SWAP_BACK) swap_abort("new command");
    switch (intent) {
    case XI_HELP:
        g_x_last = "Try: open AstroOS, sync time, what time is it, brightness up, "
                   "battery status, system status, wifi on/off, restart, shut down. "
                   "Swipe up to enter, down to exit, left for puzzles, right for knowledge.";
        g_x_orb = 0; x_finish_info(); return;
    case XI_HOME_EXIT:      xander_exit(); return;
    case XI_SWAP_SLOT:      swap_arm(); return;
    case XI_SWAP_BACK:      swap_arm_back(); return;
    case XI_SWAP_CANCEL:
        if (!swap_abort("you said cancel")) {
            g_x_last = "Nothing to cancel."; g_x_orb = 0; x_finish_info();
        }
        return;
    case XI_OPEN_PUZZLES:   g_x_console = false; g_x_top = 0; g_x_puz_view = 0; g_x_orb = 1; x_render(); return;
    case XI_OPEN_KNOWLEDGE: g_x_console = false; g_x_top = 2; g_x_kn_view = 0; g_x_kn_cat = ""; g_x_orb = 1; x_render(); return;
    case XI_OPEN_STORIES:   g_x_console = false; g_x_top = 3; g_x_st_view = 0; g_x_orb = 1; x_render(); return;
    case XI_GIVE_PUZZLE:
        x_open_puzzle(x_pick_unsolved((int)(millis() % X_NPUZ)));
        g_x_last = x_say(X_R_GIVE, X_NBANK(X_R_GIVE));
        return;
    case XI_TEACH:
        x_open_article(x_pick_unread((int)(millis() % x_nart())));
        g_x_last = "Read this one.";
        return;
    case XI_WIFI_ON:
        if (g_wifi_toggle) { g_x_last = "WiFi is already on."; g_x_orb = 0; }
        else { g_wifi_toggle = true; g_x_last = "WiFi coming up on the next sync."; g_x_orb = 1; }
        x_finish_info(); return;
    case XI_WIFI_OFF:
        if (!g_wifi_toggle) { g_x_last = "WiFi is already off."; g_x_orb = 0; }
        else { wifi_shutdown(); g_wifi_toggle = false; g_x_last = "WiFi off."; g_x_orb = 1; }
        x_finish_info(); return;
    case XI_BLE_ON:
        if (g_ble_toggle) { g_x_last = "Bluetooth is already on."; g_x_orb = 0; }
        else { wb_request(true); g_ble_toggle = true; g_x_last = "Bluetooth on."; g_x_orb = 1; }
        x_finish_info(); return;
    case XI_BLE_OFF:
        if (!g_ble_toggle) { g_x_last = "Bluetooth is already off."; g_x_orb = 0; }
        else { wb_request(false); g_ble_toggle = false; g_x_last = "Bluetooth off."; g_x_orb = 1; }
        x_finish_info(); return;
    case XI_GPS_ON:   g_x_gps = true;  g_x_last = "GPS marked on (no module wired on this board yet)."; g_x_orb = 1; x_finish_info(); return;
    case XI_GPS_OFF:  g_x_gps = false; g_x_last = "GPS off."; g_x_orb = 1; x_finish_info(); return;
    case XI_BEACON_ON:  g_x_beacon = true;  g_x_last = "Beacon marked on (virtual until hardware is fitted)."; g_x_orb = 1; x_finish_info(); return;
    case XI_BEACON_OFF: g_x_beacon = false; g_x_last = "Beacon off."; g_x_orb = 1; x_finish_info(); return;
    case XI_JOKE:
        g_x_last = xrand(X_R_JOKE, X_NBANK(X_R_JOKE)); g_x_orb = 1; x_finish_info(); return;
    case XI_SHOW_BATTERY: {
        if (g_batt_pct < 0) g_x_last = "I cannot read the battery right now.";
        else { char b[64]; snprintf(b, sizeof(b), "Battery at %d%%%s.", g_batt_pct,
                                    g_charging ? " and charging" : ""); g_x_last = b; }
        g_x_orb = 1; x_finish_info(); return;
    }
    case XI_SHOW_STATUS: {
        char b[128];
        snprintf(b, sizeof(b), "Battery %d%%%s  -  WiFi %s  -  BLE %s",
                 g_batt_pct < 0 ? 0 : g_batt_pct, g_charging ? " (chg)" : "",
                 g_wifi_connected ? "on" : "off", g_ble_toggle ? "on" : "off");
        g_x_last = b; g_x_orb = 1; x_finish_info(); return;
    }
    // ---- v1.1 clock -------------------------------------------------------
    case XI_SYNC_TIME:
    case XI_SYNC_DATE: {
        if (!g_wifi_toggle) {
            g_x_last = "WiFi is off - turn it on first.";
            g_x_orb = 2; x_finish_info(); return;
        }
        // Blocking by design, but never from inside this event: arm the
        // deferred worker one paint from now so "Syncing..." is visible and
        // LVGL is not re-entered from a callback.
        g_x_last = "Syncing over WiFi..."; g_x_orb = 3; x_finish_info();   // orb 3 = busy
        g_x_sync_date = (intent == XI_SYNC_DATE);
        g_x_sync_at   = millis() + 80;
        return;
    }
    case XI_TIME_STATUS: {
        char b[128];
        long oh = (long)(g_tp_gmt / 3600);
        long om = (long)(labs((long)g_tp_gmt % 3600L) / 60);
        snprintf(b, sizeof(b), "Clock %s - %s - UTC%s%ld:%02ld",
                 g_ntp_synced ? "synced" : "not synced",
                 g_time_24h ? "24-hour" : "12-hour",
                 g_tp_gmt < 0 ? "-" : "+", labs(oh), om);
        g_x_last = b; g_x_orb = g_ntp_synced ? 1 : 0; x_finish_info(); return;
    }
    case XI_GET_TIME: {
        struct tm tm;
        if (!getLocalTime(&tm, 5)) { g_x_last = "The clock is not set yet."; g_x_orb = 2; }
        else {
            char b[32];
            strftime(b, sizeof(b), g_time_24h ? "It is %H:%M." : "It is %I:%M %p.", &tm);
            g_x_last = b; g_x_orb = 1;
        }
        x_finish_info(); return;
    }
    case XI_GET_DATE: {
        struct tm tm;
        if (!getLocalTime(&tm, 5)) { g_x_last = "The clock is not set yet."; g_x_orb = 2; }
        else {
            char b[64];
            strftime(b, sizeof(b), "Today is %A %d %B %Y.", &tm);
            g_x_last = b; g_x_orb = 1;
        }
        x_finish_info(); return;
    }
    case XI_GET_DAY: {
        struct tm tm;
        if (!getLocalTime(&tm, 5)) { g_x_last = "The clock is not set yet."; g_x_orb = 2; }
        else {
            char b[48];
            strftime(b, sizeof(b), "It is %A.", &tm);
            g_x_last = b; g_x_orb = 1;
        }
        x_finish_info(); return;
    }
    case XI_OPEN_CLOCK_SETTINGS:
        // Leave through the deferred worker so the Settings screen is built
        // from loop(), not from inside the LVGL event that got us here.
        g_x_goto_settings = true;
        xander_exit();
        return;
    case XI_TIME_12H:
    case XI_TIME_24H: {
        g_time_24h = (intent == XI_TIME_24H);
        g_prefs.begin("dcw", false);
        g_prefs.putBool("t24", g_time_24h);
        g_prefs.end();
        update_face_time();
        g_x_last = g_time_24h ? "Clock set to 24-hour time." : "Clock set to 12-hour time.";
        g_x_orb = 1; x_finish_info(); return;
    }
    // ---- v1.1 display -----------------------------------------------------
    case XI_BRIGHT_UP:
        x_bright_apply((int)g_brightness_target + 30);
        g_x_last = x_bright_msg(g_brightness_target); g_x_orb = 1; x_finish_info(); return;
    case XI_BRIGHT_DOWN:
        x_bright_apply((int)g_brightness_target - 30);
        g_x_last = x_bright_msg(g_brightness_target); g_x_orb = 1; x_finish_info(); return;
    case XI_BRIGHT_MAX:
        x_bright_apply(255);
        g_x_last = "Brightness at maximum."; g_x_orb = 1; x_finish_info(); return;
    case XI_BRIGHT_MIN:
        x_bright_apply(20);
        g_x_last = "Brightness at minimum."; g_x_orb = 1; x_finish_info(); return;
    case XI_BRIGHT_50:
        x_bright_apply(128);
        g_x_last = "Brightness at 50 percent."; g_x_orb = 1; x_finish_info(); return;
    // ---- v1.1 power / system ----------------------------------------------
    case XI_RESTART:
        time_save_now("voice restart");
        g_x_last = "Restarting."; g_x_orb = 1; x_finish_info();
        delay(250);          // no lvgl_pump() here: this is inside an event
        esp_restart();
        return;
    case XI_RESET_ALL:
        x_stats_wipe();
        g_x_last = "Everything is back to the first page.";
        g_x_orb  = 1; g_x_console = false; g_x_top = 0;
        x_render();
        return;
    case XI_SHUTDOWN:
        time_save_now("voice shutdown");
        g_x_last = "Shutting down."; g_x_orb = 1; x_finish_info();
        delay(250);
        WiFi.disconnect(true, true);
        WiFi.mode(WIFI_OFF);
        btStop();
        if (g_has_pmu) g_pmu.shutdown();   // AXP2101 hard power-off (press PWR to boot)
        deep_sleep_now();                  // only reached if the PMU refused
        return;
    case XI_GET_MEMORY: {
        char b[128];
        snprintf(b, sizeof(b), "Heap %u KB free of %u KB. PSRAM %u KB free of %u KB.",
                 (unsigned)(ESP.getFreeHeap() / 1024), (unsigned)(ESP.getHeapSize() / 1024),
                 (unsigned)(ESP.getFreePsram() / 1024), (unsigned)(ESP.getPsramSize() / 1024));
        g_x_last = b; g_x_orb = 1; x_finish_info(); return;
    }
    case XI_GET_FREE_RAM: {
        char b[112];
        snprintf(b, sizeof(b), "%u KB RAM and %u KB PSRAM free.",
                 (unsigned)(ESP.getFreeHeap() / 1024), (unsigned)(ESP.getFreePsram() / 1024));
        g_x_last = b; g_x_orb = 1; x_finish_info(); return;
    }
    case XI_GET_FLASH_STORAGE: {
        const esp_partition_t *p = esp_ota_get_running_partition();
        char b[128];
        snprintf(b, sizeof(b), "Flash %u MB. Firmware %u KB in a %u KB slot.",
                 (unsigned)(ESP.getFlashChipSize() / (1024u * 1024u)),
                 (unsigned)(ESP.getSketchSize() / 1024u),
                 (unsigned)((p ? p->size : 0) / 1024u));
        g_x_last = b; g_x_orb = 1; x_finish_info(); return;
    }
    case XI_GET_SD_STATUS: {
        char b[112];
        if (!g_sd_ok) { g_x_last = "No SD card mounted."; g_x_orb = 2; }
        else {
            uint8_t t = (uint8_t)SD_MMC.cardType();
            snprintf(b, sizeof(b), "SD %s, %u MB, %u MB used.",
                     t == CARD_NONE ? "not present" : "mounted",
                     (unsigned)(SD_MMC.cardSize() / (1024ULL * 1024ULL)),
                     (unsigned)(SD_MMC.usedBytes() / (1024ULL * 1024ULL)));
            g_x_last = b; g_x_orb = 1;
        }
        x_finish_info(); return;
    }
    case XI_GET_FREE_STORAGE: {
        char b[112];
        if (!g_sd_ok) { g_x_last = "No SD card mounted."; g_x_orb = 2; }
        else {
            uint64_t total = SD_MMC.totalBytes();
            uint64_t used  = SD_MMC.usedBytes();
            if (used > total) used = total;
            snprintf(b, sizeof(b), "%u MB free of %u MB on the card.",
                     (unsigned)((total - used) / (1024ULL * 1024ULL)),
                     (unsigned)(total / (1024ULL * 1024ULL)));
            g_x_last = b; g_x_orb = 1;
        }
        x_finish_info(); return;
    }
    case XI_GET_SYSTEM_STATUS: {
        char b[168];
        snprintf(b, sizeof(b), "Battery %d%%%s  WiFi %s  BLE %s  SD %s  Heap %u KB  up %lumin",
                 g_batt_pct < 0 ? 0 : g_batt_pct, g_charging ? " chg" : "",
                 g_wifi_connected ? "on" : "off", g_ble_toggle ? "on" : "off",
                 g_sd_ok ? "ok" : "none",
                 (unsigned)(ESP.getFreeHeap() / 1024),
                 (unsigned long)(millis() / 60000UL));
        g_x_last = b; g_x_orb = 1; x_finish_info(); return;
    }
    default: g_x_last = x_miss_line(); g_x_orb = 2; x_finish_info(); return;
    }
}
static void x_process(String raw) {
    String in = raw; in.toLowerCase(); in.trim();
    g_x_ask = raw; g_x_ask.trim(); if (g_x_ask.length() > 60) g_x_ask.remove(60);
    if (in.length() == 0) { x_sugg_clear(); g_x_last = x_miss_line(); g_x_orb = 2; x_finish_info(); return; }

    String t[12]; int n = x_norm_tokens(in, t, 12);

    // Typing anything while a slot swap is waiting is a "no" (v1.7.1).
    swap_abort("new command");

    // 0) secrets -- typed only.  The spoken vocabulary is fixed by the model in
    //    srmodels.bin, so the console is the one place new words can live.
    if (x_secret(in)) return;

    // 1) A named OS on the card ("open AstroOS", "spotifyos", "go to dual link").
    if (x_try_launch_os(t, n)) return;

    // 2) The fixed v1.1 phrase table.  This runs BEFORE the "what is" knowledge
    //    trigger, otherwise "what is the time" would be answered with "I do not
    //    have that in my library yet".
    int pi = -1;
    if (x_phrase_match(t, n, pi)) { x_do(pi); return; }

    // 3) knowledge-topic triggers
    static const char *trigs[] = { "what is", "what's", "whats", "what are",
                                   "tell me about", "explain", "define", "teach me about" };
    int tp = -1;
    for (unsigned i = 0; i < sizeof(trigs)/sizeof(trigs[0]); i++) {
        int idx = in.indexOf(trigs[i]);
        if (idx >= 0) { tp = idx + (int)strlen(trigs[i]); break; }
    }
    if (tp >= 0) {
        String topic = in.substring(tp); topic.replace("?", " "); topic.trim();
        int a = x_find_article(topic.length() ? topic : in);
        if (a >= 0) { x_open_article(a); g_x_last = "Here is what I have."; return; }
        g_x_last = "I do not have that in my library yet."; g_x_orb = 2; x_finish_info(); return;
    }
    int ti; int ts = x_best_tmpl(t, n, ti);
    int ai; int as = x_find_app_tok(t, n, ai);
    bool launchVerb = x_tok_has(t, n, "launch") || x_tok_has(t, n, "start") ||
                      x_tok_has(t, n, "run") || x_tok_has(t, n, "open");
    if (as > 0 && (as > ts || (launchVerb && as >= ts))) { x_launch_app(ai); return; }
    if (ts >= 1 && ti >= 0) { x_do(kTmpl[ti].intent); return; }
    if (as > 0) { x_launch_app(ai); return; }
    x_sugg_from(in);   // offer the two closest commands instead of a dead end
    g_x_last = x_miss_line(); g_x_orb = 2; x_finish_info();
}

// ---- enter / exit / swipe --------------------------------------------------
static void xander_enter() {
    x_stats_load();
    x_sd_load();                    // v2.6: /WATCH/Xander/know.txt, if the card has one
    g_xander_active = true;
    current_screen  = SCREEN_FACE;   // exit always returns to the watch face
    g_x_top = 1; g_x_console = false; g_x_orb = 0; g_x_voice_show = false; g_x_kb = true;
    g_x_puz_view = 0; g_x_kn_view = 0; g_x_kn_cat = "";
    g_x_thinking = false; g_x_qat = 0; g_x_hist_view = 0; g_x_ask = "";
    g_x_goto_settings = false;   // v1.0.10: a face swipe-up always lands on home
    x_nick_pick();
    g_x_greet    = x_greet_line();   // idle line, shown until the first reply
    g_x_last     = "";
    g_x_greet_ms = millis();
    g_x_echo = "";
    // The real build happens in loop() -> xander_service().  This keeps us out
    // of the LVGL event that may have called us (a Settings card tap) and lets
    // us free the launcher screens before allocating Xander's views.
    g_x_action = XA_ENTER;
    USBSerial.println("[XANDER] enter requested");
}
static void xander_exit() {
    g_xander_active = false;
    g_x_thinking = false; g_x_qat = 0;
    g_x_action = XA_EXIT;            // rebuild launcher + fade to face in loop()
    USBSerial.println("[XANDER] exit requested");
}

// ---- deferred Xander worker (called every loop(), NEVER from an event) ------
static void xander_free_launcher_screens() {
    // Reclaim the LVGL object pool the launcher's heavy screens hold while
    // Xander is on top.  FACE is kept (we return to it) and we never delete the
    // screen that is active right now.
    lv_obj_t *act = lv_scr_act();
    for (int i = 0; i < NUM_SCREENS; i++) {
        if (i == SCREEN_FACE) continue;
        if (screens[i] && screens[i] != act) {
            lv_obj_del(screens[i]);
            screens[i] = nullptr;
        }
    }
}
static void xander_rebuild_launcher_screens() {
    if (!screens[SCREEN_APPS])     build_screen_apps();
    if (!screens[SCREEN_SETTINGS]) build_screen_settings();
    if (!screens[SCREEN_BATTERY])  build_screen_battery();
    if (!screens[SCREEN_FACES])    build_screen_faces();
}
static void xander_service() {
    // Delayed 2nd free pass: frees whatever screen was active at enter time
    // (e.g. Settings) once Xander has become the active screen.
    if (g_x_free_at && millis() >= g_x_free_at) {
        g_x_free_at = 0;
        if (g_xander_active) xander_free_launcher_screens();
    }
    // v1.1 deferred NTP sync (armed by XI_SYNC_TIME / XI_SYNC_DATE).  Runs in
    // loop() context, one paint after the "Syncing..." screen was built, so
    // the ~10 s round-trip cannot re-enter LVGL from an event callback.
    if (g_x_sync_at && millis() >= g_x_sync_at) {
        g_x_sync_at = 0;
        g_ntp_synced     = false;     // honest result, even if it was true before
        g_wifi_connected = false;
        wifi_connect_and_sync();      // connects, NTPs, then drops WiFi again
        lastTouchMs = millis();       // the round-trip can outlast the sleep timer
        if (g_ntp_synced) {
            time_save_now("voice sync");
            g_x_last = g_x_sync_date ? "Date and time synced." : "Time synced.";
            g_x_orb  = 1;
        } else {
            g_x_last = "Sync failed - no network reachable.";
            g_x_orb  = 2;
        }
        if (current_screen == SCREEN_FACE) update_face_time();
        if (g_xander_active) { g_x_action = XA_RENDER; }
    }

    // v2.15: the layer is alive while it is open.  Two things follow: the
    // header strip is refreshed in place (its clock used to be the arrival
    // time), and a deep page holds the panel lit -- a story page takes longer
    // to read than the 10 s idle countdown allows, so it used to go dark
    // mid-sentence.  The hold is bounded, so a page left open still sleeps.
    if (g_xander_active) {
        if (g_x_strip && millis() - g_x_strip_ms >= 1000) {
            g_x_strip_ms = millis();
            x_strip_refresh();
        }
        if (x_depth()) {
            if (!g_x_read_ms) g_x_read_ms = millis();
            if (millis() - g_x_read_ms < X_READ_HOLD_MS) lastTouchMs = millis();
        } else g_x_read_ms = 0;
        if (g_x_top == 1 && !g_x_console && !g_x_last.length() && !g_x_thinking &&
            g_x_greet.length() && millis() - g_x_greet_ms >= 60000UL) {
            g_x_greet_ms = millis();
            g_x_greet    = x_greet_line();
            if (g_x_resp_lbl) lv_label_set_text(g_x_resp_lbl, g_x_greet.c_str());
        }
        // v7.4: a quick ask shows THINKING for 650 ms, then runs its command.
        if (g_x_thinking && g_x_qat && (int32_t)(millis() - g_x_qat) >= 0) {
            g_x_qat = 0; g_x_thinking = false;
            x_do(g_x_qintent);
        }
    }
    if (g_x_action == XA_NONE) return;
    XAction act = g_x_action;
    g_x_action = XA_NONE;

    if (act == XA_ENTER) {
        // Free what we safely can BEFORE building so the pool has headroom.
        xander_free_launcher_screens();
        if (!g_x_scr) g_x_scr = x_new_screen();
        x_orb_anim_stop();
        lv_obj_clean(g_x_scr);
        g_x_resp_lbl = nullptr;
        x_build_into(g_x_scr);
        lv_scr_load_anim(g_x_scr, LV_SCR_LOAD_ANIM_FADE_ON, 160, 0, false);
        g_x_free_at = millis() + 240;   // free the (now-inactive) enter screen next
    } else if (act == XA_RENDER) {
        if (g_xander_active) {
            if (!g_x_scr) g_x_scr = x_new_screen();
            bool was_active = (lv_scr_act() == g_x_scr);
            x_orb_anim_stop();          // the orb it targets is about to be freed
            lv_obj_clean(g_x_scr);      // reference pattern: clear + redraw in place
            g_x_resp_lbl = nullptr;
            x_build_into(g_x_scr);
            if (!was_active)
                lv_scr_load_anim(g_x_scr, LV_SCR_LOAD_ANIM_FADE_ON, 90, 0, false);
        }
    } else if (act == XA_EXIT) {
        // Clear Xander's widgets FIRST (frees the pool), then rebuild the
        // launcher screens and fade back to the face.  g_x_scr is kept (empty)
        // for reuse on the next enter.
        x_orb_anim_stop();
        if (g_x_scr) lv_obj_clean(g_x_scr);
        g_x_resp_lbl = nullptr;
        g_x_ta       = nullptr;
        x_stats_export();               // v2.15: the card copy outlives a flash erase
        xander_rebuild_launcher_screens();
        // v1.1: "open clock settings" lands on Settings; every other exit
        // (swipe down, "return home", help) lands on the clock face as before.
        bool to_settings = g_x_goto_settings;
        g_x_goto_settings = false;
        current_screen = to_settings ? SCREEN_SETTINGS : SCREEN_FACE;
        lastTouchMs = millis();
        lv_scr_load_anim(screens[current_screen], LV_SCR_LOAD_ANIM_FADE_ON, 160, 0, false);
    }
}
static void xander_handle_swipe(SwipeEvent ev) {
    if (!g_xander_active) return;
    if (g_x_console) { if (ev == SWIPE_DOWN) x_back(); return; }
    if (g_x_top == 1) {
        // v7.4: home is the conversation.  Up/Down step through the last five
        // messages.  Down on the newest message (or Up with no older one) keeps
        // the old exit / page behaviour.
        if (ev == SWIPE_UP) {
            if (g_x_hist_view < g_x_hist_n) { g_x_hist_view++; x_render(); }
            return;
        }
        if (ev == SWIPE_DOWN) {
            if (g_x_hist_view > 0) { g_x_hist_view--; x_render(); }
            else xander_exit();
            return;
        }
    } else if (ev == SWIPE_DOWN) { xander_exit(); return; }
    if (ev == SWIPE_LEFT || ev == SWIPE_RIGHT) {
        // first pop any open sub-view before moving the top-level ring
        if (x_back()) return;
        int ni = g_x_top + (ev == SWIPE_LEFT ? -1 : 1);
        if (ni < 0) ni = 0; if (ni > 3) ni = 3;
        if (ni != g_x_top) {
            g_x_top = ni;
            if (ni == 0) g_x_puz_view = 0;
            if (ni == 3) g_x_st_view = 0;
            if (ni == 2) { g_x_kn_view = 0; g_x_kn_cat = ""; }
            g_x_orb = 0; g_x_last = "";
            x_render();
        }
    }
}

// ---- Settings -> Xander subview --------------------------------------------
static lv_obj_t *g_xset_scr = nullptr;
// v1.1.1: the single exit from Xander Settings (back pill/row or right swipe).
static void xset_leave() {
    current_screen = SCREEN_SETTINGS;
    g_xset_scr = nullptr;
    lv_scr_load_anim(screens[SCREEN_SETTINGS], LV_SCR_LOAD_ANIM_FADE_ON,
                     SCREEN_SWITCH_ANIM_MS, 0, true);
}
static void xset_back_cb(lv_event_t *) {
    if (millis() - lastSwipeMs < CLICK_AFTER_SWIPE_MS) return;
    xset_leave();
}
static void xset_voice_cb(lv_event_t *e) {
    if (millis() - lastSwipeMs < CLICK_AFTER_SWIPE_MS) return;
    g_x_voice = lv_obj_has_state(lv_event_get_target(e), LV_STATE_CHECKED); x_settings_save();
}
// Declared here because the Always-On toggle is built long before the
// push-to-talk engine (and its overlay) that these reach into.
static void aon_restart();
static void aon_wake_disarm(bool wait);
static void ptt_flash(const String &msg, uint32_t holdMs = 0);   // 0 = hold scales with the text

static void xset_aon_cb(lv_event_t *e) {
    if (millis() - lastSwipeMs < CLICK_AFTER_SWIPE_MS) return;
    g_x_alwayson = lv_obj_has_state(lv_event_get_target(e), LV_STATE_CHECKED); x_settings_save();
    aon_restart();          // apply immediately, no reboot needed
    ptt_flash(g_x_alwayson ? "Always-on on" : "Always-on off", 1200);
}
static void xset_blim_cb(lv_event_t *e) {
    if (millis() - lastSwipeMs < CLICK_AFTER_SWIPE_MS) return;
    g_x_battlim = lv_dropdown_get_selected(lv_event_get_target(e)); x_settings_save();
}
static void xset_reset_cb(lv_event_t *) {
    if (millis() - lastSwipeMs < CLICK_AFTER_SWIPE_MS) return;
    g_xs_solved = g_xs_correct = g_xs_hints = g_xs_streak = g_xs_best = g_xs_hard = 0;
    x_stats_save();
    show_xander_settings();   // rebuild to reflect zeros
}
// Defined with the push-to-talk module far below; declared here because the
// settings card is built before that code.
static void ptt_mictest();
static void ptt_boot_off();
static void xset_mictest_cb(lv_event_t *e) { (void)e; ptt_mictest(); }

// BOOT-to-talk: on = a press opens the mic (the default), off = the button is
// ignored by voice entirely.  Turning it off mid-window closes the mic rather
// than leaving a session open that no press can end.
static void xset_bootmic_cb(lv_event_t *e) {
    if (millis() - lastSwipeMs < CLICK_AFTER_SWIPE_MS) return;
    g_x_bootmic = lv_obj_has_state(lv_event_get_target(e), LV_STATE_CHECKED);
    x_settings_save();
    if (!g_x_bootmic) ptt_boot_off();
    ptt_flash(g_x_bootmic ? "BOOT to talk on" : "BOOT to talk off", 1200);
}


static void xset_charm_cb(lv_event_t *e) {
    if (millis() - lastSwipeMs < CLICK_AFTER_SWIPE_MS) return;
    g_x_charm = (int)lv_dropdown_get_selected(lv_event_get_target(e));
    x_settings_save();
}
static void xset_theme_cb(lv_event_t *e) {
    if (millis() - lastSwipeMs < CLICK_AFTER_SWIPE_MS) return;
    int v = (int)lv_dropdown_get_selected(lv_event_get_target(e));
    if (v < 0 || v > 2) v = 0;
    g_x_theme = v;
    x_settings_save();
    show_xander_settings();
}
static void xset_wifi_cb(lv_event_t *e) {
    (void)e;
    if (millis() - lastSwipeMs < CLICK_AFTER_SWIPE_MS) return;
    // v1.1.1: put the regular Settings screen back before opening WiFi.
    // WiFi returns to screens[SCREEN_SETTINGS]; the old Xander Setup screen
    // must not stay referenced as current, or Settings swipes would be read
    // as Xander Setup swipes.
    lv_obj_t *old = g_xset_scr;
    g_xset_scr = nullptr;
    current_screen = SCREEN_SETTINGS;
    if (screens[SCREEN_SETTINGS]) lv_scr_load(screens[SCREEN_SETTINGS]);
    if (old) lv_obj_del(old);
    wifi_screen_open(SCREEN_SETTINGS);
}
static void show_xander_settings() {
    x_stats_load();
    g_xset_scr = lv_obj_create(NULL);
    lv_obj_set_style_bg_color(g_xset_scr, lv_color_hex(x_bg()), 0);
    lv_obj_set_style_bg_opa(g_xset_scr, LV_OPA_COVER, 0);
    lv_obj_clear_flag(g_xset_scr, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_t *h1 = lv_label_create(g_xset_scr);
    lv_label_set_text(h1, "Xander");
    lv_obj_set_style_text_color(h1, lv_color_hex(X_PARCHMENT), 0);
    lv_obj_set_style_text_font(h1, &lv_font_montserrat_28, 0);
    lv_obj_align(h1, LV_ALIGN_TOP_LEFT, 24, 22);
    lv_obj_t *h2 = lv_label_create(g_xset_scr);
    lv_label_set_text(h2, "companion settings");
    lv_obj_set_style_text_color(h2, lv_color_hex(X_SMOKE), 0);
    lv_obj_set_style_text_font(h2, &lv_font_montserrat_12, 0);
    lv_obj_align(h2, LV_ALIGN_TOP_LEFT, 24, 58);
    lv_obj_t *list = lv_obj_create(g_xset_scr);
    // v1.1.1: a vertical drag here scrolls the Xander Settings list and stays
    // on this screen (it used to be read as a swipe and leave Xander Settings).
    lv_obj_add_flag(list, LV_OBJ_FLAG_USER_1);
    lv_obj_set_size(list, LCD_WIDTH - 30, LCD_HEIGHT - 100);
    lv_obj_align(list, LV_ALIGN_TOP_MID, 0, 88);
    lv_obj_set_style_bg_opa(list, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(list, 0, 0);
    lv_obj_set_style_pad_all(list, 6, 0);
    lv_obj_set_style_pad_row(list, 10, 0);
    lv_obj_set_style_pad_right(list, 2, 0);
    // v1.1.2: the same brass hairline scrollbar as the other Xander lists.
    lv_obj_set_style_width(list, 3, LV_PART_SCROLLBAR);
    lv_obj_set_style_radius(list, 2, LV_PART_SCROLLBAR);
    lv_obj_set_style_bg_color(list, lv_color_hex(X_COOL), LV_PART_SCROLLBAR);
    lv_obj_set_style_bg_opa(list, LV_OPA_70, LV_PART_SCROLLBAR);
    lv_obj_set_flex_flow(list, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(list, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_START);
    lv_obj_set_scroll_dir(list, LV_DIR_VER);
    lv_obj_set_scrollbar_mode(list, LV_SCROLLBAR_MODE_AUTO);
    // v1.9: a dossier, not a spreadsheet.  g_xs_hints was counted and saved for
    // months without ever being shown; the vault count and the bits are new.
    char sb[160];
    snprintf(sb, sizeof(sb),
             "Vault %d/%d  -  right %ld  -  hints %ld\nbest streak %ld  -  hardest %ld/5  -  bits %ld  -  found %ld",
             x_vault_count(), X_NPUZ, g_xs_correct, g_xs_hints,
             g_xs_best, g_xs_hard, g_xs_bits, g_xs_shen);
    lv_obj_t *stat = lv_label_create(list);
    lv_label_set_text(stat, sb);
    lv_obj_set_style_text_color(stat, lv_color_hex(X_ACCENT), 0);
    lv_obj_set_style_text_font(stat, &lv_font_montserrat_14, 0);
    card_dropdown(list, "Theme", "OG / Image 2 / Image 1",
                  "Ink & Brass (OG)\nMoonlit Blue (Image 2)\nWatchorn Gold (Image 1)", g_x_theme, xset_theme_cb);
    card_action(list, "Test Microphone", "1 s level check, result on serial",
                LV_SYMBOL_AUDIO "  Test", X_ACCENT, xset_mictest_cb);
    card_toggle(list, "BOOT to Talk", "press BOOT to open the mic", g_x_bootmic, xset_bootmic_cb);
    card_toggle(list, "Voice Response", "spoken replies (v1.5)", g_x_voice, xset_voice_cb);
    card_toggle(list, "Always-On Xander", "wake-word listening (v1.5)", g_x_alwayson, xset_aon_cb);
    card_dropdown(list, "Charm", "how much Xander you get",
                  "Dry\nCharming\nFull Xander", g_x_charm, xset_charm_cb);
    card_action(list, "Join a network", "scan, password, sync time",
                LV_SYMBOL_WIFI "  Open", X_ACCENT, xset_wifi_cb);
    card_dropdown(list, "Battery Limit", "pause always-on below",
                  "20%\n30%\n40%\nNever", g_x_battlim, xset_blim_cb);
    card_action(list, "Reset Puzzle Stats", "clears all counters",
                LV_SYMBOL_TRASH "  Reset", X_OXBLOOD, xset_reset_cb);
    card_action(list, "Back", "return to settings",
                LV_SYMBOL_LEFT "  Back", X_ACCENT, xset_back_cb);
    lv_scr_load_anim(g_xset_scr, LV_SCR_LOAD_ANIM_FADE_ON, SCREEN_SWITCH_ANIM_MS, 0, false);
}

// ---- settings-card entry points --------------------------------------------
static void xander_open_home_cb(lv_event_t *) {
    if (millis() - lastSwipeMs < CLICK_AFTER_SWIPE_MS) return;
    xander_enter();
}
static void xander_open_settings_cb(lv_event_t *) {
    if (millis() - lastSwipeMs < CLICK_AFTER_SWIPE_MS) return;
    show_xander_settings();
}
// ============================================================================
//  v1.9  WIFI SCREEN -- scan, password, save to NVS, sync the clock
// ----------------------------------------------------------------------------
//  Until now a network could only come from the SD list or the hardcoded
//  fallback; there was no way to type one in on the watch.  This screen scans,
//  takes the password on the on-screen keyboard, stores the pair in the "net"
//  NVS namespace and syncs the clock.  Every other sync path then uses the
//  saved network first (wifi_connect_and_sync, batt_wifi_reconnect_all).
//
//  Scanning (~2 s) and joining (~12 s) both block, so neither runs inside an
//  LVGL event: a tap arms a deadline and wifi_screen_service(), called from
//  loop(), does the work with the busy line already painted.
// ============================================================================
static lv_obj_t *g_ws_scr      = nullptr;
static lv_obj_t *g_ws_ta       = nullptr;
static int       g_ws_view     = 0;      // 0 list, 1 password, 2 busy, 3 result
static int       g_ws_return   = SCREEN_BATTERY;
static int       g_ws_action   = 0;      // 0 join + save, 1 sync only
static bool      g_ws_passshow = false;
static String    g_ws_pick_ssid;
static String    g_ws_pick_pass;
static String    g_ws_msg;
static uint32_t  g_ws_msg_col  = 0xBBBBBB;
static uint32_t  g_ws_scan_at  = 0;
static uint32_t  g_ws_join_at  = 0;
// v2.13: the WiFi screen is a modal overlay, and the network name is a field
// rather than a caption, so a hidden or out-of-range network can be joined too.
static bool      g_ws_open      = false;
static bool      g_ws_ssid_edit = false;
static lv_obj_t *g_ws_ssid_ta   = nullptr;
static lv_obj_t *g_ws_kb        = nullptr;

#define WS_SCAN_MAX 16
static String g_ws_scan_ssid[WS_SCAN_MAX];
static int    g_ws_scan_rssi[WS_SCAN_MAX];
static int    g_ws_scan_n = 0;

static void wifi_screen_render();

static void wifi_screen_close() {
    if (g_ws_scr) lv_obj_clean(g_ws_scr);
    g_ws_ta      = nullptr;
    g_ws_ssid_ta = nullptr;
    g_ws_kb      = nullptr;
    g_ws_open    = false;
    g_ws_scan_at = 0;                  // cancel queued work so it cannot draw on a closed screen
    g_ws_join_at = 0;
    g_ws_view    = 0;
    int back = g_ws_return;
    if (back < 0 || back >= NUM_SCREENS || !screens[back]) back = SCREEN_FACE;
    current_screen = back;
    lastTouchMs  = millis();
    g_pending_swipe = SWIPE_NONE;
    lv_scr_load_anim(screens[back], LV_SCR_LOAD_ANIM_FADE_ON, SCREEN_SWITCH_ANIM_MS, 0, false);
}
static void wifi_screen_open(int from_screen) {
    g_ws_return  = from_screen;
    g_ws_view    = 0;
    g_ws_msg_col = 0xBBBBBB;
    g_ws_open    = true;
    g_ws_ssid_edit = false;
    lastTouchMs  = millis();
    if (!g_ws_scr) {
        g_ws_scr = lv_obj_create(NULL);
        lv_obj_set_style_bg_color(g_ws_scr, lv_color_hex(theme_bg()), 0);
        lv_obj_set_style_bg_opa(g_ws_scr, LV_OPA_COVER, 0);
        lv_obj_clear_flag(g_ws_scr, LV_OBJ_FLAG_SCROLLABLE);
    }
    wifi_saved_load();
    g_ws_msg = g_ws_n ? "Pick a saved network, or scan for a new one."
                      : "Tap Scan to look for networks.";
    wifi_screen_render();
    lv_scr_load_anim(g_ws_scr, LV_SCR_LOAD_ANIM_FADE_ON, SCREEN_SWITCH_ANIM_MS, 0, false);
}
static void wifi_back_cb(lv_event_t *) {
    if (millis() - lastSwipeMs < CLICK_AFTER_SWIPE_MS) return;
    if (g_ws_view == 1) { g_ws_view = 0; g_ws_msg = ""; wifi_screen_render(); return; }
    wifi_screen_close();
}
// "Back to Clock": leave the WiFi screen for the clock face, wherever it was
// opened from (Battery button, Settings list, or the Xander command).
static void wifi_clock_cb(lv_event_t *) {
    if (millis() - lastSwipeMs < CLICK_AFTER_SWIPE_MS) return;
    g_ws_return = SCREEN_FACE;
    wifi_screen_close();
}
static void wifi_scan_cb(lv_event_t *) {
    if (millis() - lastSwipeMs < CLICK_AFTER_SWIPE_MS) return;
    if (g_ws_scan_at || g_ws_join_at) return;
    g_ws_view    = 2;
    g_ws_scan_n  = 0;                  // drop the previous scan's rows
    g_ws_msg     = "Scanning for networks...";
    g_ws_msg_col = 0xBBBBBB;
    wifi_screen_render();
    g_ws_scan_at = millis() + 150;
}
static void wifi_pick_cb(lv_event_t *e) {
    int i = (int)(intptr_t)lv_event_get_user_data(e);
    if (i < 0 || i >= g_ws_scan_n) return;
    wifi_saved_load();
    g_ws_pick_ssid = g_ws_scan_ssid[i];
    g_ws_pick_pass = "";
    for (int k = 0; k < g_ws_n; k++)
        if (g_ws_ssid[k] == g_ws_pick_ssid) g_ws_pick_pass = g_ws_pass[k];
    g_ws_view      = 1;
    g_ws_passshow  = false;
    g_ws_ssid_edit = false;
    g_ws_msg       = g_ws_pick_pass.length() ? "Saved password - connect or change it." : "";
    g_ws_msg_col  = 0xBBBBBB;
    wifi_screen_render();
}
static void wifi_saved_cb(lv_event_t *e) {
    int i = (int)(intptr_t)lv_event_get_user_data(e);
    wifi_saved_load();
    if (i < 0 || i >= g_ws_n) return;
    g_ws_pick_ssid = g_ws_ssid[i];
    g_ws_pick_pass = g_ws_pass[i];
    g_ws_action    = 0;
    g_ws_view      = 2;
    g_ws_msg       = String("Connecting to ") + g_ws_pick_ssid + "...";
    g_ws_msg_col   = 0xBBBBBB;
    wifi_screen_render();
    g_ws_join_at = millis() + 150;
}
static void wifi_forget_cb(lv_event_t *e) {
    wifi_saved_erase((int)(intptr_t)lv_event_get_user_data(e));
    g_ws_view    = 0;
    g_ws_msg     = "Forgotten.";
    g_ws_msg_col = 0xFFB300;
    wifi_screen_render();
}
static void wifi_join_cb(lv_event_t *) {
    if (millis() - lastSwipeMs < CLICK_AFTER_SWIPE_MS) return;
    if (g_ws_join_at) return;
    if (g_ws_ssid_ta) {
        g_ws_pick_ssid = lv_textarea_get_text(g_ws_ssid_ta);
        g_ws_pick_ssid.trim();
    }
    if (g_ws_ta) g_ws_pick_pass = lv_textarea_get_text(g_ws_ta);
    if (!g_ws_pick_ssid.length()) return;
    g_ws_action  = 0;
    g_ws_view    = 2;
    g_ws_msg     = String("Connecting to ") + g_ws_pick_ssid + "...";
    g_ws_msg_col = 0xBBBBBB;
    wifi_screen_render();
    g_ws_join_at = millis() + 150;
}
static void wifi_sync_cb(lv_event_t *) {
    if (millis() - lastSwipeMs < CLICK_AFTER_SWIPE_MS) return;
    if (g_ws_join_at) return;
    g_ws_action  = 1;
    g_ws_view    = 2;
    g_ws_msg     = "Syncing: trying every known network...";
    g_ws_msg_col = 0xBBBBBB;
    wifi_screen_render();
    g_ws_join_at = millis() + 150;
}
static void wifi_pass_toggle_cb(lv_event_t *) {
    g_ws_passshow = !g_ws_passshow;
    if (g_ws_ta) lv_textarea_set_password_mode(g_ws_ta, !g_ws_passshow);
}

// Runs from loop(), never from a tap: scanNetworks() and the join wait both
// block for seconds and would freeze the frame mid-animation.
static void wifi_screen_service() {
    if (g_ws_scan_at && (int32_t)(millis() - g_ws_scan_at) >= 0) {
        g_ws_scan_at = 0;
        WiFi.mode(WIFI_STA);
        WiFi.disconnect(false, false);
        delay(60);             // the radio needs a beat after the last WIFI_OFF
        WiFi.scanDelete();     // never mix one scan's rows with another's
        int raw = WiFi.scanNetworks();
        // -2 means "a scan is already running" (the 12 h resync or the battery
        // button) and -1 means the driver refused.  Neither is "no networks",
        // and reporting them as an empty list is what made this screen look
        // dead.  Wait for the other scan to finish and ask once more.
        if (raw < 0) { delay(500); raw = WiFi.scanNetworks(); }
        USBSerial.printf("[wifi] scan returned %d\n", raw);
        if (raw < 0) {
            g_ws_scan_n  = 0;
            g_ws_view    = 0;
            g_ws_msg     = "Radio busy - tap Scan again.";
            g_ws_msg_col = 0xFFB300;
            lastTouchMs  = millis();
            wifi_screen_render();
            return;
        }
        // v2.1: collapse duplicates (every mesh node advertises the same SSID),
        // drop hidden ones with no name, keep the strongest copy, strongest
        // first -- so the list is the actual networks in range rather than the
        // first twelve rows the driver happened to return.
        int found = 0;
        for (int i = 0; i < raw; i++) {
            String ss = WiFi.SSID(i);
            ss.trim();
            if (!ss.length()) {                      // hidden AP: nothing to tap
                USBSerial.printf("[wifi]   %d: <hidden> %d dBm\n", i, WiFi.RSSI(i));
                continue;
            }
            const int r = WiFi.RSSI(i);
            USBSerial.printf("[wifi]   %d: \"%s\" %d dBm\n", i, ss.c_str(), r);
            int at = -1;
            for (int k = 0; k < found; k++)
                if (g_ws_scan_ssid[k] == ss) { at = k; break; }
            if (at >= 0) {
                if (r > g_ws_scan_rssi[at]) g_ws_scan_rssi[at] = r;
                continue;
            }
            if (found >= WS_SCAN_MAX) continue;
            int pos = found;
            while (pos > 0 && g_ws_scan_rssi[pos - 1] < r) {
                g_ws_scan_ssid[pos] = g_ws_scan_ssid[pos - 1];
                g_ws_scan_rssi[pos] = g_ws_scan_rssi[pos - 1];
                pos--;
            }
            g_ws_scan_ssid[pos] = ss;
            g_ws_scan_rssi[pos] = r;
            found++;
        }
        g_ws_scan_n = found;
        WiFi.scanDelete();
        g_ws_view = 0;
        if (g_ws_scan_n) {
            char m[48];
            snprintf(m, sizeof(m), "%d found - tap one to connect", g_ws_scan_n);
            g_ws_msg     = m;
            g_ws_msg_col = 0x00FF80;
        } else {
            g_ws_msg     = "No networks found. Try again near the router.";
            g_ws_msg_col = 0xFFB300;
        }
        lastTouchMs = millis();
        wifi_screen_render();
        return;
    }
    if (g_ws_join_at && (int32_t)(millis() - g_ws_join_at) >= 0) {
        g_ws_join_at = 0;
        bool ok = false;
        String got = g_ws_pick_ssid;
        if (g_ws_action == 0) {
            ok = wifi_join(g_ws_pick_ssid.c_str(), g_ws_pick_pass.c_str(), 12000);
            if (ok) {
                String real = WiFi.SSID();
                if (real.length()) got = real;
                wifi_saved_put(got, g_ws_pick_pass);
                g_wifi_toggle = true;      // the 12 h resync can use it now
            }
        } else {
            // v2.1: walk saved -> config.txt -> hardcoded, showing which one the
            // radio is on right now instead of silently retrying the newest
            // saved entry and calling that "sync".
            String cs[WIFI_CAND_MAX], cp[WIFI_CAND_MAX];
            const int nc = wifi_candidates(cs, cp, WIFI_CAND_MAX);
            for (int i = 0; i < nc && !ok; i++) {
                g_ws_msg     = String("Trying ") + (i + 1) + "/" + nc + ": " + cs[i] + "...";
                g_ws_msg_col = 0xBBBBBB;
                wifi_screen_render();
                ok = wifi_join(cs[i].c_str(), cp[i].c_str(), 8000);
                if (ok) got = cs[i];
                if (ok && WiFi.SSID().length()) got = WiFi.SSID();
            }
        }
        if (ok) {
            ntp_sync_now();
            g_ws_msg = g_ntp_synced
                     ? String("Connected: ") + got + "  - clock synced."
                     : String("Connected: ") + got + "  - NTP failed.";
            g_ws_msg_col = g_ntp_synced ? 0x00FF80 : 0xFFB300;
        } else {
            g_ws_msg     = String("Could not join ") + got + ". Check the password.";
            g_ws_msg_col = 0xFF4040;
        }
        // The clock was the point; don't leave the radio running for it.
        WiFi.disconnect(false, false);
        WiFi.mode(WIFI_OFF);
        g_wifi_connected = false;
#if POWER_SAVE
        g_last_sync_ms = millis();
#endif
        g_ws_view   = 3;
        lastTouchMs = millis();
        wifi_screen_render();
        return;
    }
}

// v2.9: the hardcoded network is a real entry in the list, not a hidden
// fallback.  Tapping it opens the password page pre-filled with the built-in
// password, so it can be corrected on the watch and saved to NVS like any
// other -- which is what makes it stick for next time.
static void wifi_hc_pick_cb(lv_event_t *) {
    if (millis() - lastSwipeMs < CLICK_AFTER_SWIPE_MS) return;
    g_ws_pick_ssid = HC_WIFI_SSID;
    g_ws_pick_pass = HC_WIFI_PASS;
    g_ws_passshow  = false;
    g_ws_ssid_edit = false;
    g_ws_view      = 1;               // password page
    g_ws_msg       = "Built-in network - password is pre-filled.";
    g_ws_msg_col   = 0xBBBBBB;
    wifi_screen_render();
}

// v2.13: a network that the scan cannot see -- hidden SSID, 5 GHz-only AP,
// out of range right now -- is still joinable: the name is typed on the same
// page as the password instead of being a caption you cannot change.
static void wifi_other_cb(lv_event_t *) {
    if (millis() - lastSwipeMs < CLICK_AFTER_SWIPE_MS) return;
    g_ws_pick_ssid = "";
    g_ws_pick_pass = "";
    g_ws_passshow  = false;
    g_ws_ssid_edit = true;
    g_ws_view      = 1;
    g_ws_msg       = "Type the network name, then its password.";
    g_ws_msg_col   = 0xBBBBBB;
    wifi_screen_render();
}
// The keyboard drives one textarea at a time; tapping the password field moves
// it there, so the name and the password can both be typed on this page.
static void wifi_pass_focus_cb(lv_event_t *) {
    if (g_ws_kb && g_ws_ta) lv_keyboard_set_textarea(g_ws_kb, g_ws_ta);
}

static void wifi_screen_render() {
    if (!g_ws_scr) return;
    lv_obj_clean(g_ws_scr);
    g_ws_ta      = nullptr;
    g_ws_ssid_ta = nullptr;
    g_ws_kb      = nullptr;

    lv_obj_t *bk = lv_btn_create(g_ws_scr);
    lv_obj_remove_style_all(bk);
    lv_obj_clear_flag(bk, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_size(bk, 46, 40);
    lv_obj_align(bk, LV_ALIGN_TOP_LEFT, 8, 8);
    lv_obj_set_style_bg_opa(bk, LV_OPA_TRANSP, 0);
    lv_obj_t *bl = lv_label_create(bk);
    lv_label_set_text(bl, LV_SYMBOL_LEFT);
    lv_obj_set_style_text_color(bl, lv_color_hex(X_ACCENT), 0);
    lv_obj_set_style_text_font(bl, &lv_font_montserrat_16, 0);
    lv_obj_center(bl);
    lv_obj_add_event_cb(bk, wifi_back_cb, LV_EVENT_CLICKED, NULL);

    lv_obj_t *t = lv_label_create(g_ws_scr);
    lv_label_set_text(t, "WIFI");
    lv_obj_set_style_text_color(t, lv_color_hex(X_ACCENT), 0);
    lv_obj_set_style_text_font(t, &lv_font_montserrat_20, 0);
    lv_obj_set_style_text_letter_space(t, 2, 0);
    lv_obj_align(t, LV_ALIGN_TOP_MID, 0, 14);

    lv_obj_t *rule = lv_obj_create(g_ws_scr);
    lv_obj_remove_style_all(rule);
    lv_obj_clear_flag(rule, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_size(rule, 76, 2);
    lv_obj_set_style_bg_color(rule, lv_color_hex(X_ACCENT), 0);
    lv_obj_set_style_bg_opa(rule, 200, 0);
    lv_obj_set_style_radius(rule, 1, 0);
    lv_obj_align(rule, LV_ALIGN_TOP_MID, 0, 38);

    lv_obj_t *msg = x_wraplbl(g_ws_scr, g_ws_msg.length() ? g_ws_msg.c_str() : "",
                              LCD_WIDTH - 60, g_ws_msg_col, &lv_font_montserrat_12);
    lv_obj_set_style_text_align(msg, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_align(msg, LV_ALIGN_TOP_MID, 0, 46);

    if (g_ws_view == 1) {
        if (g_ws_ssid_edit) {
            g_ws_ssid_ta = lv_textarea_create(g_ws_scr);
            lv_textarea_set_one_line(g_ws_ssid_ta, true);
            lv_textarea_set_placeholder_text(g_ws_ssid_ta, "network name");
            lv_textarea_set_text(g_ws_ssid_ta, g_ws_pick_ssid.c_str());
            lv_obj_set_width(g_ws_ssid_ta, LCD_WIDTH - 40);
            lv_obj_set_style_text_font(g_ws_ssid_ta, &lv_font_montserrat_16, 0);
            lv_obj_align(g_ws_ssid_ta, LV_ALIGN_TOP_LEFT, 20, 74);
        } else {
            char sl[80];
            snprintf(sl, sizeof(sl), "Network: %s", g_ws_pick_ssid.c_str());
            lv_obj_t *nl = lv_label_create(g_ws_scr);
            lv_label_set_text(nl, sl);
            lv_obj_set_style_text_color(nl, lv_color_hex(0xFFFFFF), 0);
            lv_obj_set_style_text_font(nl, &lv_font_montserrat_16, 0);
            lv_obj_set_style_text_letter_space(nl, 1, 0);
            lv_obj_align(nl, LV_ALIGN_TOP_LEFT, 20, 78);
        }

        g_ws_ta = lv_textarea_create(g_ws_scr);
        lv_textarea_set_one_line(g_ws_ta, true);
        lv_textarea_set_password_mode(g_ws_ta, !g_ws_passshow);
        lv_textarea_set_placeholder_text(g_ws_ta, "password");
        lv_textarea_set_text(g_ws_ta, g_ws_pick_pass.c_str());
        lv_obj_set_width(g_ws_ta, LCD_WIDTH - 40);
        lv_obj_set_style_text_font(g_ws_ta, &lv_font_montserrat_16, 0);
        lv_obj_align(g_ws_ta, LV_ALIGN_TOP_LEFT, 20, g_ws_ssid_edit ? 132 : 108);
        lv_obj_add_event_cb(g_ws_ta, wifi_pass_focus_cb, LV_EVENT_CLICKED, NULL);

        lv_obj_t *bar = lv_obj_create(g_ws_scr);
        lv_obj_remove_style_all(bar);
        lv_obj_clear_flag(bar, LV_OBJ_FLAG_SCROLLABLE);
        lv_obj_set_size(bar, LCD_WIDTH - 20, 50);
        lv_obj_align(bar, LV_ALIGN_TOP_MID, 0, g_ws_ssid_edit ? 194 : 170);
        lv_obj_set_flex_flow(bar, LV_FLEX_FLOW_ROW);
        lv_obj_set_style_pad_column(bar, 8, 0);
        x_cbtn(bar, g_ws_passshow ? "Hide" : "Show", 96, theme_accent(), wifi_pass_toggle_cb, 0);
        x_cbtn(bar, LV_SYMBOL_WIFI "  Connect", 178, X_ACCENT, wifi_join_cb, 0);

        // Back to the clock face without leaving the password page first.
        lv_obj_t *cbk = x_cbtn(g_ws_scr, LV_SYMBOL_LEFT "  Back to Clock", LCD_WIDTH - 40,
                               X_ACCENT, wifi_clock_cb, 0);
        lv_obj_align(cbk, LV_ALIGN_TOP_MID, 0, g_ws_ssid_edit ? 248 : 226);

        lv_obj_t *kb = lv_keyboard_create(g_ws_scr);
        lv_obj_set_size(kb, LCD_WIDTH, 196);
        lv_obj_align(kb, LV_ALIGN_BOTTOM_MID, 0, 0);
        lv_keyboard_set_mode(kb, LV_KEYBOARD_MODE_TEXT_LOWER);
        g_ws_kb = kb;
        lv_keyboard_set_textarea(kb, (g_ws_ssid_edit && g_ws_ssid_ta) ? g_ws_ssid_ta : g_ws_ta);
        return;
    }

    // 76 clears a two-line message; 204 leaves the Back to Clock button and
    // the Scan/Sync bar their 50 px each.
    lv_obj_t *list = x_list_in(g_ws_scr, 76, LCD_HEIGHT - 204);
    if (g_ws_view == 2) {
        x_group_hdr(list, "WORKING");
        x_wraplbl(list, "Hold still - the radio is busy.",
                  LCD_WIDTH - 54, 0x888888, &lv_font_montserrat_14);
    } else {
        // FOUND first: after a scan that is what the user is looking for, and
        // it used to sit under the saved rows where the list's own scroll
        // position could leave it entirely off-screen -- the "it only shows how
        // many there are" symptom.
        if (g_ws_scan_n) {
            x_group_hdr(list, "FOUND");
            for (int i = 0; i < g_ws_scan_n; i++) {
                char lbl[96];
                int pct = (g_ws_scan_rssi[i] <= -100) ? 0
                        : (g_ws_scan_rssi[i] >= -50) ? 100
                        : 2 * (g_ws_scan_rssi[i] + 100);
                bool known = false;
                for (int k = 0; k < g_ws_n; k++)
                    if (g_ws_ssid[k] == g_ws_scan_ssid[i]) { known = true; break; }
                snprintf(lbl, sizeof(lbl), "%s  %d%%%s", g_ws_scan_ssid[i].c_str(), pct,
                         known ? "  (saved)" : "");
                x_row_btn(list, lbl, known ? X_ACCENT : theme_primary(),
                          wifi_pick_cb, (intptr_t)i);
            }
        }
        {
            x_group_hdr(list, "BUILT-IN");
            char hcl[96];
            snprintf(hcl, sizeof(hcl), "%s  (hardcoded)", HC_WIFI_SSID);
            x_row_btn(list, hcl, theme_primary(), wifi_hc_pick_cb, (intptr_t)0);
        }
        {
            x_group_hdr(list, "OTHER");
            x_row_btn(list, "Type a network name", theme_primary(), wifi_other_cb, 0);
        }
        if (g_ws_n) {
            x_group_hdr(list, "SAVED");
            for (int i = 0; i < g_ws_n; i++) {
                lv_obj_t *row = lv_obj_create(list);
                lv_obj_remove_style_all(row);
                lv_obj_clear_flag(row, LV_OBJ_FLAG_SCROLLABLE);
                lv_obj_set_width(row, LV_PCT(100));
                lv_obj_set_height(row, 52);
                lv_obj_set_flex_flow(row, LV_FLEX_FLOW_ROW);
                lv_obj_set_style_pad_column(row, 6, 0);
                lv_obj_t *b = x_row_btn(row, g_ws_ssid[i].c_str(), X_ACCENT,
                                        wifi_saved_cb, (intptr_t)i);
                lv_obj_set_width(b, LCD_WIDTH - 118);
                x_cbtn(row, LV_SYMBOL_CLOSE, 48, theme_danger(), wifi_forget_cb, (intptr_t)i);
            }
        }
        if (!g_ws_n && !g_ws_scan_n)
            x_wraplbl(list, "Nothing saved yet. Scan, then type the password.",
                      LCD_WIDTH - 54, 0x777777, &lv_font_montserrat_14);
        lv_obj_update_layout(list);
        lv_obj_scroll_to_y(list, 0, LV_ANIM_OFF);
    }

    lv_obj_t *bar = lv_obj_create(g_ws_scr);
    lv_obj_remove_style_all(bar);
    lv_obj_clear_flag(bar, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_size(bar, LCD_WIDTH - 20, 50);
    lv_obj_align(bar, LV_ALIGN_BOTTOM_MID, 0, -14);
    lv_obj_set_flex_flow(bar, LV_FLEX_FLOW_ROW);
    lv_obj_set_style_pad_column(bar, 8, 0);
    x_cbtn(bar, LV_SYMBOL_WIFI "  Scan", (LCD_WIDTH - 46) / 2, X_ACCENT, wifi_scan_cb, 0);
    x_cbtn(bar, LV_SYMBOL_REFRESH "  Sync time", (LCD_WIDTH - 46) / 2, theme_primary(), wifi_sync_cb, 0);

    // Full-width thumb button above Scan/Sync time: closes WiFi and shows the clock face.
    lv_obj_t *cbk = x_cbtn(g_ws_scr, LV_SYMBOL_LEFT "  Back to Clock", LCD_WIDTH - 20,
                           X_ACCENT, wifi_clock_cb, 0);
    lv_obj_align(cbk, LV_ALIGN_BOTTOM_MID, 0, -74);
}
// ############################################################################
// #                        END XANDER v1.0 MODULE                            #
// ############################################################################

// ============================================================================
//  v1.2  PUSH-TO-TALK VOICE
//  ----------------------------------------------------------------------------
//  PRESS BOOT (GPIO0) anywhere in the launcher to start listening.  ONE press,
//  no second press:
//      press  -> the mic opens, ESP_SR MultiNet listens in COMMAND mode
//      match  -> the phrase runs (launch OS / system intent) on its own, after
//                a short "HEARD: ..." flash so a wrong match is visible
//      6 s    -> the window closes and whatever was heard runs; a press that
//                heard nothing simply ends
//
//  The button IS the wake word, so "Xander" is not required and is not in the
//  phrase list.
//
//  Not hold-to-talk: you can lower your arm and keep talking, and the window is
//  timed rather than gated on the button staying down.  A second press during
//  the window still ends it early and runs the match, so the wait is optional.
//
//  Why it is shaped this way:
//   * ESP_SR calls onEvent() FROM ITS OWN TASK.  The handler only records the
//     id; teardown, UI and launching all happen in loop() -- no LVGL from a
//     foreign task, and no I2S.end() while a feed task is still reading.
//   * No 'model' partition -> the feature disables itself with one clear log
//     line and every other launcher path behaves exactly as before.
//   * The listener never coexists with another I2S user (the launcher has none).
// ============================================================================
#define PTT_PIN            0      // onboard BOOT, active LOW
#define PTT_DEBOUNCE_MS    25

// ============================================================================
//  MICROPHONE -- read this before touching the pin numbers
// ============================================================================
//  This board has NO raw I2S microphone.  The 2.06 uses an ES7210 ADC with two
//  digital mics feeding it, and an ES8311 for playback; both codecs sit on the
//  SAME I2S clocks (the ESP32-S3 is master and must generate MCLK):
//
//      BCLK 41   LRCK/WS 45   MCLK 16   codec -> ESP32 (DIN) 42
//
//  Those numbers are not guesses: they are BSP_I2S_SCLK / LCLK / MCLK / DSIN in
//  the vendor's own board support package for this exact panel
//  (waveshare/esp32_s3_touch_amoled_2_06).  Pin 40 is the ESP32 -> codec data
//  line and is not used here because the launcher does not play audio.
//
//  A raw-mic setup on any other pins reads nothing at all: the ESP32 happily
//  clocks an idle bus and every sample is 0 -> "-99 dBFS, peak 0".  That was
//  the v7.0 behaviour (it looked for an INMP441 on 17/18/16).
//
//  The ES7210 also has to be woken over I2C before it puts anything on SDOUT.
//  Reset defaults leave its ADC powered down, so without es7210_start() the
//  data line stays silent no matter which pins are used.  The sequence below is
//  the vendor's (esp_codec_dev es7210_open + es7210_enable) in slave mode, MIC1 +
//  MIC2 enabled, 16-bit, plain I2S -- i.e. left slot = MIC1, right = MIC2, which
//  is why a mono-left read gets a single clean mic.
// ============================================================================
#define PTT_I2S_BCLK_PIN   41     // shared with the ES8311
#define PTT_I2S_WS_PIN     45     // LRCK
#define PTT_I2S_DIN_PIN    42     // ES7210 SDOUT -> ESP32
#define PTT_I2S_MCLK_PIN   16     // ESP32 -> both codecs, 256 * fs
#define ES7210_GAIN_CODE   10     // 0..14 = 0..37.5 dB in 3 dB steps; 10 = 30 dB

static uint8_t g_micAddr  = 0;      // 7-bit address that answered, 0 = none
static bool    g_micReady = false;  // registers written, ADC running

static bool mic_i2c_probe(uint8_t a) {
    Wire.beginTransmission(a);
    return Wire.endTransmission() == 0;
}

static bool es7210_write(uint8_t reg, uint8_t val) {
    Wire.beginTransmission(g_micAddr);
    Wire.write(reg);
    Wire.write(val);
    return Wire.endTransmission() == 0;
}

static bool es7210_update(uint8_t reg, uint8_t mask, uint8_t val) {
    Wire.beginTransmission(g_micAddr);
    Wire.write(reg);
    if (Wire.endTransmission(false) != 0) return false;
    if (Wire.requestFrom((int)g_micAddr, 1) != 1) return false;
    uint8_t regv = Wire.read();
    return es7210_write(reg, (uint8_t)((regv & ~mask) | (mask & val)));
}

// One register script that leaves the ES7210 capturing.  Call only while the
// I2S clocks are already running: the chip is a slave, and its power-up state
// machine needs MCLK/BCLK/LRCK to finish starting.  It is re-run on every bus
// open (button, always-on, mic test) because closing I2S stops MCLK, and a
// slave codec whose clocks vanish does not necessarily come back on its own.
static bool es7210_start() {

    // AD1/AD0 strap the address; this board leaves them at 00 (= 0x40), but a
    // wrong address is indistinguishable from a dead codec, so probe first.
    if (!g_micAddr) {
        for (uint8_t a = 0x40; a <= 0x43; a++)
            if (mic_i2c_probe(a)) { g_micAddr = a; break; }
    }
    if (!g_micAddr) {
        USBSerial.println("[mic] no ES7210 on I2C 0x40..0x43 - the mic cannot work");
        return false;
    }

    bool ok = true;
    ok &= es7210_write(0x00, 0xff);              // reset
    ok &= es7210_write(0x00, 0x41);
    ok &= es7210_write(0x01, 0x3f);              // all ADC clocks off for now
    ok &= es7210_write(0x09, 0x30);              // power-on state timing
    ok &= es7210_write(0x0A, 0x30);
    ok &= es7210_write(0x23, 0x2a);              // HPF "quick setup"
    ok &= es7210_write(0x22, 0x0a);
    ok &= es7210_write(0x20, 0x0a);
    ok &= es7210_write(0x21, 0x2a);
    ok &= es7210_update(0x08, 0x01, 0x00);       // slave: clocks come from the S3
    ok &= es7210_write(0x40, 0x43);              // analog power, VDDA 3.3 V
    ok &= es7210_write(0x41, 0x70);              // MIC bias 2.87 V
    ok &= es7210_write(0x42, 0x70);
    ok &= es7210_write(0x07, 0x20);              // OSR
    ok &= es7210_write(0x02, 0xc1);              // ADC clock, clear state

    // MIC1 + MIC2 (two mics => plain I2S, not TDM: TDM only kicks in at 3+).
    for (uint8_t r = 0x43; r <= 0x46; r++) ok &= es7210_update(r, 0x10, 0x00);
    ok &= es7210_write(0x4B, 0xff);
    ok &= es7210_write(0x4C, 0xff);
    ok &= es7210_update(0x01, 0x0b, 0x00);       // enable the MIC1/MIC2 ADC clock
    ok &= es7210_write(0x4B, 0x00);              // MIC bias + PGA for 1/2
    ok &= es7210_update(0x43, 0x10, 0x10);       // MIC1 PGA on
    ok &= es7210_update(0x44, 0x10, 0x10);       // MIC2 PGA on
    ok &= es7210_write(0x12, 0x00);              // SDOUT: 2-slot I2S, not TDM
    ok &= es7210_update(0x43, 0x0f, ES7210_GAIN_CODE);
    ok &= es7210_update(0x44, 0x0f, ES7210_GAIN_CODE);

    // Bring the ADC out of power-down.
    ok &= es7210_write(0x01, 0x34);              // 0x3f with the clock bits cleared
    ok &= es7210_write(0x06, 0x00);
    ok &= es7210_write(0x40, 0x43);
    ok &= es7210_write(0x47, 0x08);
    ok &= es7210_write(0x48, 0x08);
    ok &= es7210_write(0x49, 0x08);
    ok &= es7210_write(0x4A, 0x08);
    ok &= es7210_write(0x40, 0x43);
    ok &= es7210_write(0x00, 0x71);
    ok &= es7210_write(0x00, 0x41);

    // 16-bit samples, Philips I2S framing.
    ok &= es7210_update(0x11, 0xe0, 0x60);
    ok &= es7210_update(0x11, 0x03, 0x00);

    if (!ok) {
        USBSerial.printf("[mic] ES7210 at 0x%02X did not accept its registers\n", g_micAddr);
        return false;
    }
    g_micReady = true;
    USBSerial.printf("[mic] ES7210 at 0x%02X running: 16 kHz, 16-bit, MIC1 left / MIC2 right, gain %d dB\n",
                     g_micAddr, ES7210_GAIN_CODE * 3);
    return true;
}

// Boot-time presence check.  Answers the only question that matters when the
// level reads -99: is the codec there at all, and at which address?
static void mic_probe_report() {
    uint8_t found = 0;
    for (uint8_t a = 0x40; a <= 0x43; a++)
        if (mic_i2c_probe(a)) { found = a; break; }
    const bool es8311 = mic_i2c_probe(0x18) || mic_i2c_probe(0x19);
    USBSerial.printf("[mic] i2c probe: ES7210 %s, ES8311 %s\n",
                     found ? "found" : "** MISSING **",
                     es8311 ? "found" : "** MISSING **");
    if (found) g_micAddr = found;
}
// One press = one window.  The phrase that matched runs automatically when the
// window closes -- there is no second press to remember.
//
// MultiNet closes its own window first: esp32-hal-sr.c creates it with a fixed
// 5760 ms (multinet->create(mn_name, 5760)) and reports SR_EVENT_TIMEOUT, which
// ptt_service() treats as the end of the session.  So the real window is 5.76 s
// and PTT_MAX_SESSION_MS is only the backstop for the case where the engine
// never reaches a verdict at all (dead mic, stalled feed): without it the mic
// would stay open and drain the battery.
#define PTT_MAX_SESSION_MS 6000
#define PTT_RUN_DELAY_MS   700    // show "HEARD: ..." this long, then run it

// PTT_WAKE is the always-on gate.  It lives in the same phrase table as every
// other command, so one ESP_SR engine covers both button push-to-talk and the
// hands-free path -- there is no second sketch and no second model.
enum PttKind : uint8_t { PTT_APP = 0, PTT_INTENT = 1, PTT_WAKE = 2 };

struct PttCmd {
    const char *phrase;   // what MultiNet is trained to hear
    uint8_t     kind;     // PTT_APP | PTT_INTENT
    int16_t     arg;      // XI_* for PTT_INTENT
    const char *bin;      // .bin base name for PTT_APP
};

// Keep the phrases SHORT and DISTINCT: MultiNet spots whole phrases, so
// "astro" and "spotify" overlap far less than "open astro o s" would, and a
// button-gated session has no wake word to strip first.
static const PttCmd kPtt[] = {
    // ---- wake gate for always-on (settings > Always-On Xander) -----------
    { "xander",              PTT_WAKE, 0, nullptr       },
    // ---- the ten OS .bin files -------------------------------------------
    { "astro",               PTT_APP, 0, "AstroOS"    },
    { "spotify",             PTT_APP, 0, "SpotifyOS"  },
    // v2.13g: the two apps that had no spoken name.  "music" is what people
    // actually say for SpotifyOS, and the coffee app is Coffeelings.bin -- the
    // typed console already resolves both spellings, this is the voice door.
    { "music",               PTT_APP, 0, "SpotifyOS"  },
    { "coffee",              PTT_APP, 0, "Coffeelings" },
    { "taekwondo",           PTT_APP, 0, "TKDOS"      },
    { "sport",               PTT_APP, 0, "SportOS"    },
    { "game",                PTT_APP, 0, "GameOS"     },
    { "explore",             PTT_APP, 0, "ExplorerOS" },
    { "tactical",            PTT_APP, 0, "TacticalOS" },
    { "book",                PTT_APP, 0, "BookOS"     },
    { "waypoint",            PTT_APP, 0, "WaypointOS" },
    { "dual link",           PTT_APP, 0, "Dual_Link"  },
    { "find my",             PTT_APP, 0, "Dual_Link"  },
    { "find my phone",       PTT_APP, 0, "Dual_Link"  },
    // ---- v1.7.1 slot swap: writes DualBoot.bin over the RUNNING slot -------
    // MultiNet takes its phrase list at runtime, so these need no new model.
    { "dual boot",           PTT_INTENT, XI_SWAP_SLOT,   nullptr },
    { "hero time",           PTT_INTENT, XI_SWAP_SLOT,   nullptr },
    { "dual",                PTT_INTENT, XI_SWAP_SLOT,   nullptr },
    { "hero",                PTT_INTENT, XI_SWAP_SLOT,   nullptr },
    { "cancel",              PTT_INTENT, XI_SWAP_CANCEL, nullptr },
    { "back to dualboot",    PTT_INTENT, XI_SWAP_BACK,   nullptr },
    { "back to dual",        PTT_INTENT, XI_SWAP_BACK,   nullptr },
    // ---- clock -----------------------------------------------------------
    { "what time is it",     PTT_INTENT, XI_GET_TIME,          nullptr },
    { "what is the date",    PTT_INTENT, XI_GET_DATE,          nullptr },
    { "sync time",           PTT_INTENT, XI_SYNC_TIME,         nullptr },
    { "check time status",   PTT_INTENT, XI_TIME_STATUS,       nullptr },
    // ---- display ---------------------------------------------------------
    { "brightness up",       PTT_INTENT, XI_BRIGHT_UP,         nullptr },
    { "brightness down",     PTT_INTENT, XI_BRIGHT_DOWN,       nullptr },
    { "maximum brightness",  PTT_INTENT, XI_BRIGHT_MAX,        nullptr },
    { "minimum brightness",  PTT_INTENT, XI_BRIGHT_MIN,        nullptr },
    // ---- radios ----------------------------------------------------------
    { "turn wifi on",        PTT_INTENT, XI_WIFI_ON,           nullptr },
    { "turn wifi off",       PTT_INTENT, XI_WIFI_OFF,          nullptr },
    { "turn bluetooth on",   PTT_INTENT, XI_BLE_ON,            nullptr },
    { "turn bluetooth off",  PTT_INTENT, XI_BLE_OFF,           nullptr },
    // ---- power / status / navigation -------------------------------------
    { "battery status",      PTT_INTENT, XI_SHOW_BATTERY,      nullptr },
    { "system status",       PTT_INTENT, XI_GET_SYSTEM_STATUS, nullptr },
    { "restart the watch",   PTT_INTENT, XI_RESTART,           nullptr },
    { "shut down the watch", PTT_INTENT, XI_SHUTDOWN,          nullptr },
    { "open puzzles",        PTT_INTENT, XI_OPEN_PUZZLES,      nullptr },
    { "open knowledge",      PTT_INTENT, XI_OPEN_KNOWLEDGE,    nullptr },
    { "open stories",        PTT_INTENT, XI_OPEN_STORIES,      nullptr },
    { "return home",         PTT_INTENT, XI_HOME_EXIT,         nullptr },
};
#define PTT_N ((int)(sizeof(kPtt) / sizeof(kPtt[0])))

// ---- v1.8: what the Xander console lists -----------------------------------
// The console is defined far above this table, so it reaches the spoken phrases
// through these functions instead of the array itself.  The wake gate and the
// slot swap are deliberately not tappable: the way back to DualBoot is voice
// only, and a console row must not become a second door to it.
static int x_voice_count() { return PTT_N; }
static const char *x_voice_label(int i) {
    return (i >= 0 && i < PTT_N) ? kPtt[i].phrase : "";
}
static bool x_voice_tappable(int i) {
    if (i < 0 || i >= PTT_N) return false;
    const PttCmd &c = kPtt[i];
    if (c.kind == PTT_WAKE) return false;
    return !(c.arg == XI_SWAP_SLOT || c.arg == XI_SWAP_BACK || c.arg == XI_SWAP_CANCEL);
}
static bool x_voice_run(int i) {
    if (!x_voice_tappable(i)) return false;
    const PttCmd &c = kPtt[i];
    if (c.kind == PTT_APP) {
        const int idx = app_resolve(c.bin);
        if (idx < 0) {
            g_x_last = String(c.bin) + " is not on the card."; g_x_orb = 2; x_finish_info();
            return true;
        }
        x_launch_app(idx);            // OTA-copies + reboots; does not return
        return true;
    }
    x_do((int)c.arg);
    return true;
}

static sr_cmd_t   g_pttCmds[PTT_N];      // built in ptt_init()
static I2SClass   g_pttI2S;
static bool       g_pttReady     = false; // phrase table built
static bool       g_pttUsable    = true;  // false after a hard failure
static bool       g_pttArmed     = false; // this press is already handled
static bool       g_pttListening = false;
static volatile int g_pttHit     = 0;     // written by ESP_SR's task
static uint32_t   g_pttStartMs   = 0;
static uint32_t   g_pttHitMs     = 0;     // when loop() first saw the match
static lv_obj_t  *g_pttBox       = nullptr;
static uint32_t   g_pttHideAt    = 0;
static int        g_pttShownHit  = -1;    // hit already painted in the overlay
static uint8_t    g_pttFails     = 0;     // failed starts this boot
static int        g_pttLastId    = 0;
static uint32_t   g_pttLastMs    = 0;

// MultiNet is created with a fixed listening window (esp32-hal-sr.c calls
// create(mn_name, 5760)) and, when it expires, puts the engine in SR_MODE_OFF --
// detection is then OFF, not paused.  For a button press that expiry IS the end
// of the session, so this timestamp is all that is needed to run the match.
// (Always-on keeps one renewal: its gate is 7 s long and a speaker who says
// "xander", pauses, then speaks should not be cut off at 5.76 s.)
static volatile uint32_t g_pttMnExpiredAt = 0;   // set by ESP_SR's task
static volatile uint8_t  g_pttMnRearms    = 0;   // window renewals (always-on only)

// ---- always-on (settings > Always-On Xander) ----------------------------
// One engine, two doors.  The button opens a manual session that runs what it
// heard as soon as it hears it; always-on keeps the same engine open and runs
// a phrase the moment the wake gate has been spoken.  No EI model, no second
// sketch -- MultiNet already has every phrase, "xander" included.
static bool       g_pttAuto      = false; // this session was opened by always-on
static uint32_t   g_aonWakeMs    = 0;     // last time the wake gate was opened
#define AON_GATE_MS        7000   // how long after "xander" a phrase may run

static void ptt_on_event(sr_event_t event, int command_id, int phrase_id) {
    (void)phrase_id;
    if (event == SR_EVENT_COMMAND && command_id > 0 && g_pttHit == 0)
        g_pttHit = command_id;          // first match wins; read in loop()
    else if (event == SR_EVENT_TIMEOUT)
        g_pttMnExpiredAt = millis() ? millis() : 1;   // handled in ptt_service()
}

// ---- LVGL object pool -> PSRAM (see LV_MEM_CUSTOM in lv_conf.h) -----------
// One ~64 KB pool is requested at lv_init() and grown in small steps.  Keeping
// it out of internal DRAM is worth far more to ESP-SR (which needs one large
// contiguous internal block) than the extra latency of touching PSRAM during
// widget layout.  Internal RAM, then the generic heap, are the fallbacks, so a
// device without working PSRAM still boots.
//
// NOTE: defined here, not at the top of the file.  The Arduino prototype pass
// injects generated prototypes ahead of the FIRST function definition in the
// sketch; if that definition sits above `struct LTheme`, every later prototype
// that mentions LTheme fails with "does not name a type".
extern "C" void *lv_pool_alloc(size_t size) {
    if (!size) size = 1;
    void *p = heap_caps_malloc(size, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!p) p = heap_caps_malloc(size, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
    if (!p) p = heap_caps_malloc(size, MALLOC_CAP_8BIT);
    return p;
}

extern "C" void lv_pool_free(void *ptr) {
    if (ptr) heap_caps_free(ptr);
}

extern "C" void *lv_pool_realloc(void *ptr, size_t size) {
    if (!size) size = 1;
    void *p = heap_caps_realloc(ptr, size, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!p) p = heap_caps_realloc(ptr, size, MALLOC_CAP_8BIT);
    return p;
}

// Internal RAM is what the AFE/MultiNet allocations come from, and what LVGL
// draws out of.  Printing it either side of ESP_SR.begin() turns a silent
// "voice unavailable" into a number you can act on.
static void ptt_heap(const char *tag) {
    USBSerial.printf("[ptt] heap %-14s internal free %6u  largest %6u  psram free %7u\n",
                     tag,
                     (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL),
                     (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL),
                     (unsigned)heap_caps_get_free_size(MALLOC_CAP_SPIRAM));
}

// Same probe as the standalone sketch: the label must exist and not be blank,
// otherwise esp_srmodel_init() would fail deep inside AFE bring-up.
static bool ptt_model_ok() {
    const esp_partition_t *p = esp_partition_find_first(
        ESP_PARTITION_TYPE_DATA, ESP_PARTITION_SUBTYPE_ANY, "model");
    if (!p) {
        USBSerial.println("[ptt] no 'model' partition - voice disabled");
        return false;
    }
    uint8_t head[16] = {0};
    if (esp_partition_read(p, 0, head, sizeof(head)) != ESP_OK) return false;
    for (size_t i = 0; i < sizeof(head); i++) {
        if (head[i] != 0xFF) {
            USBSerial.printf("[ptt] model @ 0x%06X (%u KB) ready\n",
                             (unsigned)p->address, (unsigned)(p->size / 1024));
            return true;
        }
    }
    USBSerial.printf("[ptt] model @ 0x%06X is blank - flash srmodels.bin there\n",
                     (unsigned)p->address);
    return false;
}

// ============================================================================
//  Voice model provisioning from the card
//  ----------------------------------------------------------------------------
//  The MultiNet blob is 3.3 MB and the factory slot is 5 MB with ~3.85 MB of
//  launcher already in it, so the model can never be part of the app image.
//  It has to reach 0x910000 some other way, and there are exactly two:
//
//    (a) the Upload rule in the "DualCore 5MB APP / 3.9MB MODEL" menu entry,
//        which writes srmodels.bin in the same esptool call as the app;
//    (b) this function -- srmodels.bin sits on the SD card and a blank model
//        partition is filled on the next boot.
//
//  (b) is what makes "upload the launcher and nothing else" actually true, and
//  it also repairs a watch whose partition was wiped by an "EraseFlash: Enabled"
//  upload without re-flashing from a PC.  Once written it never runs again:
//  ptt_model_ok() sees a non-blank head and returns early.
// ============================================================================
static const char *kModelSrc[] = {
    "/WATCH/srmodels.bin", "/WATCH/SRMODELS.BIN",
    "/WATCH/bin/srmodels.bin", "/WATCH/bin/SRMODELS.BIN",
    "/srmodels.bin", "/bin/srmodels.bin",
};
static uint8_t g_modelChunk[4096];

static bool sd_provision_model() {
    const esp_partition_t *p = esp_partition_find_first(
        ESP_PARTITION_TYPE_DATA, ESP_PARTITION_SUBTYPE_ANY, "model");
    if (!p) {
        USBSerial.println("[model] no 'model' partition in this table - voice needs the DualCore 5MB one");
        return false;
    }
    if (ptt_model_ok()) return true;        // already there (menu entry or an earlier boot)

    const char *src = nullptr;
    size_t len = 0;
    for (size_t i = 0; i < sizeof(kModelSrc) / sizeof(kModelSrc[0]); i++) {
        if (!SD_MMC.exists(kModelSrc[i])) continue;
        File f = SD_MMC.open(kModelSrc[i], FILE_READ);
        if (!f) continue;
        len = (size_t)f.size();
        f.close();
        if (len == 0 || len > (size_t)p->size) {
            USBSerial.printf("[model] %s is %u B, partition holds %u - skipped\n",
                             kModelSrc[i], (unsigned)len, (unsigned)p->size);
            continue;
        }
        src = kModelSrc[i];
        break;
    }
    if (!src) {
        USBSerial.printf("[model] blank at 0x%06X and no srmodels.bin on the card\n",
                         (unsigned)p->address);
        USBSerial.println("[model] copy srmodels.bin to /WATCH/srmodels.bin once, or Upload the 'DualCore 5MB' scheme");
        return false;
    }

    USBSerial.printf("[model] writing %s (%u KB) -> 0x%06X\n",
                     src, (unsigned)(len / 1024), (unsigned)p->address);
    File f = SD_MMC.open(src, FILE_READ);
    if (!f) return false;

    const size_t span = (len + 4095u) & ~(size_t)4095u;   // erase in 4 KB sectors
    if (esp_partition_erase_range(p, 0, span) != ESP_OK) {
        USBSerial.println("[model] erase failed");
        f.close();
        return false;
    }

    size_t done = 0, painted = 0;
    bool ok = true;
    while (done < len) {
        size_t want = len - done;
        if (want > sizeof(g_modelChunk)) want = sizeof(g_modelChunk);
        int got = f.read(g_modelChunk, want);
        if (got <= 0) { ok = false; break; }
        if (esp_partition_write(p, done, g_modelChunk, (size_t)got) != ESP_OK) { ok = false; break; }
        done += (size_t)got;
        if (done - painted >= 262144u) {          // repaint the splash every 256 KB
            painted = done;
            char msg[32];
            snprintf(msg, sizeof(msg), "voice model %u%%", (unsigned)(done * 100 / len));
            splash_progress(74 + (int)(done * 22 / len), msg);
        }
    }
    f.close();
    if (!ok || done != len) {
        USBSerial.printf("[model] write failed at %u/%u B - partition left blank\n",
                         (unsigned)done, (unsigned)len);
        return false;
    }
    USBSerial.printf("[model] %u KB written, verifying\n", (unsigned)(len / 1024));
    return ptt_model_ok();      // re-reads the head: a silent failure is caught here
}

static void ptt_box_cb(lv_event_t *) {      // tap the overlay: dismiss it now
    if (g_pttBox) lv_obj_add_flag(g_pttBox, LV_OBJ_FLAG_HIDDEN);
    g_pttHideAt = 0;
}

static void ptt_flash(const String &msg, uint32_t holdMs) {
    // Voice feedback is pointless on a dark panel.  Every caller runs in loop
    // context, and this is the single choke point for "Opening mic...",
    // "Yes?", "HEARD: ..." and the command results, so waking the screen here
    // covers a BOOT press, a wake word, and a session that was already open.
    if (screenIsOff) screen_on();
    log_msg(msg);                       // v2.7: survives the pill
    if (!g_pttBox) {
        g_pttBox = lv_label_create(lv_layer_top());
        lv_obj_set_style_bg_color(g_pttBox, lv_color_hex(0x000000), 0);
        lv_obj_set_style_bg_opa(g_pttBox, 220, 0);
        lv_obj_set_style_radius(g_pttBox, 16, 0);
        lv_obj_set_style_pad_hor(g_pttBox, 14, 0);
        lv_obj_set_style_pad_ver(g_pttBox, 8, 0);
        lv_obj_set_style_border_color(g_pttBox, lv_color_hex(theme_primary()), 0);
        lv_obj_set_style_border_width(g_pttBox, 1, 0);
        lv_obj_set_style_text_color(g_pttBox, lv_color_hex(0xFFFFFF), 0);
        lv_obj_set_style_text_font(g_pttBox, &lv_font_montserrat_16, 0);
        lv_obj_clear_flag(g_pttBox, LV_OBJ_FLAG_SCROLLABLE);
        // v1.8: wrap instead of clipping, and let a tap dismiss the pill, so a
        // long answer does not have to be waited out or read in one clipped line.
        lv_label_set_long_mode(g_pttBox, LV_LABEL_LONG_WRAP);
        lv_obj_set_style_max_width(g_pttBox, LCD_WIDTH - 56, 0);
        lv_obj_set_style_text_align(g_pttBox, LV_TEXT_ALIGN_CENTER, 0);
        lv_obj_add_flag(g_pttBox, LV_OBJ_FLAG_CLICKABLE);
        lv_obj_add_event_cb(g_pttBox, ptt_box_cb, LV_EVENT_CLICKED, NULL);
    }
    // v1.8: a fixed 1.6 s was far too short for the long answers ("system
    // status" is ~170 characters), so the hold now scales with the text.
    if (!holdMs) {
        holdMs = 1100 + (uint32_t)msg.length() * 32;
        if (holdMs > 5200) holdMs = 5200;
    }
    lv_label_set_text(g_pttBox, msg.c_str());
    lv_obj_clear_flag(g_pttBox, LV_OBJ_FLAG_HIDDEN);
    // v1.7: inside Xander the top band is the header, so the overlay drops one
    // band lower there instead of painting over the title.
    lv_obj_align(g_pttBox, LV_ALIGN_TOP_MID, 0, g_xander_active ? 56 : 14);
    lv_obj_move_foreground(g_pttBox);
    lv_timer_handler();                 // loop context: safe to paint now
    g_pttHideAt = millis() + holdMs;
}

// AFE + MultiNet are allocated from internal RAM inside begin().  Below this
// largest-block figure create_from_config() starts failing, so refuse cleanly
// instead of risking an assert deep inside ESP-SR.
#define PTT_MIN_LARGEST_BLOCK 40000

static const char *g_pttErr = nullptr;
// Backing store for the one message that carries a measurement (the RAM
// refusal).  The screen shows "need 40K, have 18K" instead of a bare
// "Not enough RAM", which is the difference between a guess and a diagnosis.
static char        g_pttErrBuf[48];

// AFE + MultiNet want real time; at the 80 MHz idle clock the feed task can
// fall behind the microphone.  Every exit path from the bring-up restores the
// idle clock, so a failed start cannot leave the watch burning 240 MHz.
#if POWER_SAVE
static inline void ptt_cpu(bool fast) {
    // v1.6: the boost is still local to the voice path, but the restore now
    // asks the power manager for the CURRENT state's clock instead of forcing
    // the old fixed idle value -- otherwise leaving a phrase would pin the
    // watch at 80 MHz until the next state change.
    if (fast) { g_pmMicBusy = true;  setCpuFrequencyMhz(CPU_FREQ_BUSY_MHZ); }
    else      { g_pmMicBusy = false; pm_restore_cpu(); }
}
#else
static inline void ptt_cpu(bool) {}
#endif

// ----------------------------------------------------------------------------
//  Bring-up: bus + codec in loop context, sr_start() on a throwaway task.
//  ----------------------------------------------------------------------------
//  sr_start() in esp32-hal-sr.c has an error path that runs
//  `vTaskDelete(g_sr_data->handle_task)`.  With a NULL handle -- one of the
//  three ESP-SR tasks failed to allocate -- that is vTaskDelete(NULL), which
//  deletes THE TASK THAT CALLED IT.  Called from loop() that task is the
//  Arduino loop task, and the symptom is exactly the report: the last painted
//  frame stays on the panel ("Opening mic..." forever), no panic, no log line,
//  nothing answers touch or BOOT afterwards.
//
//  So only sr_start() moves to a throwaway task.  I2S and the ES7210 stay in
//  loop context: they are quick, and Wire must not be shared with a second task
//  while the panel is being serviced.
// ----------------------------------------------------------------------------
static volatile uint8_t  g_pttBring     = 0;   // 0 idle, 1 starting, 2 up, 3 failed
static volatile uint32_t g_pttBringMs   = 0;
static bool              g_pttBringAuto = false;
#define PTT_BRING_TIMEOUT_MS 8000UL

static bool ptt_open_mic() {
    if (!g_pttReady)  { g_pttErr = "Voice not ready";   return false; }
    // Keep a specific reason set at boot ("No voice model") -- it tells the
    // user what to flash, whereas "Voice unavailable" tells them nothing.
    if (!g_pttUsable) { if (!g_pttErr) g_pttErr = "Voice unavailable"; return false; }

    const uint32_t largest = heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL);
    if (largest < PTT_MIN_LARGEST_BLOCK) {
        USBSerial.printf("[ptt] refusing to start: largest internal block %u < %u\n",
                         (unsigned)largest, (unsigned)PTT_MIN_LARGEST_BLOCK);
        ptt_heap("short on ram");
        snprintf(g_pttErrBuf, sizeof g_pttErrBuf, "Need %uK RAM, have %uK",
                 (unsigned)(PTT_MIN_LARGEST_BLOCK / 1024), (unsigned)(largest / 1024));
        g_pttErr = g_pttErrBuf;
        // Deliberately NOT latched to g_pttUsable: the shortfall is a snapshot
        // of internal SRAM at this instant (a screen teardown still in flight, an
        // I2S buffer held by the wake-word task).  The next press re-measures and
        // may pass, so keep voice retryable instead of dead until reboot.
        return false;
    }

    ptt_cpu(true);

    g_pttHit         = 0;
    g_pttShownHit    = -1;
    g_pttHitMs       = 0;
    g_pttMnExpiredAt = 0;
    g_pttMnRearms    = 0;
    ptt_heap("before begin");

    g_pttI2S.setPins(PTT_I2S_BCLK_PIN, PTT_I2S_WS_PIN, -1,
                     PTT_I2S_DIN_PIN, PTT_I2S_MCLK_PIN);
    g_pttI2S.setTimeout(2000);
    if (!g_pttI2S.begin(I2S_MODE_STD, 16000, I2S_DATA_BIT_WIDTH_16BIT,
                        I2S_SLOT_MODE_MONO, I2S_STD_SLOT_LEFT)) {
        USBSerial.println("[ptt] I2S start failed - BCLK 41, WS 45, DIN 42, MCLK 16");
        g_pttErr = "Mic did not start";
        ptt_cpu(false);
        return false;
    }
    USBSerial.println("[ptt] I2S open: 16 kHz / 16-bit / mono-left, MCLK 4.096 MHz");

    // The ES7210 stays silent until it is told to start, and it only accepts
    // that once the clocks above are running.  Without this the session would
    // open, listen to a dead bus and time out -- the old "it hears nothing".
    if (!es7210_start()) {
        g_pttI2S.end();
        g_pttErr = "Mic codec failed";
        ptt_cpu(false);
        return false;
    }

    ESP_SR.onEvent(ptt_on_event);        // the callback is set once per boot
    return true;
}

// The one call that can delete its caller.  Two attempts: a failed create can
// leave the heap fragmented enough that the second succeeds, and sr_start()
// cleans up after itself on a clean error return.
static void ptt_sr_task(void *) {
    bool ok = false;
    for (int attempt = 1; attempt <= 2 && !ok; attempt++) {
        ok = ESP_SR.begin(g_pttI2S, g_pttCmds, PTT_N, SR_CHANNELS_MONO,
                          SR_MODE_COMMAND, "M");
        if (!ok) delay(60);
    }
    g_pttBring = ok ? 2 : 3;
    vTaskDelete(NULL);
}

// 0 = still starting, 1 = listening, -1 = failed.  Never blocks past the
// I2S/ES7210 register writes, so loop() keeps painting and stays responsive
// even if sr_start() wedges or dies on the way in.
static int ptt_start_poll(bool autoMode) {
    if (g_pttListening) return 1;

    if (g_pttBring == 1) {
        if (millis() - g_pttBringMs <= PTT_BRING_TIMEOUT_MS) return 0;
        // The task never reported back: it is wedged inside ESP-SR, or the
        // library's error path deleted it.  Latch voice off for this boot --
        // retrying a half-built engine just wedges again -- and leave the bus
        // alone, because a live feed task may still own it.
        g_pttBring  = 4;
        g_pttUsable = false;
        g_pttErr    = "Voice hung - reboot";
        USBSerial.println("[ptt] sr start never returned - voice latched off");
    }

    if (g_pttBring == 4) {
        // Hung, not failed: no I2S.end() and no clock change here.  A feed task
        // that survived inside ESP-SR may still be reading the bus, and closing
        // it underneath would be the freeze this whole split exists to avoid.
        g_pttBring = 0;
        return -1;
    }

    if (g_pttBring == 2) {
        g_pttBring = 0;
        ptt_heap("after begin");
        g_pttAuto      = g_pttBringAuto;
        g_pttListening = true;
        g_pttStartMs   = millis();
        USBSerial.printf("[ptt] listening... (%d phrases, %lus window)\n",
                         PTT_N, (unsigned long)(PTT_MAX_SESSION_MS / 1000));
        return 1;
    }

    if (g_pttBring == 3) {
        g_pttBring = 0;
        // A clean failure means sr_stop() already ran inside ESP-SR, so the
        // bus is ours again: close it and drop back to the idle clock.
        g_pttI2S.end();
        ptt_cpu(false);
        USBSerial.println("[ptt] ESP_SR.begin failed - is srmodels.bin at 0x910000?");
        if (++g_pttFails >= 3) {
            g_pttUsable = false;
            USBSerial.println("[ptt] disabled for this boot after 3 failures");
        }
        g_pttErr = "Voice unavailable";
        return -1;
    }

    // Idle: open the bus, wake the codec, then hand sr_start() to its task.
    if (!g_pttUsable) { if (!g_pttErr) g_pttErr = "Voice unavailable"; return -1; }
    if (!ptt_open_mic()) return -1;

    g_pttErr       = nullptr;
    g_pttBringAuto = autoMode;
    g_pttBringMs   = millis();
    g_pttBring     = 1;
    if (xTaskCreatePinnedToCore(ptt_sr_task, "ptt sr", 4096, nullptr, 4, nullptr, 0) != pdPASS) {
        g_pttBring = 3;
        return ptt_start_poll(autoMode);   // close the bus, report, once
    }
    return 0;
}

// ESP_SR's tasks must stop before the bus does; this is the only teardown path.
// v2.13d: the ES7210 has no shutdown of its own.  es7210_start() leaves the
// analog block (0x40 = 0x43), the 2.87 V MIC bias (0x41/0x42 = 0x70) and both
// PGAs (0x43/0x44) on, and nothing ever wrote them back -- so after the first
// push-to-talk the mic front end stayed biased for the rest of the day.  Start
// does a full reset + re-init, so dropping these here costs nothing on the next
// press.
static void es7210_sleep() {
    if (!g_micAddr) return;
    es7210_write(0x01, 0x3f);            // all ADC clocks off
    es7210_update(0x43, 0x10, 0x00);     // MIC1 PGA off
    es7210_update(0x44, 0x10, 0x00);     // MIC2 PGA off
    es7210_write(0x41, 0x00);            // MIC bias off
    es7210_write(0x42, 0x00);
    es7210_write(0x40, 0x00);            // analog block off
    USBSerial.println("[mic] ES7210 powered down");
}
static int ptt_stop() {
    if (!g_pttListening) return 0;
    ESP_SR.end();
    g_pttI2S.end();
    es7210_sleep();
    g_pttListening   = false;
    g_pttAuto        = false;
    g_pttHitMs       = 0;
    g_pttMnExpiredAt = 0;
    g_aonWakeMs      = 0;   // the gate never outlives the session that opened it
    ptt_cpu(false);
    int id = g_pttHit;
    g_pttHit = 0;
    g_pttLastMs = millis() - g_pttStartMs;
    g_pttLastId = id;
    if (id > 0 && id <= PTT_N)
        USBSerial.printf("[ptt] session ended after %lums, id=%d (\"%s\")\n",
                         (unsigned long)g_pttLastMs, id, kPtt[id - 1].phrase);
    else
        USBSerial.printf("[ptt] session ended after %lums, nothing matched\n",
                         (unsigned long)g_pttLastMs);
    return id;
}

// Settings > BOOT to Talk turned off while a button window is open.  Always-on
// sessions are left alone: they are opened by the wake word, not the button.
static void ptt_boot_off() {
    if (g_pttListening && !g_pttAuto) ptt_stop();
    USBSerial.println("[ptt] BOOT button disabled by settings");
}

// Holds the panel on for as long as the command runs: wakes it if it was dark,
// pauses the idle countdown for the duration, and restarts the countdown when
// the command returns.  Commands that reboot (an SD app launch) never reach the
// destructor, which is exactly right -- the panel should stay lit until the
// restart.  The cap only bounds a wedged command.
#define COMMAND_SCREEN_HOLD_MS 300000UL         // 5 min
struct CommandScreenHold {
    CommandScreenHold() {
        if (screenIsOff) screen_on();
        lastTouchMs = millis();
        screen_hold(COMMAND_SCREEN_HOLD_MS);
    }
    ~CommandScreenHold() { screen_hold_release(); }
};

// v2.13f: the ack is a bank, not one word.  Rotating rather than random is
// deliberate -- it guarantees "Yes?" cannot come up twice running, which a
// fixed phrase already did, while the millis() term keeps the order from being
// predictable.  Same 1.2 s flash, same place, so nothing downstream changed.
static const char *kAck[] = {
    "Yes?", "Listening", "Go ahead", "Your move", "Make it fun",
    "New game?", "Go on then", "I'm here"
};
static void aon_ack() {
    static uint8_t n = 0;
    const uint8_t cnt = (uint8_t)(sizeof(kAck) / sizeof(kAck[0]));
    n = (uint8_t)((n + 1 + (uint8_t)(millis() >> 6)) % cnt);
    ptt_flash(kAck[n], 1200);
    USBSerial.printf("[aon] ack: %s\n", kAck[n]);
}
static void ptt_run(int id) {
    if (id <= 0) { ptt_flash("No command heard"); return; }
    if (id > PTT_N) return;
    const PttCmd &c = kPtt[id - 1];
    CommandScreenHold screenHold;       // lit + paused for the whole command

    // The gate itself is not a command: it only arms the window in which a
    // hands-free phrase is allowed to run.
    if (c.kind == PTT_WAKE) {
        g_aonWakeMs   = millis();
        g_pttMnRearms = 0;
        USBSerial.println("[aon] wake accepted");
        aon_ack();
        // v2.13e: hearing the wake word inside a hands-free session is a request
        // to LISTEN, not a timer refresh.  ESP_SR goes to SR_MODE_OFF the instant
        // it detects, so without this the ack played while nothing was
        // capturing: the window looked open for 7 s and heard nothing.
        if (g_pttAuto && g_pttListening) ESP_SR.setMode(SR_MODE_COMMAND);
        return;
    }

    // Puzzles and Knowledge live INSIDE the Xander layer, so voice has to open
    // that layer first when the normal launcher screens are showing.
    // v2.15: three of the four doors, not two.  Stories could only be opened by
    // tapping it, which is the one thing every other page does not require.
    if (!g_xander_active && (c.arg == XI_OPEN_PUZZLES || c.arg == XI_OPEN_KNOWLEDGE ||
                             c.arg == XI_OPEN_STORIES)) {
        xander_enter();
        if      (c.arg == XI_OPEN_PUZZLES)   { g_x_top = 0; g_x_puz_view = 0; }
        else if (c.arg == XI_OPEN_KNOWLEDGE) { g_x_top = 2; g_x_kn_view = 0; g_x_kn_cat = ""; }
        else                                 { g_x_top = 3; g_x_st_view = 0; }
        ptt_flash(c.arg == XI_OPEN_PUZZLES   ? "Puzzles"
                : c.arg == XI_OPEN_KNOWLEDGE ? "Knowledge" : "Stories", 900);
        return;
    }
    if (!g_xander_active && c.arg == XI_HOME_EXIT) {
        ptt_flash("Already home", 900);
        return;
    }

    if (c.kind == PTT_APP) {
        // Same lookup the app grid uses: /WATCH/bin on the card is the truth,
        // whatever spelling the file arrived with (see app_resolve).
        int idx = app_resolve(c.bin);
        if (idx < 0) {
            USBSerial.printf("[ptt] %s not found under %s\n", c.bin, apps_dir().c_str());
            ptt_flash(String(c.bin) + " is not in /WATCH/bin");
            return;
        }
        USBSerial.printf("[ptt] launch %s <- %s\n", c.bin, g_apps[idx].path.c_str());
        ptt_flash(String("Opening ") + c.bin, 900);
        load_app_from_sd(g_apps[idx]);   // OTA-copies + reboots; does not return
        return;
    }

    USBSerial.printf("[ptt] intent %d (%s)\n", (int)c.arg, c.phrase);
    ptt_flash(String("\"") + c.phrase + "\"", 900);
    x_do((int)c.arg);                   // some of these block (sync) or reboot
    if (g_x_last.length()) ptt_flash(g_x_last);
}

// Called every loop(); owns the whole toggle lifecycle.
static void ptt_service() {
    const uint32_t now  = millis();
    const bool     down = (digitalRead(PTT_PIN) == LOW);

    // Engine bring-up in flight (ptt_start_poll).  Report the outcome the
    // moment the task says so; nothing here blocks, so the panel keeps painting
    // and a failed start is a message on the overlay instead of a frozen frame.
    // Polled before the toggle check: a session must always be finalised, even
    // if the button is switched off while the engine is still coming up.
    if (g_pttBring) {
        const int st = ptt_start_poll(g_pttBringAuto);
        if (st == 1)     ptt_flash("LISTENING - speak now", 60000);
        else if (st < 0) ptt_flash(g_pttErr ? g_pttErr : "Voice unavailable", 2200);
        if (g_pttBring) return;                 // still coming up
    }

    // Settings > BOOT to Talk off: the button is not ours, so no session, no
    // "Opening mic..." overlay, nothing.  The press is swallowed (and re-armed
    // on release) so flipping the toggle back on cannot inherit a stale press.
    if (!g_x_bootmic) {
        if (g_pttListening && !g_pttAuto) ptt_stop();
        g_pttArmed = down;
        if (g_pttHideAt && now >= g_pttHideAt) {
            g_pttHideAt = 0;
            if (g_pttBox) lv_obj_add_flag(g_pttBox, LV_OBJ_FLAG_HIDDEN);
        }
        return;
    }

    // MultiNet's window closed (esp32-hal-sr.c: 5760 ms, then SR_MODE_OFF).
    // For a button press that is the end of the session: whatever was matched
    // inside the window runs now, and a press that heard nothing just ends.
    // Re-arming is gone on purpose -- a second window would only listen to a
    // room the speaker already stopped talking into.
    if (g_pttListening && g_pttMnExpiredAt) {
        if (now - g_pttMnExpiredAt < 30) return;      // let the SR task settle
        g_pttMnExpiredAt = 0;
        if (!g_pttAuto) {
            USBSerial.printf("[ptt] window closed after %lums\n",
                             (unsigned long)(now - g_pttStartMs));
            ptt_run(ptt_stop());
            g_pttArmed = down;
            return;
        }
        // Always-on: MultiNet's own window is 5.76 s, so a 7 s conversation
        // window needs one renewal to stay audible to the end.  The cap of 3 is
        // only there so a stuck setMode loop cannot hold the mic open forever;
        // aon_service() still closes the session when the window expires.
        if ((int32_t)(millis() - g_aonWakeMs) < (int32_t)AON_GATE_MS &&
            ++g_pttMnRearms <= 3) {
            ESP_SR.setMode(SR_MODE_COMMAND);
            USBSerial.printf("[aon] command window renewed (%d)\n", (int)g_pttMnRearms);
        }
    }

    // Backstop: the engine never reached a verdict (dead mic, stalled feed), so
    // nothing would ever close the mic.  End the session and run the match.
    if (g_pttListening && !g_pttAuto && (now - g_pttStartMs > PTT_MAX_SESSION_MS)) {
        ptt_run(ptt_stop());
        g_pttArmed = down;
        return;
    }

    if (g_pttListening) {
        // No screen-off mid-session -- including an always-on window, which can
        // sit open for the 7 s gate after being triggered on a dark screen.
        lastTouchMs = now;
    }
    if (g_pttListening && !g_pttAuto) {
        // A match ends the listening itself: ESP_SR puts the engine in
        // SR_MODE_OFF the instant it detects one (esp32-hal-sr.c,
        // ESP_MN_STATE_DETECTED), so there is nothing left to listen to.  Paint
        // what was heard for a beat -- long enough to read it, and to see a
        // mis-match -- then run it.  No second press, no waiting out the window.
        if (g_pttHit > 0) {
            if (!g_pttHitMs) {
                g_pttHitMs    = now;
                g_pttShownHit = g_pttHit;
                String heard = String("HEARD: \"") + kPtt[g_pttHit - 1].phrase + "\"";
                ptt_flash(heard, 60000);
                USBSerial.printf("[ptt] matched \"%s\"\n", kPtt[g_pttHit - 1].phrase);
            }
            if (now - g_pttHitMs >= PTT_RUN_DELAY_MS) {
                ptt_run(ptt_stop());
                g_pttArmed = down;
                return;
            }
        }
    }

    if (down) {
        if (g_pttArmed) return;                 // this press is already handled
        // BOOT is the voice button, so a press from a dark screen serves both
        // halves of the request: light the panel, then open the window.  This
        // press used to be handed to the wake path alone, which is how a
        // session could run with its overlay invisible on a black screen.
        if (screenIsOff) screen_on();
        // v2.13f: this used to be "delay(PTT_DEBOUNCE_MS); if still HIGH, it was
        // bounce", so a tap that ended before the debounce was thrown away
        // entirely -- a quick press did nothing at all.  What a real contact
        // bounce cannot survive is 12 ms of continuous LOW; a human tap easily
        // does.  Same blocking cost as the old delay.
        {
            const uint32_t lowAt   = millis();
            const uint32_t maxWait = (PTT_DEBOUNCE_MS > 20) ? PTT_DEBOUNCE_MS : 20;
            bool tap = false;
            while (millis() - lowAt < maxWait) {
                if (digitalRead(PTT_PIN) != LOW) break;       // released early
                if (millis() - lowAt >= 12) { tap = true; break; }
                delay(2);
            }
            if (!tap) return;
        }
        g_pttArmed = true;

        // Hands-free session: a press is "listen now", not "stop".  It opens
        // the same gate the wake phrase opens, so BOOT stays useful when the
        // wake word is missed without tearing the engine down.
        if (g_pttListening && g_pttAuto) {
            g_aonWakeMs = millis();
            ptt_flash("Yes?", 1200);
            return;
        }

        if (g_pttListening) {
            // v2.13f: a press during a window that has heard nothing used to END
            // the window and flash "No command heard" -- which is exactly what a
            // second tap looks like when the first one seemed to do nothing, and
            // is why it felt like the button needed three tries.  With a match
            // waiting the press still runs it; with nothing heard it simply
            // restarts the window, because a press always means "listen".
            if (g_pttHit > 0) {
                ptt_run(ptt_stop());
            } else {
                g_pttHitMs   = 0;
                g_pttStartMs = now;             // the MultiNet window starts again
                ESP_SR.setMode(SR_MODE_COMMAND);
                ptt_flash("Listening...", 900);
                USBSerial.println("[ptt] window restarted by a press");
            }
        } else {
            // The detector may be holding the mic; release it before ESP_SR
            // opens its own, or I2S comes up already claimed.
            aon_wake_disarm(true);
            // Paint before the bring-up so the press feels acknowledged
            // immediately; the rest of it lands on later loop passes, which is
            // what keeps the panel alive if sr_start() misbehaves.
            ptt_flash("Opening mic...", 1200);
            const int st = ptt_start_poll(false);
            if (st == 1)     ptt_flash("LISTENING - speak now", 60000);
            else if (st < 0) ptt_flash(g_pttErr ? g_pttErr : "Voice unavailable", 2200);
            // st == 0: the poll at the top of ptt_service finishes the job.
        }
        return;
    }

    // ---- released: re-arm for the next press, retire the overlay ----------
    g_pttArmed = false;
    if (g_pttHideAt && now >= g_pttHideAt) {
        g_pttHideAt = 0;
        if (g_pttBox) lv_obj_add_flag(g_pttBox, LV_OBJ_FLAG_HIDDEN);
    }
}

// Resolved in ptt_init() (before the detector task exists) so a model without a
// "Xander" class can be reported at boot instead of failing silently later.
static int g_wakeLabel = -1;

static void ptt_init() {
    pinMode(PTT_PIN, INPUT_PULLUP);
    for (int i = 0; i < PTT_N; i++) {
        g_pttCmds[i].command_id = i + 1;
        snprintf(g_pttCmds[i].str, sizeof(g_pttCmds[i].str), "%s", kPtt[i].phrase);
        USBSerial.printf("[ptt]  %2d  %s\n", i + 1, kPtt[i].phrase);
    }
    // Resolve the EI class by NAME: a re-export can reorder the 10 classes and
    // index 5 would then be a different word.
    g_wakeLabel = -1;
    for (int i = 0; i < EI_CLASSIFIER_LABEL_COUNT; i++) {
        if (strcmp(ei_classifier_inferencing_categories[i], "Xander") == 0) {
            g_wakeLabel = i;
            break;
        }
    }
    USBSerial.printf("[aon] EI detector: class 'Xander' %s (index %d of %d)\n",
                     g_wakeLabel >= 0 ? "found" : "MISSING", g_wakeLabel,
                     EI_CLASSIFIER_LABEL_COUNT);

    g_pttReady  = true;
    g_pttUsable = ptt_model_ok();
    if (!g_pttUsable) g_pttErr = "No voice model";
    if (g_pttUsable)
        USBSerial.printf("[ptt] press BOOT to talk (%d phrases) - button %s\n",
                         PTT_N, g_x_bootmic ? "enabled" : "DISABLED in settings");
    USBSerial.printf("[aon] always-on %s\n",
                     !g_x_alwayson ? "off" : (g_pttUsable ? "armed" : "requested but unavailable"));
}

// ============================================================================
//  ALWAYS-ON  (settings > Always-On Xander)
// ============================================================================
// Two stages, both inside this sketch:
//
//   STAGE 1  the Edge Impulse "WATCH" model scores 250 ms slices and opens the
//            gate when class "Xander" >= AON_WAKE_THRESHOLD on two consecutive
//            slices.  This is the part MultiNet cannot do: "Xander" is out of
//            vocabulary, so letter-to-sound rules mangle it.
//   STAGE 2  ESP_SR MultiNet hears the command inside AON_GATE_MS and runs it
//            exactly as a button session would, then hands the mic back.
//
// Why a task: one detector slice costs ~250 ms of capture plus inference, and
// spending that inside loop() would stall LVGL for a third of a second at a
// time -- swipes and card taps would stutter.  Stage 1 therefore runs on core 0
// while the UI keeps core 1.  Only one owner has the I2S bus at a time: the
// task closes it and parks before ESP_SR (or a button session) opens its own.
//
// Cost, stated plainly: while armed the mic and the detector stay powered, so
// the battery falls noticeably faster than push-to-talk.  The Battery Limit
// dropdown stops it, and stopping releases I2S completely.

#define AON_WAKE_THRESHOLD 0.70f   // class confidence for "Xander"
#define AON_WAKE_CONFIRM   2       // consecutive slices above it

static I2SClass         g_wakeI2S;
static TaskHandle_t     g_wakeTask    = nullptr;
static volatile bool    g_wakeWanted  = false;  // main asks the task to listen
static volatile bool    g_wakeBusOpen = false;  // the task holds the I2S bus
static volatile bool    g_wakeParked  = true;   // bus released, task idle
static volatile bool    g_wakeHit     = false;  // "Xander" confirmed
static volatile uint8_t g_wakeErr     = 0;      // 1 = I2S, 2 = inference, 3 = mic codec
// v1.3-voice RAM fix: this used to be `static int16_t g_wakeSlice[N]` -- 8 KB
// (EI_CLASSIFIER_SLICE_SIZE samples) of internal DRAM reserved for the whole
// boot whether or not Always-On was switched on.  Voice (AFE + MultiNet) needs
// one big contiguous internal block, so those 8 KB are worth more as heap.
// The task allocates the slice when it opens the mic and frees it when it
// parks, in PSRAM when there is any.
static int16_t         *g_wakeSlice  = nullptr;

// The SDK's signal adapter: offset/length are int16 samples from g_wakeSlice.
static int aon_ei_get_data(size_t offset, size_t length, float *out_ptr) {
    return numpy::int16_to_float(g_wakeSlice + offset, out_ptr, length);
}

// Fill one 250 ms slice.  Runs on the wake task only; the stall timeout keeps a
// dead I2S from wedging the detector forever.
static bool aon_capture_slice(size_t samples) {
    if (!g_wakeSlice) return false;
    size_t got = 0;
    uint32_t last = millis();
    while (got < samples) {
        if (!g_wakeWanted) return false;            // asked to release
        size_t want = samples - got;
        if (want > 512) want = 512;
        const size_t bytes = g_wakeI2S.readBytes((char *)(g_wakeSlice + got),
                                                 want * sizeof(int16_t));
        if (bytes == 0) {
            if (millis() - last > 400) return false;
            vTaskDelay(pdMS_TO_TICKS(2));
            continue;
        }
        got += bytes / sizeof(int16_t);
        last = millis();
    }
    return true;
}

static void aon_wake_task(void *) {
    int  hits   = 0;
    bool inited = false;

    for (;;) {
        if (!g_wakeWanted) {
            if (g_wakeBusOpen) {
                g_wakeI2S.end();                    // hand the bus back
                g_wakeBusOpen = false;
                inited = false;
            }
            if (g_wakeSlice) {                      // parked == slice buffer released
                heap_caps_free(g_wakeSlice);
                g_wakeSlice = nullptr;
            }
            g_wakeParked = true;
            ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
            continue;
        }

        if (!g_wakeSlice) {
            g_wakeSlice = (int16_t *)heap_caps_malloc(
                EI_CLASSIFIER_SLICE_SIZE * sizeof(int16_t),
                MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
            if (!g_wakeSlice)
                g_wakeSlice = (int16_t *)heap_caps_malloc(
                    EI_CLASSIFIER_SLICE_SIZE * sizeof(int16_t),
                    MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
            if (!g_wakeSlice) {
                USBSerial.println("[aon] cannot allocate the detector slice "
                                  "- always-on stays off");
                g_wakeErr    = 2;
                g_wakeWanted = false;
                vTaskDelay(pdMS_TO_TICKS(200));
                continue;
            }
        }

        if (!g_wakeBusOpen) {
            g_wakeI2S.setPins(PTT_I2S_BCLK_PIN, PTT_I2S_WS_PIN, -1,
                              PTT_I2S_DIN_PIN, PTT_I2S_MCLK_PIN);
            g_wakeI2S.setTimeout(500);
            if (!g_wakeI2S.begin(I2S_MODE_STD, 16000, I2S_DATA_BIT_WIDTH_16BIT,
                                 I2S_SLOT_MODE_MONO, I2S_STD_SLOT_LEFT)) {
                g_wakeErr = 1;
                vTaskDelay(pdMS_TO_TICKS(1000));
                continue;
            }
            if (!es7210_start()) {          // clocks are up, wake the ADC
                g_wakeErr = 3;
                g_wakeI2S.end();
                vTaskDelay(pdMS_TO_TICKS(1000));
                continue;
            }
            g_wakeBusOpen = true;
            g_wakeParked  = false;
        }
        if (!inited) {
            run_classifier_init();              // fresh window after a handover
            hits   = 0;
            inited = true;
        }

        if (!aon_capture_slice(EI_CLASSIFIER_SLICE_SIZE)) {
            vTaskDelay(pdMS_TO_TICKS(50));
            continue;
        }

        signal_t signal     = {};
        signal.total_length = EI_CLASSIFIER_SLICE_SIZE;
        signal.get_data     = &aon_ei_get_data;

        ei_impulse_result_t result = {};
        if (run_classifier_continuous(&signal, &result, false, false) != EI_IMPULSE_OK) {
            g_wakeErr = 2;
            run_classifier_init();
            hits = 0;
            continue;
        }
        if (g_wakeLabel < 0) continue;

        const float score = result.classification[g_wakeLabel].value;
        hits = (score >= AON_WAKE_THRESHOLD) ? hits + 1 : 0;
        if (hits >= AON_WAKE_CONFIRM) {
            g_wakeHit    = true;
            g_wakeWanted = false;   // next pass closes the bus and parks
        }
    }
}

static void aon_wake_arm() {
    if (!g_x_alwayson || !g_pttReady || !g_pttUsable) return;
    if (g_wakeLabel < 0) return;                    // no "Xander" class in model
    if (!g_wakeTask) {
        if (xTaskCreatePinnedToCore(aon_wake_task, "aon_wake", 8192, nullptr,
                                    1, &g_wakeTask, 0) != pdPASS) {
            g_wakeTask = nullptr;
            USBSerial.println("[aon] cannot create the wake task");
            return;
        }
    }
    if (!g_wakeWanted) {
        g_wakeHit    = false;
        g_wakeWanted = true;
        if (g_wakeParked) xTaskNotifyGive(g_wakeTask);
        USBSerial.println("[aon] EI wake armed - say \"Xander\"");
    }
}

// Release the mic for a button session or the mic test.  wait=true spins
// briefly so the caller can open I2S immediately afterwards without racing
// the detector for the peripheral.
static void aon_wake_disarm(bool wait) {
    if (!g_wakeTask) return;
    g_wakeWanted = false;
    g_wakeHit    = false;
    if (g_wakeParked) return;
    xTaskNotifyGive(g_wakeTask);                    // nudge it out of a wait
    if (!wait) return;
    for (int i = 0; i < 250 && !g_wakeParked; i++) delay(2);
}

static int aon_batt_floor() {
    switch (g_x_battlim) {          // dropdown order: 20%, 30%, 40%, Never
        case 0:  return 20;
        case 1:  return 30;
        case 2:  return 40;
        default: return 0;          // Never
    }
}

static bool aon_battery_low() {
    const int floor_pct = aon_batt_floor();
    return floor_pct > 0 && g_batt_pct >= 0 && g_batt_pct <= floor_pct;
}

static void aon_stop(const char *why) {
    if (!g_pttListening || !g_pttAuto) return;
    ptt_stop();                     // discards whatever was half-heard
    USBSerial.printf("[aon] stopped (%s)\n", why);
}

static void aon_restart() {
    if (!g_x_alwayson) {
        aon_stop("toggle off");
        aon_wake_disarm(true);
        return;
    }
    if (!g_pttReady || !g_pttUsable) return;
    if (g_pttListening || g_pttBring) return;   // a session (or its bring-up) is running
    aon_wake_arm();
}

// Called every loop(), right after ptt_service().
static void aon_service() {
    // A listening wake word cannot survive deep sleep, so the power manager
    // refuses to park the SoC while Always-On Xander is asked for.  Set here,
    // above every early return, so the flag always describes this pass.
    g_pmVoiceArmed = g_x_alwayson;
    if (!g_x_alwayson) {
        aon_stop("off");
        aon_wake_disarm(false);
        return;
    }
    if (!g_pttReady || !g_pttUsable) return;    // no model, or disabled this boot

    if (aon_battery_low()) {
        aon_stop("battery limit");
        aon_wake_disarm(false);
        return;
    }

    // A button session -- or its bring-up -- owns the mic; the detector stays
    // parked until it ends.  A bring-up is polled here as well: ptt_service()
    // cannot be relied on (the button may be disabled in settings), and a
    // wake-word session has to be finalised by somebody.
    if (g_pttBring) {
        aon_wake_disarm(false);
        if (ptt_start_poll(g_pttBringAuto) < 0 && g_x_alwayson && g_pttUsable)
            aon_wake_arm();
        return;
    }
    if (g_pttListening && !g_pttAuto) { aon_wake_disarm(false); return; }

    if (g_wakeErr) {
        USBSerial.printf("[aon] detector problem (%s)\n",
                         g_wakeErr == 1 ? "I2S would not open"
                                        : (g_wakeErr == 3 ? "ES7210 mic codec did not start"
                                                          : "inference failed"));
        g_wakeErr = 0;
    }

    if (!g_pttListening) {
        if (g_wakeHit) {
            if (!g_wakeParked) return;          // bus still closing; next loop
            g_wakeHit     = false;
            g_aonWakeMs   = millis();
            g_pttMnRearms = 0;              // a fresh conversation window
            USBSerial.println("[aon] wake accepted (edge impulse)");
            aon_ack();
            const int st = ptt_start_poll(true);
            if (st < 0) {
                USBSerial.printf("[aon] command window failed (%s)\n",
                                 g_pttErr ? g_pttErr : "unknown");
                aon_wake_arm();                 // straight back to listening
            }
            return;
        }
        aon_wake_arm();
        return;
    }

    if (!g_pttAuto) return;                     // a button session is in charge

    const int hit = g_pttHit;
    if (hit > 0 && hit <= PTT_N) {
        g_pttHit      = 0;
        g_pttShownHit = -1;

        // MultiNet may also hear "xander"; that only refreshes the gate.
        if (kPtt[hit - 1].kind == PTT_WAKE) { ptt_run(hit); return; }

        const int id = ptt_stop();              // closes the window, frees I2S
        ptt_run(id);                            // may reboot (app) or block (sync)
        // v2.13e: no automatic follow-up window.  A window opens when "Xander"
        // is said and at no other time, so the mic is handed straight back to
        // the detector after a command.  Saying the name again is cheap now that
        // a live session re-arms MultiNet (see ptt_run, PTT_WAKE), which is the
        // part that was actually broken.
        if (g_x_alwayson && g_pttUsable) aon_wake_arm();
        return;
    }

    // Nothing heard: close the window and hand the mic back to the detector
    // instead of leaving MultiNet listening to the room.
    if (!g_aonWakeMs || millis() - g_aonWakeMs > AON_GATE_MS) {
        aon_stop("gate expired");
        aon_wake_arm();
    }
}

// One-second level check, reachable from Xander > settings > Test Microphone.
// Opens the exact I2S path ESP_SR uses, so a healthy number here means the
// wiring is right and any remaining problem is the phrase model, not the mic.
//   -20..-12 dBFS  speaking near the watch
//   -60..-40 dBFS  quiet room with a working mic
//   -90 or "no data"  nothing arriving (wiring / power / slot select)
static void ptt_mictest() {
    if (g_pttListening || g_pttBring) { ptt_flash("Already listening", 1200); return; }

    aon_wake_disarm(true);          // the detector must let go of the mic first
    ptt_flash("Mic test: stay quiet", 700);
    g_pttI2S.setPins(PTT_I2S_BCLK_PIN, PTT_I2S_WS_PIN, -1,
                     PTT_I2S_DIN_PIN, PTT_I2S_MCLK_PIN);
    g_pttI2S.setTimeout(500);
    if (!g_pttI2S.begin(I2S_MODE_STD, 16000, I2S_DATA_BIT_WIDTH_16BIT,
                        I2S_SLOT_MODE_MONO, I2S_STD_SLOT_LEFT)) {
        USBSerial.println("[mic] I2S would not open");
        ptt_flash("Mic did not start", 2200);
        return;
    }
    if (!es7210_start()) {
        g_pttI2S.end();
        ptt_flash("No ES7210 mic", 2400);
        return;
    }

    static int16_t buf[512];
    uint32_t n = 0;
    int64_t  sum = 0;
    int32_t  peak = 0;
    double   sq = 0.0;
    const uint32_t t0 = millis();

    while (n < 16000 && (millis() - t0) < 3000) {
        size_t bytes = g_pttI2S.readBytes(reinterpret_cast<char *>(buf), sizeof(buf));
        if (bytes == 0) { delay(2); continue; }
        const size_t got = bytes / sizeof(int16_t);
        for (size_t i = 0; i < got; i++) {
            const int32_t v = buf[i];
            sum += v;
            if (abs(v) > peak) peak = abs(v);
            sq += (double)v * (double)v;
        }
        n += got;
    }
    g_pttI2S.end();

    if (n < 1600) {
        USBSerial.printf("[mic] no data (only %lu samples in %lums)\n",
                         (unsigned long)n, (unsigned long)(millis() - t0));
        ptt_flash("No mic data on DIN 42", 2400);
        return;
    }

    const double dc     = (double)sum / (double)n;
    const double meanSq = sq / (double)n;
    const double acVar  = meanSq - dc * dc;
    const double rms    = sqrt(acVar > 0 ? acVar : 0);
    const double dbfs   = (rms > 0.5) ? 20.0 * log10(rms / 32768.0) : -99.0;

    USBSerial.printf("[mic] %lu samples  dc %.1f  rms %.1f (%.1f dBFS)  peak %ld\n",
                     (unsigned long)n, dc, rms, dbfs, (long)peak);
    if (dbfs <= -90.0)
        USBSerial.println("[mic] silent: ES7210 answered but SDOUT is flat - "
                          "MCLK (16) or DIN (42) not reaching the codec");
    else if (dbfs < -55.0)
        USBSerial.println("[mic] very quiet - usable, but speak close for MultiNet");
    else
        USBSerial.println("[mic] level looks healthy");

    char msg[48];
    snprintf(msg, sizeof(msg), "Mic %.0f dBFS  peak %ld", dbfs, (long)peak);
    ptt_flash(msg, 4000);
}

// ============================================================================
//  v1.7.1  SLOT SWAP  --  "Dual Boot" / "Dual" / "Hero" / "Hero Time"
//  ----------------------------------------------------------------------------
//  Every other launch copies a .bin into the NEXT OTA slot and reboots there.
//  A swap does the opposite: it puts the image into the slot this firmware is
//  executing from.  That cannot be done in place -- erasing the flash you are
//  running out of kills the CPU on the next instruction fetch, and
//  esp_ota_begin() refuses the running partition outright.
//
//  v1.9 does it in ONE stage: DualBoot.bin is written into the slot that is not
//  running, verified, and the bootloader is aimed at it.  Nothing executes from
//  the target slot, so there is no in-place erase problem -- and no second boot
//  for the hand-off to get lost in.  The launcher stays exactly where it is.
//
//  The old two-stage version (clone the launcher into the spare slot, reboot
//  into the clone, only then write DualBoot) is gone.  Its second boot was
//  where installs died silently: the clone came up, its own note looked stale
//  because "lfrom" named the slot it had just left, the note was dropped, and
//  the watch rebooted into a fresh copy of the launcher with DualBoot never
//  written -- exactly the symptom "it copies the launcher but never boots
//  DualBoot".  boot_resolve() is the only thing that finishes or clears a note
//  left by a firmware that still used one.
//
//  Layout assumed (partitions.csv): factory 5 MB + ota_0 4 MB + otadata.  Both
//  directions work -- the target is whichever app slot is not the running one.
// ============================================================================
// v1.7.1: the hand-off note lives in the OTHER firmware's namespace and uses
// its key names ("dualboot" / lswap / lpath / ltry) so both sketches agree and
// either side can finish a swap the other started.  "lfrom" is ours alone: it
// records the slot the note was written from, which the other side ignores.
#define SWAP_NS             "dualboot"
#define SWAP_IMG_PRIMARY    "/WATCH/DualBoot/DualBoot.bin"
#define SWAP_CONFIRM_MS     5000      // cancel window; nothing is erased before it
#define SWAP_MAX_TRIES      2         // stage-2 attempts before giving up
#define SWAP_MIN_PCT        30        // refuse below this on battery alone
#define SWAP_CHIP_ID        0x0009    // ESP32-S3, the chip id at image header +12

static Preferences g_swapNvs;
static bool        g_swapBusy    = false;
static int32_t     g_swapLastSec = -1;

// ---------------------------------------------------------------- the note ---
static void swap_note_set(const char *path, const char *from) {
    g_swapNvs.begin(SWAP_NS, false);
    g_swapNvs.putBool("lswap", true);
    g_swapNvs.putString("lpath", path ? path : "");
    g_swapNvs.putString("lfrom", from ? from : "");
    g_swapNvs.putInt("ltry", 0);
    g_swapNvs.end();
}
static bool swap_note_pending() {
    g_swapNvs.begin(SWAP_NS, true);
    const bool v = g_swapNvs.getBool("lswap", false);
    g_swapNvs.end();
    return v;
}
static String swap_note_path() {
    g_swapNvs.begin(SWAP_NS, true);
    String v = g_swapNvs.getString("lpath", "");
    g_swapNvs.end();
    return v;
}
static String swap_note_from() {
    g_swapNvs.begin(SWAP_NS, true);
    String v = g_swapNvs.getString("lfrom", "");
    g_swapNvs.end();
    return v;
}
static int swap_note_try() {
    g_swapNvs.begin(SWAP_NS, true);
    const int v = g_swapNvs.getInt("ltry", 0);
    g_swapNvs.end();
    return v;
}
static void swap_note_try_set(int n) {
    g_swapNvs.begin(SWAP_NS, false);
    g_swapNvs.putInt("ltry", n);
    g_swapNvs.end();
}
static void swap_note_clear() {
    g_swapNvs.begin(SWAP_NS, false);
    g_swapNvs.remove("lswap");
    g_swapNvs.remove("lpath");
    g_swapNvs.remove("lfrom");
    g_swapNvs.remove("ltry");
    g_swapNvs.end();
}

// -------------------------------------------------------------- the slots ---
// esp_partition_find_first() rather than walking an iterator: the iterator's
// partition field lives inside the iterator and must be released, whereas the
// pointer find_first hands back is the same one esp_ota_* return and keeps.
static const esp_partition_t *swap_other_app(const esp_partition_t *self) {
    const esp_partition_t *f = esp_partition_find_first(
        ESP_PARTITION_TYPE_APP, ESP_PARTITION_SUBTYPE_APP_FACTORY, nullptr);
    if (f && f != self) return f;
    const esp_partition_t *o = esp_partition_find_first(
        ESP_PARTITION_TYPE_APP, ESP_PARTITION_SUBTYPE_APP_OTA_0, nullptr);
    if (o && o != self) return o;
    return nullptr;
}

// The documented home is WATCH/DualBoot/; the rest are here because a card
// formatted on a PC loves to upper-case an extension or land the file a folder
// over.
static const char *swap_pick_image() {
    static const char *cand[] = {
        SWAP_IMG_PRIMARY,
        "/WATCH/DualBoot/DualBoot.BIN",
        "/WATCH/bin/DualBoot.bin",
        "/DualBoot.bin",
    };
    for (unsigned i = 0; i < sizeof(cand) / sizeof(cand[0]); i++)
        if (SD_MMC.exists(cand[i])) return cand[i];
    return nullptr;
}

// ---- v2.16: the next-boot marker on the SD card ----------------------------
// /WATCH/nextboot.txt sits outside /WATCH/DualBoot/ and names the firmware the
// running transaction must install: "launcher" (LauncherOS update) or
// "dualboot" (DualBoot switch).  It is written ONLY by the two named entry
// points, just before the reboot, and removed when the boot that resumes the
// transaction finishes or stops.  The update path never writes "dualboot".
static const char *bk_kind_name(uint8_t k) {
    return (k == BK_KIND_LAUNCHER) ? "launcher" :
           (k == BK_KIND_DUALBOOT) ? "dualboot" : "none";
}
static String nextboot_read() {
    if (!g_sd_ok || !SD_MMC.exists(NEXTBOOT_FILE)) return String("");
    File f = SD_MMC.open(NEXTBOOT_FILE, FILE_READ);
    if (!f) return String("");
    String s = f.readString();
    f.close();
    s.trim();
    if (s.length() > 16) s = s.substring(0, 16);
    return s;
}
static bool nextboot_write(uint8_t kind) {
    if (!g_sd_ok || kind == BK_KIND_NONE) return false;
    SD_MMC.remove(NEXTBOOT_FILE);
    File f = SD_MMC.open(NEXTBOOT_FILE, FILE_WRITE);
    if (!f) return false;
    f.print(bk_kind_name(kind));
    f.close();
    const String back = nextboot_read();
    USBSerial.printf("[nextboot] wrote %s='%s' (read back '%s')\n",
                     NEXTBOOT_FILE, bk_kind_name(kind), back.c_str());
    return back == bk_kind_name(kind);
}
static void nextboot_clear() {
    if (g_sd_ok && SD_MMC.exists(NEXTBOOT_FILE)) SD_MMC.remove(NEXTBOOT_FILE);
}

// ---------------------------------------------------------- image checking ---
// A real ESP32 app image starts with 0xE9 and carries an esp_app_desc_t at 0x20.
static bool swap_head_ok(const uint8_t *h, const char **why) {
    if (!h || h[0] != 0xE9) { if (why) *why = "not an ESP image"; return false; }
    const uint16_t chip = (uint16_t)(h[12] | (h[13] << 8));
    if (chip != SWAP_CHIP_ID) { if (why) *why = "built for a different chip"; return false; }
    uint32_t desc = 0;
    memcpy(&desc, h + 0x20, sizeof(desc));
    if (desc != ESP_APP_DESC_MAGIC_WORD) {
        if (why) *why = "merged .bin, use the app-only image";
        return false;
    }
    return true;
}

static bool swap_probe_image(const char *path, size_t *total_out, const char **why) {
    File f = SD_MMC.open(path, FILE_READ);
    if (!f || f.isDirectory()) {
        if (f) f.close();
        if (why) *why = "cannot open file";
        return false;
    }
    const size_t total = f.size();
    uint8_t h[0x24];
    memset(h, 0, sizeof(h));
    if (total < 8192) {
        f.close();
        if (why) *why = "file is too small";
        return false;
    }
    const bool rd = (f.read(h, sizeof(h)) == (int)sizeof(h));
    f.close();
    if (!rd) { if (why) *why = "cannot read file"; return false; }
    if (!swap_head_ok(h, why)) return false;
    if (total_out) *total_out = total;
    return true;
}

// Throttled feedback.  ptt_flash() is the one overlay that exists on every
// screen (and it wakes the panel), so the swap uses it instead of a dialog.
static void swap_flash_progress(size_t done, size_t total, const char *verb) {
    static uint32_t last = 0;
    const uint32_t now = millis();
    if (done < total && (uint32_t)(now - last) < 120) return;
    last = now;
    const int pct = total ? (int)((done * 100) / total) : 0;
    char b[48];
    snprintf(b, sizeof(b), "%s %d%%", verb, pct);
    ptt_flash(String(b), 2500);
    lvgl_pump();
}

// Stream a file into a partition with raw partition calls.  esp_ota_begin() is
// not used on purpose: it refuses the running partition and its bookkeeping
// buys nothing here.
static bool swap_write_image(const char *path, const esp_partition_t *dst, size_t total,
                             const char *verb = "Installing DualBoot") {
    File f = SD_MMC.open(path, FILE_READ);
    if (!f || f.isDirectory()) { if (f) f.close(); return false; }
    if (!total || total > dst->size) { f.close(); return false; }
    // Erase granularity is 4 KiB and the span must be rounded UP, or the tail of
    // the image lands in a sector that was never erased.
    const size_t span = (total + 4095u) & ~(size_t)4095u;
    if (span > dst->size) { f.close(); return false; }
    if (esp_partition_erase_range(dst, 0, span) != ESP_OK) { f.close(); return false; }
    uint8_t *buf = (uint8_t *)heap_caps_malloc(8200, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
    if (!buf) { f.close(); return false; }
    size_t off = 0;
    bool ok = true;
    int retry = 0;
    while (off < total) {
        (void)esp_task_wdt_reset();            // harmless when not subscribed
        const size_t want = (total - off > 8192) ? 8192 : (size_t)(total - off);
        const int n = f.read(buf, want);
        if (n <= 0) {
            if (retry++ == 0) { f.seek(off); delay(15); continue; }
            ok = false;
            break;
        }
        size_t wlen = (size_t)n;
        while (wlen & 3u) buf[wlen++] = 0xFF;     // partition writes go in 4-byte units
        if (esp_partition_write(dst, off, buf, wlen) != ESP_OK) { ok = false; break; }
        off += (size_t)n;
        retry = 0;
        swap_flash_progress(off, total, verb);
    }
    free(buf);
    f.close();
    return ok && off == total;
}

// Verify what actually landed, not what we meant to write: the first byte and
// the app descriptor magic are what the bootloader itself will check.
static bool swap_verify_slot(const esp_partition_t *p) {
    if (!p) return false;
    uint8_t h[0x24];
    memset(h, 0, sizeof(h));
    if (esp_partition_read(p, 0, h, sizeof(h)) != ESP_OK) return false;
    return swap_head_ok(h, nullptr);
}

static const char *swap_boot_name(const esp_partition_t *p) {
    if (!p) return "none";
    if (p->subtype == ESP_PARTITION_SUBTYPE_APP_FACTORY) return "factory";
    if (p->subtype == ESP_PARTITION_SUBTYPE_APP_OTA_0)   return "ota_0";
    if (p->subtype == ESP_PARTITION_SUBTYPE_APP_OTA_1)   return "ota_1";
    return "other";
}

// Aim otadata at a slot, then prove it took.  A refused or lost write here is the
// failure that looks from outside like "it switched the partition but never
// booted", so the read-back is not optional.
static bool swap_commit(const esp_partition_t *target) {
    if (!target) return false;
    esp_err_t e = esp_ota_set_boot_partition(target);
    if (e != ESP_OK) {
        USBSerial.printf("[swap] set_boot_partition failed (%d), retrying\n", (int)e);
        delay(20);
        e = esp_ota_set_boot_partition(target);
    }
    const esp_partition_t *sel = esp_ota_get_boot_partition();
    const bool ok = (e == ESP_OK) && sel &&
                    sel->address == target->address &&
                    sel->subtype == target->subtype;
    if (!ok) {
        USBSerial.printf("[swap] boot slot did not take %s (%d)\n",
                         swap_boot_name(target), (int)e);
        return false;
    }
    USBSerial.printf("[swap] boot slot -> %s @ 0x%06X\n",
                     swap_boot_name(target), (unsigned)target->address);
    return true;
}

// One line per boot that answers "did the switch happen" without a debugger.
static void swap_boot_report() {
    USBSerial.printf("[swap] running from %s, boot slot %s\n",
                     swap_boot_name(esp_ota_get_running_partition()),
                     swap_boot_name(esp_ota_get_boot_partition()));
}

// v2.10: list every app slot the bootloader can see, and which one this build
// treats as HOME.  The Arduino IDE builds the partition table from Tools >
// Partition Scheme and ignores the partitions.csv sitting next to this sketch,
// so the only way to know which table is really on the chip is to print it.
// With the factory CSV this reads:
//     factory @ 0x010000 5120 KB <- home
//     ota_0   @ 0x510000 4096 KB        <- transit, the swap target
// If it shows two ota_ slots instead, the factory table was not flashed.
static void bk_table_report() {
    USBSerial.printf("[swap] flash %lu MB, app slots:\n",
                     (unsigned long)(ESP.getFlashChipSize() / (1024u * 1024u)));
    for (esp_partition_iterator_t it = esp_partition_find(
             ESP_PARTITION_TYPE_APP, ESP_PARTITION_SUBTYPE_ANY, nullptr);
         it != nullptr; it = esp_partition_next(it)) {
        const esp_partition_t *pt = esp_partition_get(it);
        USBSerial.printf("[swap]   %-7s @ 0x%06X %5lu KB%s\n",
                         swap_boot_name(pt), (unsigned)pt->address,
                         (unsigned long)(pt->size / 1024u),
                         bk_is_home(pt) ? "  <- home" : "");
    }
    if (!bk_transit())
        USBSerial.println("[swap]   no second app slot - the hand-off cannot run");
}

// -------------------------------------------------- the way back to DualBoot ---
// The hand-off in the other direction: aim the bootloader at the dual-boot image in
// ota_0 and reboot.  Pass a path to replace that image first, or nullptr to boot
// whatever is already there.  Changes nothing if the target is not bootable.
static bool swap_back_to_dualboot(const char *bin_on_card, const char **why) {
    // v2.0: the same transaction as the forward hand-off, not a side door.
    // DualBoot has to end up in factory (HOME).  Written into ota_0 with otadata
    // selecting it, its own resolver sees "record IDLE while running from the
    // spare slot", calls that an orphaned clone, verifies factory and hands the
    // boot slot straight back -- the "it copies across but will not switch"
    // symptom.  Cloning the launcher to ota_0 first and writing DualBoot into
    // factory afterwards keeps the invariant both firmwares now share.
    const char *img = (bin_on_card && bin_on_card[0]) ? bin_on_card : swap_pick_image();
    if (!img) {
        if (why) *why = "DualBoot.bin is not in WATCH/DualBoot on the card";
        return false;
    }
    if (!dualboot_switch_install(img)) {
        if (why) *why = g_x_last.length() ? g_x_last.c_str() : "the swap did not start";
        return false;
    }
    return true;
}

// ============================================================================
//  v2.0 -- BOOT PROTOCOL: the hand-off as a transaction, not a flag
// ----------------------------------------------------------------------------
//  The old hand-off was a boolean ("lswap") plus a path and a try counter, and
//  every failure it ever had came from that shape.  A boolean cannot tell
//  "armed" from "installing" from "gave up", so a boot that landed in the wrong
//  slot could only guess -- and the guesses compounded: otadata left pointing at
//  the spare slot, a half-written factory nobody recorded, a USB reflash the
//  bootloader ignored because otadata still selected the clone.
//
//  This is the transaction from the boot protocol, adopted verbatim so both
//  firmwares speak the same one:
//
//      IDLE -> PREPARED -> ARMED -> INSTALLING -> INSTALLED -> IDLE
//
//  HOME    = factory  (this table: 5 MB @ 0x010000)  -- where the launcher lives
//  TRANSIT = ota_0    (this table: 4 MB @ 0x510000)  -- the copy that keeps HOME
//                                                       safe to erase
//
//  Invariants, in the order they matter:
//   1. never erase the slot we are executing from;
//   2. the record describes reality or it is cleared -- boot_resolve() decides;
//   3. otadata is committed only after the destination verifies, and the record
//      is cleared only after otadata reads back selecting it;
//   4. every phase resumes; none assumes it ran once;
//   5. a failed transaction ends in HOME running a verified launcher;
//   6. one writer of otadata at a time -- the on-boot anchor is gated on IDLE.
//
//  Record: NVS namespace "dualboot", the spec's key names, so DualBoot can
//  finish what we started and we can finish what it started.  rcrc is CRC32 over
//  the canonical text "1|st|tx|ilen|icrc|clen|ccrc|att|why|path"; sv is written
//  0 first and 1 last, so a torn write reads as version 0 and is ignored.
// ============================================================================

static const char *bk_phase_name(uint8_t p) {
    switch (p) {
    case BK_PREPARED:   return "PREPARED";
    case BK_ARMED:      return "ARMED";
    case BK_INSTALLING: return "INSTALLING";
    case BK_INSTALLED:  return "INSTALLED";
    default:            return "IDLE";
    }
}
static const char *bk_why_text(uint8_t w) {
    switch (w) {
    case BK_WHY_NO_CARD:          return "no SD card";
    case BK_WHY_NO_IMAGE:         return "image not found";
    case BK_WHY_BAD_IMAGE:        return "image will not boot";
    case BK_WHY_BATTERY:          return "battery too low";
    case BK_WHY_CLONE_UNBOOTABLE: return "launcher copy would not boot";
    case BK_WHY_ORPHAN_HOME:      return "launcher slot will not verify";
    case BK_WHY_WRITE:            return "write failed";
    case BK_WHY_VERIFY:           return "verify failed";
    case BK_WHY_BOOTSLOT:         return "boot slot did not take";
    case BK_WHY_RB_VERIFY:        return "rollback copy will not verify";
    case BK_WHY_RB_WRITE:         return "rollback write failed";
    case BK_WHY_RESUME:           return "attempt budget spent";
    case BK_WHY_MARKER:           return "next-boot marker missing or wrong";
    case BK_WHY_NOT_DUALBOOT:     return "DualBoot.bin is LauncherOS";
    default:                      return "none";
    }
}

// ROM CRC32 (reflected, init 0, no final xor).  The same call on the card, on
// the write and on the read-back -- a short write shows up as a mismatch, which
// 0xE9 at offset 0 and a 0x24-byte head check can never do.
static uint32_t bk_crc(uint32_t crc, const void *buf, size_t n) {
    // Reflected CRC32, polynomial 0xEDB88320, init 0, no final xor -- the same
    // numbers esp_rom_crc32_le() produces, without depending on a ROM header the
    // Arduino include path does not reliably expose.  The table is built once,
    // 1 KB of .bss, and this runs at ~30 MB/s: 1.5 MB verifies in about 50 ms.
    static uint32_t tab[256];
    static bool built = false;
    if (!built) {
        for (uint32_t i = 0; i < 256; i++) {
            uint32_t c = i;
            for (int k = 0; k < 8; k++) c = (c & 1u) ? (0xEDB88320u ^ (c >> 1)) : (c >> 1);
            tab[i] = c;
        }
        built = true;
    }
    const uint8_t *q = (const uint8_t *)buf;
    while (n--) crc = tab[(crc ^ *q++) & 0xFFu] ^ (crc >> 8);
    return crc;
}
static uint32_t bk_crc_slot(const esp_partition_t *p, uint32_t len) {
    if (!p || !len || len > p->size) return 0;
    uint8_t *buf = (uint8_t *)malloc(4096);
    if (!buf) return 0;
    uint32_t crc = 0, off = 0;
    while (off < len) {
        const size_t n = (len - off > 4096) ? 4096 : (size_t)(len - off);
        if (esp_partition_read(p, off, buf, n) != ESP_OK) { free(buf); return 0; }
        crc = bk_crc(crc, buf, n);
        off += (uint32_t)n;
        (void)esp_task_wdt_reset();
    }
    free(buf);
    return crc;
}
static uint32_t bk_crc_file(const char *path, uint32_t *len_out) {
    File f = SD_MMC.open(path, FILE_READ);
    if (!f || f.isDirectory()) { if (f) f.close(); return 0; }
    uint8_t *buf = (uint8_t *)malloc(4096);
    if (!buf) { f.close(); return 0; }
    uint32_t crc = 0, off = 0;
    for (;;) {
        const int n = f.read(buf, 4096);
        if (n <= 0) break;
        crc = bk_crc(crc, buf, (size_t)n);
        off += (uint32_t)n;
        (void)esp_task_wdt_reset();
    }
    free(buf);
    f.close();
    if (len_out) *len_out = off;
    return crc;
}

// Bytes from the start of a slot to the end of its last non-0xFF byte, rounded
// up to 4 KB.  A 1.5 MB launcher clones in ~3 s instead of copying 5 MB.  The
// tail was 0xFF in the source too and erased flash is 0xFF, so the shortened
// copy is still a byte-exact image.  Any doubt falls back to the whole slot.
static uint32_t used_span(const esp_partition_t *p) {
    if (!p) return 0;
    uint8_t *buf = (uint8_t *)malloc(4096);
    if (!buf) return p->size;
    for (uint32_t off = p->size; off >= 4096; off -= 4096) {
        if (esp_partition_read(p, off - 4096, buf, 4096) != ESP_OK) { free(buf); return p->size; }
        for (int i = 0; i < 4096; i++)
            if (buf[i] != 0xFF) { free(buf); return off; }
    }
    free(buf);
    return 0;
}

// v2.10: HOME and TRANSIT are resolved from the table that is ACTUALLY flashed.
//
// The custom partitions.csv next to this sketch is not used by the Arduino IDE:
// the table comes from Tools > Partition Scheme, so on every stock dual-OTA
// scheme there is no 'factory' partition at all.  bk_home() therefore returned
// nullptr, boot_prepare() refused with "no factory/ota_0 pair", and the whole
// dual-boot hand-off looked broken no matter what was on the card.
//
//   factory present (the custom CSV, or any table with one)
//       HOME = factory      TRANSIT = ota_0
//   no factory (stock dual-OTA schemes, e.g. the IDE's default dual layout)
//       HOME = ota_0        TRANSIT = ota_1
//
// Nothing else changes: HOME is still the slot the launcher must run from, and
// TRANSIT is still the slot that gets overwritten so HOME stays safe.
static const esp_partition_t *bk_home() {
    const esp_partition_t *f = esp_partition_find_first(
        ESP_PARTITION_TYPE_APP, ESP_PARTITION_SUBTYPE_APP_FACTORY, nullptr);
    if (f) return f;
    return esp_partition_find_first(ESP_PARTITION_TYPE_APP,
                                    ESP_PARTITION_SUBTYPE_APP_OTA_0, nullptr);
}
static const esp_partition_t *bk_transit() {
    const esp_partition_t *f = esp_partition_find_first(
        ESP_PARTITION_TYPE_APP, ESP_PARTITION_SUBTYPE_APP_FACTORY, nullptr);
    const esp_partition_t *t = esp_partition_find_first(
        ESP_PARTITION_TYPE_APP,
        f ? ESP_PARTITION_SUBTYPE_APP_OTA_0 : ESP_PARTITION_SUBTYPE_APP_OTA_1, nullptr);
    if (t && f && t->address == f->address) return nullptr;
    return t;
}
static bool bk_is_home(const esp_partition_t *p) {
    const esp_partition_t *h = bk_home();
    return p && h && p->address == h->address;
}
static bool bk_head_ok(const esp_partition_t *p, const char **why) {
    if (!p) { if (why) *why = "no such slot"; return false; }
    uint8_t h[0x24];
    memset(h, 0, sizeof(h));
    if (esp_partition_read(p, 0, h, sizeof(h)) != ESP_OK) {
        if (why) *why = "read failed";
        return false;
    }
    return swap_head_ok(h, why);
}
static bool bk_verified(const esp_partition_t *p, uint32_t len, uint32_t want, const char **why) {
    if (!bk_head_ok(p, why)) return false;
    if (!len || !want) { if (why) *why = "no length/crc in the record"; return false; }
    if (len > p->size) { if (why) *why = "longer than the slot"; return false; }
    if (bk_crc_slot(p, len) != want) { if (why) *why = "crc mismatch"; return false; }
    return true;
}

// Slot -> slot copy of exactly len bytes: the clone (self -> TRANSIT) and the
// rollback (TRANSIT -> HOME).  Neither ever targets the running slot.
static bool bk_copy_slot(const esp_partition_t *src, const esp_partition_t *dst, uint32_t len) {
    if (!src || !dst || src == dst || !len || len > dst->size) return false;
    const size_t span = ((size_t)len + 4095u) & ~(size_t)4095u;
    if (span > dst->size) return false;
    if (esp_partition_erase_range(dst, 0, span) != ESP_OK) return false;
    uint8_t *buf = (uint8_t *)malloc(8192);
    if (!buf) return false;
    uint32_t off = 0;
    bool ok = true;
    while (off < len) {
        const size_t n = (len - off > 8192) ? 8192 : (size_t)(len - off);
        if (esp_partition_read(src, off, buf, n) != ESP_OK) { ok = false; break; }
        if (esp_partition_write(dst, off, buf, n) != ESP_OK) { ok = false; break; }
        off += (uint32_t)n;
        (void)esp_task_wdt_reset();
    }
    free(buf);
    return ok;
}
// Exact length of the app image at the start of a slot: header + segments +
// checksum + padding, plus the 32-byte appended SHA256 when the header says
// it is there.  used_span() scans the whole slot, so stale bytes above a
// smaller image (left by an older, larger build) made it report more than the
// 4 MB ota_0 slot and the launcher clone was refused.  The image itself is
// what has to fit, not the leftover flash behind it.
static uint32_t bk_image_len(const esp_partition_t *p) {
    if (!p) return 0;
    uint8_t h[24];
    if (esp_partition_read(p, 0, h, sizeof(h)) != ESP_OK) return 0;
    if (h[0] != 0xE9) return 0;
    const uint8_t segs = h[1];
    if (segs < 1 || segs > 16) return 0;
    uint32_t off = 24;
    for (uint8_t i = 0; i < segs; i++) {
        uint8_t sh[8];
        if (off + 8u > p->size) return 0;
        if (esp_partition_read(p, off, sh, sizeof(sh)) != ESP_OK) return 0;
        const uint32_t dl = (uint32_t)sh[4] | ((uint32_t)sh[5] << 8) |
                            ((uint32_t)sh[6] << 16) | ((uint32_t)sh[7] << 24);
        off += 8u;
        if (dl > p->size || off + dl > p->size) return 0;
        off += (dl + 3u) & ~3u;
    }
    off += 1u;                                   // checksum byte
    off = (off + 15u) & ~15u;                    // 16-byte alignment
    if (h[23]) {                                 // appended SHA256
        if (off + 32u > p->size) return 0;
        off += 32u;
    }
    return off;
}
static bool bk_clone_self(const esp_partition_t *self, const esp_partition_t *dst,
                          uint32_t &clen_out, uint32_t &ccrc_out) {
    if (!self || !dst || self == dst) return false;
    uint32_t total = bk_image_len(self);
    if (!total) total = used_span(self);
    if (!total || total > dst->size) return false;
    if (!bk_copy_slot(self, dst, total)) return false;
    clen_out = total;
    ccrc_out = bk_crc_slot(dst, total);
    return ccrc_out != 0;
}

// ---- v2.16: is this card image a copy of LauncherOS? -----------------------
// The app descriptor is the same in every Arduino build of this core (project
// "arduino-lib-builder", version "6671d0b"), so the name cannot tell the two
// firmwares apart.  Two checks can:
//   1. same length and CRC32 as the image in the running launcher slot;
//   2. SHA-256 equal to a published LauncherOS firmware build.
// The DualBoot switch refuses such a file before a single flash byte is erased.
static const char *const kLauncherSha[] = {
    "8f2386808434546f3ad9b7b6edad2913f5ab7b960ffdca2f0943f0e48469c263",  // 1.0.2
    "4a8322a2f73e0e694d48655ec068a7dcb04597b627a41c6454cdc847367f25fa",  // 1.0.3
    "ed4983863c89c46b6edd7293dc2bf207baf2575801b209326e6b9861dc417627",  // 1.0.4
};
static bool bk_launcher_file(const char *path, String &why) {
    if (!path || !path[0]) return false;
    // 1. the image in the running launcher slot, byte for byte
    const esp_partition_t *self = esp_ota_get_running_partition();
    const uint32_t rlen = bk_image_len(self);
    File f = SD_MMC.open(path, FILE_READ);
    if (!f || f.isDirectory()) { if (f) f.close(); return false; }
    const uint32_t flen = (uint32_t)f.size();
    f.close();
    if (rlen && flen == rlen && bk_crc_file(path, nullptr) == bk_crc_slot(self, rlen)) {
        why = "same bytes as the running launcher";
        USBSerial.printf("[swap] card image %s is the running launcher\n", path);
        return true;
    }
    // 2. a published LauncherOS build
    File g = SD_MMC.open(path, FILE_READ);
    if (!g) return false;
    uint8_t *buf = (uint8_t *)malloc(4096);
    if (!buf) { g.close(); return false; }
    mbedtls_sha256_context ctx;
    mbedtls_sha256_init(&ctx);
    mbedtls_sha256_starts(&ctx, 0);
    for (;;) {
        const int n = g.read(buf, 4096);
        if (n <= 0) break;
        mbedtls_sha256_update(&ctx, buf, (size_t)n);
        (void)esp_task_wdt_reset();
    }
    uint8_t got[32];
    mbedtls_sha256_finish(&ctx, got);
    mbedtls_sha256_free(&ctx);
    free(buf);
    g.close();
    char hex[65];
    for (int i = 0; i < 32; i++) snprintf(hex + i * 2, 3, "%02x", got[i]);
    hex[64] = 0;
    for (unsigned i = 0; i < sizeof(kLauncherSha) / sizeof(kLauncherSha[0]); i++)
        if (strcmp(hex, kLauncherSha[i]) == 0) {
            why = "published LauncherOS firmware";
            USBSerial.printf("[swap] card image %s is LauncherOS (sha256 %s)\n", path, hex);
            return true;
        }
    USBSerial.printf("[swap] card image %s sha256=%s (not LauncherOS)\n", path, hex);
    return false;
}
static bool bk_dualboot_image_ok(const char *path, String &why) {
    size_t len = 0;
    const char *w = nullptr;
    if (!swap_probe_image(path, &len, &w)) {
        why = String("DualBoot.bin will not boot: ") + (w ? w : "bad image");
        return false;
    }
    String lw;
    if (bk_launcher_file(path, lw)) {
        why = String("DualBoot.bin is LauncherOS, not DualBoot (") + lw + ")";
        return false;
    }
    return true;
}

static uint32_t bk_rec_crc(const BootRec &r) {
    char line[304];               // 160-char path + fields + markers
    snprintf(line, sizeof(line), "%d|%d|%d|%lu|%lu|%lu|%lu|%lu|%d|%d|%s",
             (int)BK_SV, (int)r.phase, (int)r.kind,
             (unsigned long)r.tx, (unsigned long)r.ilen, (unsigned long)r.icrc,
             (unsigned long)r.clen, (unsigned long)r.ccrc,
             (int)r.att, (int)r.why, r.path.c_str());
    return bk_crc(0, line, strlen(line));
}
static bool bk_rec_load(BootRec &r) {
    g_swapNvs.begin(BK_NS, true);
    const uint8_t sv = g_swapNvs.getUChar("sv", 0);
    r.phase = g_swapNvs.getUChar("st", 0);
    r.kind  = g_swapNvs.getUChar("kind", 0);
    r.tx    = g_swapNvs.getULong("tx", 0);
    r.ilen  = g_swapNvs.getULong("ilen", 0);
    r.icrc  = g_swapNvs.getULong("icrc", 0);
    r.clen  = g_swapNvs.getULong("clen", 0);
    r.ccrc  = g_swapNvs.getULong("ccrc", 0);
    r.att   = g_swapNvs.getUChar("att", 0);
    r.why   = g_swapNvs.getUChar("why", 0);
    r.path  = g_swapNvs.getString("path", "");
    const uint32_t rcrc = g_swapNvs.getULong("rcrc", 0);
    g_swapNvs.end();
    if (sv != BK_SV) return false;                // torn or foreign record
    if (r.phase > BK_INSTALLED) return false;     // nonsense phase
    if (r.kind > BK_KIND_DUALBOOT) return false;  // nonsense kind
    if (r.path.length() > 160) return false;
    if (rcrc != bk_rec_crc(r)) return false;      // payload does not match
    return true;
}
static void bk_rec_save(BootRec &r) {
    g_swapNvs.begin(BK_NS, false);
    g_swapNvs.putUChar("sv", 0);                  // invalid while we write
    g_swapNvs.putUChar("kind", r.kind);
    g_swapNvs.putULong("tx", r.tx);
    g_swapNvs.putString("path", r.path);
    g_swapNvs.putULong("ilen", r.ilen);
    g_swapNvs.putULong("icrc", r.icrc);
    g_swapNvs.putULong("clen", r.clen);
    g_swapNvs.putULong("ccrc", r.ccrc);
    g_swapNvs.putUChar("att", r.att);
    g_swapNvs.putUChar("why", r.why);
    g_swapNvs.putULong("rcrc", bk_rec_crc(r));
    g_swapNvs.putUChar("st", r.phase);            // phase after its payload
    g_swapNvs.putUChar("sv", BK_SV);              // valid marker last of all
    g_swapNvs.end();
}
static void bk_rec_clear() {
    g_swapNvs.begin(BK_NS, false);
    static const char *k[] = { "sv", "st", "kind", "tx", "path", "ilen", "icrc",
                               "clen", "ccrc", "att", "why", "rcrc",
                               "lswap", "lpath", "ltry", "lfrom" };  // legacy tail
    for (unsigned i = 0; i < sizeof(k) / sizeof(k[0]); i++) g_swapNvs.remove(k[i]);
    g_swapNvs.end();
    nextboot_clear();          // v2.16: the marker lives exactly as long as the transaction
}
static uint8_t bk_phase() {
    BootRec r;
    return bk_rec_load(r) ? r.phase : (uint8_t)BK_IDLE;
}
static void bk_report(BootRec &r) {
    USBSerial.printf("[lswap] tx=%lu stopped in %s: %s\n",
                     (unsigned long)r.tx, bk_phase_name(r.phase), bk_why_text(r.why));
    ptt_flash(String("Swap: ") + bk_why_text(r.why), 2600);
}

// ---- rollback: the only terminal state, and it targets HOME ---------------
static void bk_rollback(BootRec &r) {
    const esp_partition_t *home    = bk_home();
    const esp_partition_t *transit = bk_transit();
    USBSerial.printf("[lswap] tx=%lu rollback from %s: %s\n",
                     (unsigned long)r.tx, bk_phase_name(r.phase), bk_why_text(r.why));
    ptt_flash("Putting the launcher back", 1600);
    const char *why = nullptr;
    // v2.16: if the new image already landed in HOME and verifies, do not
    // overwrite it with the launcher copy -- aim the boot slot at it again.
    if (bk_verified(home, r.ilen, r.icrc, nullptr) && swap_commit(home)) {
        bk_rec_clear();
        USBSerial.printf("[lswap] tx=%lu kind=%s home holds the verified image, otadata -> factory, restarting\n",
                         (unsigned long)r.tx, bk_kind_name(r.kind));
        ptt_flash("Launching", 900);
        lvgl_pump();
        delay(250);
        esp_restart();
        return;
    }
    if (!bk_verified(transit, r.clen, r.ccrc, &why)) {
        r.why = BK_WHY_RB_VERIFY;                  // do not make it worse
        bk_rec_clear();
        bk_report(r);
        return;
    }
    if (!bk_copy_slot(transit, home, r.clen) ||
        !bk_verified(home, r.clen, r.ccrc, &why)) {
        r.why = BK_WHY_RB_WRITE;
        bk_rec_clear();                            // IDLE+TRANSIT self-heals
        bk_report(r);
        return;
    }
    if (!swap_commit(home)) {
        r.why = BK_WHY_BOOTSLOT;
        bk_rec_clear();
        bk_report(r);
        return;
    }
    bk_rec_clear();
    USBSerial.printf("[lswap] tx=%lu otadata -> factory, launcher restored\n",
                     (unsigned long)r.tx);
    ptt_flash("Launcher restored", 900);
    lvgl_pump();
    delay(300);
    esp_restart();
}

// A failure inside a phase either retries (record kept, reboot) or goes to the
// terminal state.  att was already bumped when the resolver entered.
static void bk_phase_failed(BootRec &r) {
    const uint8_t budget = (r.phase == BK_INSTALLED) ? BK_ATT_OTA : BK_ATT_WRITE;
    if (r.att >= budget) { bk_rollback(r); return; }
    USBSerial.printf("[lswap] tx=%lu %s on next boot (%u/%u): %s\n",
                     (unsigned long)r.tx, bk_phase_name(r.phase),
                     (unsigned)r.att, (unsigned)budget, bk_why_text(r.why));
    ptt_flash(String("Swap: ") + bk_why_text(r.why) + ", retrying", 2200);
    lvgl_pump();
    delay(500);
    esp_restart();
}

// ---- INSTALLING -> INSTALLED: HOME is written only while running TRANSIT ---
static void bk_install(BootRec &r) {
    const esp_partition_t *home = bk_home();
    if (!home) { r.why = BK_WHY_WRITE; bk_rec_clear(); bk_report(r); return; }
    if (!g_sd_ok) {                                // keep the record: insert card
        r.why = BK_WHY_NO_CARD;
        bk_rec_save(r);
        bk_report(r);
        return;
    }
    // v2.16: the DualBoot path never writes a LauncherOS copy into HOME.
    const bool db = (r.kind == BK_KIND_DUALBOOT);
    if (db) {
        String lw;
        if (bk_launcher_file(r.path.c_str(), lw)) {
            USBSerial.printf("[lswap] tx=%lu refused: %s is LauncherOS (%s)\n",
                             (unsigned long)r.tx, r.path.c_str(), lw.c_str());
            r.why = BK_WHY_NOT_DUALBOOT;
            bk_rollback(r);
            return;
        }
    }
    const char *verb = db ? "Installing DualBoot" : "Installing LauncherOS";
    r.phase = BK_INSTALLING;                       // commit point before any erase
    r.why   = BK_WHY_NONE;
    bk_rec_save(r);
    USBSerial.printf("[lswap] tx=%lu kind=%s phase=ARMED -> INSTALLING  %s -> slot %s (%s)  %lu B  crc 0x%08lX\n",
                     (unsigned long)r.tx, bk_kind_name(r.kind), r.path.c_str(),
                     swap_boot_name(home), db ? "DualBoot" : "LauncherOS",
                     (unsigned long)r.ilen, (unsigned long)r.icrc);
    ptt_flash(verb, 1200);
    if (!swap_write_image(r.path.c_str(), home, (size_t)r.ilen, verb)) {
        r.why = BK_WHY_WRITE;
        bk_rec_save(r);
        bk_phase_failed(r);
        return;
    }
    const char *why = nullptr;
    if (!bk_verified(home, r.ilen, r.icrc, &why)) {
        USBSerial.printf("[lswap] tx=%lu factory verify failed: %s\n",
                         (unsigned long)r.tx, why ? why : "?");
        r.why = BK_WHY_VERIFY;
        bk_rec_save(r);
        bk_phase_failed(r);
        return;
    }
    r.phase = BK_INSTALLED;
    bk_rec_save(r);
    USBSerial.printf("[lswap] tx=%lu write -> factory, verified  crc ok\n",
                     (unsigned long)r.tx);
    if (!swap_commit(home)) {                      // keep the note: retry 4 bytes
        r.why = BK_WHY_BOOTSLOT;
        bk_rec_save(r);
        bk_phase_failed(r);
        return;
    }
    bk_rec_clear();
    USBSerial.printf("[lswap] tx=%lu kind=%s otadata -> slot %s, %s '%s' launched\n",
                     (unsigned long)r.tx, bk_kind_name(r.kind), swap_boot_name(home),
                     db ? "DualBoot" : "LauncherOS", r.path.c_str());
    ptt_flash("Launching", 900);
    lvgl_pump();
    delay(250);
    esp_restart();
}

// ---- migration: adopt a note left behind by the old build -----------------
static bool bk_migrate_legacy(BootRec &r) {
    if (!swap_note_pending()) return false;
    const String p = swap_note_path();
    if (!p.length()) { bk_rec_clear(); return false; }
    const esp_partition_t *self    = esp_ota_get_running_partition();
    const esp_partition_t *transit = bk_transit();
    r = BootRec();
    r.tx    = (uint32_t)(millis() / 1000u) + 1u;
    r.path  = p;
    r.kind  = BK_KIND_DUALBOOT;     // v1.x notes only ever came from the switch
    r.why   = BK_WHY_RESUME;
    r.phase = bk_is_home(self) ? (uint8_t)BK_PREPARED : (uint8_t)BK_ARMED;
    if (transit) {
        const uint32_t span = used_span(transit);
        if (span) { r.clen = span; r.ccrc = bk_crc_slot(transit, span); }
    }
    size_t len = 0;
    if (g_sd_ok && swap_probe_image(p.c_str(), &len, nullptr) && len) {
        r.ilen = (uint32_t)len;
        r.icrc = bk_crc_file(p.c_str(), nullptr);
    }
    bk_rec_save(r);
    USBSerial.printf("[lswap] adopted legacy note tx=%lu as %s (%s)\n",
                     (unsigned long)r.tx, bk_phase_name(r.phase), p.c_str());
    return true;
}

// ---- the resolver: one entry point, called before the UI exists -----------
static void boot_resolve() {
    BootRec r;
    bool have = bk_rec_load(r);
    if (!have) {
        if (!bk_migrate_legacy(r)) {
            // v2.16: no live transaction.  A leftover marker is stale: read it,
            // act on it, and remove it.  "dualboot" while LauncherOS is running
            // means the switch did not start DualBoot.
            if (g_sd_ok) {
                const String stale = nextboot_read();
                if (stale.length()) {
                    const esp_partition_t *s = esp_ota_get_running_partition();
                    USBSerial.printf("[nextboot] stale marker '%s' cleared (running %s)\n",
                                     stale.c_str(), swap_boot_name(s));
                    if (stale == "dualboot" && bk_is_home(s)) {
                        USBSerial.println("[nextboot] dualboot marker but LauncherOS booted: switch did not take");
                        ptt_flash("DualBoot did not start", 2200);
                        lvgl_pump();
                    }
                    nextboot_clear();
                }
            }
            const esp_partition_t *self = esp_ota_get_running_partition();
            if (bk_is_home(self)) return;          // normal boot; setup anchors
            // IDLE + TRANSIT: the orphaned clone -- record lost, or the old
            // build's "give up" branch.  Hand the boot slot back instead of
            // drifting, which is the wedge users could not get out of.
            USBSerial.println("[lswap] orphaned clone in ota_0, checking factory");
            if (bk_head_ok(bk_home(), nullptr) && swap_commit(bk_home())) {
                USBSerial.println("[lswap] otadata -> factory, restarting");
                ptt_flash("Back to LauncherOS", 800);
                lvgl_pump();
                delay(200);
                esp_restart();
            }
            USBSerial.println("[lswap] factory will not verify, staying on the copy");
            r.why = BK_WHY_ORPHAN_HOME;
            bk_report(r);
            return;
        }
    }

    const esp_partition_t *self = esp_ota_get_running_partition();
    const bool in_home = bk_is_home(self);
    // v2.16: the card marker and the record must name the same firmware before
    // any flash is written.  Missing or different -> stop and change nothing.
    {
        const String nb = nextboot_read();
        if (nb != bk_kind_name(r.kind)) {
            USBSerial.printf("[lswap] tx=%lu kind=%s marker='%s' mismatch -> stopping\n",
                             (unsigned long)r.tx, bk_kind_name(r.kind), nb.c_str());
            r.why = BK_WHY_MARKER;
            if (r.phase == BK_INSTALLING || r.phase == BK_INSTALLED) { bk_rollback(r); return; }
            bk_rec_clear();
            bk_report(r);
            if (!in_home && bk_head_ok(bk_home(), nullptr) && swap_commit(bk_home())) {
                ptt_flash("Switch stopped: card marker mismatch", 1800);
                lvgl_pump();
                delay(200);
                esp_restart();
            }
            return;
        }
    }
    const uint8_t budget = (r.phase == BK_PREPARED || r.phase == BK_INSTALLED)
                         ? BK_ATT_OTA : BK_ATT_WRITE;

    USBSerial.printf("[lswap] tx=%lu kind=%s phase=%s running=%s att=%u/%u\n",
                     (unsigned long)r.tx, bk_kind_name(r.kind), bk_phase_name(r.phase),
                     in_home ? "factory" : "ota_0",
                     (unsigned)r.att, (unsigned)budget);
    if (r.att >= budget) {
        USBSerial.printf("[lswap] tx=%lu budget spent in %s\n",
                         (unsigned long)r.tx, bk_phase_name(r.phase));
        if (r.phase == BK_INSTALLING || r.phase == BK_INSTALLED) { bk_rollback(r); return; }
        if (!r.why) r.why = BK_WHY_RESUME;
        bk_rec_clear();
        bk_report(r);
        return;
    }
    r.att++;
    bk_rec_save(r);

    switch (r.phase) {
    case BK_PREPARED:
        if (in_home) {
            if (swap_commit(bk_transit())) {
                r.phase = BK_ARMED;
                bk_rec_save(r);
                USBSerial.printf("[lswap] tx=%lu otadata -> ota_0, restarting\n",
                                 (unsigned long)r.tx);
                ptt_flash("Restarting to finish", 700);
                lvgl_pump();
                delay(150);
                esp_restart();
            }
            r.why = BK_WHY_BOOTSLOT;               // resolver re-arms next boot
            bk_rec_save(r);
            bk_report(r);
        } else {
            r.phase = BK_ARMED;                    // otadata took, record did not
            bk_rec_save(r);
            boot_resolve();
        }
        return;

    case BK_ARMED:
        if (!in_home) { bk_install(r); return; }
        // the bootloader fell back: the clone would not boot
        r.why = BK_WHY_CLONE_UNBOOTABLE;
        if (r.att < 2 && bk_head_ok(bk_transit(), nullptr) && swap_commit(bk_transit())) {
            USBSerial.printf("[lswap] tx=%lu re-arming the copy once more\n",
                             (unsigned long)r.tx);
            delay(100);
            esp_restart();
        }
        bk_rec_clear();
        bk_report(r);
        return;

    case BK_INSTALLING:
        if (!in_home) { bk_install(r); return; }
        // fell back to HOME and HOME boots: the image may already be there
        if (bk_verified(bk_home(), r.ilen, r.icrc, nullptr)) {
            r.phase = BK_INSTALLED;
            r.why   = BK_WHY_NONE;
            bk_rec_save(r);
            if (swap_commit(bk_home())) { bk_rec_clear(); esp_restart(); }
            bk_rollback(r);
            return;
        }
        r.why = BK_WHY_VERIFY;
        bk_rec_save(r);
        bk_rollback(r);
        return;

    case BK_INSTALLED:
        if (in_home) {
            bk_rec_clear();
            USBSerial.printf("[lswap] tx=%lu launcher is in factory, transaction closed\n",
                             (unsigned long)r.tx);
            return;
        }
        if (swap_commit(bk_home())) {
            bk_rec_clear();
            USBSerial.printf("[lswap] tx=%lu otadata -> factory, restarting\n",
                             (unsigned long)r.tx);
            ptt_flash("Launching", 700);
            lvgl_pump();
            delay(150);
            esp_restart();
        }
        r.why = BK_WHY_BOOTSLOT;
        bk_rec_save(r);
        bk_phase_failed(r);
        return;

    default:
        bk_rec_clear();
        return;
    }
}

// ---- IDLE -> PREPARED: preconditions, clone, record, arm ------------------
// Runs while executing from HOME.  Nothing is written until every check passes.
// v2.16: private to the two named entry points (launcher_update_install and
// dualboot_switch_install).  Each one passes its own kind, image and target.
static bool bk_prepare_image(const char *path, uint8_t kind) {
    if (kind != BK_KIND_LAUNCHER && kind != BK_KIND_DUALBOOT) {
        g_x_last = "Internal error: no switch kind. Nothing was changed.";
        g_x_orb = 2; x_finish_info();
        return false;
    }
    if (kind == BK_KIND_DUALBOOT) {
        String dwhy;
        if (!bk_dualboot_image_ok(path, dwhy)) {
            g_x_last = String("Switch stopped. ") + dwhy + ". Nothing was changed.";
            g_x_orb = 2; x_finish_info();
            return false;
        }
    }
    const esp_partition_t *home    = bk_home();
    const esp_partition_t *transit = bk_transit();
    const esp_partition_t *self    = esp_ota_get_running_partition();
    if (!home || !transit || !self) {
        g_x_last = "This partition table has no second app slot to swap into.";
        g_x_orb = 2; x_finish_info();
        return false;
    }
    if (!bk_is_home(self)) {
        g_x_last = "The launcher must be running from its home slot to move itself.";
        g_x_orb = 2; x_finish_info();
        return false;
    }
    if (bk_phase() != BK_IDLE) {
        g_x_last = "A swap is already in progress. Reboot to let it finish.";
        g_x_orb = 2; x_finish_info();
        return false;
    }
    size_t len = 0;
    const char *why = nullptr;
    if (!swap_probe_image(path, &len, &why)) {
        g_x_last = String("That image will not boot: ") +
                   (why ? why : "not an app image") + ".";
        g_x_orb = 2; x_finish_info();
        return false;
    }
    if (!len || len > home->size) {
        g_x_last = "That image does not fit the launcher slot.";
        g_x_orb = 2; x_finish_info();
        return false;
    }
    const uint32_t icrc = bk_crc_file(path, nullptr);
    if (!icrc) {
        g_x_last = "Could not read the image off the card.";
        g_x_orb = 2; x_finish_info();
        return false;
    }

    BootRec r;
    r.tx    = (uint32_t)(millis() / 1000u) + 1u;
    r.path  = path;
    r.kind  = kind;
    r.ilen  = (uint32_t)len;
    r.icrc  = icrc;
    r.phase = BK_PREPARED;
    USBSerial.printf("[lswap] tx=%lu kind=%s phase=IDLE -> PREPARED  image=%s target slot=%s  %lu B  crc 0x%08lX\n",
                     (unsigned long)r.tx, bk_kind_name(kind), path, swap_boot_name(home),
                     (unsigned long)r.ilen, (unsigned long)r.icrc);
    ptt_flash("Moving the launcher aside", 1200);
    bool transit_ok = bk_clone_self(home, transit, r.clen, r.ccrc) &&
                      bk_verified(transit, r.clen, r.ccrc, &why);
    if (!transit_ok) {
        // A launcher image can be larger than the transit slot (the current
        // LauncherOS is ~4.25 MB, ota_0 is 4 MB), so the rollback clone does
        // not fit.  The new image itself fits: boot into it instead of a copy
        // of ourselves.  It speaks the same transaction and writes DualBoot.bin
        // into HOME on the next boot, so the install still finishes the same way.
        r.clen = 0; r.ccrc = 0;
        const uint32_t span = ((uint32_t)len + 4095u) & ~(uint32_t)4095u;
        if (len <= transit->size && span <= transit->size &&
            swap_write_image(path, transit, (size_t)len, "Preparing update") &&
            bk_verified(transit, (uint32_t)len, icrc, &why)) {
            r.clen = (uint32_t)len;
            r.ccrc = icrc;
            transit_ok = true;
            USBSerial.printf("[lswap] tx=%lu launcher is larger than the spare slot; new image %u B goes to ota_0\n",
                             (unsigned long)r.tx, (unsigned)len);
            ptt_flash("Preparing update", 900);
            lvgl_pump();
        }
    }
    if (!transit_ok) {
        USBSerial.printf("[lswap] tx=%lu clone failed: %s\n",
                         (unsigned long)r.tx, why ? why : "write");
        r.why = BK_WHY_CLONE_UNBOOTABLE;
        bk_rec_clear();                            // nothing was armed
        g_x_last = "Copying the launcher to the spare slot failed. Nothing was switched.";
        g_x_orb = 2; x_finish_info();
        ptt_flash("Swap failed", 2200);
        return false;
    }
    USBSerial.printf("[lswap] tx=%lu clone -> ota_0 %lu B  crc ok\n",
                     (unsigned long)r.tx, (unsigned long)r.clen);
    // v2.16: the SD marker is written here, just before the reboot, and only
    // with this transaction's kind ("launcher" or "dualboot").
    if (!nextboot_write(kind)) {
        r.why = BK_WHY_WRITE;
        bk_rec_clear();
        g_x_last = "Could not write " NEXTBOOT_FILE ". Nothing was switched.";
        g_x_orb = 2; x_finish_info();
        ptt_flash("Swap failed", 2200);
        return false;
    }
    bk_rec_save(r);                                // commit point of PREPARED
    if (!swap_commit(transit)) {
        r.why = BK_WHY_BOOTSLOT;                   // resolver re-arms next boot
        bk_rec_save(r);
        g_x_last = "Could not select the spare slot. Reboot will retry.";
        g_x_orb = 2; x_finish_info();
        return false;
    }
    r.phase = BK_ARMED;
    bk_rec_save(r);
    USBSerial.printf("[lswap] tx=%lu otadata -> ota_0, restarting\n",
                     (unsigned long)r.tx);
    ptt_flash("Restarting to finish", 900);
    lvgl_pump();
    delay(250);
    esp_restart();
    return false;
}

// ---- v2.16: the two named entry points, each with its own image and target --
// DualBoot switch.  Image: /WATCH/DualBoot/DualBoot.bin (swap_pick_image()).
// Target: factory (HOME) -- DualBoot's own resolver forces factory, so this
// and the launcher update both end there; the next-boot marker names which
// firmware is allowed in it.  This is the ONLY writer of the "dualboot"
// marker.  It refuses any LauncherOS copy before a flash byte is erased.
static bool dualboot_switch_install(const char *img) {
    if (!g_sd_ok) {
        g_x_last = "No SD card, so I cannot install anything.";
        g_x_orb = 2; x_finish_info();
        return false;
    }
    const char *path = (img && img[0]) ? img : swap_pick_image();
    if (!path) {
        g_x_last = "DualBoot.bin is not in WATCH/DualBoot on the card.";
        g_x_orb = 2; x_finish_info();
        return false;
    }
    String why;
    if (!bk_dualboot_image_ok(path, why)) {
        USBSerial.printf("[swap] refused %s: %s\n", path, why.c_str());
        g_x_last = String("Switch stopped. ") + why + ". Nothing was changed.";
        g_x_orb = 2; x_finish_info();
        ptt_flash("Not DualBoot", 2200);
        return false;
    }
    USBSerial.printf("[swap] DUALBOOT switch: image=%s target slot=%s kind=dualboot\n",
                     path, swap_boot_name(bk_home()));
    return bk_prepare_image(path, BK_KIND_DUALBOOT);
}

// -------------------------------------------------------- voice / UI entry ---
// No dialog means no undo, so arming is separate from installing: everything
// that can be checked without touching flash happens here, then a 5 s window
// runs where any other command (or "cancel") aborts.
static void swap_arm() {
    if (g_swapArmMs) {
        g_x_last = "A slot swap is already waiting.";
        g_x_orb = 0; x_finish_info(); return;
    }
    if (!g_sd_ok) {
        g_x_last = "No SD card, so I cannot install anything.";
        g_x_orb = 2; x_finish_info(); return;
    }
    const char *img = swap_pick_image();
    if (!img) {
        g_x_last = "DualBoot.bin is not in WATCH/DualBoot on the card.";
        g_x_orb = 2; x_finish_info(); return;
    }
    size_t len = 0;
    const char *why = nullptr;
    if (!swap_probe_image(img, &len, &why)) {
        g_x_last = String("That DualBoot.bin will not boot: ") +
                   (why ? why : "not an app image") + ".";
        g_x_orb = 2; x_finish_info(); return;
    }
    String lwhy;
    if (bk_launcher_file(img, lwhy)) {
        USBSerial.printf("[swap] refused: %s is LauncherOS (%s)\n", img, lwhy.c_str());
        g_x_last = "WATCH/DualBoot/DualBoot.bin is LauncherOS, not DualBoot. "
                   "Copy the real DualBoot.bin to the card and say Dual Boot again.";
        g_x_orb = 2; x_finish_info(); return;
    }
    const esp_partition_t *self = esp_ota_get_running_partition();
    const esp_partition_t *dst = swap_other_app(self);
    if (!self || !dst || dst == self || len > dst->size) {
        g_x_last = "This layout has no second app slot for that image.";
        g_x_orb = 2; x_finish_info(); return;
    }
    if (g_has_pmu && g_batt_pct >= 0 && g_batt_pct < SWAP_MIN_PCT && !g_charging) {
        char b[96];
        snprintf(b, sizeof(b), "Battery %d%%. Charge to %d%% or plug in first.",
                 g_batt_pct, SWAP_MIN_PCT);
        g_x_last = b; g_x_orb = 2; x_finish_info(); return;
    }
    g_swapArmMs   = millis() | 1;        // never 0: 0 means "not armed"
    g_swapImgPath = img;
    g_swapLastSec = -1;
    pm_activity("slot swap armed");
    USBSerial.printf("[swap] armed: %s (%u B) target slot=factory kind=dualboot\n",
                     img, (unsigned)len);
    g_x_last = "Installing DualBoot into the launcher slot in 5 s. Say cancel, or any "
               "other command, to stop. One reboot, about 20 s, do not power off.";
    g_x_orb = 1; x_finish_info();
}

// Returns true when something was actually cancelled.
// The way back is a reboot, not a write, so it is armed the same way: 5 s to
// change your mind, and nothing is touched until the window closes.
static void swap_arm_back() {
    if (g_swapArmMs) {
        g_x_last = "A slot change is already waiting.";
        g_x_orb = 0; x_finish_info(); return;
    }
    const esp_partition_t *self = esp_ota_get_running_partition();
    const esp_partition_t *other = swap_other_app(self);
    if (!other || other == self) {
        g_x_last = "There is no other slot to boot.";
        g_x_orb = 2; x_finish_info(); return;
    }
    if (!swap_verify_slot(other)) {
        g_x_last = "The other slot holds nothing bootable. Say Dual Boot to install one.";
        g_x_orb = 2; x_finish_info(); return;
    }
    g_swapBack    = true;
    g_swapImgPath = nullptr;
    g_swapArmMs   = millis() | 1;
    g_swapLastSec = -1;
    pm_activity("back to dualboot armed");
    g_x_last = "Booting DualBoot in 5 s. Say cancel to stay here.";
    g_x_orb = 1; x_finish_info();
}

static bool swap_abort(const char *why) {
    if (!g_swapArmMs) return false;
    g_swapArmMs = 0;
    g_swapImgPath = nullptr;
    g_swapBack    = false;
    g_swapLastSec = -1;
    USBSerial.printf("[swap] cancelled (%s)\n", why ? why : "cancel");
    g_x_last = String("Slot swap cancelled") +
               (why && *why ? String(" - ") + why : String("")) +
               ". Nothing was written.";
    g_x_orb = 0; x_finish_info();
    ptt_flash("Cancelled", 1200);
    return true;
}

// Runs every loop(), never inside an LVGL event: the installer erases and writes
// flash and pumps the panel while it does.
static void swap_service() {
    if (!g_swapArmMs || g_swapBusy) return;
    const uint32_t now = millis();
    const int32_t  age = (int32_t)(now - g_swapArmMs);   // signed: see the pm_* notes
    if (age < 0) { g_swapArmMs = now | 1; return; }       // clock went backwards
    int32_t left = (SWAP_CONFIRM_MS - age + 999) / 1000;
    if (left < 0) left = 0;
    if (left != g_swapLastSec) {
        g_swapLastSec = left;
        char b[48];
        snprintf(b, sizeof(b), g_swapBack ? "Booting DualBoot in %d"
                                          : "Installing Dual Boot in %d", (int)left);
        ptt_flash(String(b), 1400);
    }
    if (age < SWAP_CONFIRM_MS) return;
    const char *img = g_swapImgPath;
    const bool  back = g_swapBack;
    g_swapBack = false;
    g_swapArmMs = 0;
    g_swapImgPath = nullptr;
    g_swapLastSec = -1;
    if (!img && !back) return;
    g_swapBusy = true;
    if (back) {
        USBSerial.println("[swap] window closed, handing back to DualBoot");
        const char *why = nullptr;
        swap_back_to_dualboot(nullptr, &why);        // reboots; returns only on failure
        g_swapBusy = false;
        g_x_last = String("Could not boot DualBoot") +
                   (why ? String(": ") + why : String("")) + ".";
        g_x_orb = 2; x_finish_info();
        ptt_flash("No DualBoot", 2000);
        return;
    }
    USBSerial.println("[swap] window closed, installing");
    if (!dualboot_switch_install(img)) {
        g_swapBusy = false;
        g_x_last = "Slot swap failed. Nothing was rebooted and the launcher is intact.";
        g_x_orb = 2; x_finish_info();
        ptt_flash("Swap failed", 2000);
        return;
    }
    g_swapBusy = false;
}


// ============================================================================
//  boot
// ============================================================================
// ============================================================================
//  v2.8 SD MOUNT  --  ported from DualBoot's sd_bootstrap()
// ============================================================================
// A card that has just been powered up (or pushed in while the watch was
// already running) does not always answer the first CMD0, and one failed
// begin() used to leave the launcher with no apps, no wallpapers and no
// WATCH/wifi/config.txt -- which also reads as "Wi-Fi is broken", because
// that file is where the network list comes from.
//
// Three attempts, with the pins re-applied between them, exactly the way the
// DualBoot launcher does it.  1-bit mode on D0 only, which is what the board's
// slot is wired for.
static bool sd_mount() {
    SD_MMC.setPins(SDMMC_CLK, SDMMC_CMD, SDMMC_DATA);
    bool ok = false;
    for (uint8_t attempt = 1; attempt <= 3 && !ok; attempt++) {
        ok = SD_MMC.begin("/sdcard", true);
        if (ok) {
            USBSerial.printf("[sd] mounted on attempt %u\n", (unsigned)attempt);
            break;
        }
        USBSerial.printf("[sd] mount attempt %u failed\n", (unsigned)attempt);
        delay(80);
        SD_MMC.setPins(SDMMC_CLK, SDMMC_CMD, SDMMC_DATA);
    }
    if (!ok) {
        USBSerial.println("[sd] mount failed -- card seated?  CLK=2 CMD=1 D0=3  ALDO3=3V3");
        return false;
    }
    if (!SD_MMC.exists("/WATCH")) SD_MMC.mkdir("/WATCH");
    return true;
}

// v2.13d: drop the card when the panel goes black.  The face wallpaper is a
// decoded lv_img_dsc_t in PSRAM and every article / puzzle / app path is in
// flash, so nothing on the dark screen needs the card.  g_sd_ok is left alone:
// it means "this watch has a working card", which is still true while asleep.
static bool g_sd_asleep = false;
static void sd_sleep(const char *why) {
#if SD_SLEEP_WHEN_DARK
    if (!g_sd_ok || g_sd_asleep) return;
    if (g_pttListening) return;          // never pull the bus from a live session
    SD_MMC.end();
    g_sd_asleep = true;
    USBSerial.printf("[sd] unmounted (%s) - card rail idle\n", why ? why : "dark");
#endif
}
static void sd_wake() {
    if (!g_sd_asleep) return;
    g_sd_asleep = false;
    if (sd_mount()) {
        g_sd_ok = true;
        USBSerial.println("[sd] remounted after wake");
    } else {
        g_sd_ok = false;
        USBSerial.println("[sd] remount failed - Settings > Cards > Rescan");
    }
}

// ============================================================================
//  SOFTWARE UPDATE -- Stable / Experimental over the DualCore catalogue Worker
// ----------------------------------------------------------------------------
//  Settings > Update Now and a swipe down on the Battery screen open the
//  update panel.  Opening the panel never touches WiFi: only the "Check for
//  updates" button starts WiFi and the check (and the 03:00 night check, which
//  is its own WiFi use).  The panel has a channel choice: Stable (default) or
//  Experimental (manual choice only).  Calls:
//      GET /v1/channel/<channel>             channel file (R2 DualCore/Latest/<channel>.json)
//      GET /v1/channel/<channel>/release     release.json (the file release_path names)
//      GET /v1/channel/<channel>/file/<url>  one file listed in files[]
//  A manifest is refused when its channel does not match the selected channel,
//  when a sha256 is not 64 hex characters, when a size is missing or too
//  large, or when a module destination is not under /WATCH/bin/.
//
//  Storage contract:
//   * modules stage in /WATCH/updates/stage/<name> and install to /WATCH/bin/...
//   * LauncherOS.bin stages at /WATCH/DualBoot/LauncherOS.bin and is installed
//     straight from that path by launcher_update_install(): target factory
//     (HOME), marker /WATCH/nextboot.txt = "launcher".  /WATCH/DualBoot/
//     DualBoot.bin is the DualBoot firmware and the update never writes it.
//   * The DualBoot switch is the other entry point, dualboot_switch_install():
//     image /WATCH/DualBoot/DualBoot.bin, target factory (HOME), marker
//     "dualboot".  It refuses a file that is a LauncherOS copy.
//   * Both go through bk_prepare_image(): clone the running launcher into
//     ota_0 (rollback copy), reboot into the clone, write the image into the
//     factory slot, check head + CRC, aim the boot slot at factory, reboot.
//     A failed check rolls the old launcher back.
//   * every outcome goes to /WATCH/updates/updates.json
//     (time, channel, release, files, result) and the installed version state
//     goes to /WATCH/updates/installed.json + NVS.
//   * "complete" is written only after the commit.  A firmware update writes
//     "reboot_required" before the reboot and "complete" after the new
//     firmware is running (see upd_boot_finalize()).
//
//  Silent Night Check: at 03:00, while charging and with the backlight off,
//  the launcher checks the Stable channel when at least N days (default 20)
//  have passed since the last check.  If a prerequisite is not met it defers.
// ============================================================================
#define UPD_BASE           "https://dualcore-catalogue.dualcore-connect.workers.dev"
#define UPD_CH_DEFAULT     "stable"
#define UPD_LOCAL_VERSION  "1.0.0"         // DualCore 1.0.0 runs here
#define UPD_DIR            "/WATCH/updates"
#define UPD_STAGE_DIR      "/WATCH/updates/stage"
#define UPD_HISTORY_FILE   "/WATCH/updates/updates.json"
#define UPD_INSTALLED_FILE "/WATCH/updates/installed.json"
#define UPD_LCH_STAGE      "/WATCH/DualBoot/LauncherOS.bin"
#define UPD_LCH_PART       "/WATCH/DualBoot/LauncherOS.bin.part"
#define UPD_DB_PATH        "/WATCH/DualBoot/DualBoot.bin"   // v2.16: real DualBoot firmware
#define UPD_DB_BAK         "/WATCH/DualBoot/DualBoot.bak"
#define UPD_MAX_FILES      12
#define UPD_MAX_FILE_SIZE  (12UL * 1024UL * 1024UL)
#define UPD_DEF_DAYS       20
#define UPD_NIGHT_HOUR     3
#define UPD_NIGHT_RETRY_MS (30UL * 60000UL)
#define UPD_SCROLL_Y       294
#define UPD_SCROLL_H_FULL  116      // no Update Now button: info fills the space
#define UPD_SCROLL_H_SAVE  72       // Update Now button shown above Back/Check

// ---- v2.16: LauncherOS update entry point ----------------------------------
// Image: UPD_LCH_STAGE (the staged LauncherOS.bin).  Target: factory (HOME).
// This is the ONLY writer of the "launcher" marker; it can never write
// "dualboot" and it never touches /WATCH/DualBoot/DualBoot.bin.
static bool launcher_update_install() {
    if (!g_sd_ok) {
        g_x_last = "No SD card, so I cannot install anything.";
        g_x_orb = 2; x_finish_info();
        return false;
    }
    if (!SD_MMC.exists(UPD_LCH_STAGE)) {
        g_x_last = "The downloaded LauncherOS.bin is not on the card.";
        g_x_orb = 2; x_finish_info();
        return false;
    }
    USBSerial.printf("[upd] LAUNCHER update: image=%s target slot=%s kind=launcher\n",
                     UPD_LCH_STAGE, swap_boot_name(bk_home()));
    return bk_prepare_image(UPD_LCH_STAGE, BK_KIND_LAUNCHER);
}

enum UpdState {
    US_IDLE, US_CHECK, US_UPTODATE, US_AVAIL, US_DOWNLOAD,
    US_VERIFY, US_INSTALL, US_COMPLETE, US_REBOOT, US_ERROR
};
static const char *upd_state_name(int s) {
    switch (s) {
        case US_IDLE:     return "Idle";
        case US_CHECK:    return "Checking";
        case US_UPTODATE: return "Up to date";
        case US_AVAIL:    return "Update available";
        case US_DOWNLOAD: return "Downloading";
        case US_VERIFY:   return "Verifying";
        case US_INSTALL:  return "Installing";
        case US_COMPLETE: return "Complete";
        case US_REBOOT:   return "Reboot required";
        case US_ERROR:    return "Error";
    }
    return "Idle";
}

struct UpdFile {
    String filename, type, component, version, destination, sha256, url, result;
    uint32_t size;
    bool required, launcher, dualboot;
};
static UpdFile  g_upd_files[UPD_MAX_FILES];
static int      g_upd_file_count = 0;
static String   g_upd_release, g_upd_notes;
static String   g_upd_ch_sel = UPD_CH_DEFAULT;
static int      g_upd_ver_now[3] = {0, 0, 0}, g_upd_ver_new[3] = {0, 0, 0};
static bool     g_upd_available = false;
static bool     g_upd_busy = false;
static bool     g_upd_locked = false;        // install started: channel is fixed
static bool     g_upd_joined_wifi = false;
static bool     g_upd_want_check = false, g_upd_want_install = false;
static bool     g_upd_night_busy = false, g_upd_night_mode = false;
static bool     g_upd_last_failed = false;
static uint32_t g_upd_night_next_try = 0;
static int      g_upd_state = US_IDLE;
static lv_obj_t *g_upd_modal = nullptr, *g_upd_state_lbl = nullptr, *g_upd_status = nullptr;
static lv_obj_t *g_upd_info = nullptr, *g_upd_bar = nullptr, *g_upd_pct = nullptr;
static lv_obj_t *g_upd_pkg = nullptr, *g_upd_bytes = nullptr, *g_upd_speed = nullptr;
static lv_obj_t *g_upd_install = nullptr, *g_upd_ch_btn[2] = {nullptr, nullptr};
static lv_obj_t *g_upd_check = nullptr, *g_upd_scroll = nullptr;
static lv_obj_t *g_upd_inst_val = nullptr, *g_upd_latest_val = nullptr, *g_upd_last_lbl = nullptr;
// Update centre pages: 0 home, 1 OS detail, 2 update settings, 3 update logs.
static lv_obj_t *g_upd_page[4] = {nullptr, nullptr, nullptr, nullptr};
static lv_obj_t *g_upd_sub_s = nullptr;                 // hero subtitle
static lv_obj_t *g_upd_tile_sub[3] = {nullptr, nullptr, nullptr};
static lv_obj_t *g_upd_dt_title = nullptr, *g_upd_dt_name = nullptr, *g_upd_dt_pill = nullptr;
static lv_obj_t *g_upd_dt_pill_lbl = nullptr;           // label inside the pill box
static lv_obj_t *g_upd_dt_meta = nullptr, *g_upd_dt_ver = nullptr, *g_upd_whats = nullptr;
static lv_obj_t *g_upd_dt_tabs[3] = {nullptr, nullptr, nullptr};
static lv_obj_t *g_upd_dt_body[3] = {nullptr, nullptr, nullptr};
static lv_obj_t *g_upd_logs_list = nullptr, *g_upd_sw_night = nullptr, *g_upd_dd_days = nullptr;
static lv_obj_t *g_upd_clog = nullptr, *g_upd_tile[3] = {nullptr, nullptr, nullptr};
static int g_upd_lib_total = 0, g_upd_lib_stable = 0, g_upd_lib_exp = 0;
static bool g_upd_lib_ok = false;
static int g_upd_page_cur = 0, g_upd_tab_cur = 0;
static void cards_on_night_upd_cb(lv_event_t *e);
static void cards_on_upd_days_cb(lv_event_t *e);
static void upd_show_page(int p);
static void upd_show_tab(int t);
static void upd_logs_load();
static void upd_show_info();

// ---- NVS settings + installed version state --------------------------------
static const int kUpdDayChoices[] = {1, 7, 14, 20, 30, 60};
static bool upd_night_on() {
    g_prefs.begin("dcw", true);
    bool v = g_prefs.getBool("upd_auto", true);
    g_prefs.end();
    return v;
}
static void upd_night_on_set(bool v) {
    g_prefs.begin("dcw", false);
    g_prefs.putBool("upd_auto", v);
    g_prefs.end();
}
static int upd_days_get() {
    g_prefs.begin("dcw", true);
    String s = g_prefs.getString("upd_days", String(UPD_DEF_DAYS));
    g_prefs.end();
    long d = s.toInt();
    if (d < 1) d = UPD_DEF_DAYS;
    if (d > 365) d = 365;
    return (int)d;
}
static void upd_days_set(int d) {
    g_prefs.begin("dcw", false);
    g_prefs.putString("upd_days", String(d));
    g_prefs.end();
}
static int upd_days_index() {
    int d = upd_days_get();
    int best = 3, best_delta = 0x7FFFFFFF;
    for (int i = 0; i < 6; i++) {
        int delta = abs(kUpdDayChoices[i] - d);
        if (delta < best_delta) { best_delta = delta; best = i; }
    }
    return best;
}
static uint32_t upd_last_check_get() {
    g_prefs.begin("dcw", true);
    String s = g_prefs.getString("upd_last", "");
    g_prefs.end();
    if (!s.length()) return 0;
    return (uint32_t)strtoul(s.c_str(), nullptr, 10);
}
static void upd_mark_checked() {
    time_t t = time(nullptr);
    if (t < (time_t)TIME_VALID_MIN) return;
    g_prefs.begin("dcw", false);
    g_prefs.putString("upd_last", String((uint32_t)t));
    g_prefs.end();
}
static String upd_installed_ver_get() {
    g_prefs.begin("dcw", true);
    String v = g_prefs.getString("upd_ver", UPD_LOCAL_VERSION);
    g_prefs.end();
    if (!v.length()) v = UPD_LOCAL_VERSION;
    return v;
}
static void upd_installed_ver_set(const String &v) {
    g_prefs.begin("dcw", false);
    g_prefs.putString("upd_ver", v);
    g_prefs.end();
}
static void upd_pend_set(const String &ver, const String &rel, const String &ch,
                         uint32_t size, const String &sha) {
    g_prefs.begin("dcw", false);
    g_prefs.putString("upd_pend", ver);
    g_prefs.putString("upd_pend_rel", rel);
    g_prefs.putString("upd_pend_ch", ch);
    g_prefs.putULong("upd_pend_size", (unsigned long)size);
    g_prefs.putString("upd_pend_sha", sha);
    g_prefs.end();
}
static void upd_pend_clear() {
    g_prefs.begin("dcw", false);
    g_prefs.putString("upd_pend", "");
    g_prefs.putULong("upd_pend_size", 0);
    g_prefs.putString("upd_pend_sha", "");
    g_prefs.end();
}

// ---- small UI helpers -------------------------------------------------------
static void upd_pump(uint32_t ms) {
    uint32_t t0 = millis();
    do { lv_timer_handler(); delay(5); } while (millis() - t0 < ms);
}
static void upd_status(const String &s) {
    USBSerial.printf("[upd] %s\n", s.c_str());
    if (g_upd_status) lv_label_set_text(g_upd_status, s.c_str());
    lv_timer_handler();
}
static void upd_bar(uint32_t done, uint32_t total) {
    if (!g_upd_bar) return;
    int pct = total ? (int)((done * 100UL) / total) : 0;
    if (pct < 0) pct = 0;
    if (pct > 100) pct = 100;
    lv_bar_set_value(g_upd_bar, pct, LV_ANIM_OFF);
    char b[12]; snprintf(b, sizeof(b), "%d%%", pct);
    if (g_upd_pct) lv_label_set_text(g_upd_pct, b);
    lv_timer_handler();
}
static String upd_size_str(uint32_t bytes) {
    char b[24];
    if (bytes >= 1024UL * 1024UL)
        snprintf(b, sizeof(b), "%.1f MB", (double)bytes / (1024.0 * 1024.0));
    else
        snprintf(b, sizeof(b), "%lu KB", (unsigned long)((bytes + 1023UL) / 1024UL));
    return String(b);
}
static void upd_bytes(uint32_t done, uint32_t total) {
    if (!g_upd_bytes) return;
    String s = upd_size_str(done) + " / " + upd_size_str(total);
    lv_label_set_text(g_upd_bytes, s.c_str());
    lv_timer_handler();
}
static void upd_speed_clear() {
    if (g_upd_speed) lv_label_set_text(g_upd_speed, "");
}
static void upd_pkg_set(const String &name) {
    if (!g_upd_pkg) return;
    String s = "Package: " + name;
    lv_label_set_text(g_upd_pkg, s.c_str());
}
static const char *upd_state_title(int s) {
    switch (s) {
        case US_CHECK:    return "Checking...";
        case US_UPTODATE: return "Up to Date";
        case US_AVAIL:    return "Update Available";
        case US_DOWNLOAD: return "Downloading...";
        case US_VERIFY:   return "Verifying...";
        case US_INSTALL:  return "Installing...";
        case US_COMPLETE: return "Complete";
        case US_REBOOT:   return "Reboot Required";
        case US_ERROR:    return "Update Error";
    }
    return "Update Centre";
}
static void upd_state_color(int s) {
    uint32_t c = 0xFFFFFF;
    if (s == US_ERROR) c = theme_danger();
    else if (s == US_COMPLETE || s == US_REBOOT || s == US_UPTODATE) c = 0x44DD88;
    else if (s == US_AVAIL) c = theme_accent();
    else if (s == US_CHECK || s == US_DOWNLOAD || s == US_VERIFY || s == US_INSTALL) c = theme_primary();
    if (g_upd_state_lbl) lv_obj_set_style_text_color(g_upd_state_lbl, lv_color_hex(c), 0);
}
static void upd_set_state(int s, const String &msg) {
    g_upd_state = s;
    USBSerial.printf("[upd] state=%s  %s\n", upd_state_name(s), msg.c_str());
    if (g_upd_state_lbl) {
        lv_label_set_text(g_upd_state_lbl, upd_state_title(s));
        upd_state_color(s);
    }
    upd_status(msg);
    bool working = (s == US_CHECK || s == US_DOWNLOAD || s == US_VERIFY || s == US_INSTALL);
    if (g_upd_sub_s && (working || s == US_ERROR || s == US_REBOOT || s == US_COMPLETE))
        lv_label_set_text(g_upd_sub_s, msg.c_str());
    if (s != US_DOWNLOAD) upd_speed_clear();
    if (s != US_DOWNLOAD && s != US_VERIFY && s != US_INSTALL) {
        if (g_upd_pkg) lv_label_set_text(g_upd_pkg, "");
        if (g_upd_bytes) lv_label_set_text(g_upd_bytes, "");
        upd_bar(0, 0);
    }
    if (g_upd_install) {
        if (s == US_AVAIL && !g_upd_locked) lv_obj_clear_flag(g_upd_install, LV_OBJ_FLAG_HIDDEN);
        else lv_obj_add_flag(g_upd_install, LV_OBJ_FLAG_HIDDEN);
    }
    if (g_upd_check) {
        if (working) lv_obj_add_state(g_upd_check, LV_STATE_DISABLED);
        else lv_obj_clear_state(g_upd_check, LV_STATE_DISABLED);
    }
    lv_timer_handler();
}

// ---- JSON helpers -----------------------------------------------------------
static int upd_key_pos(const String &js, const char *key, int from = 0) {
    String pat = String("\"") + key + "\"";
    int p = from;
    while (p < (int)js.length()) {
        int i = js.indexOf(pat, p);
        if (i < 0) return -1;
        int j = i + (int)pat.length();
        while (j < (int)js.length() && (js[j] == ' ' || js[j] == '\n' || js[j] == '\r' || js[j] == '\t')) j++;
        if (j < (int)js.length() && js[j] == ':') {
            j++;
            while (j < (int)js.length() && (js[j] == ' ' || js[j] == '\n' || js[j] == '\r' || js[j] == '\t')) j++;
            return j;
        }
        p = i + 1;
    }
    return -1;
}
static String upd_json_string_at(const String &js, int v) {
    String out;
    if (v < 0 || v >= (int)js.length() || js[v] != '"') return out;
    for (int i = v + 1; i < (int)js.length(); i++) {
        char c = js[i];
        if (c == '"') break;
        if (c == '\\' && i + 1 < (int)js.length()) {
            i++;
            char e = js[i];
            if (e == 'n') out += '\n';
            else if (e == 't') out += '\t';
            else if (e == 'r') out += '\r';
            else if (e == 'u' && i + 4 < (int)js.length()) { out += '?'; i += 4; }
            else out += e;
        } else out += c;
    }
    return out;
}
static String upd_field_str(const String &js, const char *key) {
    return upd_json_string_at(js, upd_key_pos(js, key));
}
static bool upd_field_bool(const String &js, const char *key) {
    int v = upd_key_pos(js, key);
    return v >= 0 && js.substring(v, v + 4) == "true";
}
static uint32_t upd_field_uint(const String &js, const char *key) {
    int v = upd_key_pos(js, key);
    if (v < 0) return 0;
    uint32_t x = 0;
    while (v < (int)js.length() && js[v] >= '0' && js[v] <= '9') { x = x * 10 + (uint32_t)(js[v] - '0'); v++; }
    return x;
}
static String upd_jesc(const String &s) {
    String out;
    for (int i = 0; i < (int)s.length(); i++) {
        char c = s[i];
        if (c == '"' || c == '\\') { out += '\\'; out += c; }
        else if (c == '\n') out += "\\n";
        else if (c == '\r') out += "\\r";
        else if (c == '\t') out += "\\t";
        else if ((uint8_t)c < 0x20) out += ' ';
        else out += c;
    }
    return out;
}
static bool upd_hex64(const String &s) {
    if (s.length() != 64) return false;
    for (int i = 0; i < 64; i++) { char c = s[i]; if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'))) return false; }
    return true;
}
static void upd_hex_to_bytes(const String &h, uint8_t *out) {
    for (int i = 0; i < 32; i++) {
        int hi = wb_hexv(h[2 * i]), lo = wb_hexv(h[2 * i + 1]);
        out[i] = (uint8_t)(((hi < 0 ? 0 : hi) << 4) | (lo < 0 ? 0 : lo));
    }
}
static bool upd_safe_rel(const String &s) {       // relative name under the release folder
    if (!s.length() || s.length() > 100) return false;
    if (s[0] == '/' || s.indexOf("..") >= 0 || s.indexOf('\\') >= 0 ||
        s.indexOf('?') >= 0 || s.indexOf('#') >= 0) return false;
    for (int i = 0; i < (int)s.length(); i++) { char c = s[i]; if (c < 0x20 || c > 0x7e) return false; }
    return true;
}
static bool upd_safe_dest(const String &s) {      // destination on the SD card
    if (!s.startsWith("/WATCH/") || s.length() > 90 || s.indexOf("..") >= 0 || s.indexOf('\\') >= 0) return false;
    for (int i = 0; i < (int)s.length(); i++) { char c = s[i]; if (c < 0x20 || c > 0x7e) return false; }
    return true;
}
static String upd_url_path(const String &s) {
    String out;
    for (int i = 0; i < (int)s.length(); i++) {
        char c = s[i];
        if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') ||
            c == '-' || c == '_' || c == '.' || c == '~' || c == '/') out += c;
        else { char b[8]; snprintf(b, sizeof(b), "%%%02X", (unsigned)(uint8_t)c); out += b; }
    }
    return out;
}
static bool upd_parse_ver(const String &s, int out[3]) {
    out[0] = out[1] = out[2] = 0;
    int n = (int)s.length();
    for (int i = 0; i < n; i++) {
        if (s[i] < '0' || s[i] > '9') continue;
        if (i > 0 && (s[i - 1] == '.' || (s[i - 1] >= '0' && s[i - 1] <= '9'))) continue;
        int v[3] = {0, 0, 0}, part = 0, j = i;
        while (j < n && part < 3) {
            int k = j;
            while (k < n && s[k] >= '0' && s[k] <= '9') k++;
            if (k == j) break;
            long x = 0;
            for (int q = j; q < k; q++) { x = x * 10 + (s[q] - '0'); if (x > 100000) x = 100000; }
            v[part++] = (int)x;
            if (k < n && s[k] == '.' && k + 1 < n && s[k + 1] >= '0' && s[k + 1] <= '9') j = k + 1;
            else break;
        }
        if (part >= 2) { out[0] = v[0]; out[1] = v[1]; out[2] = v[2]; return true; }
    }
    return false;
}
static int upd_ver_cmp(const int a[3], const int b[3]) {
    for (int i = 0; i < 3; i++) if (a[i] != b[i]) return a[i] < b[i] ? -1 : 1;
    return 0;
}
static String upd_ver_str(const int v[3]) {
    char b[24];
    snprintf(b, sizeof(b), "%d.%d.%d", v[0], v[1], v[2]);
    return String(b);
}
static bool upd_parse_files(const String &js) {
    g_upd_file_count = 0;
    int v = upd_key_pos(js, "files");
    if (v < 0 || v >= (int)js.length() || js[v] != '[') return false;
    int i = v + 1;
    const int n = (int)js.length();
    while (i < n) {
        while (i < n && (js[i] == ' ' || js[i] == '\n' || js[i] == '\r' || js[i] == '\t' || js[i] == ',')) i++;
        if (i >= n || js[i] == ']') break;
        if (js[i] != '{') return false;
        int start = i, depth = 0;
        bool instr = false, esc = false;
        for (; i < n; i++) {
            char c = js[i];
            if (instr) {
                if (esc) esc = false;
                else if (c == '\\') esc = true;
                else if (c == '"') instr = false;
                continue;
            }
            if (c == '"') { instr = true; continue; }
            if (c == '{') depth++;
            else if (c == '}') { depth--; if (depth == 0) { i++; break; } }
        }
        if (depth != 0) return false;
        if (g_upd_file_count >= UPD_MAX_FILES) return false;
        String o = js.substring(start, i);
        UpdFile &f = g_upd_files[g_upd_file_count];
        f = UpdFile();
        f.filename    = upd_field_str(o, "filename");
        f.type        = upd_field_str(o, "type");
        f.component   = upd_field_str(o, "component");
        f.version     = upd_field_str(o, "version");
        f.destination = upd_field_str(o, "destination");
        f.sha256      = upd_field_str(o, "sha256");
        f.url         = upd_field_str(o, "url");
        f.size        = upd_field_uint(o, "size");
        f.required    = upd_field_bool(o, "required");
        f.result      = "pending";
        if (!f.url.length()) f.url = f.filename;
        f.sha256.toLowerCase();
        // v2.16: the DualBoot firmware is its own kind of file.  It is not
        // the running firmware and never goes through the launcher swap.
        f.dualboot = wb_ieq(f.filename.c_str(), "DualBoot.bin") ||
                     wb_ieq(f.component.c_str(), "DualBoot") ||
                     wb_ieq(f.type.c_str(), "dualboot") || wb_ieq(f.type.c_str(), "bootloader");
        // The running firmware: LauncherOS.bin (by name, component or type).
        f.launcher = !f.dualboot &&
                     (wb_ieq(f.filename.c_str(), "LauncherOS.bin") ||
                      wb_ieq(f.component.c_str(), "LauncherOS") ||
                      wb_ieq(f.type.c_str(), "firmware") || wb_ieq(f.type.c_str(), "launcher"));
        g_upd_file_count++;
    }
    return g_upd_file_count > 0;
}
static bool upd_manifest_ok(String &why) {
    for (int i = 0; i < g_upd_file_count; i++) {
        UpdFile &f = g_upd_files[i];
        if (f.filename.length() < 5 || f.filename.length() > 60 ||
            f.filename.indexOf('/') >= 0 || f.filename.indexOf("..") >= 0) {
            why = "bad file name"; return false;
        }
        if (!upd_hex64(f.sha256)) { why = f.filename + ": bad sha256"; return false; }
        if (f.size < 1024 || f.size > UPD_MAX_FILE_SIZE) { why = f.filename + ": bad size"; return false; }
        if (!upd_safe_rel(f.url)) { why = f.filename + ": bad url"; return false; }
        if (f.dualboot) {
            if (!upd_safe_dest(f.destination) ||
                !wb_ieq(f.destination.c_str(), UPD_DB_PATH)) {
                why = f.filename + ": destination is not " UPD_DB_PATH; return false;
            }
        } else if (!f.launcher) {
            if (!upd_safe_dest(f.destination)) { why = f.filename + ": bad destination"; return false; }
            if (!f.destination.startsWith("/WATCH/bin/")) { why = f.filename + ": destination is not /WATCH/bin/"; return false; }
        }
    }
    return g_upd_file_count > 0;
}

// ---- history + installed state files ---------------------------------------
static String upd_time_str() {
    struct tm t;
    if (!getLocalTime(&t, 5)) return String("");
    char b[24];
    snprintf(b, sizeof(b), "%04d-%02d-%02d %02d:%02d:%02d",
             t.tm_year + 1900, t.tm_mon + 1, t.tm_mday, t.tm_hour, t.tm_min, t.tm_sec);
    return String(b);
}
static String upd_files_json(bool modules_only) {
    String out = "[";
    bool first = true;
    for (int i = 0; i < g_upd_file_count; i++) {
        UpdFile &f = g_upd_files[i];
        if (modules_only && f.launcher) continue;
        if (!first) out += ",";
        first = false;
        out += "{\"filename\":\"" + upd_jesc(f.filename) + "\",\"version\":\"" + upd_jesc(f.version) +
               "\",\"destination\":\"" +
               upd_jesc(f.launcher ? String(UPD_LCH_STAGE) : f.destination) +
               "\",\"result\":\"" + upd_jesc(f.result.length() ? f.result : String("pending")) + "\"}";
    }
    out += "]";
    return out;
}
// Keep the newest `max_keep` top-level objects from an old updates.json text.
static String upd_keep_records(const String &old, int max_keep) {
    String items[12];
    int cnt = 0, n = (int)old.length(), i = 0;
    while (i < n && cnt < max_keep) {
        int s = old.indexOf('{', i);
        if (s < 0) break;
        int depth = 0, j = s;
        bool instr = false, esc = false;
        for (; j < n; j++) {
            char c = old[j];
            if (instr) {
                if (esc) esc = false;
                else if (c == '\\') esc = true;
                else if (c == '"') instr = false;
                continue;
            }
            if (c == '"') { instr = true; continue; }
            if (c == '{') depth++;
            else if (c == '}') { depth--; if (depth == 0) { j++; break; } }
        }
        if (depth != 0) break;
        items[cnt++] = old.substring(s, j);
        i = j;
    }
    String out;
    for (int k = 0; k < cnt; k++) { if (k) out += ","; out += items[k]; }
    return out;
}
static void upd_log_outcome(const String &channel, const String &release,
                            const String &result, const String &message) {
    if (!g_sd_ok) return;
    String rec = "{\"time\":\"" + upd_jesc(upd_time_str()) +
                 "\",\"channel\":\"" + upd_jesc(channel) +
                 "\",\"release\":\"" + upd_jesc(release) +
                 "\",\"files\":" + upd_files_json(false) +
                 ",\"result\":\"" + upd_jesc(result) +
                 "\",\"message\":\"" + upd_jesc(message) + "\"}";
    wb_make_parents(UPD_HISTORY_FILE);
    String old;
    File f = SD_MMC.open(UPD_HISTORY_FILE, FILE_READ);
    if (f) {
        if (f.size() < 60000) old = f.readString();
        f.close();
    }
    String out = "[\n" + rec;
    String kept = upd_keep_records(old, 11);
    if (kept.length()) out += ",\n" + kept;
    out += "\n]\n";
    File w = SD_MMC.open(UPD_HISTORY_FILE, FILE_WRITE);
    if (w) { w.print(out); w.close(); }
    USBSerial.printf("[upd] updates.json: %s %s (%s)\n", channel.c_str(), result.c_str(), message.c_str());
}
static void upd_write_installed(const String &channel, const String &ver, bool modules) {
    if (!g_sd_ok) return;
    String out = "{\"launcher\":\"" + upd_jesc(ver) +
                 "\",\"channel\":\"" + upd_jesc(channel) +
                 "\",\"updated\":\"" + upd_jesc(upd_time_str()) +
                 "\",\"files\":" + (modules ? upd_files_json(true) : String("[]")) + "}\n";
    wb_make_parents(UPD_INSTALLED_FILE);
    File w = SD_MMC.open(UPD_INSTALLED_FILE, FILE_WRITE);
    if (w) { w.print(out); w.close(); }
    USBSerial.printf("[upd] installed.json: launcher=%s\n", ver.c_str());
}
// Read the running app partition and compare its sha256 with the staged image.
// This proves the new firmware is really running, whatever version string an
// older build prints.
static bool upd_running_sha_ok(uint32_t size, const String &sha_hex) {
    if (size < 1024 || !upd_hex64(sha_hex)) return false;
    const esp_partition_t *self = esp_ota_get_running_partition();
    if (!self || size > self->size) return false;
    uint8_t *buf = (uint8_t *)malloc(4096);
    if (!buf) return false;
    mbedtls_sha256_context ctx;
    mbedtls_sha256_init(&ctx);
    mbedtls_sha256_starts(&ctx, 0);
    uint32_t off = 0;
    bool ok = true;
    while (off < size) {
        const size_t n = (size - off > 4096) ? 4096 : (size_t)(size - off);
        if (esp_partition_read(self, off, buf, n) != ESP_OK) { ok = false; break; }
        mbedtls_sha256_update(&ctx, buf, n);
        off += (uint32_t)n;
        (void)esp_task_wdt_reset();
    }
    free(buf);
    uint8_t got[32], want[32];
    mbedtls_sha256_finish(&ctx, got);
    mbedtls_sha256_free(&ctx);
    if (!ok) return false;
    upd_hex_to_bytes(sha_hex, want);
    return memcmp(got, want, 32) == 0;
}
// Called at boot after the SD card is mounted.  A pending firmware update can
// only be marked complete here, when the new image is really running.
static void upd_boot_finalize() {
    g_prefs.begin("dcw", true);
    String pend = g_prefs.getString("upd_pend", "");
    String prel = g_prefs.getString("upd_pend_rel", "");
    String pch  = g_prefs.getString("upd_pend_ch", UPD_CH_DEFAULT);
    String psha = g_prefs.getString("upd_pend_sha", "");
    uint32_t psize = (uint32_t)g_prefs.getULong("upd_pend_size", 0);
    g_prefs.end();
    if (!pend.length()) return;
    upd_pend_clear();
    g_upd_file_count = 0;
    int a[3], b[3];
    bool same = upd_parse_ver(UPD_LOCAL_VERSION, a) && upd_parse_ver(pend, b) &&
                upd_ver_cmp(a, b) == 0;
    if (!same && psha.length()) same = upd_running_sha_ok(psize, psha);
    if (same) {
        upd_installed_ver_set(pend);
        upd_write_installed(pch, pend, false);
        upd_log_outcome(pch, prel.length() ? prel : pend, "complete",
                        "firmware committed; running " + pend);
    } else {
        upd_log_outcome(pch, prel.length() ? prel : pend, "failed",
                        "firmware " + pend + " is not running after reboot (running " + upd_installed_ver_get() + ")");
    }
}

// ---- HTTPS (HTTPClient + WiFiClientSecure, toolchain cert bundle) ----------
static String upd_channel_url(const char *ch) {
    return String(UPD_BASE) + "/v1/channel/" + ch;
}
static int upd_http_get_text(const String &url, String &out) {
    out = "";
    WiFiClientSecure tls;
    tls.useBuiltinCACertBundle();
    tls.setHandshakeTimeout(15);
    tls.setTimeout(15000);
    HTTPClient http;
    http.setTimeout(15000);
    http.setConnectTimeout(10000);
    http.setFollowRedirects(HTTPC_STRICT_FOLLOW_REDIRECTS);
    if (!http.begin(tls, url)) return -1;
    http.addHeader("Accept", "application/json");
    int code = http.GET();
    if (code == 200) out = http.getString();
    http.end();
    USBSerial.printf("[upd] GET %s -> %d (%u B)\n", url.c_str(), code, (unsigned)out.length());
    return code;
}

// Stream one file to the SD stage path, hashing as it goes.  The stage file is
// removed on any failure.  Success means: exactly `expect` bytes, sha256 match.
static bool upd_download(const String &url, const String &stage, const String &sha_hex,
                         uint32_t expect, String &err) {
    if (SD_MMC.exists(stage.c_str())) SD_MMC.remove(stage.c_str());
    wb_make_parents(stage.c_str());
    File f = SD_MMC.open(stage.c_str(), FILE_WRITE);
    if (!f) { err = "cannot write " + stage; return false; }
    WiFiClientSecure tls;
    tls.useBuiltinCACertBundle();
    tls.setHandshakeTimeout(15);
    tls.setTimeout(20000);
    HTTPClient http;
    http.setTimeout(20000);
    http.setConnectTimeout(10000);
    http.setFollowRedirects(HTTPC_STRICT_FOLLOW_REDIRECTS);
    if (!http.begin(tls, url)) { f.close(); SD_MMC.remove(stage.c_str()); err = "bad url"; return false; }
    int code = http.GET();
    if (code != 200) {
        http.end(); f.close(); SD_MMC.remove(stage.c_str());
        err = String("HTTP ") + code;
        USBSerial.printf("[upd] GET %s -> %d\n", url.c_str(), code);
        return false;
    }
    NetworkClient *st = http.getStreamPtr();
    mbedtls_sha256_context ctx;
    mbedtls_sha256_init(&ctx);
    mbedtls_sha256_starts(&ctx, 0);
    // Heap, not stack: the loop task stack is only 8 KB and LVGL runs inside
    // this loop (upd_pump) while the buffer is live.
    uint8_t *buf = (uint8_t *)malloc(4096);
    if (!buf) {
        http.end(); f.close(); SD_MMC.remove(stage.c_str());
        mbedtls_sha256_free(&ctx);
        err = "out of memory";
        return false;
    }
    uint32_t got = 0, last = millis(), last_ui = 0, last_sp = 0, t_start = millis();
    bool io_ok = true;
    while (got < expect) {
        size_t want = (size_t)(expect - got);
        if (want > 4096) want = 4096;
        int n = 0;
        if (st) {
            int avail = st->available();
            if (avail > 0) n = st->read(buf, (avail < (int)want) ? avail : (int)want);
        }
        if (n > 0) {
            mbedtls_sha256_update(&ctx, buf, (size_t)n);
            if (f.write(buf, (size_t)n) != (size_t)n) { io_ok = false; err = "card write failed"; break; }
            got += (uint32_t)n;
            last = millis();
            if (last - last_ui >= 100) {
                last_ui = last;
                upd_bar(got, expect);
                upd_bytes(got, expect);
            }
            // Speed and ETA only when the measurement is real: at least 2 s
            // of transfer and at least 32 KB moved.
            if (last - t_start >= 2000 && got >= 32768U && last - last_sp >= 250) {
                last_sp = last;
                uint32_t el = last - t_start;
                uint32_t rate = (uint32_t)(((uint64_t)got * 1000ULL) / el);
                uint32_t left = expect - got;
                uint32_t eta = rate ? (uint32_t)((left + rate - 1) / rate) : 0;
                if (g_upd_speed) {
                    char sb[64];
                    snprintf(sb, sizeof(sb), "%lu KB/s, ETA %lu s",
                             (unsigned long)(rate / 1024UL), (unsigned long)eta);
                    lv_label_set_text(g_upd_speed, sb);
                }
            }
        } else {
            if (!st || (!st->connected() && st->available() <= 0)) break;
            if (millis() - last > 15000) { io_ok = false; err = "download timed out"; break; }
            upd_pump(20);
        }
    }
    free(buf);
    http.end();
    f.close();
    uint8_t sha_got[32];
    memset(sha_got, 0, sizeof(sha_got));
    if (io_ok && got == expect) mbedtls_sha256_finish(&ctx, sha_got);
    mbedtls_sha256_free(&ctx);
    if (!io_ok || got != expect) {
        if (!err.length()) {
            char b[64]; snprintf(b, sizeof(b), "size mismatch (got %lu of %lu)",
                                 (unsigned long)got, (unsigned long)expect);
            err = b;
        }
        SD_MMC.remove(stage.c_str());
        return false;
    }
    uint8_t sha_want[32];
    upd_hex_to_bytes(sha_hex, sha_want);
    if (memcmp(sha_got, sha_want, 32) != 0) {
        err = "sha256 mismatch";
        SD_MMC.remove(stage.c_str());
        return false;
    }
    USBSerial.printf("[upd] verified %s %lu B sha256 ok\n", stage.c_str(), (unsigned long)got);
    return true;
}

// ---- SD helpers ------------------------------------------------------------
static bool upd_copy_file(const String &src, const String &dst, String &err) {
    if (SD_MMC.exists(dst.c_str())) SD_MMC.remove(dst.c_str());
    wb_make_parents(dst.c_str());
    File in = SD_MMC.open(src.c_str(), FILE_READ);
    if (!in) { err = "cannot read " + src; return false; }
    File out = SD_MMC.open(dst.c_str(), FILE_WRITE);
    if (!out) { in.close(); err = "cannot write " + dst; return false; }
    uint8_t *buf = (uint8_t *)malloc(4096);   // heap: keep the loop stack small
    if (!buf) { in.close(); out.close(); SD_MMC.remove(dst.c_str()); err = "out of memory"; return false; }
    bool ok = true;
    for (;;) {
        int n = in.read(buf, 4096);
        if (n <= 0) break;
        if (out.write(buf, (size_t)n) != (size_t)n) { ok = false; break; }
    }
    free(buf);
    in.close();
    out.close();
    if (!ok) { err = "copy failed: " + dst; SD_MMC.remove(dst.c_str()); }
    return ok;
}
static void upd_stage_cleanup() {
    for (int i = 0; i < g_upd_file_count; i++) {
        if (g_upd_files[i].launcher) continue;
        String stage = String(UPD_STAGE_DIR) + "/" + g_upd_files[i].filename;
        if (SD_MMC.exists(stage.c_str())) SD_MMC.remove(stage.c_str());
    }
    if (SD_MMC.exists(UPD_LCH_PART)) SD_MMC.remove(UPD_LCH_PART);
}
// Size + sha256 of a file already on the card.
static bool upd_file_sha_ok(const char *path, const String &sha_hex, uint32_t expect) {
    File f = SD_MMC.open(path, FILE_READ);
    if (!f || f.isDirectory()) { if (f) f.close(); return false; }
    if ((size_t)f.size() != (size_t)expect) { f.close(); return false; }
    mbedtls_sha256_context ctx;
    mbedtls_sha256_init(&ctx);
    mbedtls_sha256_starts(&ctx, 0);
    uint8_t *buf = (uint8_t *)malloc(4096);   // heap: keep the loop stack small
    if (!buf) { f.close(); mbedtls_sha256_free(&ctx); return false; }
    for (;;) {
        int n = f.read(buf, 4096);
        if (n <= 0) break;
        mbedtls_sha256_update(&ctx, buf, (size_t)n);
    }
    free(buf);
    f.close();
    uint8_t got[32], want[32];
    mbedtls_sha256_finish(&ctx, got);
    mbedtls_sha256_free(&ctx);
    upd_hex_to_bytes(sha_hex, want);
    return upd_hex64(sha_hex) && memcmp(got, want, 32) == 0;
}

// ---- v2.16: DualBoot firmware from the release ------------------------------
// Separate from the launcher swap: no swap record, no boot slot change, no
// reboot.  The staged file is verified (size, sha256, bootable image, not a
// LauncherOS copy) before /WATCH/DualBoot/DualBoot.bin is touched.  The old
// file is moved to DualBoot.bak and put back if the copy fails.
static bool upd_install_dualboot(const String &filename, const String &sha_hex,
                                 uint32_t size, String &err) {
    const String stage = String(UPD_STAGE_DIR) + "/" + filename;
    upd_pkg_set(filename);
    upd_set_state(US_INSTALL, "Installing DualBoot.bin...");
    if (!upd_file_sha_ok(stage.c_str(), sha_hex, size)) {
        err = "staged file failed the size/hash check";
        return false;
    }
    String why;
    if (!bk_dualboot_image_ok(stage.c_str(), why)) {
        err = why;
        return false;
    }
    if (SD_MMC.exists(UPD_DB_BAK)) SD_MMC.remove(UPD_DB_BAK);
    const bool had_old = SD_MMC.exists(UPD_DB_PATH);
    if (had_old && !SD_MMC.rename(UPD_DB_PATH, UPD_DB_BAK)) {
        err = "cannot move the old file aside";
        return false;
    }
    String cerr;
    bool ok = upd_copy_file(stage, UPD_DB_PATH, cerr) &&
              upd_file_sha_ok(UPD_DB_PATH, sha_hex, size);
    if (!ok) {
        if (SD_MMC.exists(UPD_DB_PATH)) SD_MMC.remove(UPD_DB_PATH);
        if (had_old) SD_MMC.rename(UPD_DB_BAK, UPD_DB_PATH);
        err = cerr.length() ? cerr : String("the written file failed the size/hash check");
        return false;
    }
    if (had_old) SD_MMC.remove(UPD_DB_BAK);
    SD_MMC.remove(stage.c_str());
    USBSerial.printf("[upd] installed %s -> %s (%lu B)\n", filename.c_str(),
                     UPD_DB_PATH, (unsigned long)size);
    return true;
}

// ---- manifest fetch ---------------------------------------------------------
static bool upd_fetch_manifest(String &err) {
    const String sel = g_upd_ch_sel;
    String chJson;
    int code = upd_http_get_text(upd_channel_url(sel.c_str()), chJson);
    if (code != 200) {
        err = code > 0 ? String("Update server error (HTTP ") + code + ")."
                       : String("Cannot reach the update server.");
        return false;
    }
    String ch = upd_field_str(chJson, "channel");
    ch.toLowerCase();
    if (ch.length() && ch != sel) {
        err = "Server channel is " + ch + ", not " + sel + ". Refused.";
        return false;
    }
    const String latest = upd_field_str(chJson, "latest_release");
    String relJson;
    code = upd_http_get_text(upd_channel_url(sel.c_str()) + "/release", relJson);
    if (code != 200) {
        err = code > 0 ? String("Release manifest error (HTTP ") + code + ")."
                       : String("Cannot reach the update server.");
        return false;
    }
    String mch = upd_field_str(relJson, "channel");
    mch.toLowerCase();
    if (mch.length() && mch != sel) {
        err = "Release channel is " + mch + ", not " + sel + ". Refused.";
        return false;
    }
    g_upd_file_count = 0;
    g_upd_release = upd_field_str(relJson, "release");
    if (!g_upd_release.length()) g_upd_release = upd_field_str(relJson, "name");
    if (!g_upd_release.length()) g_upd_release = latest;
    g_upd_notes = upd_field_str(relJson, "release_notes");
    if (!g_upd_notes.length()) g_upd_notes = upd_field_str(relJson, "notes");
    if (!g_upd_notes.length()) g_upd_notes = upd_field_str(relJson, "description");
    if (!upd_parse_files(relJson)) {
        err = "Release manifest has no files.";
        return false;
    }
    String why;
    if (!upd_manifest_ok(why)) {
        err = "Manifest refused: " + why;
        return false;
    }
    String have = upd_installed_ver_get();
    if (!upd_parse_ver(have, g_upd_ver_now)) {
        err = "Cannot read the installed version: " + have;
        return false;
    }
    if (!upd_parse_ver(g_upd_release, g_upd_ver_new)) {
        err = "Cannot read the release version: " + g_upd_release;
        return false;
    }
    g_upd_available = upd_ver_cmp(g_upd_ver_new, g_upd_ver_now) > 0;
    return true;
}

// Library counts for the home tiles and Full Library tile.  Real data from the
// existing /v1/library route; called only during a manual check (WiFi is up).
static void upd_fetch_library() {
    g_upd_lib_ok = false;
    String js;
    int code = upd_http_get_text(String(UPD_BASE) + "/v1/library", js);
    if (code != 200 || js.length() < 20) return;
    int tot = 0, st = 0, ex = 0;
    const String key = "\"channel\":";
    int p = 0;
    while ((p = js.indexOf(key, p)) >= 0) {
        int v = p + (int)key.length();
        while (v < (int)js.length() && (js[v] == ' ' || js[v] == '"')) v++;
        if (js.startsWith("stable", v)) st++;
        else if (js.startsWith("experimental", v)) ex++;
        tot++;
        p = v + 1;
    }
    if (tot > 0) {
        g_upd_lib_total = tot;
        g_upd_lib_stable = st;
        g_upd_lib_exp = ex;
        g_upd_lib_ok = true;
        USBSerial.printf("[upd] library: %d entries (%d stable, %d experimental)\n", tot, st, ex);
    }
}

// ---- WiFi -------------------------------------------------------------------
static bool upd_wifi_ensure() {
    if (WiFi.status() == WL_CONNECTED) return true;
    String cs[WIFI_CAND_MAX], cp[WIFI_CAND_MAX];
    const int nc = wifi_candidates(cs, cp, WIFI_CAND_MAX);
    const uint32_t budget_end = millis() + 32000;
    for (int i = 0; i < nc; i++) {
        if ((int32_t)(millis() - budget_end) >= 0) break;
        upd_status("Connecting to " + cs[i] + "...");
        if (wifi_join(cs[i].c_str(), cp[i].c_str(), 12000)) {
            g_wifi_connected = true;
            g_upd_joined_wifi = true;
            return true;
        }
    }
    return false;
}

// ---- install ----------------------------------------------------------------
static void upd_show_info();
static void upd_fail(const String &msg, bool record) {
    upd_set_state(US_ERROR, msg);
    if (record) upd_log_outcome(g_upd_ch_sel, g_upd_release, "failed", msg);
    upd_stage_cleanup();
    g_upd_last_failed = true;
    g_upd_busy = false;
    screen_hold_release();
    lv_timer_handler();
}
static void upd_do_install() {
    if (g_upd_busy || !g_upd_available || !g_upd_file_count) return;
    g_upd_locked = true;
    g_upd_busy = true;
    g_upd_last_failed = false;
    screen_hold(600000);
    if (!g_sd_ok) { upd_fail("No SD card. Insert the card and try again.", false); return; }
    // A firmware write erases flash for several seconds: same guard as the
    // DualBoot flow, so the watch cannot brown out in the middle of it.
    bool has_launcher = false;
    for (int i = 0; i < g_upd_file_count; i++) if (g_upd_files[i].launcher) has_launcher = true;
    if (has_launcher && g_has_pmu && g_batt_pct >= 0 && g_batt_pct < SWAP_MIN_PCT && !g_charging) {
        char b[96];
        snprintf(b, sizeof(b), "Battery %d%%. Charge to %d%% or plug in before the update.",
                 g_batt_pct, SWAP_MIN_PCT);
        upd_fail(String(b), false);
        return;
    }
    if (!upd_wifi_ensure()) {
        upd_fail("No WiFi. Join a network in Settings > Join a network.", true);
        return;
    }
    for (int i = 0; i < g_upd_file_count; i++) g_upd_files[i].result = "pending";
    // Phase A: download and verify every file before anything is installed.
    for (int i = 0; i < g_upd_file_count; i++) {
        UpdFile &f = g_upd_files[i];
        String stage = f.launcher ? String(UPD_LCH_PART) : (String(UPD_STAGE_DIR) + "/" + f.filename);
        upd_pkg_set(f.filename);
        upd_bar(0, f.size);
        upd_bytes(0, f.size);
        upd_set_state(US_DOWNLOAD, "Downloading " + f.filename + "...");
        String url = upd_channel_url(g_upd_ch_sel.c_str()) + "/file/" + upd_url_path(f.url);
        String derr;
        if (!upd_download(url, stage, f.sha256, f.size, derr)) {
            f.result = "failed";
            upd_fail("Download failed: " + f.filename + ": " + derr + ". Nothing was installed.", true);
            return;
        }
        upd_set_state(US_VERIFY, "Verifying " + f.filename + "...");
        upd_bar(f.size, f.size);
        upd_bytes(f.size, f.size);
        upd_pump(120);
        if (f.launcher) {
            if (SD_MMC.exists(UPD_LCH_STAGE)) SD_MMC.remove(UPD_LCH_STAGE);
            if (!SD_MMC.rename(stage.c_str(), UPD_LCH_STAGE)) {
                f.result = "failed";
                upd_fail("Could not stage " + f.filename + " at " UPD_LCH_STAGE ". Nothing was installed.", true);
                return;
            }
            if (!upd_file_sha_ok(UPD_LCH_STAGE, f.sha256, f.size)) {
                SD_MMC.remove(UPD_LCH_STAGE);
                f.result = "failed";
                upd_fail("Staged " UPD_LCH_STAGE " failed the size/hash check. Nothing was installed.", true);
                return;
            }
        } else if (!upd_file_sha_ok(stage.c_str(), f.sha256, f.size)) {
            SD_MMC.remove(stage.c_str());
            f.result = "failed";
            upd_fail("Staged " + f.filename + " failed the size/hash check. Nothing was installed.", true);
            return;
        }
        if (f.dualboot) {
            String bwhy;
            if (!bk_dualboot_image_ok(stage.c_str(), bwhy)) {
                SD_MMC.remove(stage.c_str());
                f.result = "failed";
                upd_fail("DualBoot.bin refused: " + bwhy +
                         ". Old DualBoot.bin was not changed. Nothing was installed.", true);
                return;
            }
        }
        f.result = "verified";
    }
    // Phase B: modules first (/WATCH/bin/), LauncherOS firmware last.
    bool installed_any = false;
    int launcher_idx = -1, dual_idx = -1;
    for (int i = 0; i < g_upd_file_count; i++) {
        UpdFile &f = g_upd_files[i];
        if (f.launcher) { launcher_idx = i; continue; }
        if (f.dualboot) { dual_idx = i; continue; }
        String stage = String(UPD_STAGE_DIR) + "/" + f.filename;
        upd_pkg_set(f.filename);
        upd_set_state(US_INSTALL, "Installing " + f.filename + "...");
        String cerr;
        if (!upd_copy_file(stage, f.destination, cerr)) {
            f.result = "failed";
            upd_fail("Install failed: " + cerr + ". Firmware was not touched.", true);
            return;
        }
        SD_MMC.remove(stage.c_str());
        f.result = "installed";
        installed_any = true;
        USBSerial.printf("[upd] installed %s -> %s (%lu B)\n", f.filename.c_str(),
                         f.destination.c_str(), (unsigned long)f.size);
    }
    if (installed_any) scan_apps();

    // v2.16: DualBoot firmware.  Its own function, separate from the launcher
    // swap.  Only the verified copy replaces /WATCH/DualBoot/DualBoot.bin.
    if (dual_idx >= 0) {
        UpdFile &f = g_upd_files[dual_idx];
        String derr;
        if (!upd_install_dualboot(f.filename, f.sha256, f.size, derr)) {
            f.result = "failed";
            upd_fail("DualBoot.bin was not installed: " + derr +
                     ". Old DualBoot.bin was kept.", true);
            return;
        }
        f.result = "installed";
    }

    if (launcher_idx >= 0) {
        UpdFile &f = g_upd_files[launcher_idx];
        upd_pkg_set(f.filename);
        upd_set_state(US_INSTALL, "Installing LauncherOS firmware...");
        size_t len = 0;
        const char *why = nullptr;
        if (!swap_probe_image(UPD_LCH_STAGE, &len, &why)) {
            f.result = "failed";
            upd_fail(String("LauncherOS.bin is not a bootable image: ") +
                     (why ? why : "bad header") + ". Nothing was flashed.", true);
            return;
        }
        if (bk_phase() != BK_IDLE) {
            f.result = "failed";
            upd_fail("A DualBoot swap is in progress. Reboot first.", true);
            return;
        }
        // Install straight from the staged LauncherOS.bin.  Do not touch
        // /WATCH/DualBoot/DualBoot.bin: that file is the DualBoot firmware,
        // and overwriting it with LauncherOS broke the DualBoot switch.
        f.result = "staged";
        USBSerial.printf("[upd] LauncherOS.bin ready at %s (%lu B)\n",
                         UPD_LCH_STAGE, (unsigned long)len);
        const String pend_ver = upd_ver_str(g_upd_ver_new);
        upd_pend_set(pend_ver, g_upd_release, g_upd_ch_sel, f.size, f.sha256);
        upd_set_state(US_REBOOT, "Reboot required. Restarting to install the firmware...");
        upd_log_outcome(g_upd_ch_sel, g_upd_release, "reboot_required",
                        "installing " UPD_LCH_STAGE ", restarting");
        upd_pump(400);
        screen_hold_release();
        // v2.16: the launcher update has its own entry point, its own image
        // (UPD_LCH_STAGE) and its own marker ("launcher").  It cannot write the
        // "dualboot" marker and cannot touch DualBoot.bin.
        if (!launcher_update_install()) {
            upd_pend_clear();
            String msg = g_x_last.length() ? g_x_last : String("Could not start the firmware install.");
            upd_fail(msg, true);
            return;
        }
        g_upd_busy = false;
        return;
    }

    // Modules only: the commit is done, so "complete" is true now.
    upd_installed_ver_set(upd_installed_ver_get());
    upd_write_installed(g_upd_ch_sel, upd_installed_ver_get(), true);
    upd_set_state(US_COMPLETE, "Complete. Update installed.");
    upd_log_outcome(g_upd_ch_sel, g_upd_release, "complete", "modules installed");
    g_upd_busy = false;
    screen_hold_release();
    upd_show_info();
    lv_timer_handler();
}

// ---- check (manual, Update Now) --------------------------------------------
static void upd_do_check() {
    if (g_upd_busy) return;
    g_upd_busy = true;
    g_upd_locked = false;
    g_upd_last_failed = false;
    screen_hold(180000);
    g_upd_file_count = 0;
    g_upd_release = "";
    g_upd_notes = "";
    g_upd_available = false;
    if (!g_sd_ok) { upd_fail("No SD card. Insert the card and try again.", false); return; }
    upd_set_state(US_CHECK, "Checking for updates...");
    upd_show_info();
    if (!upd_wifi_ensure()) {
        upd_fail("No WiFi. Join a network in Settings > Join a network.", false);
        return;
    }
    String err;
    if (!upd_fetch_manifest(err)) {
        upd_fail(err, true);
        return;
    }
    upd_fetch_library();
    upd_mark_checked();
    if (g_upd_available) {
        upd_set_state(US_AVAIL, "Update available. Tap Install.");
        upd_log_outcome(g_upd_ch_sel, g_upd_release, "update_available", "manual check");
    } else {
        upd_set_state(US_UPTODATE, "Up to date.");
        upd_log_outcome(g_upd_ch_sel, g_upd_release, "up_to_date", "manual check");
    }
    upd_show_info();
    g_upd_busy = false;
    screen_hold_release();
    lv_timer_handler();
}

// ---- silent night check -----------------------------------------------------
// Runs from loop(): 03:00, charger connected, backlight off, at least N days
// since the last check, Stable channel only.  Any missing prerequisite defers
// the check (nothing is recorded as checked).
static void upd_night_service() {
    if (!g_sd_ok) return;
    if (g_upd_modal || g_upd_busy || g_upd_night_busy) return;
    static uint32_t last_chk = 0;
    uint32_t now = millis();
    if (last_chk && (uint32_t)(now - last_chk) < 60000UL) return;
    last_chk = now;
    if (!upd_night_on()) return;
    if (!screenIsOff || g_cur_brightness != 0) return;          // backlight must be off
    if (g_upd_night_next_try && (int32_t)(now - g_upd_night_next_try) < 0) return;
    struct tm tm;
    if (!getLocalTime(&tm, 0)) return;
    if (tm.tm_hour != UPD_NIGHT_HOUR) return;
    time_t nowt = time(nullptr);
    if (nowt < (time_t)TIME_VALID_MIN) return;
    uint32_t last = upd_last_check_get();
    uint32_t gap = (uint32_t)upd_days_get() * 86400UL;
    if (last && (uint32_t)nowt - last < gap) return;            // at most every N days
    bool chg = g_charging;
    if (!chg && g_has_pmu) chg = g_pmu.isVbusIn();
    if (!chg) return;                                           // defer: no charger

    g_upd_night_busy = true;
    g_upd_night_mode = true;
    g_upd_last_failed = false;
    pm_activity("night update check");
    USBSerial.println("[upd] night check: start (Stable)");
    sd_wake();                                                  // card sleeps while the panel is dark
    if (!g_sd_ok) {
        USBSerial.println("[upd] night check deferred: no SD card");
        g_upd_night_next_try = millis() + UPD_NIGHT_RETRY_MS;
    } else {
        g_upd_ch_sel = UPD_CH_DEFAULT;
        g_upd_locked = false;
        g_upd_file_count = 0;
        g_upd_release = "";
        g_upd_notes = "";
        g_upd_available = false;
        String err;
        if (!upd_wifi_ensure()) {
            USBSerial.println("[upd] night check deferred: no WiFi");
            g_upd_night_next_try = millis() + UPD_NIGHT_RETRY_MS;
        } else {
            upd_set_state(US_CHECK, "Checking for updates...");
            if (!upd_fetch_manifest(err)) {
                USBSerial.printf("[upd] night check deferred: %s\n", err.c_str());
                upd_log_outcome(UPD_CH_DEFAULT, g_upd_release, "failed", err);
                g_upd_night_next_try = millis() + UPD_NIGHT_RETRY_MS;
            } else if (g_upd_available) {
                USBSerial.printf("[upd] night check: update available: %s\n", g_upd_release.c_str());
                upd_log_outcome(UPD_CH_DEFAULT, g_upd_release, "update_available", "night check");
                upd_do_install();                               // may reboot into new firmware
                if (!g_upd_last_failed) {
                    upd_mark_checked();
                    g_upd_night_next_try = 0;
                } else {
                    g_upd_night_next_try = millis() + UPD_NIGHT_RETRY_MS;
                }
            } else {
                USBSerial.println("[upd] night check: up to date");
                upd_mark_checked();
                upd_log_outcome(UPD_CH_DEFAULT, g_upd_release, "up_to_date", "night check");
                g_upd_night_next_try = 0;
            }
        }
        if (g_upd_joined_wifi) {
            g_upd_joined_wifi = false;
            g_wifi_connected = false;
            wifi_shutdown();
        }
        if (screenIsOff) sd_sleep("night update done");
        upd_state_color(g_upd_state);
    }
    g_upd_night_busy = false;
    g_upd_night_mode = false;
}

// Runs from loop(): manual check / install requests and the night check.
static void upd_service() {
    if (g_upd_want_install) {
        g_upd_want_install = false;
        upd_do_install();
        return;
    }
    if (g_upd_want_check) {
        g_upd_want_check = false;
        upd_do_check();
        return;
    }
    upd_night_service();
}

// ---- panel ------------------------------------------------------------------
// Redesigned update centre: 4 pages on one 386x472 card over the watch face.
//   page 0 home      page 1 OS detail      page 2 update settings      page 3 update logs
// Every function and setting of the old panel is kept.  Opening the panel,
// switching pages or switching the channel never touches WiFi: only the
// "Check for updates" button starts WiFi and the check.
static lv_obj_t *upd_mk_label(lv_obj_t *parent, const char *txt, const lv_font_t *font,
                              uint32_t color, int x, int y) {
    lv_obj_t *l = lv_label_create(parent);
    lv_label_set_text(l, txt);
    lv_obj_set_style_text_color(l, lv_color_hex(color), 0);
    lv_obj_set_style_text_font(l, font, 0);
    lv_obj_align(l, LV_ALIGN_TOP_LEFT, x, y);
    return l;
}
static lv_obj_t *upd_mk_box(lv_obj_t *parent, int x, int y, int w, int h,
                            uint32_t bg, uint32_t border, int radius) {
    lv_obj_t *o = lv_obj_create(parent);
    lv_obj_set_size(o, w, h);
    lv_obj_align(o, LV_ALIGN_TOP_LEFT, x, y);
    lv_obj_set_style_bg_color(o, lv_color_hex(bg), 0);
    lv_obj_set_style_bg_opa(o, LV_OPA_COVER, 0);
    lv_obj_set_style_border_color(o, lv_color_hex(border), 0);
    lv_obj_set_style_border_width(o, border ? 1 : 0, 0);
    lv_obj_set_style_radius(o, radius, 0);
    lv_obj_set_style_pad_all(o, 0, 0);
    lv_obj_set_style_shadow_width(o, 0, 0);
    lv_obj_clear_flag(o, LV_OBJ_FLAG_SCROLLABLE);
    return o;
}
static lv_obj_t *upd_mk_page(lv_obj_t *card) {
    lv_obj_t *p = lv_obj_create(card);
    lv_obj_remove_style_all(p);
    lv_obj_set_size(p, 386, 472);
    lv_obj_align(p, LV_ALIGN_TOP_LEFT, 0, 0);
    lv_obj_clear_flag(p, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_clear_flag(p, LV_OBJ_FLAG_CLICKABLE);
    return p;
}
static lv_obj_t *upd_mk_back(lv_obj_t *p, lv_event_cb_t cb) {
    lv_obj_t *b = lv_btn_create(p);
    lv_obj_set_size(b, 40, 40);
    lv_obj_align(b, LV_ALIGN_TOP_LEFT, 14, 10);
    lv_obj_set_style_radius(b, 20, 0);
    lv_obj_set_style_bg_color(b, lv_color_hex(0x161616), 0);
    lv_obj_set_style_bg_opa(b, LV_OPA_COVER, 0);
    lv_obj_set_style_border_color(b, lv_color_hex(0x2E2E2E), 0);
    lv_obj_set_style_border_width(b, 1, 0);
    lv_obj_set_style_shadow_width(b, 0, 0);
    lv_obj_set_style_pad_all(b, 0, 0);
    lv_obj_t *l = lv_label_create(b);
    lv_label_set_text(l, LV_SYMBOL_LEFT);
    lv_obj_set_style_text_color(l, lv_color_hex(0xFFFFFF), 0);
    lv_obj_set_style_text_font(l, &lv_font_montserrat_16, 0);
    lv_obj_center(l);
    lv_obj_add_event_cb(b, cb, LV_EVENT_CLICKED, NULL);
    return b;
}
static lv_obj_t *upd_mk_scroll(lv_obj_t *parent, int x, int y, int w, int h, int radius) {
    lv_obj_t *sc = lv_obj_create(parent);
    lv_obj_set_size(sc, w, h);
    lv_obj_align(sc, LV_ALIGN_TOP_LEFT, x, y);
    lv_obj_set_style_bg_opa(sc, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(sc, 0, 0);
    lv_obj_set_style_radius(sc, radius, 0);
    lv_obj_set_style_pad_all(sc, 0, 0);
    lv_obj_set_scroll_dir(sc, LV_DIR_VER);
    lv_obj_set_scrollbar_mode(sc, LV_SCROLLBAR_MODE_AUTO);
    lv_obj_set_style_bg_color(sc, lv_color_hex(theme_accent()), LV_PART_SCROLLBAR);
    lv_obj_set_style_bg_opa(sc, 110, LV_PART_SCROLLBAR);
    lv_obj_set_style_width(sc, 3, LV_PART_SCROLLBAR);
    return sc;
}
static void upd_mk_row(lv_obj_t *parent, int y, const char *icon, const char *title,
                       const char *sub, lv_event_cb_t cb) {
    lv_obj_t *r = upd_mk_box(parent, 16, y, 354, 48, 0x111111, 0x242424, 15);
    lv_obj_add_flag(r, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_style_bg_color(r, lv_color_hex(0x1B1B1B), LV_STATE_PRESSED);
    upd_mk_label(r, icon, &lv_font_montserrat_16, theme_accent(), 14, 15);
    upd_mk_label(r, title, &lv_font_montserrat_14, 0xFFFFFF, 46, 6);
    upd_mk_label(r, sub, &lv_font_montserrat_12, 0x8A8A8A, 46, 25);
    upd_mk_label(r, LV_SYMBOL_RIGHT, &lv_font_montserrat_16, 0x777777, 324, 15);
    if (cb) lv_obj_add_event_cb(r, cb, LV_EVENT_CLICKED, NULL);
}

static void upd_show_info() {
    const String ver = upd_installed_ver_get();
    bool ch_exp = (g_upd_ch_sel == "experimental");
    uint32_t total = 0;
    uint32_t lsz = 0;
    int mods = 0;
    for (int i = 0; i < g_upd_file_count; i++) {
        total += g_upd_files[i].size;
        if (g_upd_files[i].launcher) lsz = g_upd_files[i].size; else mods++;
    }
    String ver_new = ver;
    if (upd_parse_ver(g_upd_release, g_upd_ver_new)) ver_new = upd_ver_str(g_upd_ver_new);
    if (g_upd_inst_val) lv_label_set_text(g_upd_inst_val, ("DualCore " + ver).c_str());
    if (g_upd_latest_val)
        lv_label_set_text(g_upd_latest_val, g_upd_release.length() ? g_upd_release.c_str() : "Not checked");
    if (g_upd_last_lbl) {
        uint32_t last = upd_last_check_get();
        char b[72];
        if (last) {
            time_t lt = (time_t)last;
            struct tm t;
            localtime_r(&lt, &t);
            int h12 = t.tm_hour % 12; if (h12 == 0) h12 = 12;
            const char *ap = t.tm_hour < 12 ? "AM" : "PM";
            if (t.tm_hour == UPD_NIGHT_HOUR)
                snprintf(b, sizeof(b), "Last Check: %d:00 %s (Silent Night Check)", h12, ap);
            else
                snprintf(b, sizeof(b), "Last Check: %d:%02d %s (Manual Check)", h12, t.tm_min, ap);
        } else {
            snprintf(b, sizeof(b), "Last Check: never");
        }
        lv_label_set_text(g_upd_last_lbl, b);
    }
    // Hero subtitle while resting (working / error states set it themselves).
    if (g_upd_sub_s && (g_upd_state == US_IDLE || g_upd_state == US_AVAIL || g_upd_state == US_UPTODATE)) {
        String sub;
        if (g_upd_state == US_AVAIL) sub = "DualCore v" + ver_new + "  ·  " + upd_size_str(total);
        else if (g_upd_state == US_UPTODATE) sub = "DualCore " + ver + " is current";
        else sub = g_upd_file_count ? (g_upd_release + " ready") : "Tap Check for updates";
        lv_label_set_text(g_upd_sub_s, sub.c_str());
    }
    // Home tiles: real library counts when a check fetched them.
    if (g_upd_tile_sub[0])
        lv_label_set_text(g_upd_tile_sub[0], g_upd_lib_ok ? (String(g_upd_lib_stable) + " modules").c_str() : "Select");
    if (g_upd_tile_sub[1])
        lv_label_set_text(g_upd_tile_sub[1], g_upd_lib_ok ? (String(g_upd_lib_exp) + " modules").c_str() : "Select");
    if (g_upd_tile_sub[2])
        lv_label_set_text(g_upd_tile_sub[2], g_upd_lib_ok ? (String(g_upd_lib_total) + " modules").c_str() : "Library");
    // Detail card.
    if (g_upd_dt_title) lv_label_set_text(g_upd_dt_title, "DualCore");
    if (g_upd_dt_name) {
        String nm = "DualCore v" + (g_upd_release.length() ? ver_new : ver);
        lv_label_set_text(g_upd_dt_name, nm.c_str());
    }
    if (g_upd_dt_pill) {
        lv_obj_set_style_bg_color(g_upd_dt_pill, lv_color_hex(ch_exp ? 0x3A2266 : 0x143A24), 0);
        if (!g_upd_dt_pill_lbl) g_upd_dt_pill_lbl = lv_obj_get_child(g_upd_dt_pill, 0);
        if (g_upd_dt_pill_lbl) {
            lv_label_set_text(g_upd_dt_pill_lbl, ch_exp ? "Experimental" : "Stable");
            lv_obj_set_style_text_color(g_upd_dt_pill_lbl, lv_color_hex(ch_exp ? 0xC8A0FF : 0x44DD88), 0);
        }
    }
    if (g_upd_dt_ver)
        lv_label_set_text(g_upd_dt_ver, ("v" + (g_upd_release.length() ? ver_new : ver)).c_str());
    if (g_upd_dt_meta) {
        String meta;
        if (g_upd_file_count) {
            if (lsz) meta = "LauncherOS  ·  " + upd_size_str(lsz);
            else meta = String(mods) + (mods == 1 ? " module  ·  " : " modules  ·  ") + upd_size_str(total);
            if (lsz && mods) meta += "  +  " + String(mods) + " module" + (mods == 1 ? "" : "s");
        } else {
            meta = "LauncherOS  ·  installed " + ver;
        }
        lv_label_set_text(g_upd_dt_meta, meta.c_str());
    }
    // What's New bullets.
    if (g_upd_whats) {
        String w;
        if (g_upd_notes.length()) {
            String n = g_upd_notes;
            n.trim();
            int s0 = 0;
            while (s0 < (int)n.length()) {
                int e = n.indexOf('\n', s0);
                if (e < 0) e = (int)n.length();
                String line = n.substring(s0, e);
                line.trim();
                if (line.length()) {
                    if (line[0] != '-' && line[0] != '*' && (uint8_t)line[0] != 0xE2) w += "•  ";
                    w += line;
                    w += "\n";
                }
                s0 = e + 1;
            }
        }
        if (!w.length()) {
            if (g_upd_file_count) {
                w = "No release notes in this release.\n•  Files: ";
                for (int i = 0; i < g_upd_file_count; i++) {
                    if (i) w += ", ";
                    w += g_upd_files[i].filename;
                }
            } else {
                w = "Tap Check for updates to fetch the " +
                    String(ch_exp ? "Experimental" : "Stable") + " release.";
            }
        }
        lv_label_set_text(g_upd_whats, w.c_str());
    }
    // Details tab.
    if (g_upd_info) {
        String info = "Installed: DualCore " + ver + "\nChannel: " + String(ch_exp ? "Experimental" : "Stable");
        uint32_t last = upd_last_check_get();
        if (last) {
            time_t lt = (time_t)last;
            struct tm t;
            localtime_r(&lt, &t);
            char b[48];
            snprintf(b, sizeof(b), "Last check: %04d-%02d-%02d %02d:%02d",
                     t.tm_year + 1900, t.tm_mon + 1, t.tm_mday, t.tm_hour, t.tm_min);
            info += "\n";
            info += b;
        }
        info += "\nNight check: ";
        info += upd_night_on() ? "on" : "off";
        info += ", 03:00, Stable, every ";
        info += String(upd_days_get());
        info += " day(s)\n";
        info += "Night check uses the charger, dark screen and WiFi.\n";
        if (g_upd_file_count) {
            char b[96];
            snprintf(b, sizeof(b), "\nDownload: %s in %d file(s)\n",
                     upd_size_str(total).c_str(), g_upd_file_count);
            info += b;
            for (int i = 0; i < g_upd_file_count; i++) {
                UpdFile &f = g_upd_files[i];
                info += "\n" + f.filename + " (" + upd_size_str(f.size) + ")\n  ";
                info += f.launcher ? "firmware -> /WATCH/DualBoot/LauncherOS.bin" : f.destination;
                info += "\n  sha256 " + f.sha256.substring(0, 16) + "...\n";
            }
        }
        lv_label_set_text(g_upd_info, info.c_str());
    }
    // Changelog tab.
    if (g_upd_clog) {
        String c;
        if (g_upd_release.length()) {
            c = g_upd_release + "  ·  " + String(ch_exp ? "Experimental" : "Stable") + " channel\n\n";
            if (g_upd_notes.length()) c += g_upd_notes;
            else if (g_upd_file_count) {
                c += "Files in this release:\n";
                for (int i = 0; i < g_upd_file_count; i++) {
                    c += "•  " + g_upd_files[i].filename + " (" + upd_size_str(g_upd_files[i].size) + ")\n";
                }
            } else c += "No release notes in this release.";
        } else {
            c = "No release loaded yet.\nTap Check for updates on the home page.";
        }
        lv_label_set_text(g_upd_clog, c.c_str());
    }
    lv_timer_handler();
}
static void upd_style_tab(int i, bool sel) {
    lv_obj_t *b = g_upd_dt_tabs[i];
    if (!b) return;
    lv_obj_set_style_bg_color(b, lv_color_hex(sel ? theme_accent() : 0x141414), 0);
    lv_obj_set_style_bg_opa(b, sel ? LV_OPA_COVER : LV_OPA_TRANSP, 0);
    lv_obj_t *l = lv_obj_get_child(b, 0);
    if (l) lv_obj_set_style_text_color(l, lv_color_hex(sel ? 0x000000 : 0xB0B0B0), 0);
}
static void upd_style_channel() {
    for (int i = 0; i < 2; i++) {
        bool sel = (i == 0) == (g_upd_ch_sel == "stable");
        lv_obj_t *b = g_upd_ch_btn[i];
        if (b) {
            lv_obj_set_style_bg_color(b, lv_color_hex(sel ? theme_accent() : 0x1C1C1C), 0);
            lv_obj_set_style_border_color(b, lv_color_hex(sel ? theme_accent() : 0x333333), 0);
            lv_obj_t *l = lv_obj_get_child(b, 0);
            if (l) lv_obj_set_style_text_color(l, lv_color_hex(sel ? 0x000000 : 0xB8B8B8), 0);
        }
        lv_obj_t *t = g_upd_tile[i];
        if (t) {
            lv_obj_set_style_border_color(t, lv_color_hex(sel ? theme_accent() : 0x262626), 0);
            lv_obj_set_style_border_width(t, sel ? 2 : 1, 0);
            lv_obj_set_style_bg_color(t, lv_color_hex(sel ? 0x0F1A1E : 0x101010), 0);
            lv_obj_t *ic = lv_obj_get_child(t, 0);
            if (ic) lv_obj_set_style_text_color(ic, lv_color_hex(sel ? theme_accent() : 0xC8A0FF), 0);
        }
    }
    lv_timer_handler();
}
static void upd_clear_refs() {
    g_upd_state_lbl = g_upd_status = g_upd_info = g_upd_bar = g_upd_pct = nullptr;
    g_upd_pkg = g_upd_bytes = g_upd_speed = g_upd_install = g_upd_check = g_upd_scroll = nullptr;
    g_upd_inst_val = g_upd_latest_val = g_upd_last_lbl = nullptr;
    g_upd_ch_btn[0] = g_upd_ch_btn[1] = nullptr;
    g_upd_page[0] = g_upd_page[1] = g_upd_page[2] = g_upd_page[3] = nullptr;
    g_upd_sub_s = nullptr;
    g_upd_tile[0] = g_upd_tile[1] = g_upd_tile[2] = nullptr;
    g_upd_tile_sub[0] = g_upd_tile_sub[1] = g_upd_tile_sub[2] = nullptr;
    g_upd_dt_title = g_upd_dt_name = g_upd_dt_pill = g_upd_dt_pill_lbl = g_upd_dt_meta = nullptr;
    g_upd_dt_ver = g_upd_whats = g_upd_clog = nullptr;
    g_upd_dt_tabs[0] = g_upd_dt_tabs[1] = g_upd_dt_tabs[2] = nullptr;
    g_upd_dt_body[0] = g_upd_dt_body[1] = g_upd_dt_body[2] = nullptr;
    g_upd_logs_list = g_upd_sw_night = g_upd_dd_days = nullptr;
}
static void upd_logs_load() {
    if (!g_upd_logs_list) return;
    String out;
    if (!g_sd_ok) {
        out = "SD card is not ready.";
    } else {
        File f = SD_MMC.open(UPD_HISTORY_FILE, FILE_READ);
        String js;
        if (f) {
            if (f.size() < 60000) js = f.readString();
            f.close();
        }
        int pos = 0, n = 0;
        const int len = (int)js.length();
        while (n < 8 && pos < len) {
            int s = js.indexOf('{', pos);
            if (s < 0) break;
            int depth = 0, j = s;
            bool instr = false, esc = false;
            for (; j < len; j++) {
                char c = js[j];
                if (instr) {
                    if (esc) esc = false;
                    else if (c == '\\') esc = true;
                    else if (c == '"') instr = false;
                    continue;
                }
                if (c == '"') { instr = true; continue; }
                if (c == '{') depth++;
                else if (c == '}') { depth--; if (depth == 0) { j++; break; } }
            }
            if (depth != 0) break;
            String o = js.substring(s, j);
            pos = j;
            String tm = upd_field_str(o, "time");
            String ch = upd_field_str(o, "channel");
            String rel = upd_field_str(o, "release");
            String res = upd_field_str(o, "result");
            String msg = upd_field_str(o, "message");
            if (!rel.length()) rel = "DualCore";
            String line = tm;
            if (ch.length()) line += "  [" + ch + "]";
            line += "\n" + rel + ": " + res + "\n" + msg;
            if (out.length()) out += "\n\n";
            out += line;
            n++;
        }
        if (!out.length()) out = "No update history yet.\nTap Check for updates on the home page.";
    }
    lv_label_set_text(g_upd_logs_list, out.c_str());
}
static void upd_show_tab(int t) {
    if (t < 0 || t > 2) t = 0;
    g_upd_tab_cur = t;
    for (int i = 0; i < 3; i++) {
        if (g_upd_dt_body[i]) {
            if (i == t) lv_obj_clear_flag(g_upd_dt_body[i], LV_OBJ_FLAG_HIDDEN);
            else lv_obj_add_flag(g_upd_dt_body[i], LV_OBJ_FLAG_HIDDEN);
        }
        upd_style_tab(i, i == t);
    }
    lv_timer_handler();
}
static void upd_show_page(int p) {
    if (p < 0 || p > 3) return;
    g_upd_page_cur = p;
    for (int i = 0; i < 4; i++) {
        if (!g_upd_page[i]) continue;
        if (i == p) lv_obj_clear_flag(g_upd_page[i], LV_OBJ_FLAG_HIDDEN);
        else lv_obj_add_flag(g_upd_page[i], LV_OBJ_FLAG_HIDDEN);
    }
    if (p == 1) {
        upd_show_tab(g_upd_tab_cur);
        upd_show_info();
    } else if (p == 2) {
        if (g_upd_sw_night) {
            if (upd_night_on()) lv_obj_add_state(g_upd_sw_night, LV_STATE_CHECKED);
            else lv_obj_clear_state(g_upd_sw_night, LV_STATE_CHECKED);
        }
        if (g_upd_dd_days) lv_dropdown_set_selected(g_upd_dd_days, (uint16_t)upd_days_index());
        upd_style_channel();
    } else if (p == 3) {
        upd_logs_load();
    }
    lv_timer_handler();
}
static void upd_close_cb(lv_event_t *) {
    if (g_upd_busy) return;
    if (g_upd_modal) {
        lv_obj_del(g_upd_modal);
        g_upd_modal = nullptr;
        upd_clear_refs();
    }
    screen_hold_release();
    if (g_upd_joined_wifi) {
        g_upd_joined_wifi = false;
        g_wifi_connected = false;
        wifi_shutdown();
    }
}
static void upd_install_cb(lv_event_t *) {
    if (millis() - lastSwipeMs < CLICK_AFTER_SWIPE_MS) return;
    if (g_upd_busy || !g_upd_available || g_upd_locked) return;
    g_upd_want_install = true;
}
static void upd_check_cb(lv_event_t *) {
    if (millis() - lastSwipeMs < CLICK_AFTER_SWIPE_MS) return;
    if (g_upd_busy || g_upd_locked) return;
    // WiFi starts only here (via upd_service -> upd_do_check -> upd_wifi_ensure).
    g_upd_want_check = true;
}
static void upd_ch_cb(lv_event_t *e) {
    if (millis() - lastSwipeMs < CLICK_AFTER_SWIPE_MS) return;
    if (g_upd_busy || g_upd_locked) return;
    int idx = (int)(intptr_t)lv_event_get_user_data(e);
    const char *ch = idx ? "experimental" : "stable";
    if (g_upd_ch_sel == ch) return;
    // Channel choice only.  No WiFi and no check until Check for updates.
    g_upd_ch_sel = ch;
    g_upd_release = ""; g_upd_notes = ""; g_upd_file_count = 0; g_upd_available = false;
    upd_style_channel();
    upd_set_state(US_IDLE, String("Channel set to ") + (idx ? "Experimental" : "Stable") +
                           ". Tap Check for updates.");
    upd_show_info();
}
static void upd_hero_cb(lv_event_t *) {
    if (millis() - lastSwipeMs < CLICK_AFTER_SWIPE_MS) return;
    if (g_upd_busy) return;
    if (g_upd_file_count) upd_show_page(1);
    else g_upd_want_check = true;
}
static void upd_go_home_cb(lv_event_t *) {
    if (millis() - lastSwipeMs < CLICK_AFTER_SWIPE_MS) return;
    upd_show_page(0);
}
static void upd_go_set_cb(lv_event_t *) {
    if (millis() - lastSwipeMs < CLICK_AFTER_SWIPE_MS) return;
    upd_show_page(2);
}
static void upd_go_logs_cb(lv_event_t *) {
    if (millis() - lastSwipeMs < CLICK_AFTER_SWIPE_MS) return;
    upd_show_page(3);
}
static void upd_tab_cb(lv_event_t *e) {
    if (millis() - lastSwipeMs < CLICK_AFTER_SWIPE_MS) return;
    upd_show_tab((int)(intptr_t)lv_event_get_user_data(e));
}
static lv_obj_t *upd_mk_btn(lv_obj_t *parent, const char *txt, lv_event_cb_t cb, void *ud) {
    lv_obj_t *b = lv_btn_create(parent);
    lv_obj_set_style_radius(b, 19, 0);
    lv_obj_set_style_shadow_width(b, 0, 0);
    lv_obj_set_style_border_width(b, 1, 0);
    lv_obj_set_style_bg_color(b, lv_color_hex(0x1C1C1C), 0);
    lv_obj_set_style_border_color(b, lv_color_hex(0x333333), 0);
    lv_obj_set_style_bg_opa(b, LV_OPA_COVER, 0);
    lv_obj_set_style_pad_all(b, 0, 0);
    lv_obj_t *l = lv_label_create(b);
    lv_label_set_text(l, txt);
    lv_obj_set_style_text_color(l, lv_color_hex(0xB8B8B8), 0);
    lv_obj_set_style_text_font(l, &lv_font_montserrat_14, 0);
    lv_obj_center(l);
    lv_obj_add_event_cb(b, cb, LV_EVENT_CLICKED, ud);
    return b;
}

static void upd_build_home(lv_obj_t *card) {
    lv_obj_t *p = upd_mk_page(card);
    g_upd_page[0] = p;

    // Header: icon + name + dark night strip with a moon.
    lv_obj_t *hbox = upd_mk_box(p, 16, 12, 42, 42, 0x12181E, theme_accent(), 13);
    lv_obj_t *hl = lv_label_create(hbox);
    lv_label_set_text(hl, LV_SYMBOL_DOWNLOAD);
    lv_obj_set_style_text_color(hl, lv_color_hex(theme_accent()), 0);
    lv_obj_set_style_text_font(hl, &lv_font_montserrat_18, 0);
    lv_obj_center(hl);
    upd_mk_label(p, "DualCore", &lv_font_montserrat_18, 0xFFFFFF, 68, 12);
    upd_mk_label(p, "Update Centre", &lv_font_montserrat_12, 0x8A8A8A, 68, 35);
    lv_obj_t *strip = upd_mk_box(p, 206, 10, 164, 62, 0x0A1626, 0x1C2E4E, 16);
    lv_obj_set_style_bg_grad_color(strip, lv_color_hex(0x1B3258), 0);
    lv_obj_set_style_bg_grad_dir(strip, LV_GRAD_DIR_VER, 0);
    lv_obj_t *moon = lv_obj_create(strip);
    lv_obj_remove_style_all(moon);
    lv_obj_set_size(moon, 20, 20);
    lv_obj_align(moon, LV_ALIGN_TOP_RIGHT, -14, 8);
    lv_obj_set_style_radius(moon, 10, 0);
    lv_obj_set_style_bg_color(moon, lv_color_hex(0xDCE8FF), 0);
    lv_obj_set_style_bg_opa(moon, LV_OPA_COVER, 0);
    lv_obj_t *mtn = lv_label_create(strip);
    lv_label_set_text(mtn, "▲▲▲");
    lv_obj_set_style_text_color(mtn, lv_color_hex(0x22385E), 0);
    lv_obj_set_style_text_font(mtn, &lv_font_montserrat_14, 0);
    lv_obj_align(mtn, LV_ALIGN_BOTTOM_LEFT, 8, -4);

    // Hero card: main state + subtitle + chevron.  Tap opens the OS detail.
    lv_obj_t *hero = upd_mk_box(p, 16, 80, 354, 82, 0x0E1518, theme_accent(), 20);
    lv_obj_add_flag(hero, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_style_border_width(hero, 2, 0);
    lv_obj_set_style_bg_grad_color(hero, lv_color_hex(0x0A0E12), 0);
    lv_obj_set_style_bg_grad_dir(hero, LV_GRAD_DIR_HOR, 0);
    lv_obj_set_style_bg_color(hero, lv_color_hex(0x14262A), LV_STATE_PRESSED);
    lv_obj_add_event_cb(hero, upd_hero_cb, LV_EVENT_CLICKED, NULL);
    upd_mk_label(hero, LV_SYMBOL_REFRESH, &lv_font_montserrat_20, theme_accent(), 16, 26);
    g_upd_state_lbl = upd_mk_label(hero, "Update Centre", &lv_font_montserrat_18, 0xFFFFFF, 66, 15);
    g_upd_sub_s = upd_mk_label(hero, "", &lv_font_montserrat_12, 0xB0C4CC, 66, 45);
    lv_obj_set_width(g_upd_sub_s, 238);
    lv_label_set_long_mode(g_upd_sub_s, LV_LABEL_LONG_DOT);
    upd_mk_label(hero, LV_SYMBOL_RIGHT, &lv_font_montserrat_16, 0x9AA0A6, 330, 32);

    // Three tiles: Stable, Experimental, Full Library.
    const char *t_ic[3] = { LV_SYMBOL_DOWNLOAD, LV_SYMBOL_SHUFFLE, LV_SYMBOL_LIST };
    const char *t_nm[3] = { "Stable", "Experimental", "Full Library" };
    for (int i = 0; i < 3; i++) {
        lv_obj_t *t = upd_mk_box(p, 16 + i * 121, 170, 112, 74, 0x101010, 0x262626, 16);
        g_upd_tile[i] = t;
        lv_obj_t *ic = lv_label_create(t);
        lv_label_set_text(ic, t_ic[i]);
        lv_obj_set_style_text_font(ic, &lv_font_montserrat_16, 0);
        lv_obj_set_style_text_color(ic, lv_color_hex(i == 1 ? 0xC8A0FF : theme_accent()), 0);
        lv_obj_align(ic, LV_ALIGN_TOP_MID, 0, 7);
        lv_obj_t *nm = lv_label_create(t);
        lv_label_set_text(nm, t_nm[i]);
        lv_obj_set_style_text_font(nm, &lv_font_montserrat_12, 0);
        lv_obj_set_style_text_color(nm, lv_color_hex(0xFFFFFF), 0);
        lv_obj_align(nm, LV_ALIGN_TOP_MID, 0, 30);
        g_upd_tile_sub[i] = lv_label_create(t);
        lv_label_set_text(g_upd_tile_sub[i], "");
        lv_obj_set_style_text_font(g_upd_tile_sub[i], &lv_font_montserrat_12, 0);
        lv_obj_set_style_text_color(g_upd_tile_sub[i], lv_color_hex(0x8A8A8A), 0);
        lv_obj_align(g_upd_tile_sub[i], LV_ALIGN_TOP_MID, 0, 49);
        if (i < 2) {
            lv_obj_add_flag(t, LV_OBJ_FLAG_CLICKABLE);
            lv_obj_set_style_bg_color(t, lv_color_hex(0x1A1A1A), LV_STATE_PRESSED);
            lv_obj_add_event_cb(t, upd_ch_cb, LV_EVENT_CLICKED, (void *)(intptr_t)i);
        }
    }

    // Last check bar.
    lv_obj_t *bar = upd_mk_box(p, 16, 252, 354, 38, 0x101010, 0x222222, 14);
    upd_mk_label(bar, "i", &lv_font_montserrat_14, theme_accent(), 14, 10);
    g_upd_last_lbl = upd_mk_label(bar, "Last Check: never", &lv_font_montserrat_12, 0xC8C8C8, 32, 11);
    lv_obj_set_width(g_upd_last_lbl, 288);
    lv_label_set_long_mode(g_upd_last_lbl, LV_LABEL_LONG_DOT);
    lv_obj_t *tick = upd_mk_label(bar, LV_SYMBOL_OK, &lv_font_montserrat_14, 0x44DD88, 0, 0);
    lv_obj_align(tick, LV_ALIGN_RIGHT_MID, -14, 0);

    // Rows.
    upd_mk_row(p, 300, LV_SYMBOL_SETTINGS, "Update Settings", "Schedule, Wi-Fi, channels", upd_go_set_cb);
    upd_mk_row(p, 353, LV_SYMBOL_FILE, "Update Logs", "View install history", upd_go_logs_cb);

    // Bottom row: Back + Check for updates (the only WiFi trigger).
    lv_obj_t *back = lv_btn_create(p);
    lv_obj_set_size(back, 104, 46);
    lv_obj_align(back, LV_ALIGN_TOP_LEFT, 16, 414);
    lv_obj_set_style_radius(back, 23, 0);
    lv_obj_set_style_bg_color(back, lv_color_hex(0x1C1C1C), 0);
    lv_obj_set_style_bg_opa(back, LV_OPA_COVER, 0);
    lv_obj_set_style_border_color(back, lv_color_hex(0x3A3A3A), 0);
    lv_obj_set_style_border_width(back, 1, 0);
    lv_obj_set_style_shadow_width(back, 0, 0);
    lv_obj_set_style_pad_all(back, 0, 0);
    lv_obj_t *bl = lv_label_create(back);
    lv_label_set_text(bl, "Back");
    lv_obj_set_style_text_color(bl, lv_color_hex(0xD0D0D0), 0);
    lv_obj_set_style_text_font(bl, &lv_font_montserrat_14, 0);
    lv_obj_center(bl);
    lv_obj_add_event_cb(back, upd_close_cb, LV_EVENT_CLICKED, NULL);

    g_upd_check = lv_btn_create(p);
    lv_obj_set_size(g_upd_check, 242, 46);
    lv_obj_align(g_upd_check, LV_ALIGN_TOP_RIGHT, -16, 414);
    lv_obj_set_style_radius(g_upd_check, 23, 0);
    lv_obj_set_style_bg_color(g_upd_check, lv_color_hex(theme_accent()), 0);
    lv_obj_set_style_bg_color(g_upd_check, lv_color_hex(0x27382F), LV_STATE_DISABLED);
    lv_obj_set_style_bg_opa(g_upd_check, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(g_upd_check, 0, 0);
    lv_obj_set_style_shadow_width(g_upd_check, 0, 0);
    lv_obj_set_style_pad_all(g_upd_check, 0, 0);
    lv_obj_t *cl = lv_label_create(g_upd_check);
    lv_label_set_text(cl, "Check for updates");
    lv_obj_set_style_text_color(cl, lv_color_hex(0x000000), 0);
    lv_obj_set_style_text_font(cl, &lv_font_montserrat_16, 0);
    lv_obj_center(cl);
    lv_obj_add_event_cb(g_upd_check, upd_check_cb, LV_EVENT_CLICKED, NULL);
}

static void upd_build_detail(lv_obj_t *card) {
    lv_obj_t *p = upd_mk_page(card);
    g_upd_page[1] = p;

    upd_mk_back(p, upd_go_home_cb);
    g_upd_dt_title = lv_label_create(p);
    lv_label_set_text(g_upd_dt_title, "DualCore");
    lv_obj_set_style_text_color(g_upd_dt_title, lv_color_hex(0xFFFFFF), 0);
    lv_obj_set_style_text_font(g_upd_dt_title, &lv_font_montserrat_20, 0);
    lv_obj_align(g_upd_dt_title, LV_ALIGN_TOP_MID, 0, 16);

    // OS card with the purple mountain strip.
    lv_obj_t *osc = upd_mk_box(p, 16, 62, 354, 92, 0x15131E, 0x2E2547, 18);
    lv_obj_t *gr = lv_obj_create(osc);
    lv_obj_remove_style_all(gr);
    lv_obj_set_size(gr, 150, 92);
    lv_obj_align(gr, LV_ALIGN_RIGHT_MID, 0, 0);
    lv_obj_set_style_bg_color(gr, lv_color_hex(0x241A40), 0);
    lv_obj_set_style_bg_grad_color(gr, lv_color_hex(0x40297A), 0);
    lv_obj_set_style_bg_grad_dir(gr, LV_GRAD_DIR_VER, 0);
    lv_obj_set_style_bg_opa(gr, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(gr, 18, 0);
    lv_obj_clear_flag(gr, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_clear_flag(gr, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_t *ib = upd_mk_box(osc, 12, 17, 58, 58, 0x1A1428, 0x8A5CFF, 14);
    lv_obj_t *il = lv_label_create(ib);
    lv_label_set_text(il, LV_SYMBOL_DOWNLOAD);
    lv_obj_set_style_text_color(il, lv_color_hex(0xC8A0FF), 0);
    lv_obj_set_style_text_font(il, &lv_font_montserrat_20, 0);
    lv_obj_center(il);
    g_upd_dt_name = upd_mk_label(osc, "DualCore", &lv_font_montserrat_18, 0xFFFFFF, 84, 13);
    g_upd_dt_pill = upd_mk_box(osc, 84, 40, 92, 22, 0x143A24, 0, 11);
    g_upd_dt_pill_lbl = lv_label_create(g_upd_dt_pill);
    lv_label_set_text(g_upd_dt_pill_lbl, "Stable");
    lv_obj_set_style_text_font(g_upd_dt_pill_lbl, &lv_font_montserrat_12, 0);
    lv_obj_set_style_text_color(g_upd_dt_pill_lbl, lv_color_hex(0x44DD88), 0);
    lv_obj_center(g_upd_dt_pill_lbl);
    g_upd_dt_meta = upd_mk_label(osc, "", &lv_font_montserrat_12, 0xC8CED6, 78, 68);
    lv_obj_set_width(g_upd_dt_meta, 190);
    lv_label_set_long_mode(g_upd_dt_meta, LV_LABEL_LONG_DOT);

    // 3-tab segmented control: Update / Details / Changelog.
    lv_obj_t *seg = upd_mk_box(p, 16, 162, 354, 34, 0x121212, 0x242424, 17);
    const char *tn[3] = { "Update", "Details", "Changelog" };
    for (int i = 0; i < 3; i++) {
        lv_obj_t *b = lv_btn_create(seg);
        lv_obj_set_size(b, 112, 28);
        lv_obj_align(b, LV_ALIGN_TOP_LEFT, 3 + i * 119, 3);
        lv_obj_set_style_radius(b, 14, 0);
        lv_obj_set_style_shadow_width(b, 0, 0);
        lv_obj_set_style_border_width(b, 0, 0);
        lv_obj_set_style_pad_all(b, 0, 0);
        lv_obj_set_style_bg_opa(b, LV_OPA_TRANSP, 0);
        lv_obj_t *l = lv_label_create(b);
        lv_label_set_text(l, tn[i]);
        lv_obj_set_style_text_font(l, &lv_font_montserrat_12, 0);
        lv_obj_set_style_text_color(l, lv_color_hex(0xB0B0B0), 0);
        lv_obj_center(l);
        lv_obj_add_event_cb(b, upd_tab_cb, LV_EVENT_CLICKED, (void *)(intptr_t)i);
        g_upd_dt_tabs[i] = b;
    }

    // Body 0: Update tab - What's New card + progress card.
    lv_obj_t *b0 = upd_mk_page(p);
    g_upd_dt_body[0] = b0;
    lv_obj_t *wn = upd_mk_box(b0, 16, 204, 354, 86, 0x101010, 0x262626, 18);
    upd_mk_label(wn, LV_SYMBOL_PLUS, &lv_font_montserrat_14, theme_accent(), 12, 8);
    upd_mk_label(wn, "What's New", &lv_font_montserrat_14, 0xFFFFFF, 32, 8);
    g_upd_dt_ver = upd_mk_label(wn, "", &lv_font_montserrat_12, 0x8A8A8A, 0, 10);
    lv_obj_align(g_upd_dt_ver, LV_ALIGN_TOP_RIGHT, -12, 10);
    lv_obj_t *wsc = upd_mk_scroll(wn, 8, 30, 338, 50, 10);
    g_upd_whats = lv_label_create(wsc);
    lv_label_set_text(g_upd_whats, "");
    lv_label_set_long_mode(g_upd_whats, LV_LABEL_LONG_WRAP);
    lv_obj_set_width(g_upd_whats, 322);
    lv_obj_set_style_text_color(g_upd_whats, lv_color_hex(0xD0D0D0), 0);
    lv_obj_set_style_text_font(g_upd_whats, &lv_font_montserrat_12, 0);

    lv_obj_t *pc = upd_mk_box(b0, 16, 296, 354, 72, 0x0F171A, 0x1E4A55, 18);
    lv_obj_t *pib = upd_mk_box(pc, 10, 18, 36, 36, 0x0E2A30, theme_accent(), 18);
    lv_obj_t *pil = lv_label_create(pib);
    lv_label_set_text(pil, LV_SYMBOL_DOWNLOAD);
    lv_obj_set_style_text_color(pil, lv_color_hex(theme_accent()), 0);
    lv_obj_set_style_text_font(pil, &lv_font_montserrat_14, 0);
    lv_obj_center(pil);
    g_upd_status = upd_mk_label(pc, "", &lv_font_montserrat_14, 0xFFFFFF, 56, 10);
    lv_obj_set_width(g_upd_status, 190);
    lv_label_set_long_mode(g_upd_status, LV_LABEL_LONG_DOT);
    g_upd_pct = upd_mk_label(pc, "0%", &lv_font_montserrat_18, 0xFFFFFF, 0, 8);
    lv_obj_align(g_upd_pct, LV_ALIGN_TOP_RIGHT, -14, 8);
    g_upd_bar = lv_bar_create(pc);
    lv_obj_set_size(g_upd_bar, 218, 6);
    lv_obj_align(g_upd_bar, LV_ALIGN_TOP_LEFT, 56, 34);
    lv_bar_set_range(g_upd_bar, 0, 100);
    lv_bar_set_value(g_upd_bar, 0, LV_ANIM_OFF);
    lv_obj_set_style_bg_color(g_upd_bar, lv_color_hex(0x23343A), LV_PART_MAIN);
    lv_obj_set_style_bg_opa(g_upd_bar, LV_OPA_COVER, LV_PART_MAIN);
    lv_obj_set_style_radius(g_upd_bar, 3, LV_PART_MAIN);
    lv_obj_set_style_bg_color(g_upd_bar, lv_color_hex(theme_accent()), LV_PART_INDICATOR);
    lv_obj_set_style_bg_opa(g_upd_bar, LV_OPA_COVER, LV_PART_INDICATOR);
    lv_obj_set_style_radius(g_upd_bar, 3, LV_PART_INDICATOR);
    g_upd_bytes = upd_mk_label(pc, "", &lv_font_montserrat_12, 0x9AA4AA, 56, 47);
    lv_obj_set_width(g_upd_bytes, 130);
    lv_label_set_long_mode(g_upd_bytes, LV_LABEL_LONG_DOT);
    g_upd_speed = upd_mk_label(pc, "", &lv_font_montserrat_12, 0x9AA4AA, 0, 47);
    lv_obj_align(g_upd_speed, LV_ALIGN_TOP_RIGHT, -12, 47);
    g_upd_pkg = nullptr;

    // Body 1: Details tab.
    lv_obj_t *b1 = upd_mk_page(p);
    g_upd_dt_body[1] = b1;
    g_upd_scroll = upd_mk_scroll(b1, 16, 204, 354, 190, 18);
    lv_obj_set_style_bg_color(g_upd_scroll, lv_color_hex(0x101010), 0);
    lv_obj_set_style_bg_opa(g_upd_scroll, LV_OPA_COVER, 0);
    lv_obj_set_style_border_color(g_upd_scroll, lv_color_hex(0x262626), 0);
    lv_obj_set_style_border_width(g_upd_scroll, 1, 0);
    lv_obj_set_style_pad_all(g_upd_scroll, 12, 0);
    g_upd_info = lv_label_create(g_upd_scroll);
    lv_label_set_text(g_upd_info, "");
    lv_label_set_long_mode(g_upd_info, LV_LABEL_LONG_WRAP);
    lv_obj_set_width(g_upd_info, 318);
    lv_obj_set_style_text_color(g_upd_info, lv_color_hex(0xC0C0C0), 0);
    lv_obj_set_style_text_font(g_upd_info, &lv_font_montserrat_12, 0);

    // Body 2: Changelog tab.
    lv_obj_t *b2 = upd_mk_page(p);
    g_upd_dt_body[2] = b2;
    lv_obj_t *csc = upd_mk_scroll(b2, 16, 204, 354, 190, 18);
    lv_obj_set_style_bg_color(csc, lv_color_hex(0x101010), 0);
    lv_obj_set_style_bg_opa(csc, LV_OPA_COVER, 0);
    lv_obj_set_style_border_color(csc, lv_color_hex(0x262626), 0);
    lv_obj_set_style_border_width(csc, 1, 0);
    lv_obj_set_style_pad_all(csc, 12, 0);
    g_upd_clog = lv_label_create(csc);
    lv_label_set_text(g_upd_clog, "");
    lv_label_set_long_mode(g_upd_clog, LV_LABEL_LONG_WRAP);
    lv_obj_set_width(g_upd_clog, 318);
    lv_obj_set_style_text_color(g_upd_clog, lv_color_hex(0xC0C0C0), 0);
    lv_obj_set_style_text_font(g_upd_clog, &lv_font_montserrat_12, 0);

    // Bottom row: Cancel + Install Update (shown only when an update is ready).
    lv_obj_t *cancel = lv_btn_create(p);
    lv_obj_set_size(cancel, 110, 46);
    lv_obj_align(cancel, LV_ALIGN_TOP_LEFT, 16, 414);
    lv_obj_set_style_radius(cancel, 23, 0);
    lv_obj_set_style_bg_color(cancel, lv_color_hex(0x1C1C1C), 0);
    lv_obj_set_style_bg_opa(cancel, LV_OPA_COVER, 0);
    lv_obj_set_style_border_color(cancel, lv_color_hex(0x3A3A3A), 0);
    lv_obj_set_style_border_width(cancel, 1, 0);
    lv_obj_set_style_shadow_width(cancel, 0, 0);
    lv_obj_set_style_pad_all(cancel, 0, 0);
    lv_obj_t *cal = lv_label_create(cancel);
    lv_label_set_text(cal, "Cancel");
    lv_obj_set_style_text_color(cal, lv_color_hex(0xD0D0D0), 0);
    lv_obj_set_style_text_font(cal, &lv_font_montserrat_14, 0);
    lv_obj_center(cal);
    lv_obj_add_event_cb(cancel, upd_go_home_cb, LV_EVENT_CLICKED, NULL);

    g_upd_install = lv_btn_create(p);
    lv_obj_set_size(g_upd_install, 228, 46);
    lv_obj_align(g_upd_install, LV_ALIGN_TOP_RIGHT, -16, 414);
    lv_obj_set_style_radius(g_upd_install, 23, 0);
    lv_obj_set_style_bg_color(g_upd_install, lv_color_hex(theme_accent()), 0);
    lv_obj_set_style_bg_opa(g_upd_install, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(g_upd_install, 0, 0);
    lv_obj_set_style_shadow_width(g_upd_install, 0, 0);
    lv_obj_set_style_pad_all(g_upd_install, 0, 0);
    lv_obj_t *ul = lv_label_create(g_upd_install);
    lv_label_set_text(ul, "Install Update");
    lv_obj_set_style_text_color(ul, lv_color_hex(0x000000), 0);
    lv_obj_set_style_text_font(ul, &lv_font_montserrat_16, 0);
    lv_obj_center(ul);
    lv_obj_add_event_cb(g_upd_install, upd_install_cb, LV_EVENT_CLICKED, NULL);
    lv_obj_add_flag(g_upd_install, LV_OBJ_FLAG_HIDDEN);

    upd_show_tab(0);
}

static void upd_build_settings(lv_obj_t *card) {
    lv_obj_t *p = upd_mk_page(card);
    g_upd_page[2] = p;
    upd_mk_back(p, upd_go_home_cb);
    lv_obj_t *ttl = lv_label_create(p);
    lv_label_set_text(ttl, "Update Settings");
    lv_obj_set_style_text_color(ttl, lv_color_hex(0xFFFFFF), 0);
    lv_obj_set_style_text_font(ttl, &lv_font_montserrat_20, 0);
    lv_obj_align(ttl, LV_ALIGN_TOP_MID, 0, 16);

    upd_mk_label(p, "Channel", &lv_font_montserrat_12, 0x8A8A8A, 20, 68);
    g_upd_ch_btn[0] = upd_mk_btn(p, "Stable", upd_ch_cb, (void *)0);
    lv_obj_set_size(g_upd_ch_btn[0], 172, 38);
    lv_obj_align(g_upd_ch_btn[0], LV_ALIGN_TOP_LEFT, 16, 88);
    g_upd_ch_btn[1] = upd_mk_btn(p, "Experimental", upd_ch_cb, (void *)1);
    lv_obj_set_size(g_upd_ch_btn[1], 174, 38);
    lv_obj_align(g_upd_ch_btn[1], LV_ALIGN_TOP_RIGHT, -16, 88);

    lv_obj_t *nr = upd_mk_box(p, 16, 140, 354, 56, 0x111111, 0x242424, 16);
    upd_mk_label(nr, "Night updates", &lv_font_montserrat_14, 0xFFFFFF, 14, 8);
    upd_mk_label(nr, "03:00 on charger, screen dark", &lv_font_montserrat_12, 0x8A8A8A, 14, 29);
    g_upd_sw_night = lv_switch_create(nr);
    lv_obj_set_size(g_upd_sw_night, 48, 26);
    lv_obj_align(g_upd_sw_night, LV_ALIGN_RIGHT_MID, -12, 0);
    lv_obj_set_style_bg_color(g_upd_sw_night, lv_color_hex(0x2A2A2A), LV_PART_MAIN);
    lv_obj_set_style_bg_color(g_upd_sw_night, lv_color_hex(theme_accent()),
                              (lv_style_selector_t)(LV_PART_INDICATOR | LV_STATE_CHECKED));
    if (upd_night_on()) lv_obj_add_state(g_upd_sw_night, LV_STATE_CHECKED);
    lv_obj_add_event_cb(g_upd_sw_night, cards_on_night_upd_cb, LV_EVENT_VALUE_CHANGED, NULL);

    lv_obj_t *dr = upd_mk_box(p, 16, 204, 354, 56, 0x111111, 0x242424, 16);
    upd_mk_label(dr, "Update check days", &lv_font_montserrat_14, 0xFFFFFF, 14, 8);
    upd_mk_label(dr, "minimum gap between night checks", &lv_font_montserrat_12, 0x8A8A8A, 14, 29);
    g_upd_dd_days = lv_dropdown_create(dr);
    lv_dropdown_set_options(g_upd_dd_days, "1 day\n7 days\n14 days\n20 days\n30 days\n60 days");
    lv_dropdown_set_selected(g_upd_dd_days, (uint16_t)upd_days_index());
    lv_obj_set_size(g_upd_dd_days, 96, 34);
    lv_obj_align(g_upd_dd_days, LV_ALIGN_RIGHT_MID, -10, 0);
    lv_obj_set_style_bg_color(g_upd_dd_days, lv_color_hex(0x1A1A1A), 0);
    lv_obj_set_style_border_color(g_upd_dd_days, lv_color_hex(0x3A3A3A), 0);
    lv_obj_set_style_text_color(g_upd_dd_days, lv_color_hex(0xE0E0E0), 0);
    lv_obj_set_style_text_font(g_upd_dd_days, &lv_font_montserrat_12, 0);
    lv_obj_add_event_cb(g_upd_dd_days, cards_on_upd_days_cb, LV_EVENT_VALUE_CHANGED, NULL);

    lv_obj_t *note = upd_mk_label(p,
        "Wi-Fi starts only when you tap Check for updates.\n\n"
        "The night check uses Wi-Fi at 03:00 on the charger with the screen dark, "
        "Stable channel only, at most once in the chosen number of days.",
        &lv_font_montserrat_12, 0x9A9A9A, 20, 274);
    lv_obj_set_width(note, 346);
    lv_label_set_long_mode(note, LV_LABEL_LONG_WRAP);
    upd_style_channel();
}

static void upd_build_logs(lv_obj_t *card) {
    lv_obj_t *p = upd_mk_page(card);
    g_upd_page[3] = p;
    upd_mk_back(p, upd_go_home_cb);
    lv_obj_t *ttl = lv_label_create(p);
    lv_label_set_text(ttl, "Update Logs");
    lv_obj_set_style_text_color(ttl, lv_color_hex(0xFFFFFF), 0);
    lv_obj_set_style_text_font(ttl, &lv_font_montserrat_20, 0);
    lv_obj_align(ttl, LV_ALIGN_TOP_MID, 0, 16);
    lv_obj_t *sc = upd_mk_scroll(p, 16, 64, 354, 342, 18);
    lv_obj_set_style_bg_color(sc, lv_color_hex(0x101010), 0);
    lv_obj_set_style_bg_opa(sc, LV_OPA_COVER, 0);
    lv_obj_set_style_border_color(sc, lv_color_hex(0x262626), 0);
    lv_obj_set_style_border_width(sc, 1, 0);
    lv_obj_set_style_pad_all(sc, 12, 0);
    g_upd_logs_list = lv_label_create(sc);
    lv_label_set_text(g_upd_logs_list, "");
    lv_label_set_long_mode(g_upd_logs_list, LV_LABEL_LONG_WRAP);
    lv_obj_set_width(g_upd_logs_list, 318);
    lv_obj_set_style_text_color(g_upd_logs_list, lv_color_hex(0xC0C0C0), 0);
    lv_obj_set_style_text_font(g_upd_logs_list, &lv_font_montserrat_12, 0);
}

static void upd_open() {
    if (g_upd_modal) return;
    g_upd_release = ""; g_upd_notes = ""; g_upd_file_count = 0; g_upd_available = false;
    g_upd_locked = false;
    g_upd_ch_sel = UPD_CH_DEFAULT;
    g_upd_page_cur = 0;
    g_upd_tab_cur = 0;

    lv_obj_t *ov = lv_obj_create(lv_layer_top());
    lv_obj_remove_style_all(ov);
    lv_obj_set_size(ov, LCD_WIDTH, LCD_HEIGHT);
    lv_obj_align(ov, LV_ALIGN_TOP_LEFT, 0, 0);
    lv_obj_set_style_bg_color(ov, lv_color_hex(0x000000), 0);
    lv_obj_set_style_bg_opa(ov, 215, 0);
    lv_obj_clear_flag(ov, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_flag(ov, LV_OBJ_FLAG_CLICKABLE);
    g_upd_modal = ov;

    // Card: 386 x 472 on the 410 x 502 panel.
    lv_obj_t *card = lv_obj_create(ov);
    lv_obj_set_size(card, 386, 472);
    lv_obj_align(card, LV_ALIGN_CENTER, 0, 0);
    lv_obj_set_style_bg_color(card, lv_color_hex(0x0A0A0A), 0);
    lv_obj_set_style_bg_opa(card, LV_OPA_COVER, 0);
    lv_obj_set_style_border_color(card, lv_color_hex(theme_primary()), 0);
    lv_obj_set_style_border_opa(card, 90, 0);
    lv_obj_set_style_border_width(card, 1, 0);
    lv_obj_set_style_radius(card, 26, 0);
    lv_obj_set_style_shadow_width(card, 0, 0);
    lv_obj_set_style_pad_all(card, 0, 0);
    lv_obj_clear_flag(card, LV_OBJ_FLAG_SCROLLABLE);

    upd_build_detail(card);
    upd_build_settings(card);
    upd_build_logs(card);
    upd_build_home(card);

    upd_style_channel();
    upd_show_page(0);
    upd_set_state(US_IDLE, "Tap Check for updates to look for a new release.");
    upd_show_info();
    lv_timer_handler();
}
static void cards_open_update_cb(lv_event_t *) {
    if (millis() - lastSwipeMs < CLICK_AFTER_SWIPE_MS) return;
    upd_open();
}
static void cards_on_night_upd_cb(lv_event_t *e) {
    lv_obj_t *sw = lv_event_get_target(e);
    bool on = lv_obj_has_state(sw, LV_STATE_CHECKED);
    upd_night_on_set(on);
    USBSerial.printf("[upd] night check %s\n", on ? "on" : "off");
}
static void cards_on_upd_days_cb(lv_event_t *e) {
    lv_obj_t *dd = lv_event_get_target(e);
    uint16_t idx = lv_dropdown_get_selected(dd);
    if (idx > 5) idx = 3;
    upd_days_set(kUpdDayChoices[idx]);
    USBSerial.printf("[upd] night check gap: %d day(s)\n", kUpdDayChoices[idx]);
}

void setup() {
    USBSerial.begin(115200);

    // Are we coming back from a deep sleep (Sleep Now)?  If so, the internal
    // RTC still has the wall clock, so skip splash + WiFi for a fast wake.
    bool from_deep_sleep =
        (esp_sleep_get_wakeup_cause() == ESP_SLEEP_WAKEUP_EXT1);

    USBSerial.printf("\n=== LauncherOS v7.0-ramfix (merged: themes + card settings + styles + carousel loader) ===  %s\n",
                     from_deep_sleep ? "(wake from deep sleep)" : "(cold boot)");
    if (from_deep_sleep) {
        // Deep sleep is a reset, so this is the only record of which button
        // woke us.  A boot loop caused by a stuck LOW wake line shows up here
        // as a repeating "PWR" with no button pressed.
        uint64_t who = esp_sleep_get_ext1_wakeup_status();
        USBSerial.printf("[pm] deep-sleep wake: %s%s\n",
                         (who & WAKE_BOOT_ONLY) ? "BOOT" : "",
                         (who & (1ULL << PWR_WAKE_PIN))
                             ? ((who & WAKE_BOOT_ONLY) ? "+PWR" : "PWR") : "");
    }
    // Build stamp + the two numbers that decide whether voice can start.
    // If this line is missing from the monitor, the image on the watch is not
    // this source -- re-upload before drawing conclusions about RAM.
    USBSerial.printf("[boot] built %s %s\n", __DATE__, __TIME__);
    USBSerial.printf("[boot] psram %s (size %u B, free %u B)  internal free %u B, largest %u B\n",
                     ESP.getPsramSize() ? "OK" : "** MISSING **",
                     (unsigned)ESP.getPsramSize(), (unsigned)ESP.getFreePsram(),
                     (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL),
                     (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL));
    if (!ESP.getPsramSize())
        USBSerial.println("[boot] ** PSRAM not detected: Tools > PSRAM = OPI PSRAM "
                          "(QSPI on modules with quad PSRAM), Flash Size = 16MB. "
                          "Without it the 49 KB draw buffer and the LVGL pool fall "
                          "back into internal RAM and voice cannot start. **");
    // v7.0: pull persisted preferences BEFORE we build any screen so the
    // very first paint uses the right theme + launcher style.
    theme_load_from_nvs();
    launcher_style_load_from_nvs();
    x_stats_load();
    // v1.6: power settings must exist before build_screen_settings() seeds the
    // profile / timeout / night rows (pm_init() arms the runtime later, once
    // the panel and PMU are up).
    pm_load();
    // v6.0: re-anchor the bootloader on ourselves so any loaded app that
    // reboots (intentionally, via crash, or via power-cycle) comes back
    // to LauncherOS instead of into the last-flashed OTA slot.
    // v2.0 rule 5: this is the other writer of otadata.  It must not run while a
    // transaction is live, or a bootloader fallback would re-point the boot slot
    // at factory before boot_resolve() can see what the record says.
    if (bk_phase() == BK_IDLE) anchor_launcher_as_boot();
    // v6.1: rehydrate the wall clock from NVS *before* anything else --
    // this way the splash + face show a real time even on a cold boot
    // with no WiFi, instead of "00:00".
    time_restore_from_nvs();
    g_gmt_offset_sec = g_tp_gmt;
    if (g_tp_valid) g_ntp_synced = true;


#if POWER_SAVE
    // Kill Bluetooth radio -- we never use it.  Saves ~5-10 mA.
    btStop();
    // Make sure GPIO0 (BOOT / power button) has its internal pull-up
    // enabled so it reads HIGH at rest -- light-sleep wake on LOW depends
    // on a clean idle level.
    pinMode(0, INPUT_PULLUP);
    pinMode(PWR_BTN_PIN, INPUT_PULLUP);   // side power button
#endif

    if (!gfx->begin()) USBSerial.println("gfx->begin() failed");
    gfx->fillScreen(RGB565_BLACK);
    // Start the panel completely dark.  We fade up AFTER build_splash() has
    // rendered the first frame, so the user never sees a stale buffer or
    // a hard "BANG, bright!" moment at power-on.
    static_cast<Arduino_CO5300 *>(gfx)->setBrightness(0);
    g_cur_brightness = 0;

    // I2C bus recovery: clock out any stuck transaction before Wire.begin()
    pinMode(IIC_SCL, OUTPUT);
    for (int i = 0; i < 9; i++) {
        digitalWrite(IIC_SCL, LOW); delayMicroseconds(5);
        digitalWrite(IIC_SCL, HIGH); delayMicroseconds(5);
    }

    Wire.begin(IIC_SDA, IIC_SCL);
    Wire.setClock(400000);   // v6.3: fast-mode I2C cuts every touch + PMU
                             // transaction to ~1/4 the time, letting the
                             // CPU return to idle (or light sleep) sooner.

    // Which audio codecs answer on this bus.  The mic is an ES7210 (capture)
    // and the speaker an ES8311 (output); both must be present for voice, and
    // a missing ES7210 is the one failure that shows up as "-99 dBFS".
    mic_probe_report();

    // Touch controller reset pulse
    pinMode(TP_RESET, OUTPUT);
    digitalWrite(TP_RESET, LOW);
    delay(50);
    digitalWrite(TP_RESET, HIGH);
    delay(200);

    pinMode(TP_INT, INPUT_PULLUP);
    while (FT3168->begin() == false) { USBSerial.println("FT3168 init fail"); delay(500); }
    FT3168->IIC_Write_Device_State(
        FT3168->Arduino_IIC_Touch::Device::TOUCH_POWER_MODE,
        FT3168->Arduino_IIC_Touch::Device_Mode::TOUCH_POWER_MONITOR);

    pmu_init();
    pmu_refresh();
    favs_load();

    lv_init();
    // LVGL 8.4 partial draw buffer: a 60-line RGB565 strip (lv_color_t units).
    // v1.3-voice: this 49,200 B strip comes from PSRAM.  Only the flush callback
    // touches it, and the S3's SPI DMA reads PSRAM directly, so the cost is
    // bandwidth instead of a refused PTT.
    //
    // If there is no PSRAM (wrong Tools > PSRAM setting, or a module without
    // it) the 60-line strip is 49 KB of the internal RAM voice needs.  In that
    // case fall back to a 12-line strip -- 9.8 KB, still one strip per flush,
    // just more flushes -- instead of taking the 49 KB out of the voice budget.
    size_t lines = ESP.getPsramSize() ? 60 : 12;
    size_t bufPx = LCD_WIDTH * lines;
    const char *bufWhere = "PSRAM";
    lvgl_buf = (lv_color_t *)heap_caps_malloc(bufPx*sizeof(lv_color_t),
                                              MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT);
    if (!lvgl_buf) {
        lines  = 12;                     // PSRAM refused it: shrink before retry
        bufPx  = LCD_WIDTH * lines;
        bufWhere = "internal (no PSRAM!)";
        lvgl_buf = (lv_color_t *)heap_caps_malloc(bufPx*sizeof(lv_color_t),
                                                  MALLOC_CAP_INTERNAL|MALLOC_CAP_8BIT);
    }
    if (!lvgl_buf) lvgl_buf = (lv_color_t *)heap_caps_malloc(bufPx*sizeof(lv_color_t), MALLOC_CAP_8BIT);
    USBSerial.printf("[lcd] draw buffer %u lines, %u B in %s\n",
                     (unsigned)lines, (unsigned)(bufPx * sizeof(lv_color_t)), bufWhere);
    ptt_heap("lvgl ready");          // internal headroom voice will start from
    lv_disp_draw_buf_init(&draw_buf, lvgl_buf, NULL, bufPx);

    lv_disp_drv_init(&disp_drv);
    disp_drv.flush_cb   = my_disp_flush;
    disp_drv.draw_buf   = &draw_buf;
    disp_drv.hor_res    = LCD_WIDTH;
    disp_drv.ver_res    = LCD_HEIGHT;
    lv_disp_drv_register(&disp_drv);

    lv_indev_drv_init(&indev_drv);
    indev_drv.type    = LV_INDEV_TYPE_POINTER;
    indev_drv.read_cb = my_touchpad_read;
    lv_indev_drv_register(&indev_drv);

    // v1.1: restore the persisted panel level + clock format before the first
    // bright frame, so a user who dimmed the watch is not flash-banged on boot.
    {
        g_prefs.begin("dcw", true);
        int  b     = g_prefs.getInt("bright", DEFAULT_BRIGHTNESS);
        g_time_24h = g_prefs.getBool("t24", false);
        g_prefs.end();
        if (b < 20)  b = 20;
        if (b > 255) b = 255;
        g_brightness_target = (uint8_t)b;
    }
    build_splash();
    lv_timer_handler();                      // render the first splash frame
    fade_brightness(g_brightness_target, 260); // soft fade-up out of power-on black
    splash_progress(10, "init display");
    splash_progress(25, "mounting SD");
    bool sd_ok = sd_mount();          // v2.8: retried, ALDO3-powered slot
    g_sd_ok = sd_ok;
    // v2.0: the boot protocol resolves here -- after the mount (the image is on
    // the card) and before Wi-Fi, voice and the app scan, with nothing else
    // competing for flash or heap.  It is unconditional: repairing an orphaned
    // clone needs no card, only otadata.  Every phase is re-entrant and it
    // reboots to finish, so this call is the whole of the hand-off.
    swap_boot_report();          // which slot are we in, and is it the boot slot
    bk_table_report();           // v2.10: which app slots the chip actually has
    boot_resolve();
    if (sd_ok) {
        splash_progress(40, "wifi config");      parse_wifi_config();
        time_apply_tz(g_gmt_offset_sec);
        time_publish("wifi cfg", false);
        if (from_deep_sleep) {
            // RTC kept time -- skip WiFi entirely on this wake.
            struct tm tm;
            if (getLocalTime(&tm, 5)) g_ntp_synced = true;
            splash_progress(70, "skipping wifi (RTC retained)");
        } else {
            // v2.10: WiFi stays OFF at boot, by request.  Nothing joins until
            // you ask for it -- Settings > Join a network > Sync time, the
            // Battery screen's WiFi button, or wifi_resync_if_due()'s 12 h
            // top-up.  The hardcoded network is still first in the candidate
            // list, so the sync path tries it before anything else.
            splash_progress(55, "wifi off (on demand)");
            USBSerial.println("[wifi] left off at boot, NTP syncs on demand");
        }
        splash_progress(74, "voice model");
        sd_provision_model();                     // runs only when 0x910000 is blank
        splash_progress(82, "scanning apps");    scan_apps();
        upd_boot_finalize();                      // mark a pending firmware update complete/failed
        splash_progress(88, "categories");       load_categories_txt();
        splash_progress(92, "scanning photos");  scan_photos();
        // Restore the last-used wallpaper index so the watch face -- and
        // any app that reads "wp_idx" from the same Preferences namespace
        // -- picks up where we left off.
        {
            g_prefs.begin("dcw", true);
            int saved_wp = g_prefs.getInt("wp_idx", 0);
            g_prefs.end();
            if (g_photo_count > 0) {
                if (saved_wp < 0 || saved_wp >= g_photo_count) saved_wp = 0;
                g_photo_idx = saved_wp;
            }
        }
    } else {
        splash_progress(50, "SD mount failed");  delay(800);
    }
    splash_progress(100, "ready");
    delay(from_deep_sleep ? 100 : 400);   // quick wake when coming back

    // Build all three screens once, then cross-fade from the splash into
    // the watch face.  A 260 ms fade reads as "boot finished, here's the
    // watch" rather than a hard cut.
    wf_init();          // SD font driver + face list + saved active face
    // Returned from SportOS / SpotifyOS?  Then write the no-switch note
    // (/DualCore/no_switch.txt, 5 minutes) here, even if that OS did not.
    wb_noswitch_auto("LauncherOS");
    wb_os_mark("LauncherOS");
    // BLE starts at boot only when a phone was connected before
    // (/DualCore/last_phone.txt).  Otherwise it stays off until Settings.
    if (wb_boot()) g_ble_toggle = true;
    build_screen_face();
    build_screen_apps();
    build_screen_settings();
    build_screen_battery();
    build_screen_faces();
    current_screen = SCREEN_FACE;
    lv_scr_load_anim(screens[SCREEN_FACE], LV_SCR_LOAD_ANIM_FADE_ON, 260, 0, false);
    lastTouchMs = millis();

    // v1.2: build the push-to-talk phrase table and probe the model partition.
    // Safe to do after the UI exists -- ptt_init() only touches GPIO + NVS-free
    // state, and reports a missing model instead of failing the boot.
    ptt_init();

    // v1.6: hand every power decision to the manager.  It applies the
    // profile's awake clock now that boot/WiFi/SD are done (80 MHz on Balanced
    // and Power Saver, 240 only on Performance) and adopts the panel level the
    // splash already faded up to.
    pm_init();
}

// ============================================================================
//  Companion status lines (watch -> phone)
// ============================================================================
static const char *wb_scr_name() {
    if (g_xander_active) return "Xander";
    if (g_ws_open) return "WiFi";
    if (time_card_is_open()) return "Clock";
    if (g_xset_scr && lv_scr_act() == g_xset_scr) return "Xander Setup";
    switch (current_screen) {
        case SCREEN_FACE:     return "Face";
        case SCREEN_APPS:     return "Apps";
        case SCREEN_SETTINGS: return "Settings";
        case SCREEN_BATTERY:  return "Battery";
        case SCREEN_FACES:    return "Watch Faces";
        case SCREEN_PHOTOS:   return "Photos";
    }
    return "Apps";
}

// Fills the S| line from real values only; unknown fields are left out.
static bool wb_status_fill(char *buf, size_t n) {
    int off = snprintf(buf, n, "S");
    if (off < 0 || off >= (int)n) return false;
    if (g_has_pmu && g_batt_pct >= 0 && g_batt_pct <= 100 && off + 16 < (int)n)
        off += snprintf(buf + off, n - (size_t)off, "|batt=%d", (int)g_batt_pct);
    if (g_has_pmu && off + 10 < (int)n)
        off += snprintf(buf + off, n - (size_t)off, "|chg=%d", g_charging ? 1 : 0);
    if (off + 10 < (int)n)
        snprintf(buf + off, n - (size_t)off, "|scr=%s\n", wb_scr_name());
    return buf[0] != 0;
}

// ---- app switch hint prompt (H| line, only when hints are on) --------------
static lv_obj_t *g_hint_modal = nullptr;
static char g_hint_to[16] = "";

static void hint_modal_close() {
    if (g_hint_modal) { lv_obj_del(g_hint_modal); g_hint_modal = nullptr; }
}
static void hint_no_cb(lv_event_t *) {
    if (millis() - lastSwipeMs < CLICK_AFTER_SWIPE_MS) return;
    hint_modal_close();
}
static void hint_yes_cb(lv_event_t *) {
    if (millis() - lastSwipeMs < CLICK_AFTER_SWIPE_MS) return;
    char to[16];
    strncpy(to, g_hint_to, sizeof(to) - 1);
    to[sizeof(to) - 1] = 0;
    hint_modal_close();
    if (!to[0]) return;
    if (wb_ieq(to, "SpotifyOS") || wb_ieq(to, "SportOS")) {
        const char *want = wb_ieq(to, "SpotifyOS") ? "SpotifyOS" : "SportOS";
        wb_noswitch_clear();
        int idx = app_resolve(want);
        if (idx >= 0 && idx < g_app_count) load_app_from_sd(g_apps[idx]);
        else ptt_flash(String(want) + " is not on the SD card", 1600);
    }
}

static void wb_show_hint(const char *to) {
    if (!to || !to[0] || g_xander_active || g_ws_open) return;
    const char *label = nullptr;
    if (wb_ieq(to, "SpotifyOS")) label = "SpotifyOS";
    else if (wb_ieq(to, "SportOS")) label = "SportOS";
    else return;                                  // LauncherOS: this firmware
    if (g_hint_modal) hint_modal_close();
    strncpy(g_hint_to, label, sizeof(g_hint_to) - 1);
    g_hint_to[sizeof(g_hint_to) - 1] = 0;
    if (screenIsOff) screen_on();
    lastTouchMs = millis();
    lv_obj_t *scr = lv_scr_act();
    g_hint_modal = lv_obj_create(scr);
    lv_obj_remove_style_all(g_hint_modal);
    lv_obj_set_size(g_hint_modal, LCD_WIDTH, LCD_HEIGHT);
    lv_obj_align(g_hint_modal, LV_ALIGN_TOP_LEFT, 0, 0);
    lv_obj_set_style_bg_color(g_hint_modal, lv_color_hex(0x000000), 0);
    lv_obj_set_style_bg_opa(g_hint_modal, 200, 0);
    lv_obj_clear_flag(g_hint_modal, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_flag(g_hint_modal, LV_OBJ_FLAG_CLICKABLE);   // block taps behind

    lv_obj_t *card = lv_obj_create(g_hint_modal);
    lv_obj_set_size(card, LCD_WIDTH - 70, 230);
    lv_obj_align(card, LV_ALIGN_CENTER, 0, 0);
    lv_obj_set_style_bg_color(card, lv_color_hex(0x141414), 0);
    lv_obj_set_style_bg_opa(card, LV_OPA_COVER, 0);
    lv_obj_set_style_border_color(card, lv_color_hex(theme_primary()), 0);
    lv_obj_set_style_border_width(card, 1, 0);
    lv_obj_set_style_radius(card, 22, 0);
    lv_obj_set_style_pad_all(card, 20, 0);
    lv_obj_clear_flag(card, LV_OBJ_FLAG_SCROLLABLE);

    lv_obj_t *eyebrow = lv_label_create(card);
    lv_label_set_text(eyebrow, "APP SWITCH HINT");
    lv_obj_set_style_text_color(eyebrow, lv_color_hex(theme_primary()), 0);
    lv_obj_set_style_text_font(eyebrow, &lv_font_montserrat_14, 0);
    lv_obj_set_style_text_letter_space(eyebrow, 3, 0);
    lv_obj_align(eyebrow, LV_ALIGN_TOP_MID, 0, 2);

    char q[48];
    snprintf(q, sizeof(q), "Switch to %s?", label);
    lv_obj_t *question = lv_label_create(card);
    lv_label_set_text(question, q);
    lv_obj_set_style_text_color(question, lv_color_hex(0xFFFFFF), 0);
    lv_obj_set_style_text_font(question, &lv_font_montserrat_20, 0);
    lv_obj_set_style_text_align(question, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_width(question, LCD_WIDTH - 130);
    lv_obj_align(question, LV_ALIGN_TOP_MID, 0, 40);

    lv_obj_t *no = lv_btn_create(card);
    lv_obj_set_size(no, 130, 54);
    lv_obj_align(no, LV_ALIGN_BOTTOM_LEFT, 0, 0);
    lv_obj_set_style_radius(no, 16, 0);
    lv_obj_set_style_bg_color(no, lv_color_hex(0x242424), 0);
    lv_obj_set_style_shadow_width(no, 0, 0);
    lv_obj_t *nl = lv_label_create(no);
    lv_label_set_text(nl, "No");
    lv_obj_set_style_text_color(nl, lv_color_hex(0xCCCCCC), 0);
    lv_obj_set_style_text_font(nl, &lv_font_montserrat_18, 0);
    lv_obj_center(nl);
    lv_obj_add_event_cb(no, hint_no_cb, LV_EVENT_CLICKED, NULL);

    lv_obj_t *yes = lv_btn_create(card);
    lv_obj_set_size(yes, 130, 54);
    lv_obj_align(yes, LV_ALIGN_BOTTOM_RIGHT, 0, 0);
    lv_obj_set_style_radius(yes, 16, 0);
    lv_obj_set_style_bg_color(yes, lv_color_hex(theme_primary()), 0);
    lv_obj_set_style_shadow_width(yes, 0, 0);
    lv_obj_t *yl = lv_label_create(yes);
    lv_label_set_text(yl, "Yes");
    lv_obj_set_style_text_color(yl, lv_color_hex(0x000000), 0);
    lv_obj_set_style_text_font(yl, &lv_font_montserrat_18, 0);
    lv_obj_center(yl);
    lv_obj_add_event_cb(yes, hint_yes_cb, LV_EVENT_CLICKED, NULL);
}

// ============================================================================
//  LOOP
// ============================================================================
// v1.1.6: Settings-family screen check (used by my_touchpad_read above).
static bool settings_context_active() {
    if (g_xander_active || g_ws_open || g_notif_open) return false;
    if (g_xset_scr || g_dev_screen || g_wp_picker_screen) return true;
    return current_screen == SCREEN_SETTINGS || current_screen == SCREEN_FACES ||
           current_screen == SCREEN_PHOTOS;
}
static bool settings_swipe_ok(bool horiz, int32_t dx, int32_t dy, bool on_list) {
    if (current_screen != SCREEN_SETTINGS) return false;   // sub-screens: pill only
    if (!horiz) return false;                              // vertical = scroll
    if (!on_list) return true;
    // Started on the scroll list: only a clear sideways drag counts.  A
    // scroll with sideways drift has |dy| close to |dx| and stays a scroll.
    int32_t ax = abs(dx), ay = abs(dy);
    return ax > SWIPE_THRESHOLD_PX && ax >= ay * 2;
}

// v7.2: leave the Developer / Wallpaper / Xander Setup sub-screens.
static void settings_sub_close() {
    g_dev_screen = nullptr;
    g_wp_picker_screen = nullptr;
    settings_wp_grid = nullptr;
    g_xset_scr = nullptr;
    current_screen = SCREEN_SETTINGS;
    lv_scr_load_anim(screens[SCREEN_SETTINGS], LV_SCR_LOAD_ANIM_FADE_ON,
                     SCREEN_SWITCH_ANIM_MS, 0, true);
}

void loop() {
    // LVGL tick -- skipped when LV_TICK_CUSTOM == 1 (our lv_conf.h sets it).
    static uint32_t lastMs = 0;
    uint32_t now = millis();
#if !defined(LV_TICK_CUSTOM) || (LV_TICK_CUSTOM == 0)
    lv_tick_inc(now - lastMs);
#endif
    lastMs = now;

    // v5.5: ALWAYS pump LVGL.  When the panel is dark we still want the
    // LVGL timer chain and the indev callback to keep running -- stopping
    // it caused the AXP2101 PWRKEY watchdog / task watchdog to bite after
    // a few seconds of inactivity, which is what was rebooting the watch
    // back into the splash screen every time it dimmed.
    lvgl_pump();

    // BLE link service: status lines, face upload, music updates, auto-off.
    // Runs every loop, also while the panel is dark.
    wb_service();
    notif_service();   // refresh the open Notifications list after BLE lines

    // v1.2: push-to-talk.  Hold BOOT to open the mic, release to run what was
    // heard.  Runs before the swipe/PSU logic so a held button is never treated
    // as a touch or a screen toggle.
    ptt_service();

    // v1.5: always-on.  Runs after ptt_service() so a button press is handled
    // first, and reopens the mic automatically after every executed phrase.
    aon_service();

    // v1.7.1: the slot swap's cancel window and install.  Here, outside every
    // LVGL event, because stage 1 erases and writes flash and pumps the panel.
    swap_service();

    // Consume any queued swipe (set by my_touchpad_read on release).
    if (!screenIsOff && g_pending_swipe != SWIPE_NONE) {
        SwipeEvent ev = g_pending_swipe;
        g_pending_swipe = SWIPE_NONE;
        lastSwipeMs = now;                          // arm the post-swipe click-guard

        // v1.0-XANDER gesture routing.  Xander is a hidden layer BENEATH the
        // clock face: swipe UP from the face to enter, swipe DOWN anywhere in
        // Xander to leave.  While Xander owns the screen it consumes every
        // gesture (left/right navigate Puzzles<->Home<->Knowledge).  On the
        // normal launcher screens the original horizontal nav is untouched.
        if (g_xander_active) {
            xander_handle_swipe(ev);
        } else if (g_notif_open) {
            // v7.3: Notifications overlay.  Back gesture (right), up or down
            // (when the swipe did not scroll the list) closes it.
            if (ev == SWIPE_RIGHT || ev == SWIPE_UP || ev == SWIPE_DOWN) notif_close();
        } else if (g_ws_open) {
            // v2.13: the WiFi screen is modal.  Without this a swipe loaded the
            // launcher screen underneath it, leaving a detached panel that the
            // wake path then restored to the wrong screen.  A right or down
            // swipe is "back": the password page returns to the list, any
            // other view closes the screen instead of trapping the user.
            if (ev == SWIPE_RIGHT || ev == SWIPE_DOWN) {
                if (g_ws_view == 1) { g_ws_view = 0; g_ws_msg = ""; wifi_screen_render(); }
                else wifi_screen_close();
            }
        } else if (g_xset_scr) {
            // v1.1.1: swipes inside Xander Settings stay in Xander Settings.
            // Only the back gesture (swipe right) leaves, like the Back row.
            // Up/down over the list scroll it; horizontal left is ignored.
            if (ev == SWIPE_RIGHT) xset_leave();
        } else if (g_dev_screen || g_wp_picker_screen) {
            // v7.2: Settings sub-screens close on swipe; up goes to the clock.
            if (ev == SWIPE_UP) {
                g_dev_screen = nullptr; g_wp_picker_screen = nullptr;
                settings_wp_grid = nullptr; g_xset_scr = nullptr;
                current_screen = SCREEN_FACE;
                lv_scr_load_anim(screens[SCREEN_FACE], LV_SCR_LOAD_ANIM_FADE_ON,
                                 SCREEN_SWITCH_ANIM_MS, 0, true);
            } else {
                settings_sub_close();
            }
        } else if (g_hint_modal) {
            // App switch hint prompt is modal: only its No / Yes buttons work.
        } else if (g_upd_modal) {
            // v7.2: swipe right/down steps back, then closes the update centre.
            if (ev == SWIPE_RIGHT || ev == SWIPE_DOWN) {
                if (g_upd_page_cur != 0) upd_show_page(0);
                else upd_close_cb(nullptr);
            }
        } else if (time_card_is_open()) {
            // The manual-clock card is modal: it owns every gesture.  Swiping
            // down is the second way out of it (Cancel is the first), which
            // keeps it consistent with how Xander is dismissed.
            if (ev == SWIPE_DOWN) time_card_close(true);
        } else if (current_screen == SCREEN_FACE && ev == SWIPE_UP) {
            // v1.0.10: the clock face owns its vertical swipes.  Swipe up
            // opens Xander on the home conversation card (IDLE / THINKING /
            // REPLY).  Checked before every other screen's rules so nothing
            // can swallow it.  The manual clock card is NOT here; it stays
            // one swipe up from the Battery screen.
            xander_enter();
        } else if (current_screen == SCREEN_FACE && ev == SWIPE_DOWN) {
            // v7.3: no quick-settings shade exists, so swipe down on the
            // clock face opens Notifications (Apps is one swipe left).
            notif_open();
        } else if (current_screen == SCREEN_BATTERY && ev == SWIPE_UP) {
            time_card_open();
        } else if (current_screen == SCREEN_BATTERY && ev == SWIPE_DOWN) {
            // Swipe down on the Battery screen opens SOFTWARE UPDATE -- the
            // same panel as Settings > Update Now.  No WiFi until Check.
            upd_open();
        } else if (current_screen == SCREEN_FACES && ev == SWIPE_UP) {
            goto_screen(SCREEN_FACE);
        } else if (current_screen == SCREEN_FACES && ev == SWIPE_DOWN) {
            goto_screen(SCREEN_SETTINGS);
        } else if (ev == SWIPE_UP) {
            // v2.14.3: UP means "home" everywhere it is not already spoken for
            // (the face opens Xander, the battery screen opens the manual
            // clock).  Before this, a vertical swipe on Apps or Settings did
            // nothing at all, and a gesture that silently does nothing reads as
            // a broken screen.
            goto_screen(SCREEN_FACE);
        } else if (ev == SWIPE_DOWN) {
            // ...and DOWN means the app list, so both axes answer on all four
            // screens instead of only the two the face happens to allow.
            goto_screen(SCREEN_APPS);
        } else if (ev == SWIPE_LEFT || ev == SWIPE_RIGHT) {
            if (current_screen >= SCREEN_FACES) {
                // Watch Faces opens only from Settings.  v7.2: swipe back to it.
                goto_screen(SCREEN_SETTINGS);
            } else if (current_screen == SCREEN_SETTINGS) {
                // v1.1.6: left = app list, right = battery card.
                if (ev == SWIPE_LEFT)  goto_screen(SCREEN_APPS);
                if (ev == SWIPE_RIGHT) goto_screen(SCREEN_BATTERY);
            } else if (current_screen == SCREEN_APPS && g_launcher_style == LS_COVERFLOW &&
                g_cf_count > 1) {
                if (ev == SWIPE_LEFT)  cf_goto(g_cf_index + 1, true);
                if (ev == SWIPE_RIGHT) cf_goto(g_cf_index - 1, true);
            } else {
                // Only the four main tabs cycle.  From Battery, LEFT used to
                // pass 4 = SCREEN_FACES and open the Watch Faces list; wrap the
                // index here so Battery -> Face goes straight to the clock face.
                if (ev == SWIPE_LEFT)  goto_screen((current_screen + 1) % (SCREEN_BATTERY + 1));
                if (ev == SWIPE_RIGHT) goto_screen((current_screen + SCREEN_BATTERY) % (SCREEN_BATTERY + 1));
            }
        }
    }

    // Xander builds/redraws/tears-down its screen here -- OUTSIDE the LVGL
    // event + swipe handling above -- so it can safely clean widgets and free
    // the launcher screens without freeing something mid-event.
    xander_service();

    // v1.9: the WiFi screen defers its blocking work (scan ~2 s, join ~12 s) to
    // here, never to the tap that asked for it.
    wifi_screen_service();

    // Software update: manual check/install requests and the silent night check.
    upd_service();

    // -------------------------------------------------------------------
    // Side PWR button -- routed through the AXP2101 PMU (not a GPIO).
    // Short press toggles the screen on/off; long press (>6 s) triggers
    // the AXP2101's hardware power-off.  A 400 ms debounce window guards
    // against any IRQ noise that might otherwise double-fire.
    // -------------------------------------------------------------------
    if (g_has_pmu) {
        static uint32_t pwr_last_ms = 0;
        static uint32_t pwr_last_fire_ms = 0;
        if (now - pwr_last_ms > 50) {           // 50 ms poll is plenty
            pwr_last_ms = now;
            g_pmu.getIrqStatus();
            if (g_pmu.isPekeyShortPressIrq()) {
                if (now - pwr_last_fire_ms > 400) {   // debounce
                    pwr_last_fire_ms = now;
                    USBSerial.println("[PWR] AXP2101 PKEY short press");
                    if (screenIsOff) {
                        screen_on();
                        lastTouchMs = now;
                    } else {
                        screen_off();
                    }
                } else {
                    USBSerial.println("[PWR] PKEY debounced (noise)");
                }
            }
            g_pmu.clearIrqStatus();
        }
    }

    // 1s tick - update only the visible screen.
    static uint32_t tT = 0;
    if (now - tT > 1000) {
        tT = now;
        wb_tick();      // keep the "Connect to companion" card text current
        if (!screenIsOff) {
            if (current_screen == SCREEN_FACE)    update_face_time();
            if (current_screen == SCREEN_BATTERY) update_battery_screen();
        }
    }
    // 5s/15s tick - refresh battery readings (PMU).  Battery % barely
    // moves in 3 s on a real pack, but it climbs visibly while charging,
    // so we poll fast (5 s) when on USB and slow (15 s) on battery.
    // Each PMU read is an I2C round-trip, so this alone removes ~270
    // CPU wakeups per hour while idle.
    //
    // v1.8: a dark panel keeps sampling, just slowly.  Before this, every
    // battery rule -- the low/critical latch, cell protection, charging
    // detection -- was dead whenever the screen was off, which is the state a
    // watch spends most of its life in: a pack could sit at 5 % all night
    // without the protection ever arming, and plugging in went unnoticed
    // until the next tap.  One I2C read per 5 min is invisible next to the
    // 250 ms light-sleep tick that is already running.
    static uint32_t tB = 0;
    uint32_t batt_period = screenIsOff ? PM_DARK_SAMPLE_MS
                                       : (g_charging ? 5000U : 15000U);
    if (now - tB > batt_period) {
        tB = now;
        pmu_refresh();
        pm_note_battery(now);              // v1.6: freshness for the battery policy
        if (!screenIsOff) {
            if (current_screen == SCREEN_FACE)    update_face_battery();
            if (current_screen == SCREEN_BATTERY) update_battery_screen();
        }
    }

    // v6.1: persist the wall clock to NVS every TIME_PERSIST_INTERVAL_MS
    // (default 5 min) so a sudden power loss never costs more than ~5 min
    // of accuracy on the next boot.
    if (g_ntp_synced && (now - g_last_time_save_ms) > TIME_PERSIST_INTERVAL_MS) {
        time_save_now("periodic");
    }

    // v1.6: the power manager owns the screen-off countdown, the wake tap and
    // every brightness / CPU / battery decision.  It reads exactly the same
    // signals this loop used before (touchActive, the post-wake grace, a
    // command hold) so the v5.13 hysteresis behaviour is preserved intact --
    // see pm_service() for the state machine.
    pm_service(now);

#if POWER_SAVE
    // Periodic NTP re-sync (briefly turns WiFi back on, syncs, drops it).
    // pm_wifi_allowed() already covers screen-off and a blocked radio.
    if (pm_wifi_allowed()) wifi_resync_if_due();
#endif

#if POWER_SAVE && LIGHT_SLEEP_WHEN_OFF
    // When the screen is off, sleep the SoC until either:
    //   * BOOT pulls GPIO0 LOW, or the side POWER button makes the AXP2101
    //     pull GPIO10 LOW (ext1 wake -- INSTANT for both; the power button has
    //     to be here or it can only be noticed by the 500 ms poll)
    //   * the LIGHT_SLEEP_POLL_MS timer fires so we can poll TP_INT
    //     (FT3168 IRQ -- not RTC-capable on every S3 variant, so polled)
    if (screenIsOff) {
        esp_sleep_enable_ext1_wakeup(wake_mask(), ESP_EXT1_WAKEUP_ANY_LOW);
        esp_sleep_enable_timer_wakeup((uint64_t)LIGHT_SLEEP_POLL_MS * 1000ULL);
        esp_light_sleep_start();

        esp_sleep_wakeup_cause_t why = esp_sleep_get_wakeup_cause();

        if (why == ESP_SLEEP_WAKEUP_EXT1) {
            // BOOT or POWER -- INSTANT screen-on, no touch required.
            //
            // Consume the PMU latch BEFORE waking: the AXP2101 holds its IRQ
            // line LOW until the status register is read.  Left asserted, the
            // line would pull us straight back out of the next light sleep,
            // and the short-press poll below would then find the same event
            // and toggle the screen back OFF -- the watch would blink on and
            // die again, which looks exactly like "the button does nothing".
            uint64_t who  = esp_sleep_get_ext1_wakeup_status();
            // An empty status is treated as BOOT: never silently drop a wake.
            bool boot = (who == 0) || ((who & WAKE_BOOT_ONLY) != 0);
            bool pwr  = (who & (1ULL << PWR_WAKE_PIN)) != 0;
            bool pkey = false;
            if (g_has_pmu) {
                g_pmu.getIrqStatus();
                pkey = g_pmu.isPekeyShortPressIrq();
                g_pmu.clearIrqStatus();
            }
            if (pwr && !boot && !pkey) {
                // The line went low with no PKEY event behind it, so it is not
                // a power press and it cannot be trusted to sleep on.  Take it
                // out of the mask and go straight back to sleep rather than
                // lighting the panel for a wake nobody asked for.  BOOT stays.
                wake_drop_pwr("EXT1 wake with no PKEY event");
                return;
            }
            USBSerial.printf("[pm] ext1 wake: %s%s\n",
                             boot ? "BOOT" : "",
                             pwr ? (boot ? "+PWR" : "PWR") : "");
            FT3168->IIC_Interrupt_Flag = true;
            lastTouchMs = millis();
            screen_on();
        } else if (why == ESP_SLEEP_WAKEUP_TIMER) {
            // Timer tick -- quickly check if the touch IRQ line is low
            // (FT3168 pulls TP_INT LOW while a finger is on the screen).
            if (digitalRead(TP_INT) == LOW) {
                FT3168->IIC_Interrupt_Flag = true;
                lastTouchMs = millis();
                screen_on();
            }
        }
        return;   // skip the delay() below -- we already slept
    }
#endif

    // v6.3 adaptive idle.  LVGL tells us how many ms until its next timer
    // fires; we sleep up to that long (capped) so we're not busy-looping
    // at 5 ms while the UI is doing nothing.  Touch + PWR button still get
    // polled fast enough because both fire IRQs that the LVGL pump above
    // already serviced this iteration.  Cap at 30 ms so animations + 1 Hz
    // tick stay smooth even if LVGL reports a huge interval.
    uint32_t idle_ms = lv_timer_handler();
    if (idle_ms > 30) idle_ms = 30;
    if (idle_ms < 2)  idle_ms = 2;
    delay(idle_ms);
}
