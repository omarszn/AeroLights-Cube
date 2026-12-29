"""Windows MSFS 2024 -> AircraftLights and AeroCube using a single SimConnect session."""

import argparse
import ctypes as ct
import json
import math
import os
import socket
import struct
import threading
import time
from contextlib import contextmanager

import flight_plan


ENABLE_AIRCRAFT_LIGHTS = True
ENABLE_AEROCUBE = True
AIRCRAFT_LIGHTS_HOST = "aircraftlights.local"
AEROCUBE_HOST = "aerocube.local"
LIGHTS_PORT = 4210
CUBE_PORT = 4211
LIGHTS_FORMAT = "aircraftlights"  # "csv" only for a different four-bit receiver
SIMBRIEF_USER = "1467903"  # SimBrief username or Pilot ID: the cube shows your latest OFP's route
POLL_HZ = 20

# First match wins. Keep the identifiers in sync with the AircraftLights library.
ACFT_RULES = [
    ("b737", ("737", "b737", "bbj", "max ")),
    ("b747", ("747", "b747")),
    ("b757", ("757", "b757")),
    ("b767", ("767", "b767")),
    ("b777", ("777", "b777")),
    ("b787", ("787", "b787", "dreamliner")),
    ("a220", ("a220", "a22", "cs100", "cs300", "bombardier cseries")),
    ("a320", ("a318", "a319", "a320", "a321")),
    ("a330", ("a330",)),
    ("a350", ("a350",)),
    ("a380", ("a380",)),
    ("e170", ("embraer e", "e170", "e175", "e190", "e195", "ejet", "e-jet")),
    ("crj", ("crj", "canadair", "bombardier crj")),
    ("dash8", ("dash 8", "dash8", "q400", "dhc-8", "dhc8")),
    ("atr", ("atr 42", "atr 72", "atr42", "atr72", "atr-")),
    ("md80", ("md-80", "md-81", "md-82", "md-83", "md-87", "md-88", "md-90",
              "md80", "md90", "boeing md")),
    ("citation", ("citation", "cj1", "cj2", "cj3", "cj4", "latitude", "longitude", "mustang")),
    ("learjet", ("learjet", "lear jet", "lear 45", "lear 60", "lear 75")),
    ("gulfstrm", ("gulfstream", "g650", "g700", "g500", "g550", "g280")),
    ("challeng", ("challenger", "global 5", "global 6", "global 7", "global express")),
    ("bizjet", ("falcon", "hawker", "premier", "phenom 300", "phenom", "bizjet")),
    ("c172", ("c172", "skyhawk", "cessna 172")),
    ("c208", ("c208", "caravan", "grand caravan", "skylan")),
    ("sr22", ("sr20", "sr22", "cirrus")),
    ("da40", ("da40", "da42", "da62", "diamond")),
    ("piper", ("piper", "cherokee", "archer", "warrior", "seneca", "saratoga")),
    ("cessna", ("cessna", "c152", "c182", "bonanza", "ga ")),
    ("airbus", ("airbus",)),
    ("embraer", ("embraer",)),
    ("boeing", ("boeing",)),
]

# One fixed-width definition instead of sequential blocking AircraftRequests.
# SimConnect converts angles to the requested degrees before returning them.
FLOAT64, STRING64, STRING256 = 4, 7, 9
FIELDS = (
    ("PLANE_HEADING_DEGREES_MAGNETIC", "Degrees", FLOAT64),
    ("AUTOPILOT_HEADING_LOCK_DIR", "Degrees", FLOAT64),
    ("GPS_WP_DESIRED_TRACK", "Degrees", FLOAT64),
    ("GPS_WP_DISTANCE", "Meters", FLOAT64),
    ("GROUND_VELOCITY", "Knots", FLOAT64),
    ("INDICATED_ALTITUDE", "Feet", FLOAT64),
    ("LIGHT_NAV", "Bool", FLOAT64),
    ("LIGHT_BEACON", "Bool", FLOAT64),
    ("LIGHT_STROBE", "Bool", FLOAT64),
    ("LIGHT_TAXI", "Bool", FLOAT64),
    ("PLANE_LATITUDE", "Degrees", FLOAT64),
    ("PLANE_LONGITUDE", "Degrees", FLOAT64),
    ("PLANE_HEADING_DEGREES_TRUE", "Degrees", FLOAT64),
    ("FUEL_TOTAL_QUANTITY", "Gallons", FLOAT64),
    ("FUEL_TOTAL_CAPACITY", "Gallons", FLOAT64),
    ("ENGINE_TYPE", "Number", FLOAT64),
    ("NUMBER_OF_ENGINES", "Number", FLOAT64),
    ("TURB_ENG_N1:1", "Percent", FLOAT64),
    ("TURB_ENG_N1:2", "Percent", FLOAT64),
    ("TURB_ENG_N1:3", "Percent", FLOAT64),
    ("TURB_ENG_N1:4", "Percent", FLOAT64),
    ("GENERAL_ENG_THROTTLE_LEVER_POSITION:1", "Percent", FLOAT64),
    ("GENERAL_ENG_THROTTLE_LEVER_POSITION:2", "Percent", FLOAT64),
    ("GENERAL_ENG_THROTTLE_LEVER_POSITION:3", "Percent", FLOAT64),
    ("GENERAL_ENG_THROTTLE_LEVER_POSITION:4", "Percent", FLOAT64),
    ("ENG_FUEL_FLOW_GPH:1", "Gallons per hour", FLOAT64),
    ("ENG_FUEL_FLOW_GPH:2", "Gallons per hour", FLOAT64),
    ("ENG_FUEL_FLOW_GPH:3", "Gallons per hour", FLOAT64),
    ("ENG_FUEL_FLOW_GPH:4", "Gallons per hour", FLOAT64),
    ("GPS_WP_NEXT_LAT", "Degrees", FLOAT64),
    ("GPS_WP_NEXT_LON", "Degrees", FLOAT64),
    ("GPS_WP_PREV_LAT", "Degrees", FLOAT64),
    ("GPS_WP_PREV_LON", "Degrees", FLOAT64),
    ("GPS_WP_PREV_VALID", "Bool", FLOAT64),
    ("GPS_IS_DIRECTTO_FLIGHTPLAN", "Bool", FLOAT64),
    ("GPS_WP_NEXT_ID", None, STRING64),
    ("TITLE", None, STRING256),
    ("ATC_TYPE", None, STRING64),
    ("ATC_MODEL", None, STRING64),
)
NUMBERS = 35                     # leading FLOAT64 fields
WAYPOINT = 35                    # GPS_WP_NEXT_ID
IDENTITY = slice(36, 39)         # TITLE, ATC_TYPE, ATC_MODEL
GPS_NEXT = slice(29, 31)         # lat, lon of the waypoint the aircraft is flying to
GPS_PREV = slice(31, 33)
GPS_PREV_VALID = 33
GPS_DIRECT = 34
ENGINE_JET = 1
POWER_FLOOR = 40                 # lowest power treated as able to stretch range
PACKET_LIMIT = 508               # the cube drops datagrams of 512 bytes or more
FORMATS = {FLOAT64: "d", STRING64: "64s", STRING256: "256s"}
SAMPLE = struct.Struct("<" + "".join(FORMATS[kind] for _, _, kind in FIELDS))
DATA_HEADER = struct.Struct("<10I")
EXCEPTION, QUIT, DATA_BY_TYPE = 1, 3, 9
REQUEST_ID = DEFINITION_ID = 1
LIGHT_KEYS = ("nav", "beacon", "strobe", "taxi")


E_FAIL = -2147467259  # SimConnect_Open refuses with this while MSFS is not running
WAITING = "Waiting for MSFS 2024..."
_last_status = None
_streamed = False  # simulator data reached the devices since the lights were last switched off


def announce(message):
    """Print a status line only when it changes, so retries never flood the console."""
    global _last_status
    if message != _last_status:
        _last_status = message
        print(message, flush=True)


def failure_message(exc, linked):
    """Console text for a refused or lost simulator link."""
    if getattr(exc, "winerror", None) == E_FAIL:
        return f"MSFS disconnected. {WAITING}" if linked else WAITING
    if linked and isinstance(exc, ConnectionError):
        return f"{exc}. {WAITING}"
    return f"{exc} - retrying in 2s"


def text(raw):
    return raw.split(b"\0", 1)[0].decode("ascii", errors="ignore").strip()


def preset_for(identity):
    description = " ".join(text(field) for field in identity).lower()
    for preset, keywords in ACFT_RULES:
        if any(keyword in description for keyword in keywords):
            return preset
    return "boeing"


def _percent(value):
    # Some aircraft report the throttle lever as 0-16383 rather than 0-100.
    if value > 100.5:
        value = value * 100 / 16383
    return max(0.0, min(100.0, value))


def endurance(sample, left_nm, speed):
    """Power to set, range at the power now set, and whether fuel cannot reach `left_nm`.

    Range uses the current fuel flow and ground speed, so it rises and falls as
    the throttle moves. When that range is short, the suggested power assumes
    fuel flow scales with power. If even POWER_FLOOR cannot cover the distance,
    `low` is set: more fuel is required.
    """
    blank = {"pwr": -1, "n1": 0, "rng": -1, "left": int(round(left_nm)) if left_nm > 0 else -1, "low": 0}
    if not all(math.isfinite(v) for v in sample[15:29]):
        return blank
    engines = max(1, min(4, int(round(sample[16]))))
    n1 = sample[17:21][:engines]
    throttle = [_percent(v) for v in sample[21:25][:engines]]
    flow = sum(max(0.0, v) for v in sample[25:29][:engines])
    jet = int(round(sample[15])) == ENGINE_JET and max(n1) > 5
    power = sum(n1 if jet else throttle) / engines
    fuel = max(0.0, sample[13])
    rng = fuel / flow * speed if flow > 0.5 and speed >= 40 else -1
    target, low = -1, 0
    if rng >= 0 and left_nm > 0 and power > 1:
        if rng >= left_nm:
            target = int(round(power))
        else:
            # Stretching range needs a lower burn. Below the floor, no setting is enough.
            need = power * rng / left_nm
            floor_range = rng * power / POWER_FLOOR
            if floor_range + 0.5 < left_nm or need < POWER_FLOOR:
                target, low = POWER_FLOOR, 1
            else:
                # Highest whole-percent setting whose range still covers the route.
                target = max(POWER_FLOOR, min(100, int(need)))
                while target > POWER_FLOOR and rng * power / target + 1e-6 < left_nm:
                    target -= 1
    return {
        "pwr": target,
        "n1": int(jet),
        "rng": int(round(rng)) if rng >= 0 else -1,
        "left": int(round(left_nm)) if left_nm > 0 else -1,
        "low": low,
    }


def telemetry(sample, plan=None):
    """Cube packet. With a matching flight plan, the next waypoint, its distance,
    the DTK and the visible route come from the plan instead of the sim's GPS."""
    hdg, selected, track, meters, speed, altitude = sample[:6]
    lat, lon, true_heading, fuel, capacity = sample[10:15]
    if not all(math.isfinite(n) for n in sample[:15]):
        raise ValueError("Non-finite simulator value")
    packet = {
        "hdg": round(hdg % 360, 2) % 360,
        "sel": round(selected % 360, 2) % 360,
        "dtk": round(track % 360, 2) % 360,
        "wpt": "".join(c for c in text(sample[WAYPOINT]) if c.isprintable())[:10],
        "dist": round(max(0, meters) / 1852, 2),
        "gs": max(0, round(speed)),
        "alt": round(altitude),
        "fuel": round(min(100, max(0, 100 * fuel / capacity))) if capacity > 0 else -1,
    }
    packet.update(zip(LIGHT_KEYS, (int(bool(v)) for v in sample[6:10])))
    # The first plan that matches where the aircraft is. Remaining distance is
    # then the whole route to the destination, not only the next fix.
    left = packet["dist"]
    route = active = None
    for tracker in ([plan] if isinstance(plan, flight_plan.Tracker) else plan or ()):
        active = tracker.update(lat, lon) if tracker else None
        if active is not None:
            route = tracker.route
            break
    live = flight_plan.live_leg(sample, route, active, lat, lon)
    if live:
        route, active, manual = live
        packet["man"] = int(manual)
    if route and active:
        packet.update(flight_plan.route_fields(route, active, lat, lon, true_heading,
                                               true_heading - hdg))
        left = flight_plan.remaining_nm(route, active, lat, lon)
    packet.update(endurance(sample, left, max(0, speed)))
    return packet


def encode(packet, preset, light_format):
    cube = json.dumps(packet, separators=(",", ":"), allow_nan=False).encode("ascii")
    while len(cube) > PACKET_LIMIT and len(packet.get("rt", ())) > 4:
        # Drop the farthest route point rather than the whole datagram.
        packet = {**packet, "rt": packet["rt"][:-2], "rn": packet["rn"].rsplit(" ", 1)[0]}
        cube = json.dumps(packet, separators=(",", ":"), allow_nan=False).encode("ascii")
    if light_format == "csv":
        lights = ",".join(str(packet[key]) for key in LIGHT_KEYS)
    else:
        lights = (f"NAV={packet['nav']} BCN={packet['beacon']} "
                  f"STR={packet['strobe']} ACFT={preset}")
    return cube, lights.encode("ascii")


@contextmanager
def simulator():
    from SimConnect import SimConnect

    sim = SimConnect(auto_connect=False)
    dll, handle = sim.dll, sim.hSimConnect
    # SimConnect 0.4.26 leaves this signature empty. Own the dispatch loop
    # instead of racing the package's normal background thread for replies.
    dll.GetNextDispatch.argtypes = [ct.c_void_p, ct.POINTER(ct.c_void_p), ct.POINTER(ct.c_uint32)]
    dll.GetNextDispatch.restype = ct.c_long
    dll.Open(ct.byref(handle), b"AeroLights & Cube", None, 0, None, 0)
    try:
        for key, unit, kind in FIELDS:
            name = key.replace("_", " ").encode("ascii")
            dll.AddToDataDefinition(handle, DEFINITION_ID, name, unit.encode() if unit else None,
                                    kind, 0.0, 0xFFFFFFFF)
        yield sim
    finally:
        dll.Close(handle)


def read_sample(sim):
    dll, handle = sim.dll, sim.hSimConnect
    dll.RequestDataOnSimObjectType(handle, REQUEST_ID, DEFINITION_ID, 0, 0)
    pointer, length = ct.c_void_p(), ct.c_uint32()
    latest = None
    deadline = time.monotonic() + 0.045
    while True:
        hr = dll.GetNextDispatch(handle, ct.byref(pointer), ct.byref(length))
        if hr != 0:
            if latest is not None or time.monotonic() >= deadline:
                return latest
            time.sleep(0.001)
            continue
        if length.value < 12 or not pointer.value:
            continue
        data = ct.string_at(pointer, length.value)
        kind = struct.unpack_from("<I", data, 8)[0]
        if kind == QUIT:
            raise ConnectionError("MSFS exited")
        if kind == EXCEPTION:
            code, send_id, index = struct.unpack_from("<3I", data, 12)
            raise ConnectionError(f"SimConnect exception {code}, send {send_id}, index {index}")
        if kind == DATA_BY_TYPE and len(data) >= DATA_HEADER.size + SAMPLE.size:
            header = DATA_HEADER.unpack_from(data)
            if header[3] == REQUEST_ID and header[5] == DEFINITION_ID and header[9] == len(FIELDS):
                latest = SAMPLE.unpack_from(data, DATA_HEADER.size)


def demo_sample(t):
    heading = (226 + t * 4) % 360
    return (heading, 245, 233, 1852 * (18 - (t / 20) % 18),
            265, 12400, 1, 1, int(t / 3) % 2, int(t / 7) % 2,
            25.25, 55.36, (heading + 2) % 360, 3000 - t % 3000, 4000,
            1, 2, 82, 82, 0, 0, 70, 70, 0, 0, 380, 380, 0, 0,
            0, 0, 0, 0, 0, 0,
            b"OMDB", b"Boeing 737", b"", b"")


class Destination:
    """Resolve off the sampling thread, independently for each device."""

    def __init__(self, host, port):
        self.host, self.port = host, port
        self.address = None
        self.last_warning = -math.inf
        threading.Thread(target=self.resolve, daemon=True).start()

    def warn(self, message):
        now = time.monotonic()
        if now - self.last_warning >= 30:
            print(f"{self.host}:{self.port}: {message}", flush=True)
            self.last_warning = now

    def resolve(self):
        while True:
            try:
                address = socket.gethostbyname(self.host), self.port
                if address != self.address:
                    print(f"{self.host} -> {address[0]}:{self.port}", flush=True)
                self.address = address
                time.sleep(60)
            except OSError as exc:
                self.address = None
                self.warn(f"{exc}; retrying in 5s")
                time.sleep(5)


def dispatch(sock, cube, lights, payloads):
    # Snapshot both resolutions once so an address change cannot race the check.
    addresses = [dest.address if dest else None for dest in (cube, lights)]
    a, b = addresses
    if a and b and a[0] == b[0]:
        cube.warn(f"Both devices resolved to {a[0]}. Set distinct IPs; sending paused.")
        return
    for dest, address, data in zip((cube, lights), addresses, payloads):
        if address:
            try:
                sock.sendto(data, address)
            except OSError as exc:
                dest.warn(exc)


def lights_off_payload(light_format):
    """All lights off. No ACFT field, so the board keeps its aircraft preset."""
    return b"0,0,0,0" if light_format == "csv" else b"NAV=0 BCN=0 STR=0"


def switch_lights_off(sock, lights, light_format):
    """Sent once when the simulator goes away, so the lights never latch on."""
    if lights is None or not lights.address:
        return
    for _ in range(3):  # UDP: repeat briefly in case one datagram is lost
        try:
            sock.sendto(lights_off_payload(light_format), lights.address)
        except OSError as exc:
            lights.warn(exc)
            return
        time.sleep(0.05)
    print("Lights switched off", flush=True)


def run(args, sim, sock, cube, lights):
    global _streamed
    start = deadline = last_good = time.monotonic()
    last_log = -math.inf
    last_bits = last_identity = None
    preset = "boeing"
    while True:
        now = time.monotonic()
        sample = demo_sample(now - start) if args.demo else read_sample(sim)
        plans = [source.current() for source in getattr(args, "plans", ())]
        try:
            packet = telemetry(sample, plans) if sample is not None else None
        except ValueError:
            packet = None
        if packet is not None:
            last_good = time.monotonic()
            if sim is not None:
                _streamed = True
                announce("MSFS connected - sending flight data")
            if last_identity != sample[IDENTITY]:
                last_identity = sample[IDENTITY]
                preset = preset_for(last_identity)
                print(f"Aircraft: {text(last_identity[0]) or 'unknown'} -> {preset}", flush=True)
            payloads = encode(packet, preset, args.lights_format)
            dispatch(sock, cube, lights, payloads)
            bits = tuple(packet[k] for k in LIGHT_KEYS)
            if args.debug and (bits != last_bits or now - last_log >= 2):
                print(*(p.decode() for dest, p in zip((cube, lights), payloads) if dest), flush=True)
                last_log, last_bits = now, bits
        if time.monotonic() - last_good > 5:
            raise ConnectionError("No fresh simulator data")
        deadline += 1 / POLL_HZ
        delay = deadline - time.monotonic()
        if delay > 0:
            time.sleep(delay)
        else:
            deadline = time.monotonic()


def parse_args(argv=None):
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--cube", "--cube-host", default=os.getenv("AEROCUBE_IP") or AEROCUBE_HOST)
    parser.add_argument("--lights-host", default=os.getenv("AIRCRAFTLIGHTS_IP") or AIRCRAFT_LIGHTS_HOST)
    parser.add_argument("--lights", action=argparse.BooleanOptionalAction, default=ENABLE_AIRCRAFT_LIGHTS)
    parser.add_argument("--aerocube", action=argparse.BooleanOptionalAction, default=ENABLE_AEROCUBE)
    parser.add_argument("--lights-format", choices=("aircraftlights", "csv"), default=LIGHTS_FORMAT)
    parser.add_argument("--simbrief", metavar="USER", default=os.getenv("SIMBRIEF_USER") or SIMBRIEF_USER,
                        help="SimBrief username or Pilot ID: fetch the latest OFP route automatically")
    parser.add_argument("--plan", action="append", metavar="PATH",
                        help="Fallback: a .PLN file or a folder to watch for the newest .PLN (repeatable). "
                             "Default: Documents, Downloads and Documents\\Little Navmap")
    parser.add_argument("--demo", action="store_true", help="Send synthetic data to enabled devices")
    parser.add_argument("--debug", "-d", action="store_true")
    args = parser.parse_args(argv)
    if not args.lights and not args.aerocube:
        parser.error("Enable at least one device")
    if args.lights and args.aerocube and args.cube.lower() == args.lights_host.lower():
        parser.error("AircraftLights and AeroCube need distinct hosts")
    return args


def main():
    global _streamed
    args = parse_args()
    # In order of preference; the first plan that matches the aircraft's position is shown.
    args.plans = [flight_plan.PlanSource(flight_plan.msfs_flight_files(), parse=flight_plan.parse_flt)]
    if args.simbrief:
        args.plans.append(flight_plan.SimBriefSource(args.simbrief))
    args.plans.append(flight_plan.PlanSource(args.plan or flight_plan.default_plan_dirs()))
    print("Flight plan: the flight you started in MSFS" +
          (f", else your latest SimBrief OFP ({args.simbrief})" if args.simbrief else "") +
          ", else the newest .PLN file", flush=True)
    cube = Destination(args.cube, CUBE_PORT) if args.aerocube else None
    lights = Destination(args.lights_host, LIGHTS_PORT) if args.lights else None
    with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as sock:
        if args.demo:
            print("DEMO: transmitting simulated data", flush=True)
            return run(args, None, sock, cube, lights)
        announce(WAITING)
        try:
            while True:
                linked = False
                try:
                    with simulator() as sim:
                        linked = True
                        run(args, sim, sock, cube, lights)
                except ImportError as exc:
                    raise SystemExit("Install with: py -m pip install SimConnect==0.4.26") from exc
                except OSError as exc:
                    announce(failure_message(exc, linked))
                    if _streamed:
                        _streamed = False
                        switch_lights_off(sock, lights, args.lights_format)
                    time.sleep(2)
        finally:
            if _streamed:
                _streamed = False
                switch_lights_off(sock, lights, args.lights_format)


if __name__ == "__main__":
    try:
        main()
    except KeyboardInterrupt:
        print("\nBridge stopped.")
