#pragma once
#include <string_view>

// Only explicitly listed routes can run without HTTP credentials. The hotspot
// has its own provisioning routes; its maintenance pages still require a key.
inline bool requiresDeviceKey(std::string_view path, bool post, bool hotspot) {
  if (hotspot) {
    if (post) return path != "/join" && path != "/pair";
    return path != "/" && path != "/portal" && path != "/scan";
  }
  if (post) return path != "/control" && path != "/settings" && path != "/check" && path != "/map";
  return path != "/" && path != "/status" && path != "/screen" && path != "/map.js" &&
         path != "/diagnostics" && path != "/api/diagnostics";
}
