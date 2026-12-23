"""Offline tests for the two independent destinations."""

from types import SimpleNamespace
from unittest import TestCase
from unittest.mock import Mock, call

import msfs_bridge as bridge


class RoutingTests(TestCase):
    def setUp(self):
        self.sock = Mock()
        self.cube = SimpleNamespace(address=("192.168.0.102", 4211), warn=Mock())
        self.lights = SimpleNamespace(address=("192.168.0.101", 4210), warn=Mock())
        self.payloads = (b'{"hdg":226}', b"NAV=1 BCN=1 STR=0 ACFT=b737")

    def test_independent_ips_and_protocols(self):
        bridge.dispatch(self.sock, self.cube, self.lights, self.payloads)
        self.assertEqual(self.sock.sendto.call_args_list, [
            call(self.payloads[0], self.cube.address),
            call(self.payloads[1], self.lights.address),
        ])

    def test_same_ip_from_different_names_is_blocked(self):
        self.cube.address = (self.lights.address[0], 4211)
        bridge.dispatch(self.sock, self.cube, self.lights, self.payloads)
        self.sock.sendto.assert_not_called()
        self.cube.warn.assert_called_once()

    def test_resolution_failure_and_disabled_device(self):
        self.lights.address = None
        bridge.dispatch(self.sock, self.cube, self.lights, self.payloads)
        self.sock.sendto.assert_called_once_with(self.payloads[0], self.cube.address)
        self.sock.reset_mock()
        bridge.dispatch(self.sock, self.cube, None, self.payloads)
        self.sock.sendto.assert_called_once_with(self.payloads[0], self.cube.address)

    def test_cube_failure_does_not_block_lights(self):
        self.sock.sendto.side_effect = [OSError("offline"), None]
        bridge.dispatch(self.sock, self.cube, self.lights, self.payloads)
        self.cube.warn.assert_called_once()
        self.sock.sendto.assert_called_with(self.payloads[1], self.lights.address)

    def test_single_device_flags(self):
        self.assertFalse(bridge.parse_args(["--no-aerocube", "--lights"]).aerocube)
        self.assertFalse(bridge.parse_args(["--no-lights", "--aerocube"]).lights)
