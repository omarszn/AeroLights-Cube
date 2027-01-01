"""Offline checks for the navigation map packer. No network required."""

import struct
import unittest
import zlib

import nd_map


def png_rgba(width, height, pixels):
    raw = b"".join(b"\x00" + pixels[y * width * 4:(y + 1) * width * 4] for y in range(height))
    def chunk(kind, body):
        return struct.pack(">I", len(body)) + kind + body + struct.pack(">I", zlib.crc32(kind + body) & 0xFFFFFFFF)
    return (b"\x89PNG\r\n\x1a\n" +
            chunk(b"IHDR", struct.pack(">IIBBBBB", width, height, 8, 6, 0, 0, 0)) +
            chunk(b"IDAT", zlib.compress(raw)) +
            chunk(b"IEND", b""))


class NdMapTests(unittest.TestCase):
    def test_pack_keeps_four_pixels_in_each_byte(self):
        levels = [0, 1, 2, 3] + [0] * (nd_map.SIZE * nd_map.SIZE - 4)
        packed = nd_map.pack(levels)
        self.assertEqual(len(packed), nd_map.BYTES)
        self.assertEqual(packed[0], 0b11100100)

    def test_simulator_weather_grid_becomes_radar_returns(self):
        grid = bytearray(4096)
        for y in range(8):
            for x in range(8):
                grid[y * 64 + x] = 220
        packed = nd_map.render_cloud_weather(bytes(grid), 20)
        self.assertEqual(len(packed), nd_map.BYTES)
        self.assertNotEqual(packed[0] & 3, 0)
        self.assertEqual(nd_map._cloud_level(0), 0)
        self.assertEqual(nd_map._cloud_level(200), 3)

    def test_repeated_weather_reads_are_averaged(self):
        first = bytes([40] * 4096)
        second = bytes([80] * 4096)
        third = bytes([120] * 4096)
        self.assertEqual(nd_map._average_grids([first, second, third])[0], 80)

    def test_weather_hold_keeps_the_previous_shape(self):
        previous = bytes([80] * 4096)
        noisy = bytes([120] * 4096)
        held = nd_map._hold_grid(previous, noisy)
        self.assertEqual(held[0], 90)
        close = nd_map._hold_grid(previous, bytes([100] * 4096))
        self.assertEqual(close[0], 80)

    def test_weather_box_is_wider_than_the_screen(self):
        self.assertEqual(nd_map.weather_span(40), 80)
        self.assertEqual(nd_map.weather_span(320), 320)
        self.assertGreater(nd_map.moved_nm(25.0, 55.0, 25.1, 55.0), 5)

    def test_held_weather_moves_with_the_aircraft(self):
        grid = bytearray(4096)
        grid[20 * 64 + 20] = 200
        shifted = nd_map._shift_grid(bytes(grid), 2, -1)
        self.assertEqual(shifted[22 * 64 + 19], 200)
        self.assertEqual(shifted[20 * 64 + 20], 0)

    def test_isolated_weather_cells_are_smoothed_away(self):
        grid = bytearray(4096)
        grid[32 * 64 + 32] = 255
        packed = nd_map.render_cloud_weather(bytes(grid), 20)
        self.assertEqual(sum(packed), 0)

    def test_png_reader_returns_rgba(self):
        pixels = bytes([10, 20, 30, 255, 40, 50, 60, 128])
        width, height, rgba = nd_map._png_rgba(png_rgba(2, 1, pixels))
        self.assertEqual((width, height), (2, 1))
        self.assertEqual(bytes(rgba), pixels)
