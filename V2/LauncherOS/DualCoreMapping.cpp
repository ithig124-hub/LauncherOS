#include "DualCoreMapping.h"

#include <ctype.h>
#include <stdlib.h>
#include <string.h>
#include <mbedtls/md.h>

namespace DualCoreMapping {
namespace {

const char *kDir = "/WATCH/DualCore";
const char *kPendingPath = "/WATCH/DualCore/pending.json";
const char *kInventoryPath = "/WATCH/DualCore/inventory.json";
const char *kStagingDir = "/WATCH/staging";

String g_binDir = "/WATCH/bin";
PendingEntry g_pending[kMaxPending];
int g_pendingCount = 0;
InventoryEntry g_inventory[kMaxInventory];
int g_inventoryCount = 0;

void ensureDir(const String &path) {
    if (path.length() == 0) return;
    if (!SD_MMC.exists(path.c_str())) SD_MMC.mkdir(path.c_str());
}

String lowerCopy(String s) {
    s.toLowerCase();
    return s;
}

bool readText(const char *path, String &out) {
    if (!SD_MMC.exists(path)) return false;
    File f = SD_MMC.open(path, FILE_READ);
    if (!f) return false;
    out = f.readString();
    f.close();
    return true;
}

bool writeAtomic(const char *path, const String &text) {
    String tmp = String(path) + ".tmp";
    if (SD_MMC.exists(tmp.c_str())) SD_MMC.remove(tmp.c_str());
    File f = SD_MMC.open(tmp.c_str(), FILE_WRITE);
    if (!f) return false;
    size_t written = f.write((const uint8_t *)text.c_str(), text.length());
    f.close();
    if (written != text.length()) {
        SD_MMC.remove(tmp.c_str());
        return false;
    }
    if (SD_MMC.exists(path)) SD_MMC.remove(path);
    if (!SD_MMC.rename(tmp.c_str(), path)) {
        SD_MMC.remove(tmp.c_str());
        return false;
    }
    return true;
}

String jsonEscape(const String &s) {
    String out;
    out.reserve(s.length() + 8);
    for (size_t i = 0; i < s.length(); i++) {
        char c = s[i];
        if (c == '"' || c == '\\') {
            out += '\\';
            out += c;
        } else if (c == '\n') {
            out += "\\n";
        } else if (c == '\r') {
            out += "\\r";
        } else if (c == '\t') {
            out += "\\t";
        } else if ((unsigned char)c < 0x20) {
            out += ' ';
        } else {
            out += c;
        }
    }
    return out;
}

// Parses a JSON string that starts at `quote`. Returns false on malformed text.
bool parseJsonString(const String &s, int quote, String &out, int &endPos) {
    if (quote < 0 || quote >= (int)s.length() || s[quote] != '"') return false;
    String r;
    for (int i = quote + 1; i < (int)s.length(); i++) {
        char c = s[i];
        if (c == '"') {
            out = r;
            endPos = i + 1;
            return true;
        }
        if (c == '\\') {
            if (++i >= (int)s.length()) return false;
            char e = s[i];
            if (e == 'n') r += '\n';
            else if (e == 'r') r += '\r';
            else if (e == 't') r += '\t';
            else if (e == 'b') r += '\b';
            else if (e == 'f') r += '\f';
            else if (e == 'u') {
                if (i + 4 >= (int)s.length()) return false;
                unsigned v = 0;
                for (int k = 0; k < 4; k++) {
                    char h = s[++i];
                    v <<= 4;
                    if (h >= '0' && h <= '9') v |= (unsigned)(h - '0');
                    else if (h >= 'a' && h <= 'f') v |= (unsigned)(h - 'a' + 10);
                    else if (h >= 'A' && h <= 'F') v |= (unsigned)(h - 'A' + 10);
                    else return false;
                }
                r += (v < 128) ? (char)v : '?';
            } else {
                r += e;
            }
        } else {
            r += c;
        }
    }
    return false;
}

int findKeyValue(const String &obj, const char *key) {
    String needle = String("\"") + key + "\"";
    int p = obj.indexOf(needle);
    if (p < 0) return -1;
    p = obj.indexOf(':', p + needle.length());
    if (p < 0) return -1;
    p++;
    while (p < (int)obj.length() && isspace((unsigned char)obj[p])) p++;
    return p;
}

bool stringField(const String &obj, const char *key, String &out) {
    int p = findKeyValue(obj, key);
    if (p < 0) return false;
    int end = p;
    return parseJsonString(obj, p, out, end);
}

bool uintField(const String &obj, const char *key, size_t &out) {
    int p = findKeyValue(obj, key);
    if (p < 0 || p >= (int)obj.length()) return false;
    if (!isdigit((unsigned char)obj[p])) return false;
    unsigned long long v = 0;
    while (p < (int)obj.length() && isdigit((unsigned char)obj[p])) {
        if (v > 100000000000ULL) return false;
        v = v * 10ULL + (unsigned long long)(obj[p] - '0');
        p++;
    }
    out = (size_t)v;
    return true;
}

bool arrayBody(const String &src, const char *key, String &out) {
    int p = findKeyValue(src, key);
    if (p < 0 || p >= (int)src.length() || src[p] != '[') return false;
    int start = p + 1;
    int depth = 1;
    for (int i = start; i < (int)src.length(); i++) {
        char c = src[i];
        if (c == '"') {
            String skip;
            int end = i;
            if (!parseJsonString(src, i, skip, end)) return false;
            i = end - 1;
        } else if (c == '[') {
            depth++;
        } else if (c == ']') {
            depth--;
            if (depth == 0) {
                out = src.substring(start, i);
                return true;
            }
        }
    }
    return false;
}

bool nextObject(const String &body, int &pos, String &out) {
    int i = pos;
    while (i < (int)body.length()) {
        char c = body[i];
        if (isspace((unsigned char)c) || c == ',') {
            i++;
        } else {
            break;
        }
    }
    if (i >= (int)body.length() || body[i] != '{') {
        pos = i;
        return false;
    }
    int start = i;
    int depth = 0;
    while (i < (int)body.length()) {
        char c = body[i];
        if (c == '"') {
            String skip;
            int end = i;
            if (!parseJsonString(body, i, skip, end)) return false;
            i = end;
            continue;
        }
        if (c == '{') {
            depth++;
        } else if (c == '}') {
            depth--;
            if (depth == 0) {
                out = body.substring(start, i + 1);
                pos = i + 1;
                return true;
            }
        }
        i++;
    }
    return false;
}

bool schemaOk(const String &src) {
    size_t v = 0;
    return uintField(src, "schema_version", v) && v == 1;
}

bool validRequestId(const String &s) {
    if (s.length() == 0 || s.length() > 64) return false;
    if (s.indexOf("..") >= 0) return false;
    for (size_t i = 0; i < s.length(); i++) {
        char c = s[i];
        if (!(isalnum((unsigned char)c) || c == '-' || c == '_' || c == '.')) return false;
    }
    return true;
}

bool validOsId(const String &s) {
    if (s.length() == 0 || s.length() > 48) return false;
    for (size_t i = 0; i < s.length(); i++) {
        char c = s[i];
        if (!(isalnum((unsigned char)c) || c == '-' || c == '_')) return false;
    }
    return true;
}

bool isProtectedStem(const String &stem) {
    String k = lowerCopy(stem);
    return k == "launcheros" || k == "launcher" || k == "boot" ||
           k == "recovery" || k == "dualboot" || k == "splash" ||
           k == "bootloader" || k == "srmodels";
}

bool validArtifactName(const String &s) {
    if (s.length() < 5 || s.length() > 48) return false;
    String lo = lowerCopy(s);
    if (!lo.endsWith(".bin")) return false;
    if (s[0] == '.' || s.indexOf("..") >= 0) return false;
    for (size_t i = 0; i < s.length(); i++) {
        char c = s[i];
        if (!(isalnum((unsigned char)c) || c == '.' || c == '-' || c == '_')) return false;
    }
    return !isProtectedStem(s.substring(0, s.length() - 4));
}

bool validSha(const String &s) {
    if (s.length() != 64) return false;
    for (size_t i = 0; i < s.length(); i++) {
        char c = s[i];
        if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F'))) return false;
    }
    return true;
}

size_t fileSize(const String &path) {
    File f = SD_MMC.open(path.c_str(), FILE_READ);
    if (!f) return 0;
    size_t n = f.size();
    f.close();
    return n;
}

String sha256Hex(const String &path) {
    File f = SD_MMC.open(path.c_str(), FILE_READ);
    if (!f) return String("");
    const mbedtls_md_info_t *info = mbedtls_md_info_from_type(MBEDTLS_MD_SHA256);
    if (!info) {
        f.close();
        return String("");
    }
    mbedtls_md_context_t ctx;
    mbedtls_md_init(&ctx);
    if (mbedtls_md_setup(&ctx, info, 0) != 0) {
        mbedtls_md_free(&ctx);
        f.close();
        return String("");
    }
    if (mbedtls_md_starts(&ctx) != 0) {
        mbedtls_md_free(&ctx);
        f.close();
        return String("");
    }
    uint8_t buf[4096];
    int n = 0;
    while ((n = f.read(buf, sizeof(buf))) > 0) {
        if (mbedtls_md_update(&ctx, buf, (size_t)n) != 0) {
            mbedtls_md_free(&ctx);
            f.close();
            return String("");
        }
    }
    uint8_t digest[32];
    if (mbedtls_md_finish(&ctx, digest) != 0) {
        mbedtls_md_free(&ctx);
        f.close();
        return String("");
    }
    mbedtls_md_free(&ctx);
    f.close();
    static const char *hex = "0123456789abcdef";
    String out;
    out.reserve(64);
    for (int i = 0; i < 32; i++) {
        out += hex[(digest[i] >> 4) & 0x0F];
        out += hex[digest[i] & 0x0F];
    }
    return out;
}

bool parsePendingFile() {
    g_pendingCount = 0;
    String src;
    if (!readText(kPendingPath, src)) return true;
    if (!schemaOk(src)) return false;
    String body;
    if (!arrayBody(src, "requests", body)) return true;
    int pos = 0;
    String obj;
    while (g_pendingCount < kMaxPending && nextObject(body, pos, obj)) {
        PendingEntry e;
        if (!stringField(obj, "request_id", e.request_id) ||
            !stringField(obj, "os_id", e.os_id) ||
            !stringField(obj, "name", e.name) ||
            !stringField(obj, "version", e.version) ||
            !stringField(obj, "sha256", e.sha256) ||
            !stringField(obj, "artifact_name", e.artifact_name) ||
            !stringField(obj, "state", e.state) ||
            !uintField(obj, "size_bytes", e.size_bytes)) {
            continue;
        }
        stringField(obj, "updated_at", e.updated_at);
        e.sha256 = lowerCopy(e.sha256);
        g_pending[g_pendingCount++] = e;
    }
    return true;
}

bool parseInventoryFile() {
    g_inventoryCount = 0;
    String src;
    if (!readText(kInventoryPath, src)) return true;
    if (!schemaOk(src)) return false;
    String body;
    if (!arrayBody(src, "entries", body)) return true;
    int pos = 0;
    String obj;
    while (g_inventoryCount < kMaxInventory && nextObject(body, pos, obj)) {
        InventoryEntry e;
        if (!stringField(obj, "os_id", e.os_id) ||
            !stringField(obj, "name", e.name) ||
            !stringField(obj, "version", e.version) ||
            !stringField(obj, "sha256", e.sha256) ||
            !stringField(obj, "artifact", e.artifact)) {
            continue;
        }
        stringField(obj, "installed_at", e.installed_at);
        stringField(obj, "request_id", e.request_id);
        g_inventory[g_inventoryCount++] = e;
    }
    return true;
}

void writePendingFile() {
    String out;
    out.reserve(256 + g_pendingCount * 260);
    out += "{\n  \"schema_version\": 1,\n  \"requests\": [";
    for (int i = 0; i < g_pendingCount; i++) {
        const PendingEntry &e = g_pending[i];
        if (i) out += ",";
        out += "\n    {";
        out += "\"request_id\":\"" + jsonEscape(e.request_id) + "\",";
        out += "\"os_id\":\"" + jsonEscape(e.os_id) + "\",";
        out += "\"name\":\"" + jsonEscape(e.name) + "\",";
        out += "\"version\":\"" + jsonEscape(e.version) + "\",";
        out += "\"sha256\":\"" + jsonEscape(e.sha256) + "\",";
        out += "\"size_bytes\":" + String((unsigned long)e.size_bytes) + ",";
        out += "\"artifact_name\":\"" + jsonEscape(e.artifact_name) + "\",";
        out += "\"state\":\"" + jsonEscape(e.state) + "\",";
        out += "\"updated_at\":\"" + jsonEscape(e.updated_at) + "\"";
        out += "}";
    }
    if (g_pendingCount) out += "\n  ";
    out += "]\n}\n";
    writeAtomic(kPendingPath, out);
}

void writeInventoryFile() {
    String out;
    out.reserve(256 + g_inventoryCount * 300);
    out += "{\n  \"schema_version\": 1,\n  \"entries\": [";
    for (int i = 0; i < g_inventoryCount; i++) {
        const InventoryEntry &e = g_inventory[i];
        if (i) out += ",";
        out += "\n    {";
        out += "\"os_id\":\"" + jsonEscape(e.os_id) + "\",";
        out += "\"name\":\"" + jsonEscape(e.name) + "\",";
        out += "\"version\":\"" + jsonEscape(e.version) + "\",";
        out += "\"sha256\":\"" + jsonEscape(e.sha256) + "\",";
        out += "\"artifact\":\"" + jsonEscape(e.artifact) + "\",";
        out += "\"installed_at\":\"" + jsonEscape(e.installed_at) + "\",";
        out += "\"request_id\":\"" + jsonEscape(e.request_id) + "\"";
        out += "}";
    }
    if (g_inventoryCount) out += "\n  ";
    out += "]\n}\n";
    writeAtomic(kInventoryPath, out);
}

void upsertInventory(const PendingEntry &p, const String &artifact) {
    for (int i = 0; i < g_inventoryCount; i++) {
        if (g_inventory[i].os_id == p.os_id) {
            g_inventory[i].name = p.name;
            g_inventory[i].version = p.version;
            g_inventory[i].sha256 = p.sha256;
            g_inventory[i].artifact = artifact;
            g_inventory[i].installed_at = p.updated_at;
            g_inventory[i].request_id = p.request_id;
            return;
        }
    }
    if (g_inventoryCount >= kMaxInventory) return;
    InventoryEntry e;
    e.os_id = p.os_id;
    e.name = p.name;
    e.version = p.version;
    e.sha256 = p.sha256;
    e.artifact = artifact;
    e.installed_at = p.updated_at;
    e.request_id = p.request_id;
    g_inventory[g_inventoryCount++] = e;
}

}  // namespace

bool isProtectedId(const String &osId) {
    return isProtectedStem(osId);
}

void reload() {
    ensureDir(kDir);
    parsePendingFile();
    parseInventoryFile();
}

int pendingCount() { return g_pendingCount; }

const PendingEntry *pendingAt(int index) {
    if (index < 0 || index >= g_pendingCount) return nullptr;
    return &g_pending[index];
}

int inventoryCount() { return g_inventoryCount; }

const InventoryEntry *inventoryAt(int index) {
    if (index < 0 || index >= g_inventoryCount) return nullptr;
    return &g_inventory[index];
}

String statusLine() {
    if (g_pendingCount <= 0) return String("");
    return String(g_pendingCount) + (g_pendingCount == 1 ? " from Connect" : " from Connect");
}

bool processPending() {
    PendingEntry kept[kMaxPending];
    int keptCount = 0;
    bool changed = false;

    for (int i = 0; i < g_pendingCount; i++) {
        PendingEntry e = g_pending[i];

        if (e.state == "committed") {
            changed = true;
            continue;
        }
        if (e.state != "downloaded") {
            if (keptCount < kMaxPending) kept[keptCount++] = e;
            continue;
        }

        String error;
        String staging = String(kStagingDir) + "/" + e.request_id + ".part";

        if (!validRequestId(e.request_id)) error = "Invalid request id";
        else if (!validOsId(e.os_id)) error = "Invalid OS id";
        else if (!validArtifactName(e.artifact_name)) error = "Invalid artifact name";
        else if (!validSha(e.sha256)) error = "Invalid SHA-256";
        else if (e.size_bytes == 0) error = "Invalid size";
        else if (isProtectedId(e.os_id) || isProtectedStem(e.artifact_name.substring(0, e.artifact_name.length() - 4)))
            error = "Protected system cannot be replaced";
        else if (!SD_MMC.exists(staging.c_str())) error = "Staged file missing";
        else if (fileSize(staging) != e.size_bytes) error = "Size check failed";
        else if (lowerCopy(sha256Hex(staging)) != lowerCopy(e.sha256)) error = "SHA-256 check failed";

        if (error.length()) {
            if (error == "Size check failed" || error == "SHA-256 check failed") {
                SD_MMC.remove(staging.c_str());
            }
            e.state = "failed";
            changed = true;
            if (keptCount < kMaxPending) kept[keptCount++] = e;
            continue;
        }

        ensureDir(g_binDir);
        String dest = g_binDir + "/" + e.artifact_name;
        String backup = String(kStagingDir) + "/" + e.request_id + ".bak";
        bool hadDest = SD_MMC.exists(dest.c_str());
        bool backupOk = true;
        if (hadDest) {
            if (SD_MMC.exists(backup.c_str())) SD_MMC.remove(backup.c_str());
            backupOk = SD_MMC.rename(dest.c_str(), backup.c_str());
        }

        bool moved = backupOk && SD_MMC.rename(staging.c_str(), dest.c_str());
        if (!moved) {
            if (hadDest && backupOk) SD_MMC.rename(backup.c_str(), dest.c_str());
            e.state = "failed";
            changed = true;
            if (keptCount < kMaxPending) kept[keptCount++] = e;
            continue;
        }

        if (hadDest) SD_MMC.remove(backup.c_str());
        upsertInventory(e, dest);
        changed = true;
        // A committed request is removed from pending.json.
    }

    if (changed) {
        for (int i = 0; i < keptCount; i++) g_pending[i] = kept[i];
        for (int i = keptCount; i < kMaxPending; i++) g_pending[i] = PendingEntry();
        g_pendingCount = keptCount;
        writePendingFile();
        writeInventoryFile();
    }
    return changed;
}

bool begin(const String &binDir) {
    g_binDir = binDir.length() ? binDir : String("/WATCH/bin");
    ensureDir("/WATCH");
    ensureDir(kDir);
    ensureDir(kStagingDir);
    ensureDir(g_binDir);
    reload();
    processPending();
    reload();
    return true;
}

}  // namespace DualCoreMapping
