"""Tests for the app's track guessing (skipped where Tk isn't installed)."""
import os
import sys
import unittest

sys.path.insert(0, os.path.join(os.path.dirname(__file__), ".."))
try:
    import bounce_app as ba
except ImportError:  # no tkinter
    ba = None


@unittest.skipIf(ba is None, "tkinter not available")
class Guessing(unittest.TestCase):
    def tracks(self, *specs):
        return [ba.core.TrackState(n, t, False, False) for n, t in specs]

    def test_stems(self):
        g = ba.guess_stems(self.tracks(
            ("Kick In", "AudioTrack"), ("OH L", "AudioTrack"),
            ("BV 1", "AudioTrack"), ("Lead Vox", "AudioTrack"),
            ("Bass DI", "AudioTrack"), ("Shaker", "AudioTrack"),
            ("Drums Bus", "Aux"), ("Verb Vox", "AudioTrack"),
        ), ba.STEM_TYPES)
        self.assertEqual(g["Drums"], ["Kick In", "OH L"])
        self.assertEqual(g["Backing Vocals"], ["BV 1"])
        self.assertEqual(g["Lead Vocals"], ["Lead Vox"])
        self.assertEqual(g["Percussion"], ["Shaker"])
        self.assertEqual(g["Bass"], ["Bass DI"])

    def test_returns(self):
        r = ba.guess_returns(self.tracks(("Verb Plate", "Aux"), ("Delay 1/4", "Aux"),
                                         ("Drums Bus", "Aux"), ("Verb Vox", "AudioTrack")))
        self.assertEqual(r, ["Verb Plate", "Delay 1/4"])


if __name__ == "__main__":
    unittest.main()
