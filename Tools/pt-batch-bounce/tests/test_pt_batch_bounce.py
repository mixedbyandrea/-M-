"""Offline tests: a fake Pro Tools stands in for the PTSL connection."""
import os
import sys
import tempfile
import unittest

sys.path.insert(0, os.path.join(os.path.dirname(__file__), ".."))
import pt_batch_bounce as pbb  # noqa: E402

EXAMPLE = os.path.join(os.path.dirname(__file__), "..", "bounce.example.toml")


class FakePT:
    def __init__(self, out_dir):
        self.out_dir = out_dir
        self.state = {
            "Kick": [False, False], "Snare": [False, False],
            "Drums Bus": [False, False], "Bass Bus": [False, False],
            "Gtr Bus": [False, False], "Keys Bus": [False, False],
            "Synth Pad": [False, False], "Lead Vox Explicit": [False, False],
            "Lead Vox Clean": [True, False], "BV 1": [False, False],
            "BV 2": [False, False], "Vox Bus": [False, False],
            "Vox FX Verb": [False, False], "Vox VCA": [False, False],
        }
        self.bounces = []  # (name, muted set, soloed set)

    def tracks(self):
        return [pbb.TrackState(n, "Aux", m, s) for n, (m, s) in self.state.items()]

    def session_name(self):
        return "Session.ptx"

    def session_path(self):
        return os.path.join(self.out_dir, "Session.ptx")

    def session_sample_rate(self):
        return 48000

    def set_mute(self, names, v):
        for n in names:
            self.state[n][0] = v

    def set_solo(self, names, v):
        for n in names:
            self.state[n][1] = v

    def select_song(self, song):
        return ("01:00:00:00", "01:03:00:00")

    def bounce(self, name, fmt, directory, sources, offline):
        self.bounces.append((
            name,
            {n for n, (m, _) in self.state.items() if m},
            {n for n, (_, s) in self.state.items() if s},
        ))


class Test(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.mkdtemp()
        self.cfg = pbb.load_config(EXAMPLE)
        self.cfg.output_dir = self.tmp
        self.cfg.pause_between = 0
        self.pt = FakePT(self.tmp)

    def run_all(self, **kw):
        return pbb.Runner(self.cfg, self.pt, log=lambda *a: None, **kw).run()

    def by_version(self):
        return {b[0].split("_")[1] + ("_MP3" if b[0].endswith("_MP3") else ""): b
                for b in self.pt.bounces}

    def test_versions_and_restore(self):
        before = {k: list(v) for k, v in self.pt.state.items()}
        self.assertEqual(self.run_all(), 0)
        b = self.by_version()
        # 4 versions x 2 formats + Clean (wav) + 4 stems (wav)
        self.assertEqual(len(self.pt.bounces), 13)
        self.assertEqual(b["Main"][1], {"Lead Vox Clean"})
        self.assertTrue({"Lead Vox Explicit", "BV 1", "BV 2", "Vox VCA"}
                        <= b["Instrumental"][1])
        self.assertEqual(b["A Cappella"][2],
                         {"Lead Vox Explicit", "Lead Vox Clean", "BV 1",
                          "BV 2", "Vox FX Verb"})
        self.assertNotIn("BV 1", b["TV"][1])
        self.assertEqual(b["Clean"][1], {"Lead Vox Explicit"})
        self.assertEqual(b["STEM Music"][2], {"Gtr Bus", "Keys Bus", "Synth Pad"})
        # Versions don't leak into each other: TV has no solos left from A Cappella.
        self.assertEqual(b["TV"][2], set())
        self.assertEqual(self.pt.state, before)
        self.assertTrue(any(f.endswith(".txt") for f in os.listdir(self.tmp)))

    def test_only_and_dry_run(self):
        self.assertEqual(self.run_all(only=["main"], dry_run=True), 0)
        self.assertEqual(self.pt.bounces, [])
        self.run_all(only=["Main"])
        self.assertEqual(len(self.pt.bounces), 2)

    def test_name_sanitising(self):
        self.assertEqual(pbb.render_name("{a}:{b}", a="x/y", b="z"), "x-y-z")


if __name__ == "__main__":
    unittest.main()
