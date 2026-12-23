# AeroCube dashboard and recovery · v2.0.1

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
   Sign in as `admin` with the **device key**, not the home Wi-Fi password.
   The LAN dashboard uses plain HTTP. Keep it on a trusted local network.

**Reset Wi-Fi** forgets the cube's network and restarts setup. It does not
erase the device key or change the lights. The lights have their own IP and
[separate dashboard](DASHBOARD_MANUAL.md).

## Controls

- **Active app** saves the startup choice immediately. A tap cycles navigation,
  ADS-B radar and clock. The slider saves on release; a 0.8-second hold steps
  brightness through 25%, 50%, 75% and 100%.
- **Auto-switch** moves the clock to navigation when a new simulator stream
  starts. It leaves radar alone. The return timer counts seconds from the last
  packet and applies only to automatic entry. Set `0` to stay on navigation.
- **Flight deck** mirrors heading, groundspeed, altitude and the four light
  switches from the same UDP stream on port 4211. Offline badges do not
  indicate the lights' physical state. The AircraftLights host is a shortcut,
  not a relay. For a cube-only demo, run `py Bridge\msfs_bridge.py --demo --no-lights`.
- **Radar & clock** sets the center, 1–250 NM radius, fixed UTC offset
  (quarter-hour increments) and four-character METAR station. Clear the station
  to use Open-Meteo at the radar center. Select **Save settings** for these
  fields and the automation settings. Check **Time sync** and **Live services**
  if internet data is missing.

## Manual firmware update

1. Open **System & updates → Manual update (.bin)** or
   [aerocube.local/update](http://aerocube.local/update). On the setup or
   recovery hotspot, use [192.168.4.1/update](http://192.168.4.1/update).
   Sign in as `admin` with the current hotspot key when on a hotspot.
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
A framebuffer is not proof of a working TFT. Recovery deliberately skips the
TFT and touch sensor, so their readings are unavailable there.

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
