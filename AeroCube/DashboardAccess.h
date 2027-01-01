#pragma once
#include <string_view>

// The device key is also the hotspot WPA2 key (8 or more characters) and the
// Arduino IDE upload password. Letters and digits only keeps every use valid.
inline bool validDeviceKey(std::string_view key) {
  if (key.size() < 8 || key.size() > 20) return false;
  for (char c : key)
    if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z'))) return false;
  return true;
}

// Only explicitly listed routes can run without HTTP credentials. The hotspot
// has its own provisioning routes; its maintenance pages still require a key.
inline bool requiresDeviceKey(std::string_view path, bool post, bool hotspot) {
  if (hotspot) {
    if (post) return path != "/join" && path != "/pair";
    return path != "/" && path != "/portal" && path != "/scan";
  }
  if (post) return path != "/control" && path != "/settings" && path != "/check" && path != "/install" &&
                   path != "/update" && path != "/map" && path != "/ndmap" &&
                   path != "/cleaner/start" && path != "/cleaner/stop";
  return path != "/" && path != "/status" && path != "/map.js" && path != "/update" &&
         path != "/diagnostics" && path != "/api/diagnostics";
}
