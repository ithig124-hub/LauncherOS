// DualCore Connect -> LauncherOS install mapping.
//
// Reads /WATCH/DualCore/pending.json and inventory.json (schema_version 1).
// A downloaded request is verified again on the watch, moved into /WATCH/bin,
// and recorded in inventory.json. Queued requests stay visible in the Apps
// screen under "FROM CONNECT". The contract lives in
// docs/dualcore-connect-contract.md.
#pragma once

#include <Arduino.h>
#include <FS.h>
#include <SD_MMC.h>

namespace DualCoreMapping {

constexpr int kMaxPending = 16;
constexpr int kMaxInventory = 64;

struct PendingEntry {
    String request_id;
    String os_id;
    String name;
    String version;
    String sha256;
    size_t size_bytes = 0;
    String artifact_name;
    String state;
    String updated_at;
};

struct InventoryEntry {
    String os_id;
    String name;
    String version;
    String sha256;
    String artifact;
    String installed_at;
    String request_id;
};

// Call after the SD card is mounted and before scan_apps().
bool begin(const String &binDir = "/WATCH/bin");

// Re-read both JSON files without writing anything.
void reload();

int pendingCount();
const PendingEntry *pendingAt(int index);

int inventoryCount();
const InventoryEntry *inventoryAt(int index);

bool isProtectedId(const String &osId);

// Verify and commit every "downloaded" request. Returns true if files changed.
bool processPending();

// For the Apps screen subtitle, for example "2 from Connect".
String statusLine();

}  // namespace DualCoreMapping
