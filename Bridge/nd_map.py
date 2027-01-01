"""Airport map and weather radar for the cube navigation screen.

The bridge rasterizes a north-up 200x200 picture around the aircraft and
uploads it to the cube. OpenFreeMap supplies runways and taxiways; RainViewer
supplies precipitation. The cube rotates the picture heading-up.
"""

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
USER_AGENT = "AeroLights-Cube/2.5.25 (github.com/omarszn/AeroLights-Cube)"


def fetch(url, timeout=12):
    request = urllib.request.Request(url, headers={"User-Agent": USER_AGENT})
    with urllib.request.urlopen(request, timeout=timeout) as response:
        return response.read()


def view_range(on_ground, speed, altitude, nav_range):
    if on_ground or speed < 40:
        return 1
    if altitude < 2500 and speed < 180:
        return 2
    return nav_range


def pack(levels):
    packed = bytearray(BYTES)
    for i, level in enumerate(levels):
        packed[i >> 2] |= (level & 3) << ((i & 3) * 2)
    return bytes(packed)


class _Reader:
    def __init__(self, buf):
        self.buf = buf
        self.pos = 0

    def read(self):
        value = shift = 0
        while self.pos < len(self.buf):
            byte = self.buf[self.pos]
            self.pos += 1
            value |= (byte & 127) << shift
            if byte < 128:
                return value
            shift += 7
            if shift > 63:
                break
        raise ValueError("Bad vector tile")

    def each(self, fn):
        while self.pos < len(self.buf):
            key = self.read()
            field, wire = key >> 3, key & 7
            if wire == 0:
                fn(field, self.read())
            elif wire == 2:
                length = self.read()
                end = self.pos + length
                if end > len(self.buf):
                    raise ValueError("Short vector tile")
                fn(field, self.buf[self.pos:end])
                self.pos = end
            elif wire in (1, 5):
                self.pos += wire
            else:
                raise ValueError("Unknown vector tile encoding")


def _project(lat, lon, span, z, x, y, extent, i, j):
    n = 2 ** z
    origin = math.radians(lat)
    merc_y = n * (1 - math.asinh(math.tan(math.radians(lat))) / math.pi) / 2
    # Tile-local mercator back to a local east/north offset, then to pixels.
    a = math.atan(math.sinh(math.pi * (1 - 2 * (y + j / extent) / n)))
    b = (x + i / extent - n * (lon + 180) / 360) * 2 * math.pi / n
    e = math.sin(b) * math.cos(a)
    u = math.cos(origin) * math.sin(a) - math.sin(origin) * math.cos(a) * math.cos(b)
    length = math.hypot(e, u)
    dot = math.sin(origin) * math.sin(a) + math.cos(origin) * math.cos(a) * math.cos(b)
    scale = 100 * math.atan2(length, dot) / (span * length) if length else 0
    return 100 + scale * e, 100 - scale * u


def _draw_tile(canvas, buf, lat, lon, span, z, x, y):
    layers = []

    def layer_field(field, value):
        if field == 3:
            layers.append(value)

    _Reader(buf).each(layer_field)
    for layer in layers:
        name, extent, features = "", 4096, []

        def meta(field, value, name_box=None):
            nonlocal name, extent
            if field == 1:
                name = value.decode("utf-8", "replace")
            elif field == 2:
                features.append(value)
            elif field == 5:
                extent = value

        _Reader(layer).each(meta)
        if name not in ("water", "waterway", "transportation", "aeroway", "landuse", "boundary"):
            continue
        for feature in features:
            kind, geometry = 0, b""

            def geom(field, value):
                nonlocal kind, geometry
                if field == 3:
                    kind = value
                elif field == 4:
                    geometry = value

            _Reader(feature).each(geom)
            if not geometry or kind not in (2, 3):
                continue
            reader = _Reader(geometry)
            points, i, j = [], 0, 0

            def delta():
                value = reader.read()
                return (value >> 1) ^ -(value & 1)

            try:
                while reader.pos < len(geometry):
                    command = reader.read()
                    op, count = command & 7, command >> 3
                    if op == 7:
                        if points:
                            canvas.append((name, kind, points))
                            points = []
                        continue
                    if op not in (1, 2):
                        raise ValueError("Bad geometry")
                    if op == 1 and points:
                        canvas.append((name, kind, points))
                        points = []
                    for _ in range(count):
                        i += delta()
                        j += delta()
                        points.append(_project(lat, lon, span, z, x, y, extent, i, j))
            except ValueError:
                continue
            if points:
                canvas.append((name, kind, points))


def _paint(shapes):
    # 0 empty, 1 ground, 2 pavement, 3 runway/taxiway.
    level = [1] * (SIZE * SIZE)

    def plot(x, y, value):
        if 0 <= x < SIZE and 0 <= y < SIZE:
            level[y * SIZE + x] = max(level[y * SIZE + x], value)

    def line(a, b, value, width):
        x0, y0 = a
        x1, y1 = b
        steps = max(1, int(max(abs(x1 - x0), abs(y1 - y0))))
        for step in range(steps + 1):
            x = x0 + (x1 - x0) * step / steps
            y = y0 + (y1 - y0) * step / steps
            for dx in range(-width, width + 1):
                for dy in range(-width, width + 1):
                    plot(int(round(x)) + dx, int(round(y)) + dy, value)

    def fill(points, value):
        if len(points) < 3:
            return
        ys = [p[1] for p in points]
        for y in range(max(0, int(min(ys))), min(SIZE, int(max(ys)) + 1)):
            nodes = []
            j = len(points) - 1
            for i, (x, py) in enumerate(points):
                xj, yj = points[j]
                if (py < y and yj >= y) or (yj < y and py >= y):
                    nodes.append(x + (y - py) / (yj - py) * (xj - x) if yj != py else x)
                j = i
            nodes.sort()
            for left, right in zip(nodes[0::2], nodes[1::2]):
                for x in range(max(0, int(left)), min(SIZE, int(right) + 1)):
                    plot(x, y, value)

    for name, kind, points in shapes:
        if name == "water":
            value = 0
        elif name == "aeroway":
            value = 3
        elif name in ("transportation", "landuse"):
            value = 2
        else:
            value = 1
        if kind == 3:
            fill(points, value)
        width = 1 if name == "aeroway" else 0
        for start, end in zip(points, points[1:]):
            line(start, end, 3 if name == "aeroway" else value, width)
    return level


_tile_url = None


def _vector_url():
    global _tile_url
    if _tile_url:
        return _tile_url
    meta = json.loads(fetch("https://tiles.openfreemap.org/planet"))
    url = meta["tiles"][0]
    if not url.startswith("https://tiles.openfreemap.org/"):
        raise ValueError("Unexpected map host")
    _tile_url = url
    return url


def render_map(lat, lon, nm):
    span = nm / 3440.065
    origin = math.radians(lat)
    if abs(origin) + span > math.radians(85):
        raise ValueError("Outside map coverage")
    z = max(0, min(14, round(math.log2(math.pi * math.cos(origin) / span))))
    n = 2 ** z
    mid = n * (lon + 180) / 360
    dx = n * math.asin(min(1, math.sin(span) / max(0.01, math.cos(origin)))) / (2 * math.pi)
    def tile_y(a):
        return n * (1 - math.asinh(math.tan(a)) / math.pi) / 2
    url = _vector_url()
    shapes = []
    y0, y1 = math.floor(tile_y(origin + span)), math.floor(tile_y(origin - span))
    x0, x1 = math.floor(mid - dx), math.floor(mid + dx)
    for y in range(y0, y1 + 1):
        for x in range(x0, x1 + 1):
            tile = fetch(url.replace("{z}", str(z)).replace("{x}", str((x + n) % n)).replace("{y}", str(y)))
            _draw_tile(shapes, tile, lat, lon, span, z, (x + n) % n, y)
    return pack(_paint(shapes))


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


def render_weather(lat, lon, nm):
    span = nm / 3440.065
    origin = math.radians(lat)
    z = max(0, min(7, round(math.log2(math.pi * math.cos(origin) / span))))
    n = 2 ** z
    path = _radar_path()
    levels = [0] * (SIZE * SIZE)
    # Sample the weather tile under each map pixel.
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


def upload(host, layer, packed, lat, lon, nm):
    for offset in range(0, BYTES, 1000):
        body = urllib.parse.urlencode({
            "layer": layer,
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


class Surface:
    """Keep the cube map current without slowing the simulator loop."""

    def __init__(self, cube, fetch_status=None):
        self.cube = cube
        self.lock = threading.Lock()
        self.sample = None
        self.last = None
        threading.Thread(target=self._loop, daemon=True).start()

    def update(self, lat, lon, speed, altitude, on_ground):
        with self.lock:
            self.sample = (lat, lon, speed, altitude, on_ground)

    def _status_range(self, host):
        try:
            request = urllib.request.Request(f"http://{host}/status", headers={"User-Agent": USER_AGENT})
            with urllib.request.urlopen(request, timeout=4) as response:
                return int(json.loads(response.read()).get("navRange") or 40)
        except (urllib.error.URLError, TimeoutError, ValueError, json.JSONDecodeError):
            return 40

    def _loop(self):
        import urllib.parse
        while True:
            time.sleep(1)
            with self.lock:
                sample = self.sample
            host = self.cube.address[0] if self.cube and self.cube.address else None
            if not sample or not host:
                continue
            lat, lon, speed, altitude, on_ground = sample
            nm = view_range(on_ground, speed, altitude, self._status_range(host))
            moved = self.last is None or self.last[2] != nm or abs(lat - self.last[0]) + abs(lon - self.last[1]) > 0.002
            stale_wx = self.last is None or time.monotonic() - self.last[3] > 180
            if not moved and not stale_wx:
                continue
            try:
                if moved:
                    upload(host, "map", render_map(lat, lon, nm), lat, lon, nm)
                if moved or stale_wx:
                    upload(host, "wx", render_weather(lat, lon, nm), lat, lon, nm)
                self.last = (lat, lon, nm, time.monotonic())
                print(f"Navigation map: {nm} NM around {lat:.3f},{lon:.3f}", flush=True)
            except (urllib.error.URLError, TimeoutError, ValueError, OSError) as exc:
                print(f"Navigation map: {exc}", flush=True)
                time.sleep(8)
