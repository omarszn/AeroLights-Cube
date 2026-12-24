"""Offline contract checks. No SimConnect installation, network or hardware needed."""

import contextlib
import ctypes as ct
import io
import json
import struct
import unittest
from types import SimpleNamespace

import msfs_bridge as bridge


class FakeDispatch:
    def __init__(self, *responses):
        self.queue = list(responses)
        self.requests = []

    def RequestDataOnSimObjectType(self, *args):
        self.requests.append(args)

    def GetNextDispatch(self, handle, ptr, length):
        if not self.queue:
            return -1
        raw = self.queue.pop(0)
        self.buffer = ct.create_string_buffer(raw)
        ct.cast(ptr, ct.POINTER(ct.c_void_p))[0] = ct.addressof(self.buffer)
        ct.cast(length, ct.POINTER(ct.c_uint32))[0] = len(raw)
        return 0


def response(heading):
    # SDK layout independent of the bridge's format generator.
    payload = struct.pack("<10d64s256s64s64s", heading, 245, 233, 3704, 260, 10000,
                          -1, 0, 1, 0, b"OMDB\0ignored", b"Airbus A321", b"", b"")
    return struct.pack("<10I", 40 + len(payload), 0, 9, 1, 0, 1, 0, 1, 1, 14) + payload


class BridgeTests(unittest.TestCase):
    def test_latest_sample_and_companion_protocol(self):
        dll = FakeDispatch(response(210), response(226))
        sample = bridge.read_sample(SimpleNamespace(dll=dll, hSimConnect=42))
        self.assertEqual(dll.requests, [(42, 1, 1, 0, 0)])
        packet = bridge.telemetry(sample)
        raw, switches = bridge.encode(packet, bridge.preset_for(sample[11:]), "aircraftlights")
        self.assertEqual(json.loads(raw), {
            "hdg": 226, "sel": 245, "dtk": 233, "wpt": "OMDB", "dist": 2,
            "gs": 260, "alt": 10000, "nav": 1, "beacon": 0, "strobe": 1, "taxi": 0,
        })
        self.assertLess(len(raw), 512)
        self.assertEqual(switches, b"NAV=1 BCN=0 STR=1 ACFT=a320")

    def test_csv_order_and_heading_wrap(self):
        sample = list(bridge.demo_sample(7))
        sample[:3] = [-1, 360, 721]
        packet = bridge.telemetry(sample)
        self.assertEqual((packet["hdg"], packet["sel"], packet["dtk"]), (359, 0, 1))
        self.assertEqual(bridge.encode(packet, "b737", "csv")[1], b"1,1,0,1")

    def test_disconnect_does_not_replay_old_sample(self):
        dll = FakeDispatch(response(230), struct.pack("<3I", 12, 0, 3))
        with self.assertRaises(ConnectionError):
            bridge.read_sample(SimpleNamespace(dll=dll, hSimConnect=42))

    def test_waiting_for_msfs_is_quiet_and_announced_once(self):
        refused = OSError("Unspecified error")
        refused.winerror = bridge.E_FAIL
        self.assertEqual(bridge.failure_message(refused, False), bridge.WAITING)
        self.assertEqual(bridge.failure_message(refused, True), "MSFS disconnected. " + bridge.WAITING)
        self.assertEqual(bridge.failure_message(ConnectionError("MSFS exited"), True),
                         "MSFS exited. " + bridge.WAITING)
        # A genuine setup problem must stay visible, not look like "waiting".
        self.assertIn("retrying", bridge.failure_message(FileNotFoundError("SimConnect.dll"), False))
        output = io.StringIO()
        bridge._last_status = None
        with contextlib.redirect_stdout(output):
            for _ in range(20):
                bridge.announce(bridge.WAITING)
            bridge.announce("MSFS connected - sending flight data")
            bridge.announce(bridge.WAITING)
        self.assertEqual(output.getvalue().splitlines(),
                         [bridge.WAITING, "MSFS connected - sending flight data", bridge.WAITING])

    def test_lights_switch_off_when_sim_goes_away(self):
        self.assertEqual(bridge.lights_off_payload("aircraftlights"), b"NAV=0 BCN=0 STR=0")
        self.assertEqual(bridge.lights_off_payload("csv"), b"0,0,0,0")
        sent = []
        sock = SimpleNamespace(sendto=lambda data, address: sent.append((data, address)))
        lights = SimpleNamespace(address=("192.168.0.101", 4210), warn=print)
        with contextlib.redirect_stdout(io.StringIO()):
            bridge.switch_lights_off(sock, lights, "aircraftlights")
            bridge.switch_lights_off(sock, None, "aircraftlights")  # lights disabled
            bridge.switch_lights_off(sock, SimpleNamespace(address=None), "csv")  # unresolved
        self.assertEqual(sent, [(b"NAV=0 BCN=0 STR=0", ("192.168.0.101", 4210))] * 3)

    def test_invalid_data(self):
        sample = list(bridge.demo_sample(0))
        sample[3] = float("nan")
        with self.assertRaises(ValueError):
            bridge.telemetry(sample)


if __name__ == "__main__":
    unittest.main()
