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

static void wf_faces_back_cb(lv_event_t *) {
    if (millis() - lastSwipeMs < CLICK_AFTER_SWIPE_MS) return;
    goto_screen(SCREEN_SETTINGS);
}

static void wf_build_faces_screen() {
    lv_obj_t *s = lv_obj_create(NULL);
    screens[SCREEN_FACES] = s;
    lv_obj_set_style_bg_color(s, lv_color_hex(theme_bg()), 0);
    lv_obj_set_style_bg_opa(s, LV_OPA_COVER, 0);
    lv_obj_clear_flag(s, LV_OBJ_FLAG_SCROLLABLE);

    lv_obj_t *back = lv_label_create(s);
    lv_label_set_text(back, LV_SYMBOL_LEFT "  Settings");
    lv_obj_set_style_text_color(back, lv_color_hex(theme_primary()), 0);
    lv_obj_set_style_text_font(back, &lv_font_montserrat_18, 0);
    lv_obj_align(back, LV_ALIGN_TOP_LEFT, 20, 22);
    lv_obj_add_flag(back, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(back, wf_faces_back_cb, LV_EVENT_CLICKED, NULL);

    lv_obj_t *title = lv_label_create(s);
    lv_label_set_text(title, "Watch Faces");
    lv_obj_set_style_text_color(title, lv_color_hex(0xFFFFFF), 0);
    lv_obj_set_style_text_font(title, &lv_font_montserrat_28, 0);
    lv_obj_align(title, LV_ALIGN_TOP_MID, 0, 54);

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
