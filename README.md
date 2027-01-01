# AeroLights & Cube

One MSFS 2024 SimConnect connection, two independent ESP32 devices. The bridge
samples the simulator at a target of 20 Hz and sends a separate UDP payload to
each device. Neither board needs the other to boot, configure Wi-Fi, update,
or operate. Both can be used alone.

This project preserves the Git history of
[AircraftLights-MSFS24](https://github.com/omarszn/AircraftLights-MSFS24).
It has its own releases. For simulation and hobby use only, not navigation.

## Install each board separately

Download the application images from the [combined releases](https://github.com/omarszn/AeroLights-Cube/releases/latest).
The supplied profiles are for 8 MB boards with two compatible OTA application
slots. Check the board, flash size, partition layout and recovery options first.
Never upload a merged, bootloader, partition or other device's binary.

**AircraftLights · ESP32-S3**

1. Use `AircraftLights-ESP32S3.bin`. On an existing AircraftLights installation
   use Settings → Manual `.bin` upload for the initial switch to this project.
   The original firmware cannot discover releases in the new repository.
2. For first setup join `AircraftLights-Setup` and open [4.3.2.1](http://4.3.2.1/).
   Select a 2.4 GHz network. Existing lighting and Wi-Fi preferences use the
   same NVS keys as before; don't erase flash when migrating.
3. Open [aircraftlights.local](http://aircraftlights.local/), select **MSFS 2024 UDP Auto**
   and configure brightness and timing. Online updates remain opt-in: turn
   **Local only** off in Settings to enable GitHub checks.

See the [lighting dashboard manual](DASHBOARD_MANUAL.md) and
[hardware guide](MSFS2024_Aircraft_Lighting_Build_Guide.pdf). The wiring guide
predates the combined bridge; use the commands below for this project. Verify
power limits and wiring before connecting LEDs. Incorrect wiring or excessive
current can cause overheating, fire or hardware damage.

**AeroCube · GeekMagic SmallTV Pro, classic ESP32**

1. Use `AeroCube-ESP32.bin`. An existing AeroCube installation can migrate
   using `/update`. A stock unit's USB-C may be power-only. Confirm that the
   factory updater accepts third-party applications and that the slots are
   compatible before trying it. Otherwise use a board-specific 3.3 V UART
   installation procedure. Back up stock firmware and plan recovery first.
2. Leave the top untouched during startup. Join `AeroCube-Setup` with the
   displayed key and open [192.168.4.1](http://192.168.4.1/). Select the same
   home LAN as the PC. The portal returns after a failed 15-second join.
3. Visit [aerocube.local](http://aerocube.local/). From v2.0.2 anyone on the
   LAN can use the dashboard without signing in. Keep the startup key for
   firmware updates, recovery and Wi-Fi reset (`admin`).
   Preview any app on the dashboard and select **Show on cube** to switch.
   Hold the top for 0.8 seconds to cycle ND → ADS-B radar → aviator clock.
   Adjust brightness on the dashboard and use **Test touch** to monitor the
   sensor or change sensitivity. The last manual app is the startup default. A new simulator
   stream can switch the clock to ND. Only automatic ND entry returns to the
   clock after packet loss (default 30 seconds; set 0 to disable return).
4. Set radar coordinates/radius, UTC offset, and ICAO station in the cube's
   own dashboard. Defaults: 25.4052, 55.5136, 40 NM, UTC+4 and OMSJ.
   [adsb.fi](https://opendata.adsb.fi/) refreshes every five seconds while
   the radar is visible or previewed. Tap once to zoom radar (1–250 NM)
   or ND (5–320 NM), wrapping to the widest view. Each has its own saved
   range and dashboard **+ / −** controls. Weather is from [AviationWeather](https://aviationweather.gov/)
   or, with a blank ICAO, [Open-Meteo](https://open-meteo.com/) at the radar
   center. The clock and radar don't need the PC. Internet time is required
   for HTTPS services.

The radar includes nine offline basemaps at the default center. Other
locations and custom scales use an online browser to render a map into
the cube's RAM when you preview radar. Map data: [OpenFreeMap](https://openfreemap.org/),
© [OpenMapTiles](https://openmaptiles.org/), © [OpenStreetMap contributors](https://www.openstreetmap.org/copyright)
(ODbL). The checked-in `RadarAtlas.h` needs no build-time downloads. To
regenerate the atlas, use `npm install --prefix build/tools --no-save @napi-rs/canvas@1.2.1`
then `node tools/build_maps.mjs` with Node 22+.

See the [AeroCube dashboard and recovery manual](AEROCUBE_DASHBOARD_MANUAL.md).
From v2.0.1, [Manual update](http://aerocube.local/update) and
[Diagnostics](http://aerocube.local/diagnostics) also work at `192.168.4.1`
on the protected setup and recovery hotspots. These tools require AeroCube
to boot; they cannot establish factory OTA compatibility. Writing an update
can overwrite the only remaining copy of a previous application.

## Distinct network addresses

Both boards use DHCP with their own MAC addresses. The setup IPs above are
only for provisioning. For stable LAN addresses, make two separate DHCP
reservations in your router, e.g. `192.168.0.101` for the lights and
`192.168.0.102` for the cube if available on your subnet. The firmware does
not hardcode these addresses. Verify each board's actual IP on its dashboard.

Keep the devices on a trusted LAN. HTTP and UDP are not encrypted. Do not
port-forward either dashboard, ArduinoOTA or the UDP listeners. Avoid guest
network client isolation. The cube's AircraftLights host setting is a dashboard
shortcut, not a shared configuration store or a relay.

## Bridge

On the Windows simulator PC, stop the old bridge scripts. Use 64-bit Python
3.9+ and run the following from the repository root:

```powershell
py -m pip install SimConnect==0.4.26
py Bridge\msfs_bridge.py --debug
```

- `aircraftlights.local:4210`: `NAV=1 BCN=0 STR=1 ACFT=b737` retains the
  existing switch parser and aircraft-specific blink patterns.
- `aerocube.local:4211`: JSON with `hdg`, `sel`, `dtk` (degrees), `wpt`,
  `dist` (NM), `gs` (kt), `alt` (ft), `fuel` (% of capacity, -1 unknown),
  `pwr` (power % to set), `n1` (1 when `pwr` is jet N1), `rng` (NM the fuel
  can still fly), `left` (NM to the destination), `low` (1 when fuel cannot
  reach), `lat`, `lon`, `gnd` (1 on the ground),
  `nav`, `beacon`, `strobe` and `taxi`. The bridge also uploads a north-up
  airport map and weather radar to `/ndmap` while it is running. With a flight plan, `rt` lists the
  route from the active leg's origin as heading-up x, y pairs in tenths of a
  NM and `rn` the matching fix names. Datagrams stay under 512 bytes.
  The lights rig has no physical taxi channel. `--lights-format csv` is
  only for alternative receivers expecting four numeric bits.

Each destination resolves independently. If both resolve to the same IP,
the bridge pauses delivery and warns until corrected. Override mDNS with
your actual IPs or set `AIRCRAFTLIGHTS_IP` and `AEROCUBE_IP`:

```powershell
py Bridge\msfs_bridge.py --lights-host 192.168.0.101 --cube-host 192.168.0.102
```

`--no-aerocube` sends lights only; `--no-lights` sends cube only. Permanent
defaults are `ENABLE_AIRCRAFT_LIGHTS` and `ENABLE_AEROCUBE` in the script.
SimConnect only exposes the current GPS leg, but MSFS writes the full plan of
the flight you start (World Map or Free Flight) to `CustomFlight.FLT`, with
coordinates for every fix, and the bridge reads it automatically: nothing to
download or generate. Plans are tried in this order and the first one that
matches where the aircraft is (within 100 NM) wins: that MSFS file, then your
latest SimBrief OFP (`SIMBRIEF_USER` in the script, or `--simbrief USER`;
refreshed every two minutes), then the newest `.PLN` file in Documents,
Downloads or Documents\Little Navmap (`--plan PATH` to point elsewhere).
The sim writes the file when a flight starts, so route changes made later in
an aircraft's FMC are not seen.
`--demo` sends synthetic telemetry to the enabled devices without MSFS.
Use `--demo --no-lights` if you don't want physical lights to flash.

## Build and verify

Use ESP32 Arduino core 3.3.12, ArduinoJson 7.4.2 and TFT_eSPI 2.5.43.
The shared `libraries/AeroLightsOTA` library is part of this checkout. For
Arduino IDE, add it to your sketchbook's `libraries` directory (keep it
in sync when updating). The CLI commands below use this checkout directly.
Keep the cube's `build_opt.h` alongside its sketch: it configures the separately
compiled TFT library. Adjust backlight, touch and rotation in `AeroCube.ino`.

```powershell
py -m unittest discover -s Bridge -v
py tools\check_release.py
$index = 'https://espressif.github.io/arduino-esp32/package_esp32_index.json'
arduino-cli core update-index --additional-urls $index
arduino-cli core install esp32:esp32@3.3.12 --additional-urls $index
arduino-cli lib install "ArduinoJson@7.4.2" "TFT_eSPI@2.5.43"
arduino-cli compile --libraries .\libraries --fqbn "esp32:esp32:esp32s3:FlashSize=8M,PartitionScheme=default_8MB,CDCOnBoot=cdc" --output-dir build\lights AircraftLights
arduino-cli compile --libraries .\libraries --fqbn "esp32:esp32:esp32:FlashSize=8M,PartitionScheme=default_8MB" --output-dir build\cube AeroCube
py tools\check_release.py --package-from build
```

All finished local builds share **`build\release`**. The current images are
`AeroCube-ESP32.bin` and `AircraftLights-ESP32S3.bin`. Older images get a
version suffix in the same folder. The `build\cube` and `build\lights`
directories are reusable compiler outputs, not separate releases.
The packager verifies the embedded GitHub API, version, application header,
target chip and the cube's 2,228,224-byte factory OTA limit. CI also runs
`node tools/test_cube_pages.mjs` and compiles and runs
`tools/test_cube_recovery.cpp` with a C++17 host compiler.

## Release channel

Both sketches use `libraries/AeroLightsOTA/src/AeroLightsOTA.h`. The only
release API is `https://api.github.com/repos/omarszn/AeroLights-Cube/releases/latest`.
Each board accepts only a newer numeric version, its exact filename and
repository/tag URL, a fitting OTA slot, and a matching GitHub SHA-256 digest.
Missing or incorrect assets fail closed. Neither board updates the other.

Pushes to `main` run tests and build both images without publishing a release.
The workflow checks the chip ID, embedded API URL and expected filename
in each compiled image. To publish, set `FW_VERSION` and the library's
`version` in `library.properties` together, then push a matching `vX.Y.Z`
tag on the tested commit. Both images are published in a single release.
The first combined version is `v2.0.0`. Until a public release exists,
GitHub may return HTTP 404. Subsequent checks require a newer version.
