# AeroCube dashboard and recovery · v2.5.36

These pages run **on the cube**, independently of AircraftLights and the PC.
They are not part of GeekMagic firmware or the original v2.0.0 recovery path.
Seeing a factory `/update` page does **not** establish that it accepts this
application, that the flash layout fits, or that you can revert. Confirm
compatibility and arrange a stock backup and wired recovery before a first install.

## Connect

1. Leave the top untouched during startup. Record the device key shown on the TFT.
2. If no network is saved, or the cube cannot join within about 15 seconds,
   connect to **AeroCube-Setup** using the device key. Stay connected even if
   your phone reports no internet. Open [192.168.4.1](http://192.168.4.1/).
3. Choose a 2.4 GHz network or type its name, enter its password and select
   **Save & Reboot**. Reconnect your browser device to that network.
4. Open [aerocube.local](http://aerocube.local/) or the cube's DHCP address.
   No sign-in is needed on the LAN from v2.0.2. Anyone who can reach it can
   view telemetry, location and diagnostics, change controls and settings, and
   check for updates. Use a trusted network only. The dashboard uses plain HTTP.

Firmware updates on the home network do not ask for a password. Recovery and
Wi-Fi reset still require `admin` and the **device key**. On v2.0.1, use those credentials to open the dashboard
and install the new version. Updating can overwrite the original factory image.

**Changing the password:** open **System → Admin password**, enter
the current password and a new one twice (8–20 letters or digits). It is saved
to the cube's flash and survives restarts, firmware updates and Reset Wi-Fi.
The same password signs you in to maintenance pages, protects the setup
hotspot and is used by Arduino IDE network uploads. Your browser will ask you
to sign in again. This works only on your home network, not on a hotspot. If
you forget it, use the three-start pairing recovery described below; its setup
page lets you choose a new key.

**Reset Wi-Fi** forgets the cube's network and restarts setup. It does not
erase the device key or change the lights. The lights have their own IP and
[separate dashboard](DASHBOARD_MANUAL.md).

## Preview and controls

- Select **Aviation clock**, **Aircraft radar** or **MSFS navigation** to see
  an example 240×240 preview drawn locally in the browser using your selected
  theme, colour and range. The cube never streams its screen buffer out over
  Wi-Fi. **Show on cube** changes the display and saves the startup choice.
  **Make startup app** pins an automatically selected app.
- The aviator clock is a square pilot's-watch dial. Hands show local time.
  The square bezel is a 24-hour scale with an orange GMT pointer for UTC.
  Subdials show sky cover in oktas, wind (cyan arrow = direction the wind
  comes from, knots in the center) and temperature with humidity. QNH, the
  Zulu time, digital local time with seconds and the date are in the
  center. All text stays 12 pixels from each edge so the bezel cannot hide it.
- Under the clock preview, **Clock face** chooses one of three faces. It
  applies immediately and is saved:
  - **Aviator (square watch)** as described above.
  - **Pilot (luminous dial)**: digital local time and UTC on top; Wi-Fi
    signal (dBm), QNH (altitude when MSFS is live), station and a sky-cover
    icon in the corners; temperature (left) and humidity (right) gauges;
    an inner compass card with a cyan wind-from marker (heading-up when MSFS
    is live); temperature, feels-like and wind at the bottom.
  - **Glass cockpit**: mode (DESK or SIM), Wi-Fi, UTC, local time with
    seconds, station and sky cover. The tapes show wind direction, temperature
    and QNH at the desk, and heading, ground speed and altitude in MSFS. The
    centre shows a wind arrow at the desk or track and next waypoint in MSFS.
    The bottom rows show weather, the date, signal, free memory and version.
- Every screen is drawn in 16-bit colour in four bands through a 28.8 KB
  buffer, which leaves memory free for HTTPS and updates.
- **Hold the top for 0.8 seconds** to switch once: clock → navigation →
  radar → clock. A cyan bar fills along the bottom while you hold. Lift
  your finger before the next gesture. Use the dashboard slider for brightness.
- **Tap once** on radar or navigation to zoom in one step. After the closest
  setting, the next tap goes to the widest view. The clock ignores short taps.
  The two ranges are saved independently. Use **+ / −** on the selected
  preview to zoom either way without switching apps.
- Navigation uses 5, 10, 20, 40, 80, 160 or 320 NM (default 40). The inner
  arc is half range. With a flight plan loaded on the PC, the whole route
  inside the zoom area is drawn heading-up: the active leg in magenta, later
  legs in white, every fix with a diamond and its name. Top right shows fuel on
  board as a percentage of tank capacity (amber below 15%). Top left shows the
  local clock. Mid-left shows the engine power to set (`N1 78%` on jets,
  `PWR 65%` otherwise) and, under it, how many NM the fuel can still fly out
  of the NM left to the destination. The estimate uses the current fuel flow
  and ground speed. If the current range is short, the power shown is the
  lower setting that would stretch the fuel, assuming burn scales with power.
  If even about 40% power cannot cover the distance, that box blinks amber:
  more fuel is required. The power readout sits just above the next waypoint.
  Along the bottom, the next waypoint and its distance sit on the left, ground
  speed in the center, and altitude on the right. Those numbers are larger than
  their titles and sit lower, with a gap under the titles. The beacon and strobe boxes are not drawn. While the bridge is running, the navigation screen also
  shows weather radar in green, yellow, and red, with the same sweeping beam
  and fading trail as the ADS-B radar. **Weather radar** on the dashboard turns
  that overlay on or off. The bridge uploads a wider weather box
  than the selected range, and the cube pans that picture as the aircraft moves,
  including at high simulation rates. A refresh keeps the previous returns on screen.
  Restart `msfs_bridge.py` after updating so the PC can send that radar.
- The bridge reads the plan of the flight you started in MSFS (the sim writes
  it to `CustomFlight.FLT`), so there is nothing to download. Route changes
  made later in the aircraft's FMC are not visible to it. If that plan is
  missing or doesn't match where you are, it falls back to your latest
  SimBrief OFP (`SIMBRIEF_USER` in `msfs_bridge.py`), then to the newest
  `.PLN` file in Documents, Downloads or Documents\Little Navmap (or the paths
  you pass with `--plan`). It prints the plan it uses. A plan more than
  100 NM from your aircraft is ignored. Without a plan the
  screen falls back to the simulator GPS: one magenta line along the desired
  track and the GPS waypoint name (MSFS shows `ATC.` for its own ATC plan).
- **App settings** holds the location, time, weather and simulator options.
  **System & updates** holds device information, diagnostics and maintenance.
- **Auto-switch** moves the clock to navigation when a new simulator stream
  starts. It leaves radar alone. The return timer counts seconds from the last
  packet and applies only to automatic entry. Set `0` to stay on navigation.
- **MSFS navigation** mirrors heading, groundspeed, altitude and the four light
  switches from the same UDP stream on port 4211. Offline badges do not
  indicate the lights' physical state. The AircraftLights host is a shortcut,
  not a relay. For a cube-only demo, run `py Bridge\msfs_bridge.py --demo --no-lights`.
- **Radar & clock** sets the center, 1–250 NM radius, fixed UTC offset
  (quarter-hour increments) and four-character METAR station. Clear the station
  to use Open-Meteo at the radar center. Select **Save settings** for these
  fields and the automation settings. Check **Time sync** and the app status
  lines if internet data is missing.

## Screen cleaner (image retention fix)

Long-running static screens at high brightness can leave faint ghost text on
the IPS panel. **System & updates → Screen cleaner** fills the whole display
with solid colour, with no text at all, so every subpixel is exercised evenly:

- **Color cycle** shows white, red, green and blue for 4 seconds each;
  **Solid white** holds white.
- **Duration** is 15 min (default), 30 min or continuous until stopped. The
  dashboard shows the time remaining.
- **Brightness** defaults to 50% to keep the backlight cool during long runs.

Stop it with **Stop cleaner** or a tap (or hold) on the top of the cube. When it
stops or the timer ends, the cube returns to its app at the saved brightness.
The app keeps running underneath, so if MSFS connects meanwhile the cube comes
back on navigation. Wi-Fi, the dashboard, UDP and updates keep working while
cleaning. Repeat a few times for stubborn ghosting.

## Radar map and zoom

The north-up map is centered on the saved coordinates, not a GPS fix. **+**
zooms in and **−** zooms out. Zoom changes the saved range and traffic query
immediately, even from a preview. The map fills the screen and half its
width equals the selected radius; the dashed ring is half that. The corners
lie beyond the queried range, so traffic there may be missing. Targets come
from Flightradar24 (with adsb.fi as fallback). Under the radar preview, **Radar colour** (green, amber, cyan or
white) and **Map** (bright or dim) apply to the cube immediately and are saved.
The sweep is purely visual: it turns once every four seconds on its own
timer, independent of traffic, Wi-Fi or the dashboard. Up to
48 aircraft are plotted with collision-aware labels for up to four aircraft.
Blips disappear after 20 seconds without fresh data.

At `25.36915, 55.49644`, nine simplified basemaps (1, 2, 5, 10, 20, 40, 80,
160 and 250 NM) are built into the cube's flash. No phone or PC is needed for
those maps. For any other center or range, open the dashboard once in an online
browser: it fetches map tiles for that area from OpenFreeMap, sends a 10 KB
raster to the cube, and saves that map to flash (NVS) so it survives reboots.
If tiles cannot load, the scope says **NO MAP** and traffic continues
independently. Reload the dashboard to retry. Polar areas outside ±85° are
unsupported by the map. Not for real navigation.

Map attribution: [OpenFreeMap](https://openfreemap.org/) ·
© [OpenMapTiles](https://openmaptiles.org/) · data ©
[OpenStreetMap contributors](https://www.openstreetmap.org/copyright) (ODbL).

## Manual firmware update

1. Open **System & updates → Manual update (.bin)** or
   [aerocube.local/update](http://aerocube.local/update). On the setup or
   recovery hotspot, use [192.168.4.1/update](http://192.168.4.1/update).
   Sign in as `admin` with the device key on the LAN or the current hotspot
   key on a hotspot. Hotspot diagnostics also require this login.
   Use a full browser if a captive portal cannot select a file.
2. Verify the device, running version, target slot and capacity. **Any OTA
   write can destroy the other slot's contents, even if the update fails.**
   If you want to revert instead, check the other slot before uploading.
3. Drop or select `AeroCube-ESP32.bin` from the
   [combined releases](https://github.com/omarszn/AeroLights-Cube/releases)
   or your own compiled `AeroCube.ino.bin`. Never rename an unrelated file.
   Filename, length, ESP32 chip and application header checks do not prove
   authenticity or the correct wiring. Do not use merged or ESP32-S3 images.
4. Choose **Install & Reboot** and confirm. Keep power connected. Browser
   transfer progress reaching 100% is not confirmation of installation.
   Wait for verification and reboot, reconnect, then check the running version.
   If contact is lost, verify the version before retrying.

On the home LAN, **Check for Updates** uses `omarszn/AeroLights-Cube`.
After time sync, **Install Latest from GitHub** accepts a newer release
with the cube asset and its matching GitHub SHA-256. Arduino IDE network OTA
uses `aerocube` and the device key. Neither method updates AircraftLights.

## Diagnostics and recovery

Open [Diagnostics](http://aerocube.local/diagnostics) or
[hotspot diagnostics](http://192.168.4.1/diagnostics). **Refresh readings**
samples the hardware again. Check flash size, partition offsets and capacities,
free heap, PSRAM, reset cause, early faults and touch reading against baseline.
**Screen buffer** reads *16-bit, four bands* when the display buffer was
allocated, or *none* if it could not be created.
A framebuffer is not proof of a working TFT. Recovery deliberately skips the
TFT and touch sensor, so their readings are unavailable there.

**Testing the top sensor:** On the home network select **Test touch**. The
live panel shows GPIO 32, the idle baseline, trigger, current reading, recent
low and counts since boot. Touch the top for a second and release. The reading
should fall, the panel should show **Pressed**, and **Holds** should increment
once. A short tap increments **Taps**, even when the clock is active. If the
reading falls but not enough, choose **High** (3% drop instead of 5%).
Choose **Low** (9%) for unwanted triggers. Sensitivity saves immediately and
does not affect recovery pairing. If the reading stays flat, restart with
the top untouched and check the board revision and sensor pin.

**If you can sign in:** Open **Manual update → Reboot to recovery**.
Join **AeroCube-Recovery** with the device key and open
[192.168.4.1](http://192.168.4.1/). Recovery is limited to one client and
about ten minutes. It preserves the saved network. **Restart with saved
settings** exits early. You can use the manual uploader without internet.

**Blank display and unknown key:** Only use this procedure in private.
The temporary pairing network is open and the one-boot key travels over
unencrypted HTTP. Anyone within radio range could observe it. Do not enter
home credentials on the pairing network. Never power-cycle during an update.

1. Power on for about 3–6 seconds, disconnect, repeat once, then power on a
   third time and leave it on. Each of the first two starts must reach the
   boot guard and last less than 12 seconds. Do not touch the top yet.
2. Join **AeroCube-Pair** promptly. It lasts two minutes and only offers
   pairing, not settings or updates. Open [192.168.4.1](http://192.168.4.1/)
   and select **Start pairing** within the first 90 seconds.
3. Record the temporary key. Only after seeing it, hold the top for two
   seconds within the 30-second confirmation window. The cube restarts.
4. Join **AeroCube-Recovery** with that key. To regain persistent access,
   enter your home network and a **new device key** (10–14 letters or digits)
   on the recovery setup page and save. A firmware upload alone does not
   change the old key. The temporary password expires on restart.

This gesture needs a working touch sensor on the configured pin, working
nonvolatile storage and a board that reports power-on resets. If those are
unavailable, a board-specific wired recovery may be necessary.

## Returning to another image

**Manual update → Check other slot** reads the alternate application on a
two-OTA-slot layout. **Boot other slot** appears only for an eligible image.
The cube checks its digest again before selecting it. The displayed digest
identifies the ESP image, not necessarily the complete download file. The
other image is **not guaranteed to be the factory firmware** or even AeroCube.
Only switch if you recognize it; the other firmware may have different access
instructions and no recovery dashboard.

After three consecutive early panic or watchdog resets, AeroCube attempts
one automatic switch only when ESP-IDF reports a valid rollback target.
Otherwise it starts recovery. Normal restarts, power loss, brownouts and
Wi-Fi timeouts are not counted as crashes. One minute of normal operation
clears the startup guard. This cannot recover a bootloader failure, a failure
before the sketch reaches the guard, or an overwritten stock image.
