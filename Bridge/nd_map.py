"""Weather radar for the cube navigation screen.

The bridge rasterizes a north-up 200x200 picture around the aircraft and
uploads it to the cube. The simulator weather radar is preferred; RainViewer
is the fallback. The cube rotates the picture heading-up.
"""

import ctypes as ct
import json
import math
import struct
import threading
import time
import urllib.error
import urllib.parse
import urllib.request
import zlib

SIZE = 200
BYTES = 10000
USER_AGENT = "AeroLights-Cube/2.5.35 (github.com/omarszn/AeroLights-Cube)"


def fetch(url, timeout=12):
    request = urllib.request.Request(url, headers={"User-Agent": USER_AGENT})
    with urllib.request.urlopen(request, timeout=timeout) as response:
        return response.read()


def pack(levels):
    packed = bytearray(BYTES)
    for i, level in enumerate(levels):
        packed[i >> 2] |= (level & 3) << ((i & 3) * 2)
    return bytes(packed)


def _png_rgba(data):
    if data[:8] != b"\x89PNG\r\n\x1a\n":
        raise ValueError("Not a PNG")
    pos, width, height, depth, color, raw, palette = 8, 0, 0, 0, 0, b"", b""
    while pos + 8 <= len(data):
        length = struct.unpack(">I", data[pos:pos + 4])[0]
        kind = data[pos + 4:pos + 8]
        chunk = data[pos + 8:pos + 8 + length]
        pos += 12 + length
        if kind == b"IHDR":
            width, height, depth, color, compress, filt, interlace = struct.unpack(">IIBBBBB", chunk)
            if depth != 8 or interlace or compress or filt:
                raise ValueError("Unsupported PNG")
        elif kind == b"PLTE":
            palette = chunk
        elif kind == b"IDAT":
            raw += chunk
        elif kind == b"IEND":
            break
    rows = zlib.decompress(raw)
    channels = {0: 1, 2: 3, 3: 1, 4: 2, 6: 4}[color]
    stride = width * channels
    rgba = bytearray(width * height * 4)
    prev = bytearray(stride)
    src = 0
    for y in range(height):
        filter_type = rows[src]
        src += 1
        row = bytearray(rows[src:src + stride])
        src += stride
        for i in range(stride):
            left = row[i - channels] if i >= channels else 0
            up = prev[i]
            ul = prev[i - channels] if i >= channels else 0
            if filter_type == 1:
                row[i] = (row[i] + left) & 255
            elif filter_type == 2:
                row[i] = (row[i] + up) & 255
            elif filter_type == 3:
                row[i] = (row[i] + (left + up) // 2) & 255
            elif filter_type == 4:
                p = left + up - ul
                pa, pb, pc = abs(p - left), abs(p - up), abs(p - ul)
                row[i] = (row[i] + (left if pa <= pb and pa <= pc else up if pb <= pc else ul)) & 255
            elif filter_type:
                raise ValueError("Bad PNG filter")
        prev = row
        for x in range(width):
            i = (y * width + x) * 4
            if color == 6:
                rgba[i:i + 4] = row[x * 4:x * 4 + 4]
            elif color == 2:
                rgba[i:i + 3] = row[x * 3:x * 3 + 3]
                rgba[i + 3] = 255
            elif color == 0:
                rgba[i:i + 3] = bytes([row[x]]) * 3
                rgba[i + 3] = 255
            elif color == 3:
                p = row[x] * 3
                rgba[i:i + 3] = palette[p:p + 3]
                rgba[i + 3] = 255
            else:
                rgba[i:i + 3] = bytes([row[x * 2]]) * 3
                rgba[i + 3] = row[x * 2 + 1]
    return width, height, rgba


def _rain_level(r, g, b, a):
    if a < 40:
        return 0
    if r > 180 and g < 120:
        return 3
    if r > 160 and g > 140:
        return 2
    if g > 80 or b > 80:
        return 1
    return 0


_radar = {"path": "", "checked": 0}


def _radar_path():
    now = time.monotonic()
    if _radar["path"] and now - _radar["checked"] < 120:
        return _radar["path"]
    maps = json.loads(fetch("https://api.rainviewer.com/public/weather-maps.json"))
    past = maps.get("radar", {}).get("past") or []
    if not past:
        raise ValueError("No weather radar")
    _radar["path"] = past[-1]["path"]
    _radar["checked"] = now
    return _radar["path"]


def _cloud_level(value):
    if value < 48:
        return 0
    if value < 120:
        return 1
    if value < 180:
        return 2
    return 3


def _smooth_grid(grid, passes=2):
    cells = list(grid)
    for _ in range(passes):
        nxt = [0] * 4096
        for y in range(64):
            for x in range(64):
                total = count = 0
                for dy in range(-2, 3):
                    yy = y + dy
                    if yy < 0 or yy > 63:
                        continue
                    for dx in range(-2, 3):
                        xx = x + dx
                        if xx < 0 or xx > 63:
                            continue
                        total += cells[yy * 64 + xx]
                        count += 1
                nxt[y * 64 + x] = total // count
        cells = nxt
    return cells


def _sample_grid(grid, x, y):
    x = min(63.0, max(0.0, x))
    y = min(63.0, max(0.0, y))
    x0, y0 = int(x), int(y)
    x1, y1 = min(63, x0 + 1), min(63, y0 + 1)
    fx, fy = x - x0, y - y0
    v00 = grid[y0 * 64 + x0]
    v10 = grid[y0 * 64 + x1]
    v01 = grid[y1 * 64 + x0]
    v11 = grid[y1 * 64 + x1]
    top = v00 + (v10 - v00) * fx
    bot = v01 + (v11 - v01) * fx
    return top + (bot - top) * fy


def render_cloud_weather(grid, nm):
    """Turn the simulator 64x64 weather-radar grid into the cube overlay.

    Row 0 is the north edge of the requested box, column 0 is the west edge.
    The raw cells are noisy, so they are blurred and scaled smoothly.
    """
    cells = _smooth_grid(grid)
    levels = [0] * (SIZE * SIZE)
    for y in range(SIZE):
        gy = y * 63 / (SIZE - 1)
        for x in range(SIZE):
            gx = x * 63 / (SIZE - 1)
            levels[y * SIZE + x] = _cloud_level(_sample_grid(cells, gx, gy))
    return pack(levels)


class SimWeather:
    """Own SimConnect link so the flight loop is not blocked by radar reads."""

    def __init__(self):
        self.dll = None
        self.handle = ct.c_void_p()
        self.request = 80

    def close(self):
        if self.dll and self.handle:
            self.dll.Close(self.handle)
        self.dll = None
        self.handle = ct.c_void_p()

    def open(self):
        if self.dll and self.handle:
            return
        from SimConnect import SimConnect
        sim = SimConnect(auto_connect=False)
        dll, handle = sim.dll, sim.hSimConnect
        dll.GetNextDispatch.argtypes = [ct.c_void_p, ct.POINTER(ct.c_void_p), ct.POINTER(ct.c_uint32)]
        dll.GetNextDispatch.restype = ct.c_long
        dll.Open(ct.byref(handle), b"AeroCube weather radar", None, 0, None, 0)
        dll.WeatherRequestCloudState.argtypes = [
            ct.c_void_p, ct.c_uint32, ct.c_float, ct.c_float, ct.c_float,
            ct.c_float, ct.c_float, ct.c_float, ct.c_uint32]
        dll.WeatherRequestCloudState.restype = ct.c_long
        self.dll, self.handle, self.sim = dll, handle, sim

    def grid(self, lat, lon, nm, altitude):
        self.open()
        dlat = nm / 60
        dlon = nm / (60 * max(0.2, math.cos(math.radians(lat))))
        self.request = 80 + (self.request % 20)
        hr = self.dll.WeatherRequestCloudState(
            self.handle, self.request,
            lat - dlat, lon - dlon, max(0, altitude - 4000),
            lat + dlat, lon + dlon, altitude + 12000, 0)
        if hr != 0:
            raise OSError("Simulator weather radar request failed")
        pointer, length = ct.c_void_p(), ct.c_uint32()
        deadline = time.monotonic() + 1.5
        while time.monotonic() < deadline:
            if self.dll.GetNextDispatch(self.handle, ct.byref(pointer), ct.byref(length)) != 0 or not pointer.value:
                time.sleep(0.01)
                continue
            data = ct.string_at(pointer, length.value)
            if len(data) < 20 or struct.unpack_from("<I", data, 8)[0] != 11:
                continue
            size = struct.unpack_from("<I", data, 16)[0]
            if size >= 4096 and len(data) >= 20 + 4096:
                return data[20:20 + 4096]
        raise TimeoutError("Simulator weather radar timed out")


_sim_weather = SimWeather()


def render_weather(lat, lon, nm, altitude=3000):
    span = nm / 3440.065
    origin = math.radians(lat)
    z = max(0, min(7, round(math.log2(math.pi * math.cos(origin) / span))))
    n = 2 ** z
    path = _radar_path()
    levels = [0] * (SIZE * SIZE)
    for y in range(SIZE):
        north = (100 - y) / 100 * nm
        lat_p = lat + north / 60
        for x in range(SIZE):
            east = (x - 100) / 100 * nm
            lon_p = lon + east / (60 * max(0.2, math.cos(origin)))
            xf = n * (lon_p + 180) / 360
            yf = n * (1 - math.asinh(math.tan(math.radians(lat_p))) / math.pi) / 2
            tile_x, tile_y = int(math.floor(xf)) % n, int(math.floor(yf))
            if not hasattr(render_weather, "cache"):
                render_weather.cache = {}
            key = (path, z, tile_x, tile_y)
            if key not in render_weather.cache:
                url = f"https://tilecache.rainviewer.com{path}/256/{z}/{tile_x}/{tile_y}/2/1_1.png"
                render_weather.cache[key] = _png_rgba(fetch(url))
                if len(render_weather.cache) > 16:
                    render_weather.cache.pop(next(iter(render_weather.cache)))
            width, height, rgba = render_weather.cache[key]
            px = min(width - 1, max(0, int((xf - math.floor(xf)) * width)))
            py = min(height - 1, max(0, int((yf - math.floor(yf)) * height)))
            i = (py * width + px) * 4
            levels[y * SIZE + x] = _rain_level(rgba[i], rgba[i + 1], rgba[i + 2], rgba[i + 3])
    return pack(levels)


_stable = {"grid": None, "lat": 0.0, "lon": 0.0, "nm": 0}


def _average_grids(grids):
    count = len(grids)
    return bytes(sum(grid[i] for grid in grids) // count for i in range(4096))


def _shift_grid(grid, north_cells, east_cells):
    """Move a held north-up grid so it stays aligned after the aircraft moves."""
    north, east = int(round(north_cells)), int(round(east_cells))
    if north == 0 and east == 0:
        return grid
    shifted = bytearray(4096)
    for y in range(64):
        source_y = y - north
        if source_y < 0 or source_y > 63:
            continue
        for x in range(64):
            source_x = x - east
            if 0 <= source_x <= 63:
                shifted[y * 64 + x] = grid[source_y * 64 + source_x]
    return bytes(shifted)


def _hold_grid(previous, current):
    held = []
    for i in range(4096):
        delta = current[i] - previous[i]
        held.append(previous[i] if abs(delta) < 40 else previous[i] + delta // 4)
    return bytes(held)


def stable_grid(lat, lon, nm, altitude):
    """Average several simulator reads and hold the previous picture.

    A single cloud-state read changes shape even when the aircraft has not moved.
    """
    samples = [_sim_weather.grid(lat, lon, nm, altitude) for _ in range(4)]
    grid = _average_grids(samples)
    previous = _stable["grid"]
    if previous and _stable["nm"] == nm:
        span_lat = 2 * nm / 60
        span_lon = 2 * nm / (60 * max(0.2, math.cos(math.radians(lat))))
        previous = _shift_grid(previous, (lat - _stable["lat"]) / span_lat * 63,
                               (lon - _stable["lon"]) / span_lon * 63)
        grid = _hold_grid(previous, grid)
    _stable.update(grid=grid, lat=lat, lon=lon, nm=nm)
    return grid


def weather_span(nm):
    """Fetch a wider box than the screen so high sim rates can pan before a refresh."""
    return min(320, max(nm, int(nm) * 2))


def moved_nm(lat1, lon1, lat2, lon2):
    north = (lat2 - lat1) * 60
    east = (lon2 - lon1) * 60 * math.cos(math.radians(lat1))
    return math.hypot(north, east)


def render_radar(lat, lon, nm, altitude=3000):
    """Prefer a stabilized simulator weather picture. Fall back only if needed."""
    try:
        return render_cloud_weather(stable_grid(lat, lon, nm, altitude), nm)
    except Exception:
        _sim_weather.close()
        if _stable["grid"] and _stable["nm"] == nm:
            return render_cloud_weather(_stable["grid"], nm)
        return render_weather(lat, lon, nm)


def upload(host, packed, lat, lon, nm):
    for attempt in range(6):
        try:
            for offset in range(0, BYTES, 1000):
                body = urllib.parse.urlencode({
                    "layer": "wx",
                    "offset": offset,
                    "lat": f"{lat:.5f}",
                    "lon": f"{lon:.5f}",
                    "range": int(nm),
                    "pixels": packed[offset:offset + 1000].hex(),
                }).encode()
                request = urllib.request.Request(
                    f"http://{host}/ndmap", data=body, method="POST",
                    headers={"User-Agent": USER_AGENT, "X-AeroCube": "1",
                             "Content-Type": "application/x-www-form-urlencoded"})
                with urllib.request.urlopen(request, timeout=8) as response:
                    response.read()
            return
        except urllib.error.HTTPError as exc:
            if exc.code != 409 or attempt == 2:
                raise
            time.sleep(1.0)


class Surface:
    """Keep the cube weather radar current without slowing the simulator loop."""

    def __init__(self, cube, fetch_status=None):
        self.cube = cube
        self.lock = threading.Lock()
        self.sample = None
        self.last = None
        self.nav_range = 40
        threading.Thread(target=self._loop, daemon=True).start()

    def update(self, lat, lon, speed, altitude, on_ground):
        with self.lock:
            self.sample = (lat, lon, speed, altitude, on_ground)

    def _status_range(self, host):
        try:
            request = urllib.request.Request(f"http://{host}/status", headers={"User-Agent": USER_AGENT})
            with urllib.request.urlopen(request, timeout=4) as response:
                self.nav_range = int(json.loads(response.read()).get("navRange") or self.nav_range)
                return self.nav_range
        except (urllib.error.URLError, TimeoutError, ValueError, json.JSONDecodeError):
            return self.nav_range

    def _loop(self):
        while True:
            time.sleep(1)
            with self.lock:
                sample = self.sample
            host = self.cube.address[0] if self.cube and self.cube.address else None
            if not sample or not host:
                continue
            lat, lon, speed, altitude, on_ground = sample
            nm = self._status_range(host)
            span = weather_span(nm)
            # The cube pans inside the uploaded box. Refresh after part of that
            # margin is used, so x8 and x16 do not pull a new picture every few seconds.
            margin = max(4.0, (span - nm) / 3)
            moved = (self.last is None or self.last[2] != nm or
                     moved_nm(self.last[0], self.last[1], lat, lon) > margin)
            stale = self.last is None or time.monotonic() - self.last[3] > 90
            if not moved and not stale:
                continue
            try:
                upload(host, render_radar(lat, lon, span, altitude), lat, lon, span)
                self.last = (lat, lon, nm, time.monotonic(), span)
                print(f"Weather radar: {span} NM around {lat:.3f},{lon:.3f}", flush=True)
            except (urllib.error.URLError, TimeoutError, ValueError, OSError) as exc:
                print(f"Weather radar: {exc}", flush=True)
                time.sleep(8)
