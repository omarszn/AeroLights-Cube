#pragma once
#include "BootPolicy.h"
#include <esp_app_desc.h>
#include <esp_partition.h>
#include <esp_system.h>

constexpr char RECOVERY_AP[] = "AeroCube-Recovery";
constexpr char PAIR_AP[] = "AeroCube-Pair";
constexpr uint32_t PAIR_MS = 120000, RESCUE_MS = 600000;
bool recoveryMode = false, pairingMode = false;
bool displayReady = false, touchReady = false;
uint32_t bootStarted, portalStarted;
BootPolicy::Record bootRecord{};
String recoveryReason, temporaryKey;

bool saveBootRecord() {
  return prefs.putBytes("bootGuard", &bootRecord, sizeof(bootRecord)) == sizeof(bootRecord);
}

// The write target is the previous slot only on a two-OTA-slot layout.
// Never use a factory partition, an invalidated image or an arbitrary offset.
const esp_partition_t *previousImage(bool automatic, String &fingerprint) {
  fingerprint = "";
  const auto *running = esp_ota_get_running_partition();
  if (!running || running->subtype < ESP_PARTITION_SUBTYPE_APP_OTA_MIN ||
      running->subtype >= ESP_PARTITION_SUBTYPE_APP_OTA_MAX ||
      esp_ota_get_app_partition_count() != 2) return nullptr;
  const auto *other = esp_ota_get_next_update_partition(running);
  if (!other || other->address == running->address) return nullptr;
  esp_ota_img_states_t state = ESP_OTA_IMG_UNDEFINED;
  esp_err_t status = esp_ota_get_state_partition(other, &state);
  if (status == ESP_OK) {
    if (state != ESP_OTA_IMG_VALID && state != ESP_OTA_IMG_UNDEFINED) return nullptr;
  } else if (automatic || status != ESP_ERR_NOT_FOUND) {
    return nullptr;
  }
  // An automatic change additionally requires IDF to recognize a rollback target.
  if (automatic && (state != ESP_OTA_IMG_VALID || !esp_ota_check_rollback_is_possible())) return nullptr;
  esp_app_desc_t desc{};
  uint8_t sha[32];
  if (esp_ota_get_partition_description(other,&desc) != ESP_OK ||
      esp_partition_get_sha256(other,sha) != ESP_OK) return nullptr;
  char hex[65];
  for (unsigned i=0; i<sizeof(sha); ++i) snprintf(hex+2*i,3,"%02x",sha[i]);
  fingerprint = hex;
  return other;
}

bool selectPrevious(bool automatic, const String &expected = "") {
  String fingerprint;
  const auto *target = previousImage(automatic, fingerprint);
  if (!target || (!automatic && (expected.isEmpty() || expected != fingerprint))) return false;
  // Persist before changing otadata so two bad images cannot ping-pong.
  bootRecord.rollbackTried = 1;
  if (!saveBootRecord()) return false;
  // IDF validates the application before changing the boot target.
  return esp_ota_set_boot_partition(target) == ESP_OK;
}

void beginRecovery() {
  bootStarted = millis();
  if (prefs.getBytesLength("bootGuard") == sizeof(bootRecord))
    prefs.getBytes("bootGuard",&bootRecord,sizeof(bootRecord));
  uint32_t image;
  memcpy(&image, esp_app_get_description()->app_elf_sha256, sizeof(image));
  const auto *running = esp_ota_get_running_partition();
  if (running) image ^= running->address;
  const auto reset = esp_reset_reason();
  bool fault = reset == ESP_RST_PANIC || reset == ESP_RST_INT_WDT ||
               reset == ESP_RST_TASK_WDT || reset == ESP_RST_WDT;
  auto action = BootPolicy::begin(bootRecord,image,reset == ESP_RST_POWERON,fault);
  bool stored = saveBootRecord();
  temporaryKey = prefs.getString("rescuePass","");
  if (temporaryKey.length() && (!prefs.remove("rescuePass") || temporaryKey.length()!=16))
    temporaryKey = "";
  bool requested = prefs.getBool("rescue",false);
  if (requested) prefs.remove("rescue");
  if (action == BootPolicy::Action::Pair) {
    pairingMode = true;
    return;
  }
  if (action == BootPolicy::Action::Restore && stored && selectPrevious(true)) {
    ESP.restart();
    return;
  }
  if (action == BootPolicy::Action::Restore || action == BootPolicy::Action::Rescue) {
    recoveryReason = "Repeated startup faults; no safe automatic rollback";
  } else if (requested || temporaryKey.length()) {
    recoveryReason = "Display-independent recovery requested";
  }
  recoveryMode = !recoveryReason.isEmpty();
}

void serviceBootGuard() {
  uint32_t now = millis();
  if (BootPolicy::advance(bootRecord,now-bootStarted,onlineAt ? now-onlineAt : 0)) saveBootRecord();
}

const String &portalKey() {
  return temporaryKey.length() ? temporaryKey : deviceKey;
}

// Pairing exposes no Wi-Fi configuration, OTA or stored key. A single local
// client requests a new one-boot password, then the user must touch the unit.
uint32_t pairArmedAt, pairHeldAt;
bool pairReleased;
String pairCode;
void servicePairing() {
  if (millis()-portalStarted >= PAIR_MS) { rebootSoon(); return; }
  if (!pairCode.length()) return;
  if (millis()-pairArmedAt > 30000 || WiFi.softAPgetStationNum() != 1) {
    pairCode = "";
    return;
  }
  static uint32_t lastSample;
  if (millis()-lastSample < 25) return;
  lastSample = millis();
  float sample = touchRead(TOUCH_PIN);
  if (sample >= baseline * 0.94f) pairReleased = true;
  if (!pairReleased || sample <= 0 || sample >= baseline * TOUCH_RATIO) {
    pairHeldAt = 0;
    return;
  }
  if (!pairHeldAt) pairHeldAt = millis();
  if (millis()-pairHeldAt >= 2000 && prefs.putString("rescuePass",pairCode)) rebootSoon();
}
