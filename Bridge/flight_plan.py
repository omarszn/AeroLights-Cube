"""Flight plan (.PLN) loading and active-leg tracking for the AeroCube ND.

MSFS does not publish the full flight plan through SimConnect variables, so the
bridge reads the newest .PLN file (MSFS, Little Navmap and SimBrief all write
this format) and works out the active leg from the aircraft position.
"""

import math
import os
import re
import time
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
        ident = (wp.findtext("ICAO/ICAOIdent") or wp.get("id") or "WPT").strip().upper()
        point = ("".join(c for c in ident if c.isalnum())[:6] or "WPT", _angle(lat_text), _angle(lon_text))
        if not route or route[-1] != point:
            route.append(point)
    if len(route) < 2:
        raise ValueError("Flight plan has fewer than two waypoints")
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


def default_plan_dirs():
    home = Path.home()
    dirs = [home / "Documents", home / "OneDrive" / "Documents", home / "Downloads",
            home / "Documents" / "Little Navmap"]
    return [d for d in dirs if d.is_dir()]


class PlanSource:
    """Newest .PLN among the given files or folders, reloaded when it changes."""

    def __init__(self, places):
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
                    self.route = parse_pln(newest[0].read_bytes())
                    self.tracker = Tracker(self.route)
                    print(f"Flight plan: {newest[0].name} ({len(self.route)} waypoints, "
                          f"{self.route[0][0]} -> {self.route[-1][0]})", flush=True)
                except (OSError, ValueError, ET.ParseError) as exc:
                    self.route = self.tracker = None
                    print(f"Flight plan {newest[0].name} ignored: {exc}", flush=True)
        return self.tracker
