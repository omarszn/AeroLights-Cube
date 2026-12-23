#pragma once

// Included after the original lighting controller's UI state and allLedsOff().
// Keep the existing preference keys, progress fields and opt-in policy.
static AeroOTA::Release pendingLights;

static String runLightsUpdate() {
  strlcpy(otaPhaseBuf, "Downloading", sizeof(otaPhaseBuf));
  return AeroOTA::install(pendingLights, [](int percent, int speed) {
    otaPercent = percent;
    otaSpeedBps = speed;
    if (percent == 99) strlcpy(otaPhaseBuf, "Verifying", sizeof(otaPhaseBuf));
  });
}

static void otaWorkerTask(void *) {
  {
    String error = runLightsUpdate();
    if (!error.length()) {
      ghLastMsg = "Update installed - rebooting";
      delay(600);
      ESP.restart();
    }
    ghLastMsg = "Flash failed: " + error;
  }
  strlcpy(otaPhaseBuf, "Failed", sizeof(otaPhaseBuf));
  otaPercent = -1;
  otaSpeedBps = 0;
  otaBusy = false;
  otaTaskActive = false;
  vTaskDelete(nullptr);
}

static bool checkGithubOta(bool applyIfNewer) {
  if (otaTaskActive || otaBusy) return false;
  if (cfgGhLocal) {
    ghLastMsg = "Local only - online updates disabled";
    return false;
  }
  // No external time request in local-only mode.
  if (time(nullptr) < 1700000000) {
    configTime(0,0,"pool.ntp.org","time.google.com");
    uint32_t start = millis();
    while (time(nullptr) < 1700000000 && millis()-start < 3500) delay(25);
  }
  String error = AeroOTA::lookup(pendingLights,true);
  if (error.length()) {
    ghRemoteVersion = ghReleaseNotes = "";
    ghLastMsg = error;
    return false;
  }
  ghRemoteVersion = pendingLights.tag;
  ghReleaseNotes = pendingLights.notes;
  if (pendingLights.url.isEmpty()) {
    ghLastMsg = "Up to date (version " FW_VERSION ")";
    return true;
  }
  ghLastMsg = "Update to " + ghRemoteVersion;
  if (!applyIfNewer && !cfgGhAutoUpdate) return true;
  otaBusy = otaTaskActive = true;
  otaPercent = otaSpeedBps = 0;
  strlcpy(otaPhaseBuf, "Starting", sizeof(otaPhaseBuf));
  allLedsOff();
  if (xTaskCreatePinnedToCore(otaWorkerTask,"ghota",14336,nullptr,1,nullptr,1) == pdPASS)
    return true;
  otaBusy = otaTaskActive = false;
  otaPercent = -1;
  ghLastMsg = "Unable to start updater";
  return false;
}
