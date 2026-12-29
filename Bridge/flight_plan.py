"""Flight plan loading and active-leg tracking for the AeroCube ND.

MSFS does not publish the full flight plan through SimConnect variables (only
the current GPS leg), so the bridge fetches the latest SimBrief OFP, or reads
the newest .PLN file, and works out the active leg from the aircraft position.
"""

import json
import math
import os
import re
import threading
import time
import urllib.error
import urllib.parse
import urllib.request
import xml.etree.ElementTree as ET
from pathlib import Path

EARTH_NM = 3440.065
PASSED_NM = 0.3          # waypoint counts as reached this close, or once abeam
REACQUIRE_NM = 30        # off the active leg by more than this: find the nearest leg again
MATCH_NM = 100           # farther than this from every leg: the plan is for another flight
VIEW_NM = 400            # send route points up to just beyond the largest ND range
MAX_POINTS = 14          # keeps the UDP packet within the cube's 512-byte buffer
SCAN_SECONDS = 5

_COORD = re.compile(r"([NSEW])\s*(\d+)\D+(\d+)\D+([\d.]+)")


def _angle(text):
    match = _COORD.search(text)
    if not match:
        raise ValueError(f"Bad coordinate: {text!r}")
    hemi, deg, minutes, seconds = match.groups()
    value = int(deg) + int(minutes) / 60 + float(seconds) / 3600
    return -value if hemi in "SW" else value


def parse_pln(data):
    """[(ident, lat, lon), ...] from the bytes of an MSFS .PLN file."""
    root = ET.fromstring(data)
    route = []
    for wp in root.iter("ATCWaypoint"):
        position = wp.findtext("WorldPosition") or ""
        lat_text, _, rest = position.partition(",")
        lon_text = rest.partition(",")[0]
        ident = wp.findtext("ICAO/ICAOIdent") or wp.get("id") or "WPT"
        point = (_ident(ident), _angle(lat_text), _angle(lon_text))
        if not route or route[-1] != point:
            route.append(point)
    if len(route) < 2:
        raise ValueError("Flight plan has fewer than two waypoints")
    return route


_FLT_COORD = re.compile(r"([NSEW])\s*(\d+)\D+([\d.]+)")
FLT_FIXES = "AINVU"   # airport, intersection, NDB, VOR, user waypoint (not climb/descent/pattern markers)
FLT_SECTIONS = ("[ATC_ActiveFlightPlan.0]", "[ATC_RequestedFlightPlan.0]")


def _flt_angle(text):
    match = _FLT_COORD.search(text)
    if not match:
        raise ValueError(f"Bad coordinate: {text!r}")
    hemi, degrees, minutes = match.groups()
    value = int(degrees) + float(minutes) / 60
    return -value if hemi in "SW" else value


def parse_flt(data):
    """[(ident, lat, lon), ...] from an MSFS .FLT file (CustomFlight.FLT).

    The sim writes the plan of the flight you started to
    [ATC_RequestedFlightPlan.0] (or [ATC_ActiveFlightPlan.0] in saved flights),
    one `waypoint.N=region, ident, , name, type, lat, lon, ...` line per fix,
    already with coordinates.
    """
    plans = {name: [] for name in FLT_SECTIONS}
    section = None
    for line in data.decode("latin-1").splitlines():
        line = line.strip()
        if line.startswith("["):
            section = line
        elif section in plans and line.startswith("waypoint."):
            fields = [f.strip() for f in line.partition("=")[2].split(",")]
            if len(fields) < 7 or fields[4] not in FLT_FIXES or not fields[1]:
                continue
            point = (_ident(fields[1]), _flt_angle(fields[5]), _flt_angle(fields[6]))
            if not plans[section] or plans[section][-1][0] != point[0]:
                plans[section].append(point)
    for name in FLT_SECTIONS:  # the active plan wins when the flight was saved in the air
        if len(plans[name]) >= 2:
            return plans[name]
    raise ValueError("Flight has no flight plan")


def msfs_flight_files():
    """Where MSFS 2024 (and 2020) write the flight you just started."""
    local, roaming = (Path(os.environ.get(k, "")) for k in ("LOCALAPPDATA", "APPDATA"))
    tail = Path("MISSIONS/Custom/CustomFlight/CustomFlight.FLT")
    return [local / "Packages/Microsoft.Limitless_8wekyb3d8bbwe/LocalState" / tail,
            roaming / "Microsoft Flight Simulator 2024" / tail,
            local / "Packages/Microsoft.FlightSimulator_8wekyb3d8bbwe/LocalState" / tail,
            roaming / "Microsoft Flight Simulator" / tail]


def _ident(text):
    return "".join(c for c in str(text).upper() if c.isalnum())[:6] or "WPT"


def parse_simbrief(ofp):
    """[(ident, lat, lon), ...] from a SimBrief OFP (xml.fetcher.php?json=1).

    The navlog starts after the origin and ends at the destination; top of
    climb and descent are pseudo fixes and are left out.
    """
    fixes = (ofp.get("navlog") or {}).get("fix") or []
    if isinstance(fixes, dict):  # a single fix is not wrapped in a list
        fixes = [fixes]
    route = []
    origin, destination = ofp.get("origin") or {}, ofp.get("destination") or {}
    for place in (origin, *fixes, destination):
        ident = place.get("ident") or place.get("icao_code")
        if not ident or ident in ("TOC", "TOD"):
            continue
        point = (_ident(ident), float(place["pos_lat"]), float(place["pos_long"]))
        if not route or route[-1][0] != point[0]:
            route.append(point)
    if len(route) < 2:
        raise ValueError("SimBrief OFP has no route")
    return route


def distance_bearing(lat1, lon1, lat2, lon2):
    """Great-circle distance (NM) and initial true bearing (degrees)."""
    p1, p2 = math.radians(lat1), math.radians(lat2)
    dl = math.radians(lon2 - lon1)
    a = math.sin((p2 - p1) / 2) ** 2 + math.cos(p1) * math.cos(p2) * math.sin(dl / 2) ** 2
    distance = 2 * EARTH_NM * math.asin(min(1.0, math.sqrt(a)))
    y = math.sin(dl) * math.cos(p2)
    x = math.cos(p1) * math.sin(p2) - math.sin(p1) * math.cos(p2) * math.cos(dl)
    return distance, math.degrees(math.atan2(y, x)) % 360


def _leg(route, i, lat, lon):
    """(fraction along leg i-1 -> i, cross distance in NM) for the aircraft.

    Flat-earth NM around the leg origin; accurate enough to sequence waypoints.
    """
    _, alat, alon = route[i - 1]
    _, blat, blon = route[i]
    east = 60 * math.cos(math.radians(alat))
    wrap = lambda d: (d + 540) % 360 - 180
    bx, by = wrap(blon - alon) * east, (blat - alat) * 60
    px, py = wrap(lon - alon) * east, (lat - alat) * 60
    length2 = bx * bx + by * by
    t = (px * bx + py * by) / length2 if length2 else 1.0
    c = min(1.0, max(0.0, t))
    return t, math.hypot(px - c * bx, py - c * by)


class Tracker:
    """Follows the active leg (from route[active-1] to route[active])."""

    def __init__(self, route):
        self.route = route
        self.active = None

    def update(self, lat, lon):
        """Index of the next waypoint, or None when the aircraft is not on this plan."""
        route = self.route
        if self.active is None or _leg(route, self.active, lat, lon)[1] > REACQUIRE_NM:
            legs = [(_leg(route, i, lat, lon)[1], i) for i in range(1, len(route))]
            cross, nearest = min(legs)
            if cross > MATCH_NM:
                self.active = None
                return None
            self.active = nearest
        while self.active < len(route) - 1:
            t, _ = _leg(route, self.active, lat, lon)
            reached = distance_bearing(lat, lon, *route[self.active][1:])[0] <= PASSED_NM
            if t < 1 and not reached:
                break
            self.active += 1
        return self.active


def remaining_nm(route, active, lat, lon):
    """Track distance still to fly: to the active fix, then along every later leg
    to the destination airport."""
    total = distance_bearing(lat, lon, *route[active][1:])[0]
    for i in range(active, len(route) - 1):
        total += distance_bearing(*route[i][1:], *route[i + 1][1:])[0]
    return total


def gps_ident(raw):
    """Fix name from GPS_WP_NEXT_ID. MSFS calls its own ATC-plan leg ATC."""
    if isinstance(raw, bytes):
        raw = raw.split(b"\0", 1)[0].decode("ascii", "ignore")
    ident = "".join(c for c in str(raw) if c.isalnum()).upper()[:6]
    return "" if ident in ("", "ATC") else ident


def _fix_near(route, lat, lon, limit=2.5):
    """Index of the planned fix sitting on this GPS point, if any."""
    if not route:
        return None
    nearest = min(range(len(route)), key=lambda i: distance_bearing(lat, lon, *route[i][1:])[0])
    if distance_bearing(lat, lon, *route[nearest][1:])[0] <= limit:
        return nearest
    return None


def live_leg(sample, route, active, lat, lon):
    """Follow the waypoint the aircraft is actually flying to.

    MSFS publishes the active leg (name is already in the packet; position is
    GPS WP NEXT/PREV). A fix that is not the next planned fix is treated as a
    manual waypoint or a direct-to: the drawn route becomes previous fix, that
    fix, then whatever of the saved plan still follows it. Returns
    (route, active index, manual) or None when the GPS leg is unusable.
    """
    nlat, nlon = sample[29], sample[30]
    plat, plon = sample[31], sample[32]
    if not all(math.isfinite(v) for v in (nlat, nlon)):
        return None
    if abs(nlat) < 0.01 and abs(nlon) < 0.01:
        return None
    # Some aircraft leave these coordinates on an old fix. Trust them only when
    # they agree with the distance the GPS reports to the active waypoint.
    reported = sample[3] / 1852
    measured = distance_bearing(lat, lon, nlat, nlon)[0]
    if reported > 0.2 and abs(measured - reported) > max(2.0, 0.15 * reported):
        return None
    ident = gps_ident(sample[35])
    if not ident:
        # The sim hid the fix name. Use the planned fix under the GPS point,
        # otherwise leave the plan in charge instead of showing ATC.
        hit = _fix_near(route, nlat, nlon)
        if hit is None:
            return None
        ident = route[hit][0]
    if not ident:
        return None
    direct = bool(sample[34])
    prev_ok = bool(sample[33]) and all(math.isfinite(v) for v in (plat, plon))
    names = [fix[0] for fix in route] if route else []
    manual = direct or ident not in names
    if route and ident in names:
        index = names.index(ident)
        if index < 1:
            index = 1 if len(route) > 1 else 0
        updated = list(route)
        updated[index] = (ident, nlat, nlon)
        if prev_ok and index >= 1:
            updated[index - 1] = (updated[index - 1][0], plat, plon)
        return updated, max(1, index), manual
    built = []
    if prev_ok:
        built.append(("PREV", plat, plon))
    else:
        built.append(("POS", lat, lon))
    built.append((ident, nlat, nlon))
    if route and active:
        # Keep later planned fixes only when the live fix is one of them. A
        # newly typed fix has no known continuation, so the leg ends there.
        pass
    return built, 1, True


def route_fields(route, active, lat, lon, true_heading, magvar):
    """Packet fields: next waypoint, distance, DTK and the visible route.

    `rt` is a flat list of x, y offsets in tenths of a NM in the heading-up
    frame (x right, y ahead), starting at the active leg's origin. `rn` holds
    the matching idents, space separated.
    """
    ident, wlat, wlon = route[active]
    distance, _ = distance_bearing(lat, lon, wlat, wlon)
    _, course = distance_bearing(*route[active - 1][1:], wlat, wlon)
    points, names = [], []
    for name, plat, plon in route[active - 1:active - 1 + MAX_POINTS]:
        d, b = distance_bearing(lat, lon, plat, plon)
        a = math.radians(b - true_heading)
        points += [int(round(max(-32000, min(32000, d * math.sin(a) * 10)))),
                   int(round(max(-32000, min(32000, d * math.cos(a) * 10))))]
        names.append(name)
        if d > VIEW_NM and len(names) > 2:
            break
    return {
        "wpt": ident[:10],
        "dist": round(distance, 2),
        "dtk": round((course - magvar) % 360, 2) % 360,
        "rt": points,
        "rn": " ".join(names),
    }


class SimBriefSource:
    """Latest OFP for a SimBrief username or numeric Pilot ID, refreshed in the
    background so the 20 Hz sampling loop never waits on the network."""

    URL = "https://www.simbrief.com/api/xml.fetcher.php"
    REFRESH_SECONDS = 120

    def __init__(self, user, fetch=None, start=True):
        key = "userid" if str(user).isdigit() else "username"
        self.url = f"{self.URL}?{urllib.parse.urlencode({key: user, 'json': 1})}"
        self.fetch = fetch or self._download
        self.tracker = None
        self.request_id = None
        self.last_error = None
        if start:
            threading.Thread(target=self._loop, daemon=True).start()

    def _download(self):
        try:
            with urllib.request.urlopen(self.url, timeout=15) as reply:
                return json.load(reply)
        except urllib.error.HTTPError as exc:
            # SimBrief answers bad usernames with 400 and a JSON status.
            try:
                status = json.load(exc)["fetch"]["status"]
            except (ValueError, KeyError, TypeError):
                status = f"HTTP {exc.code}"
            raise ValueError(status) from None

    def refresh(self):
        try:
            ofp = self.fetch()
            request = (ofp.get("params") or {}).get("request_id")
            if request and request == self.request_id:
                return
            route = parse_simbrief(ofp)
            self.tracker, self.request_id, self.last_error = Tracker(route), request, None
            print(f"SimBrief plan: {route[0][0]} -> {route[-1][0]} ({len(route)} waypoints)", flush=True)
        except (OSError, ValueError, KeyError, TypeError) as exc:
            message = f"SimBrief unavailable: {exc}"
            if message != self.last_error:
                self.last_error = message
                print(message, flush=True)

    def _loop(self):
        while True:
            self.refresh()
            time.sleep(self.REFRESH_SECONDS)

    def current(self, now=None):
        return self.tracker


def default_plan_dirs():
    home = Path.home()
    dirs = [home / "Documents", home / "OneDrive" / "Documents", home / "Downloads",
            home / "Documents" / "Little Navmap"]
    return [d for d in dirs if d.is_dir()]


class PlanSource:
    """Newest .PLN among the given files or folders, reloaded when it changes."""

    def __init__(self, places, parse=None):
        self.parse = parse or parse_pln
        self.places = [Path(p) for p in places]
        self.path = self.mtime = None
        self.route = None
        self.tracker = None
        self.checked = -math.inf

    def _newest(self):
        best = None
        for place in self.places:
            try:
                entries = [place] if place.is_file() else [Path(e.path) for e in os.scandir(place)
                                                           if e.is_file() and e.name.lower().endswith(".pln")]
            except OSError:
                continue
            for path in entries:
                try:
                    mtime = path.stat().st_mtime
                except OSError:
                    continue
                if best is None or mtime > best[1]:
                    best = (path, mtime)
        return best

    def current(self, now=None):
        """The loaded route's Tracker, rescanning the folders every few seconds."""
        now = time.monotonic() if now is None else now
        if now - self.checked >= SCAN_SECONDS:
            self.checked = now
            newest = self._newest()
            if newest and (newest[0], newest[1]) != (self.path, self.mtime):
                self.path, self.mtime = newest
                try:
                    self.route = self.parse(newest[0].read_bytes())
                    self.tracker = Tracker(self.route)
                    print(f"Flight plan: {newest[0].name} ({len(self.route)} waypoints, "
                          f"{self.route[0][0]} -> {self.route[-1][0]})", flush=True)
                except (OSError, ValueError, ET.ParseError) as exc:
                    self.route = self.tracker = None
                    print(f"Flight plan in {newest[0].name} ignored: {exc}", flush=True)
        return self.tracker
