"""Offline contract checks. No SimConnect installation, network or hardware needed."""

import contextlib
import ctypes as ct
import io
import json
import struct
import unittest
from types import SimpleNamespace

import flight_plan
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
    payload = struct.pack("<35d64s256s64s64s", heading, 245, 233, 3704, 260, 10000,
                          -1, 0, 1, 0, 25.25, 55.36, heading + 2, 1500, 4000,
                          1, 2, 82, 81, 0, 0, 70, 70, 0, 0, 400, 400, 0, 0,
                          0, 0, 0, 0, 0, 0,
                          b"OMDB\0ignored", b"Airbus A321", b"", b"")
    return struct.pack("<10I", 40 + len(payload), 0, 9, 1, 0, 1, 0, 1, 1, 39) + payload


PLN = """<?xml version="1.0" encoding="UTF-8"?>
<SimBase.Document Type="AceXML" version="1,0"><FlightPlan.FlightPlan>
<ATCWaypoint id="OMDB"><ATCWaypointType>Airport</ATCWaypointType>
<WorldPosition>N25° 15' 10.00",E55° 21' 52.00",+000062.00</WorldPosition><ICAO><ICAOIdent>OMDB</ICAOIdent></ICAO></ATCWaypoint>
<ATCWaypoint id="ALPHA"><WorldPosition>N25° 45' 0.00",E55° 21' 52.00",+000000.00</WorldPosition></ATCWaypoint>
<ATCWaypoint id="BRAVO"><WorldPosition>N26° 15' 0.00",E55° 51' 52.00",+000000.00</WorldPosition></ATCWaypoint>
<ATCWaypoint id="OOMS"><WorldPosition>N23° 35' 0.00",W58° 17' 0.00",+000000.00</WorldPosition><ICAO><ICAOIdent>OOMS</ICAOIdent></ICAO></ATCWaypoint>
</FlightPlan.FlightPlan></SimBase.Document>""".encode("utf-8")


class BridgeTests(unittest.TestCase):
    def test_latest_sample_and_companion_protocol(self):
        dll = FakeDispatch(response(210), response(226))
        sample = bridge.read_sample(SimpleNamespace(dll=dll, hSimConnect=42))
        self.assertEqual(dll.requests, [(42, 1, 1, 0, 0)])
        packet = bridge.telemetry(sample)
        raw, switches = bridge.encode(packet, bridge.preset_for(sample[bridge.IDENTITY]), "aircraftlights")
        body = json.loads(raw)
        self.assertEqual({k: body[k] for k in body if k not in ("pwr", "n1", "rng", "left", "low")}, {
            "hdg": 226, "sel": 245, "dtk": 233, "wpt": "OMDB", "dist": 2,
            "gs": 260, "alt": 10000, "fuel": 38, "nav": 1, "beacon": 0, "strobe": 1, "taxi": 0,
        })
        # 1500 gal at 800 gph and 260 kt is about 488 NM, far more than the 2 NM left.
        self.assertEqual((body["n1"], body["low"], body["left"]), (1, 0, 2))
        self.assertEqual(body["pwr"], 82)
        self.assertGreater(body["rng"], 400)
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

    def test_flight_plan_parse(self):
        route = flight_plan.parse_pln(PLN)
        self.assertEqual([p[0] for p in route], ["OMDB", "ALPHA", "BRAVO", "OOMS"])
        self.assertAlmostEqual(route[0][1], 25 + 15 / 60 + 10 / 3600)
        self.assertAlmostEqual(route[3][2], -(58 + 17 / 60))
        with self.assertRaises(ValueError):
            flight_plan.parse_pln(b"<SimBase.Document><FlightPlan.FlightPlan/></SimBase.Document>")

    def test_tracker_sequences_and_rejects_other_flights(self):
        route = flight_plan.parse_pln(PLN)[:3]
        tracker = flight_plan.Tracker(route)
        self.assertEqual(tracker.update(25.26, 55.3644), 1)   # just after departure
        self.assertEqual(tracker.update(25.60, 55.3644), 1)   # mid-leg
        self.assertEqual(tracker.update(25.76, 55.3644), 2)   # abeam ALPHA: next is BRAVO
        self.assertEqual(tracker.update(25.70, 55.3644), 2)   # never steps backwards
        self.assertIsNone(tracker.update(40.0, 10.0))         # a plan for another flight

    def test_route_is_heading_up_and_starts_at_leg_origin(self):
        route = flight_plan.parse_pln(PLN)[:3]
        fields = flight_plan.route_fields(route, 1, 25.50, 55.3644, 0, 2)
        self.assertEqual(fields["wpt"], "ALPHA")
        self.assertAlmostEqual(fields["dist"], 15, delta=0.1)
        self.assertAlmostEqual(fields["dtk"], 358, delta=0.1)   # true north, 2° east variation
        self.assertEqual(fields["rn"], "OMDB ALPHA BRAVO")
        x0, y0, x1, y1, x2, y2 = fields["rt"]
        self.assertTrue(abs(x0) < 2 and -150 < y0 < -140)       # origin ~14.8 NM behind
        self.assertTrue(abs(x1) < 2 and 145 < y1 < 155)         # ALPHA ~15 NM ahead
        self.assertTrue(x2 > 250 and y2 > 400)                  # BRAVO ahead and to the right
        turned = flight_plan.route_fields(route, 1, 25.50, 55.3644, 90, 2)["rt"]
        self.assertTrue(turned[2] < -145 and abs(turned[3]) < 2)  # heading east: ALPHA on the left

    def test_telemetry_uses_plan_and_fits_cube_buffer(self):
        route = [("WP%d" % i, 25 + i * 0.2, 55 + i * 0.2) for i in range(40)]
        sample = list(bridge.demo_sample(0))
        sample[10:12] = [25.1, 55.1]
        packet = bridge.telemetry(sample, flight_plan.Tracker(route))
        self.assertEqual(packet["wpt"], "WP1")
        raw, _ = bridge.encode(packet, "b737", "aircraftlights")
        decoded = json.loads(raw)
        self.assertLessEqual(len(raw), bridge.PACKET_LIMIT)
        self.assertEqual(len(decoded["rt"]), 2 * len(decoded["rn"].split()))
        self.assertGreaterEqual(len(decoded["rn"].split()), 3)
        no_plan = bridge.telemetry(sample, flight_plan.Tracker([("A", 60, 10), ("B", 61, 10)]))
        self.assertEqual(no_plan["wpt"], "OMDB")
        self.assertNotIn("rt", no_plan)
        sample[14] = 0
        self.assertEqual(bridge.telemetry(sample)["fuel"], -1)

    def test_endurance_suggests_power_and_flags_short_fuel(self):
        sample = list(bridge.demo_sample(0))
        # Plenty of fuel for a short GPS leg: hold the current N1.
        ok = bridge.endurance(sample, 18, 265)
        self.assertEqual((ok["n1"], ok["low"], ok["pwr"]), (1, 0, 82))
        self.assertGreater(ok["rng"], 18)
        # Same burn, destination farther than current range but reachable if power comes down.
        sample[13] = 200          # gallons
        short = bridge.endurance(sample, 90, 265)
        self.assertEqual(short["low"], 0)
        self.assertLess(short["pwr"], 82)
        self.assertGreaterEqual(short["pwr"], bridge.POWER_FLOOR)
        # Left-hand range stays at the power now set, so it is still short of the route.
        self.assertLess(short["rng"], 90)
        # Destination beyond even the lowest usable power: more fuel is required.
        dry = bridge.endurance(sample, 400, 265)
        self.assertEqual((dry["low"], dry["pwr"]), (1, bridge.POWER_FLOOR))
        self.assertLess(dry["rng"], 400)
        # Slow or engines off: range is unknown and nothing is flagged short.
        self.assertEqual(bridge.endurance(sample, 90, 10)["rng"], -1)
        stopped = list(sample)
        stopped[25:29] = [0, 0, 0, 0]
        self.assertEqual(bridge.endurance(stopped, 90, 265)["low"], 0)

    def test_live_leg_follows_a_manual_waypoint(self):
        sample = list(bridge.demo_sample(0))
        sample[35] = b"ETNBR"
        sample[29:31] = [25.90, 55.10]
        sample[31:33] = [25.40, 55.30]
        sample[33] = 1
        sample[3] = flight_plan.distance_bearing(sample[10], sample[11], 25.90, 55.10)[0] * 1852
        plan = flight_plan.Tracker(flight_plan.parse_pln(PLN)[:3])
        packet = bridge.telemetry(sample, plan)
        self.assertEqual(packet["wpt"], "ETNBR")
        self.assertEqual(packet["man"], 1)
        self.assertEqual(packet["rn"].split()[-1], "ETNBR")
        # A planned fix keeps the rest of the route after it.
        sample[35] = b"ALPHA"
        sample[29:31] = [25.75, 55.3644]
        sample[10:12] = [25.50, 55.3644]
        sample[3] = flight_plan.distance_bearing(25.50, 55.3644, 25.75, 55.3644)[0] * 1852
        planned = bridge.telemetry(sample, flight_plan.Tracker(flight_plan.parse_pln(PLN)[:3]))
        self.assertEqual(planned["wpt"], "ALPHA")
        self.assertEqual(planned["man"], 0)
        self.assertIn("BRAVO", planned["rn"])

    def test_atc_gps_name_keeps_the_next_waypoint(self):
        sample = list(bridge.demo_sample(0))
        sample[35] = b"ATC."
        sample[10:12] = [25.50, 55.3644]
        sample[29:31] = [25.75, 55.3644]          # GPS point is ALPHA
        sample[3] = flight_plan.distance_bearing(25.50, 55.3644, 25.75, 55.3644)[0] * 1852
        plan = flight_plan.Tracker(flight_plan.parse_pln(PLN)[:3])
        named = bridge.telemetry(sample, plan)
        self.assertEqual(named["wpt"], "ALPHA")
        self.assertNotEqual(named.get("man"), 1)
        self.assertIn("BRAVO", named["rn"])
        self.assertAlmostEqual(named["dist"], 15, delta=0.2)
        # A GPS point that is not a planned fix must not replace the plan with ATC.
        sample[29:31] = [25.55, 55.50]
        sample[3] = flight_plan.distance_bearing(25.50, 55.3644, 25.55, 55.50)[0] * 1852
        kept = bridge.telemetry(sample, flight_plan.Tracker(flight_plan.parse_pln(PLN)[:3]))
        self.assertEqual(kept["wpt"], "ALPHA")
        self.assertNotIn("ATC", kept.get("rn", ""))
        bare = bridge.telemetry(sample)
        self.assertEqual(bare["wpt"], "")

    def test_remaining_distance_follows_the_route_to_the_destination(self):
        route = flight_plan.parse_pln(PLN)[:3]
        left = flight_plan.remaining_nm(route, 1, 25.50, 55.3644)
        leg = flight_plan.distance_bearing(*route[1][1:], *route[2][1:])[0]
        self.assertAlmostEqual(left, 15 + leg, delta=0.4)

    def test_msfs_flight_file_route(self):
        # Bytes as MSFS writes them: cp1252 degree sign, decimal minutes, pseudo fixes between real ones.
        flt = ("[Main]\nTitle=x\n[ATC_Aircraft.0]\nActiveFlightPlan=False\n"
               "[ATC_RequestedFlightPlan.0]\nflightplan_version=2\n"
               "waypoint.0=OE, OERK, , OERK, A, N24\xb0 57.7667', E46\xb0 42.4833', +002021.92, , , , , , NONE\n"
               "waypoint.1=OE, ITUNI, , ITUNI, I, N25\xb0 30.9500', E47\xb0 58.0833', +030666.76, N687, , , , , NONE\n"
               "waypoint.2=, ALTC, , ALTC, G, N25\xb0 30.9500', E47\xb0 58.0833', +030666.76, , , , , , NONE\n"
               "waypoint.3=, ECLB, , EndOfClimbSection, E, N25\xb0 33.6746', E48\xb0 4.8021', +033000.00, , , , , , NONE\n"
               "waypoint.4=OB, BHR, , BHR, V, S26\xb0 15.5000', W50\xb0 39.3197', +008211.21, A453, , , , , NONE\n"
               "waypoint.5=, LAND, , TT:ATC.VFR_PATTERN.LANDING, P, N27\xb0 51.7693', E78\xb0 8.4765', +000597.52, , , , , , NONE\n"
               "waypoint.6=VI, VIAH, , VIAH, A, N27\xb0 51.6569', E78\xb0 8.8149', +000604.31, , , , , , NONE\n"
               "[Other]\nwaypoint.9=XX, NOPE, , NOPE, I, N1\xb0 0.0000', E1\xb0 0.0000', +0\n").encode("latin-1")
        route = flight_plan.parse_flt(flt)
        self.assertEqual([p[0] for p in route], ["OERK", "ITUNI", "BHR", "VIAH"])
        self.assertAlmostEqual(route[0][1], 24 + 57.7667 / 60)
        self.assertAlmostEqual(route[0][2], 46 + 42.4833 / 60)
        self.assertAlmostEqual(route[2][1], -(26 + 15.5 / 60))   # southern/western hemispheres
        self.assertAlmostEqual(route[2][2], -(50 + 39.3197 / 60))
        with self.assertRaises(ValueError):
            flight_plan.parse_flt(b"[Main]\n[ATC_RequestedFlightPlan.0]\nflightplan_version=2\n")
        active = flt.replace(b"[Main]", b"[ATC_ActiveFlightPlan.0]\n"
                             b"waypoint.0=OE, AAA, , AAA, A, N10\xb0 0.0000', E10\xb0 0.0000', +0\n"
                             b"waypoint.1=OE, BBB, , BBB, I, N11\xb0 0.0000', E10\xb0 0.0000', +0\n[Main]")
        self.assertEqual([p[0] for p in flight_plan.parse_flt(active)], ["AAA", "BBB"])
        self.assertTrue(all(isinstance(path, type(flight_plan.Path())) for path in flight_plan.msfs_flight_files()))

    def test_simbrief_ofp_becomes_route_and_wins_over_pln(self):
        def fix(ident, lat, lon):
            return {"ident": ident, "pos_lat": str(lat), "pos_long": str(lon)}
        ofp = {
            "params": {"request_id": "101"},
            "origin": {"icao_code": "OMDB", "pos_lat": "25.25", "pos_long": "55.36"},
            "destination": {"icao_code": "OOMS", "pos_lat": "23.59", "pos_long": "58.28"},
            "navlog": {"fix": [fix("DESDI", 25.5, 55.4), fix("TOC", 25.6, 55.5),
                               fix("ITLAS", 25.0, 56.5), fix("OOMS", 23.59, 58.28)]},
        }
        self.assertEqual([p[0] for p in flight_plan.parse_simbrief(ofp)], ["OMDB", "DESDI", "ITLAS", "OOMS"])
        single = {**ofp, "navlog": {"fix": fix("DESDI", 25.5, 55.4)}}
        self.assertEqual([p[0] for p in flight_plan.parse_simbrief(single)], ["OMDB", "DESDI", "OOMS"])

        replies = [ofp, ValueError("Error: Unknown UserID"), ofp]
        def fetch():
            reply = replies.pop(0)
            if isinstance(reply, Exception):
                raise reply
            return reply
        source = flight_plan.SimBriefSource("12345", fetch=fetch, start=False)
        self.assertIn("userid=12345", source.url)
        self.assertIn("username=omar", flight_plan.SimBriefSource("omar", fetch=fetch, start=False).url)
        output = io.StringIO()
        with contextlib.redirect_stdout(output):
            source.refresh()
            first = source.current()
            source.refresh()   # a failed refresh keeps the last good plan
            source.refresh()   # same request_id: not reloaded
        self.assertIs(source.current(), first)
        self.assertEqual(output.getvalue().splitlines(),
                         ["SimBrief plan: OMDB -> OOMS (4 waypoints)",
                          "SimBrief unavailable: Error: Unknown UserID"])

        sample = list(bridge.demo_sample(0))
        sample[10:12] = [25.3, 55.37]
        pln = flight_plan.Tracker(flight_plan.parse_pln(PLN))
        self.assertEqual(bridge.telemetry(sample, [first, pln])["wpt"], "DESDI")
        self.assertEqual(bridge.telemetry(sample, [None, pln])["wpt"], "ALPHA")

    def test_invalid_data(self):
        sample = list(bridge.demo_sample(0))
        sample[3] = float("nan")
        with self.assertRaises(ValueError):
            bridge.telemetry(sample)


if __name__ == "__main__":
    unittest.main()
