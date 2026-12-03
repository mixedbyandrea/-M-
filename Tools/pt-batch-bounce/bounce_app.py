#!/usr/bin/env python3
"""
Batch Bounce -- desktop app for bouncing mix versions and stems from Pro Tools.

A step-by-step window over pt_batch_bounce.py. It connects to Pro Tools
through the Pro Tools Scripting SDK, so no SoundFlow or other host is needed.

    python3 bounce_app.py          # connect to the running Pro Tools
    python3 bounce_app.py --demo   # try the app with a made-up session
"""
from __future__ import annotations

import json
import os
import queue
import re
import subprocess
import sys
import threading
import time
import tkinter as tk
from tkinter import filedialog, messagebox, ttk
from types import SimpleNamespace
from typing import Dict, List, Optional

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import pt_batch_bounce as core  # noqa: E402

APP_TITLE = "Batch Bounce"
SETTINGS_PATH = os.path.join(os.path.expanduser("~"), ".batch_bounce.json")

# Stem types offered by default, with the words used to guess their tracks.
# Order matters: a track goes to the first type that matches it.
STEM_TYPES: Dict[str, List[str]] = {
    "Backing Vocals": ["bv", "bvs", "bgv", "bgvs", "backing", "harmony", "harm",
                       "choir", "bgs", "oohs", "aahs", "adlib", "adlibs"],
    "Lead Vocals": ["lead vox", "ld vox", "lead vocal", "lv", "vox", "vocal",
                    "vocals", "voc", "vocs"],
    "Percussion": ["perc", "shaker", "tamb", "tambourine", "conga", "congas",
                   "bongo", "bongos", "clap", "claps", "snap", "snaps",
                   "cowbell", "timbale"],
    "Drums": ["kick", "kik", "snare", "snr", "sn", "tom", "toms", "hat", "hats",
              "hh", "hihat", "overhead", "overheads", "oh", "ohs", "room",
              "rooms", "drum", "drums", "kit", "cymbal", "ride", "crash", "loop"],
    "Bass": ["bass", "sub", "808", "bs"],
    "Guitars": ["gtr", "gtrs", "guitar", "guitars", "ac gtr", "acoustic",
                "elec", "dist", "lead gtr"],
    "Keys": ["piano", "pno", "keys", "key", "rhodes", "wurli", "organ", "b3",
             "clav", "ep"],
    "Synths": ["synth", "synths", "pad", "pads", "arp", "pluck", "lead synth",
               "saw", "moog"],
    "Strings": ["string", "strings", "str", "violin", "vln", "viola", "vla",
                "cello", "vc", "orch"],
    "Brass": ["brass", "horn", "horns", "trumpet", "tpt", "trombone", "tbn",
              "sax", "flute"],
    "FX": ["fx", "sfx", "riser", "risers", "impact", "impacts", "sweep",
           "sweeps", "noise", "downlifter", "uplifter", "whoosh"],
}

RETURN_WORDS = ["verb", "reverb", "rev", "delay", "dly", "echo", "plate",
                "hall", "chamber", "slap", "return", "rtn"]

# Only real sources are guessed into stems; buses / VCAs are picked by hand.
SOURCE_TYPES = {"AudioTrack", "Instrument", "Midi"}


def tokens(name: str) -> List[str]:
    name = re.sub(r"([a-z])([A-Z])", r"\1 \2", name)
    return [t for t in re.split(r"[^a-z0-9]+", name.lower()) if t]


def matches(name: str, words: List[str]) -> bool:
    toks = tokens(name)
    joined = " ".join(toks)
    for w in words:
        if " " in w:
            if f" {w} " in f" {joined} ":
                return True
        elif w in toks:
            return True
    return False


def guess_stems(tracks: List[core.TrackState],
                stem_types: Dict[str, List[str]]) -> Dict[str, List[str]]:
    out: Dict[str, List[str]] = {k: [] for k in stem_types}
    for t in tracks:
        if t.type_name not in SOURCE_TYPES or matches(t.name, RETURN_WORDS):
            continue
        for stem, words in stem_types.items():
            if matches(t.name, words):
                out[stem].append(t.name)
                break
    return out


def guess_returns(tracks: List[core.TrackState]) -> List[str]:
    return [t.name for t in tracks
            if t.type_name == "Aux" and matches(t.name, RETURN_WORDS)]


def open_folder(path: str):
    try:
        if sys.platform == "darwin":
            subprocess.Popen(["open", path])
        elif sys.platform.startswith("win"):
            os.startfile(path)  # type: ignore[attr-defined]
        else:
            subprocess.Popen(["xdg-open", path])
    except Exception:
        pass


def load_settings() -> dict:
    try:
        with open(SETTINGS_PATH, encoding="utf-8") as f:
            return json.load(f)
    except Exception:
        return {}


def save_settings(data: dict):
    try:
        with open(SETTINGS_PATH, "w", encoding="utf-8") as f:
            json.dump(data, f, indent=2)
    except Exception:
        pass


# --------------------------------------------------------------------------
# Demo session (no Pro Tools needed)
# --------------------------------------------------------------------------


class DemoProTools:
    TRACKS = [
        ("Kick In", "AudioTrack"), ("Kick Out", "AudioTrack"),
        ("Snare Top", "AudioTrack"), ("Snare Btm", "AudioTrack"),
        ("Hats", "AudioTrack"), ("Tom 1", "AudioTrack"), ("Tom 2", "AudioTrack"),
        ("OH L", "AudioTrack"), ("OH R", "AudioTrack"), ("Room", "AudioTrack"),
        ("Shaker", "AudioTrack"), ("Tamb", "AudioTrack"),
        ("Bass DI", "AudioTrack"), ("Bass Amp", "AudioTrack"),
        ("Sub 808", "Instrument"), ("Gtr Rhythm L", "AudioTrack"),
        ("Gtr Rhythm R", "AudioTrack"), ("Lead Gtr", "AudioTrack"),
        ("Acoustic", "AudioTrack"), ("Piano", "AudioTrack"),
        ("Rhodes", "Instrument"), ("Synth Pad", "Instrument"),
        ("Arp", "Instrument"), ("Strings", "Instrument"),
        ("Riser FX", "AudioTrack"), ("Lead Vox", "AudioTrack"),
        ("Lead Vox Dbl", "AudioTrack"), ("Adlibs", "AudioTrack"),
        ("BV 1", "AudioTrack"), ("BV 2", "AudioTrack"),
        ("Harmony", "AudioTrack"), ("Drums Bus", "Aux"), ("Music Bus", "Aux"),
        ("Vox Bus", "Aux"), ("Verb Plate", "Aux"), ("Verb Hall", "Aux"),
        ("Delay 1/4", "Aux"), ("Drums VCA", "Vca"), ("Vox VCA", "Vca"),
    ]

    def __init__(self):
        self.state = {n: [False, False, False] for n, _ in self.TRACKS}
        self.types = dict(self.TRACKS)

    def close(self):
        pass

    def session_name(self):
        return "Demo Song.ptx"

    def session_path(self):
        return os.path.join(os.path.expanduser("~"), "Demo Song", "Demo Song.ptx")

    def session_sample_rate(self):
        return 48000

    def tracks(self):
        return [core.TrackState(n, self.types[n], *v) for n, v in self.state.items()]

    def memory_locations(self):
        mk = lambda n, nm, a, b: SimpleNamespace(number=n, name=nm,
                                                 start_time=a, end_time=b)
        return [mk(1, "Full Song", "01:00:00:00", "01:03:32:10"),
                mk(2, "Radio Edit", "01:00:12:00", "01:03:02:00"),
                mk(3, "Chorus", "01:01:05:00", "01:01:05:00")]

    def set_mute(self, names, v):
        for n in names:
            self.state[n][0] = v

    def set_solo(self, names, v):
        for n in names:
            self.state[n][1] = v

    def set_solo_safe(self, names, v):
        for n in names:
            self.state[n][2] = v

    def select_song(self, song):
        loc = next((m for m in self.memory_locations() if m.name == song.marker),
                   None)
        return (loc.start_time, loc.end_time) if loc else (
            "01:00:00:00", "01:03:00:00")

    def bounce(self, name, fmt, directory, sources, offline):
        time.sleep(0.35)  # pretend to bounce; nothing is written in demo mode


# --------------------------------------------------------------------------
# Reusable dialogs
# --------------------------------------------------------------------------


class TrackPicker(tk.Toplevel):
    """Modal dialog: tick tracks from the session, with a search filter."""

    def __init__(self, parent, title: str, tracks: List[core.TrackState],
                 selected: List[str], prompt: str = ""):
        super().__init__(parent)
        self.title(title)
        self.transient(parent)
        self.resizable(True, True)
        self.geometry("460x580")
        self.result: Optional[List[str]] = None
        self.tracks = tracks
        self.vars = {t.name: tk.BooleanVar(value=t.name in selected) for t in tracks}

        frm = ttk.Frame(self, padding=12)
        frm.pack(fill="both", expand=True)
        if prompt:
            ttk.Label(frm, text=prompt, wraplength=400).pack(anchor="w", pady=(0, 8))

        top = ttk.Frame(frm)
        top.pack(fill="x")
        ttk.Label(top, text="Search:").pack(side="left")
        self.filter = tk.StringVar()
        ent = ttk.Entry(top, textvariable=self.filter)
        ent.pack(side="left", fill="x", expand=True, padx=6)
        self.filter.trace_add("write", lambda *_: self.refresh())
        self.only_sel = tk.BooleanVar()
        ttk.Checkbutton(top, text="Ticked only", variable=self.only_sel,
                        command=self.refresh).pack(side="left")

        bar = ttk.Frame(frm)
        bar.pack(side="bottom", fill="x")
        ttk.Button(bar, text="Cancel", command=self.destroy).pack(side="right")
        ttk.Button(bar, text="OK", command=self.ok).pack(side="right", padx=4)
        sel = ttk.Frame(frm)
        sel.pack(side="bottom", fill="x", pady=(0, 8))
        ttk.Button(sel, text="Tick shown", command=lambda: self.set_shown(True)).pack(side="left")
        ttk.Button(sel, text="Untick shown", command=lambda: self.set_shown(False)).pack(side="left", padx=4)
        self.count = ttk.Label(sel)
        self.count.pack(side="left", padx=8)

        box, self.canvas, self.inner = _scrollable(frm)
        box.pack_configure(pady=8)

        for v in self.vars.values():
            v.trace_add("write", lambda *_: self.update_count())
        self.refresh()
        self.bind("<Return>", lambda e: self.ok())
        self.bind("<Escape>", lambda e: self.destroy())
        ent.focus_set()
        _center(self, parent)
        self.grab_set()
        self.wait_window()

    def shown(self):
        f = self.filter.get().lower()
        return [t for t in self.tracks
                if (not f or f in t.name.lower())
                and (not self.only_sel.get() or self.vars[t.name].get())]

    def refresh(self):
        for w in self.inner.winfo_children():
            w.destroy()
        for t in self.shown():
            row = ttk.Frame(self.inner)
            row.pack(fill="x", anchor="w")
            ttk.Checkbutton(row, text=t.name, variable=self.vars[t.name]).pack(side="left")
            ttk.Label(row, text=_type_label(t.type_name),
                      foreground="#888").pack(side="left", padx=6)
        self.canvas.yview_moveto(0)
        self.update_count()

    def update_count(self):
        n = sum(v.get() for v in self.vars.values())
        self.count.configure(text=f"{n} ticked")

    def set_shown(self, value: bool):
        for t in self.shown():
            self.vars[t.name].set(value)

    def ok(self):
        self.result = [t.name for t in self.tracks if self.vars[t.name].get()]
        self.destroy()


class AskText(tk.Toplevel):
    def __init__(self, parent, title, prompt, initial=""):
        super().__init__(parent)
        self.title(title)
        self.transient(parent)
        self.resizable(False, False)
        self.result: Optional[str] = None
        frm = ttk.Frame(self, padding=14)
        frm.pack(fill="both")
        ttk.Label(frm, text=prompt).pack(anchor="w")
        self.var = tk.StringVar(value=initial)
        ent = ttk.Entry(frm, textvariable=self.var, width=36)
        ent.pack(fill="x", pady=8)
        bar = ttk.Frame(frm)
        bar.pack(fill="x")
        ttk.Button(bar, text="Cancel", command=self.destroy).pack(side="right")
        ttk.Button(bar, text="OK", command=self.ok).pack(side="right", padx=4)
        self.bind("<Return>", lambda e: self.ok())
        self.bind("<Escape>", lambda e: self.destroy())
        ent.focus_set()
        ent.select_range(0, "end")
        _center(self, parent)
        self.grab_set()
        self.wait_window()

    def ok(self):
        v = self.var.get().strip()
        if v:
            self.result = v
        self.destroy()


def _type_label(t: str) -> str:
    return {"AudioTrack": "audio", "Aux": "aux", "Vca": "VCA", "Midi": "MIDI",
            "Instrument": "instrument", "BasicFolder": "folder",
            "RoutingFolder": "routing folder"}.get(t, t)


def _center(win, parent):
    win.update_idletasks()
    try:
        px, py = parent.winfo_rootx(), parent.winfo_rooty()
        pw, ph = parent.winfo_width(), parent.winfo_height()
        if pw < 50:
            raise ValueError
    except Exception:
        px, py = 0, 0
        pw, ph = win.winfo_screenwidth(), win.winfo_screenheight()
    w, h = win.winfo_width(), win.winfo_height()
    win.geometry(f"+{max(0, px + (pw - w) // 2)}+{max(0, py + (ph - h) // 3)}")


def _scrollable(parent):
    """A vertically scrolling frame whose content stretches to full width."""
    box = ttk.Frame(parent)
    box.pack(fill="both", expand=True)
    canvas = tk.Canvas(box, highlightthickness=0, borderwidth=0,
                       background=ttk.Style(parent).lookup("TFrame", "background"))
    sb = ttk.Scrollbar(box, orient="vertical", command=canvas.yview)
    inner = ttk.Frame(canvas)
    win = canvas.create_window((0, 0), window=inner, anchor="nw")
    inner.bind("<Configure>", lambda e: canvas.configure(
        scrollregion=canvas.bbox("all")))
    canvas.bind("<Configure>", lambda e: canvas.itemconfigure(win, width=e.width))
    canvas.configure(yscrollcommand=sb.set)
    canvas.pack(side="left", fill="both", expand=True)
    sb.pack(side="right", fill="y")
    _bind_wheel(canvas)
    return box, canvas, inner


def _bind_wheel(canvas):
    def on_wheel(e):
        delta = e.delta if sys.platform == "darwin" else e.delta // 120
        canvas.yview_scroll(-delta, "units")
    canvas.bind("<Enter>", lambda e: canvas.bind_all("<MouseWheel>", on_wheel))
    canvas.bind("<Leave>", lambda e: canvas.unbind_all("<MouseWheel>"))


# --------------------------------------------------------------------------
# Main wizard
# --------------------------------------------------------------------------


class App(tk.Tk):
    STEPS = ["Song", "Versions", "Stems", "Format", "Review"]

    def __init__(self, demo: bool = False, address: str = "localhost:31416"):
        super().__init__()
        self.title(APP_TITLE)
        self.geometry("780x660")
        self.minsize(700, 580)
        self.demo, self.address = demo, address
        self.pt = None
        self.settings = load_settings()
        self.withdraw()
        self.after(50, self.connect)

    # ---------------- connection ----------------
    def connect(self):
        if self.demo:
            self.pt = DemoProTools()
            return self.start()

        splash = tk.Toplevel(self)
        splash.title(APP_TITLE)
        splash.resizable(False, False)
        f = ttk.Frame(splash, padding=24)
        f.pack()
        ttk.Label(f, text="Connecting to Pro Tools…",
                  font=("TkDefaultFont", 13, "bold")).pack(pady=(0, 10))
        pb = ttk.Progressbar(f, mode="indeterminate", length=260)
        pb.pack()
        pb.start(12)
        _center(splash, self)

        result = {}

        def work():
            try:
                pt = _connect(self.address)
                result["name"] = pt.session_name()  # proves a session is open
                result["pt"] = pt
            except BaseException as e:  # sys.exit from core counts too
                result["err"] = str(e) or e.__class__.__name__

        th = threading.Thread(target=work, daemon=True)
        th.start()

        def poll():
            if th.is_alive():
                return self.after(100, poll)
            splash.destroy()
            if "pt" in result:
                self.pt = result["pt"]
                return self.start()
            choice = ConnectFailed(self, result.get("err", "")).choice
            if choice == "retry":
                self.connect()
            elif choice == "demo":
                self.demo = True
                self.pt = DemoProTools()
                self.start()
            else:
                self.destroy()
        poll()

    # ---------------- state ----------------
    def start(self):
        pt = self.pt
        self.session = os.path.splitext(pt.session_name())[0]
        self.tracks = pt.tracks()
        self.track_names = [t.name for t in self.tracks]
        try:
            self.locations = [m for m in pt.memory_locations()
                              if m.start_time and m.end_time
                              and m.start_time != m.end_time]
        except Exception:
            self.locations = []

        s = self.settings
        sess = s.get("sessions", {}).get(self.session, {})
        keep = lambda names: [n for n in names if n in self.track_names]

        self.stem_types: Dict[str, List[str]] = dict(STEM_TYPES)
        for name in s.get("custom_stems", []):
            self.stem_types.setdefault(name, [])
        guessed = guess_stems(self.tracks, self.stem_types)
        saved = sess.get("stems", {})
        self.stem_tracks = {k: keep(saved[k]) if k in saved else guessed.get(k, [])
                            for k in self.stem_types}
        on = sess.get("stems_on")
        self.stem_on = {k: tk.BooleanVar(value=(k in on) if on is not None
                                         else bool(self.stem_tracks[k]))
                        for k in self.stem_types}

        self.lead_vox = keep(sess.get("lead_vox", guessed.get("Lead Vocals", [])))
        self.bvs = keep(sess.get("bvs", guessed.get("Backing Vocals", [])))
        self.returns = keep(sess.get("returns", guess_returns(self.tracks)))

        vers = s.get("versions", ["Main", "Instrumental", "A Cappella", "TV"])
        self.ver_on = {v: tk.BooleanVar(value=v in vers) for v in
                       ["Main", "Instrumental", "A Cappella", "TV",
                        "Lead Vocal Only", "No Backing Vocals"]}
        self.custom_versions: List[dict] = sess.get("custom_versions", [])

        self.range_mode = tk.StringVar(value="selection" if not self.locations
                                       else s.get("range_mode", "locations"))
        self.loc_on = {m.name: tk.BooleanVar(value=True) for m in self.locations}

        self.fmt_wav = tk.BooleanVar(value=s.get("wav", True))
        self.fmt_aif = tk.BooleanVar(value=s.get("aif", False))
        self.fmt_mp3 = tk.BooleanVar(value=s.get("mp3", True))
        self.bits = tk.StringVar(value=s.get("bits", "24-bit"))
        self.rate = tk.StringVar(value=s.get("rate", "Session rate"))
        self.stems_wav_only = tk.BooleanVar(value=s.get("stems_wav_only", True))
        default_dir = os.path.join(os.path.dirname(pt.session_path()), "Bounced Files")
        self.out_dir = tk.StringVar(value=default_dir)
        self.template = tk.StringVar(value=s.get("template", "{song} - {version}"))
        self.stem_prefix = tk.StringVar(value=s.get("stem_prefix", "Stem "))
        self.source = tk.StringVar(value=s.get("source", "Out 1-2"))
        self.source_type = tk.StringVar(value=s.get("source_type", "Output"))
        self.offline = tk.BooleanVar(value=s.get("offline", True))
        self.overwrite = tk.BooleanVar(value=s.get("overwrite", False))

        self.build_ui()
        self.deiconify()
        self.show(0)

    def remember(self):
        s = self.settings
        s.update({
            "versions": [k for k, v in self.ver_on.items() if v.get()],
            "range_mode": self.range_mode.get(),
            "wav": self.fmt_wav.get(), "aif": self.fmt_aif.get(),
            "mp3": self.fmt_mp3.get(), "bits": self.bits.get(),
            "rate": self.rate.get(), "stems_wav_only": self.stems_wav_only.get(),
            "template": self.template.get(), "stem_prefix": self.stem_prefix.get(),
            "source": self.source.get(), "source_type": self.source_type.get(),
            "offline": self.offline.get(), "overwrite": self.overwrite.get(),
            "custom_stems": [k for k in self.stem_types if k not in STEM_TYPES],
        })
        if not self.demo:
            s.setdefault("sessions", {})[self.session] = {
                "stems": self.stem_tracks,
                "stems_on": [k for k, v in self.stem_on.items() if v.get()],
                "lead_vox": self.lead_vox, "bvs": self.bvs,
                "returns": self.returns, "custom_versions": self.custom_versions,
            }
        save_settings(s)

    # ---------------- layout ----------------
    def build_ui(self):
        style = ttk.Style(self)
        if sys.platform.startswith("linux") and "clam" in style.theme_names():
            style.theme_use("clam")
        style.configure("Step.TLabel", foreground="#888")
        style.configure("StepOn.TLabel", font=("TkDefaultFont", 10, "bold"))
        style.configure("H.TLabel", font=("TkDefaultFont", 15, "bold"))
        style.configure("Sub.TLabel", foreground="#666")

        head = ttk.Frame(self, padding=(16, 12, 16, 0))
        head.pack(fill="x")
        title = f"{self.session}" + ("   (demo session)" if self.demo else "")
        ttk.Label(head, text=title, style="Sub.TLabel").pack(side="right")
        self.step_labels = []
        for i, name in enumerate(self.STEPS):
            lbl = ttk.Label(head, text=f"{i + 1}. {name}", style="Step.TLabel")
            lbl.pack(side="left", padx=(0, 14))
            self.step_labels.append(lbl)
        ttk.Separator(self).pack(fill="x", pady=(10, 0))

        foot = ttk.Frame(self, padding=(16, 10))
        foot.pack(side="bottom", fill="x")
        ttk.Separator(self).pack(side="bottom", fill="x")
        self.body = ttk.Frame(self, padding=16)
        self.body.pack(fill="both", expand=True)
        ttk.Button(foot, text="Quit", command=self.quit_app).pack(side="left")
        self.next_btn = ttk.Button(foot, text="Next ›", command=self.next)
        self.next_btn.pack(side="right")
        self.back_btn = ttk.Button(foot, text="‹ Back", command=self.back)
        self.back_btn.pack(side="right", padx=6)
        self.protocol("WM_DELETE_WINDOW", self.quit_app)

        self.pages = [self.page_song, self.page_versions, self.page_stems,
                      self.page_format, self.page_review]

    def show(self, i: int):
        self.step = i
        for w in self.body.winfo_children():
            w.destroy()
        for j, lbl in enumerate(self.step_labels):
            lbl.configure(style="StepOn.TLabel" if j == i else "Step.TLabel")
        self.back_btn.state(["disabled"] if i == 0 else ["!disabled"])
        self.next_btn.configure(text="Bounce" if i == len(self.pages) - 1 else "Next ›")
        self.pages[i](self.body)

    def back(self):
        if self.step > 0:
            self.show(self.step - 1)

    def next(self):
        problem = self.validate(self.step)
        if problem:
            messagebox.showwarning(APP_TITLE, problem, parent=self)
            return
        if self.step == len(self.pages) - 1:
            return self.run_bounce()
        self.show(self.step + 1)

    def quit_app(self):
        self.remember()
        if self.pt:
            try:
                self.pt.close()
            except Exception:
                pass
        self.destroy()

    def heading(self, parent, title, sub):
        ttk.Label(parent, text=title, style="H.TLabel").pack(anchor="w")
        ttk.Label(parent, text=sub, style="Sub.TLabel", wraplength=700,
                  justify="left").pack(anchor="w", pady=(2, 12))

    def scroll_area(self, parent):
        return _scrollable(parent)[2]

    # ---------------- step 1: song ----------------
    def page_song(self, p):
        self.heading(p, "What do you want to bounce?",
                     "Pick the part of the session to bounce. Each memory location "
                     "you tick is bounced as its own song, named after the location.")
        ttk.Radiobutton(p, text="The current timeline selection in Pro Tools",
                        variable=self.range_mode, value="selection",
                        command=lambda: self.show(0)).pack(anchor="w")
        rb = ttk.Radiobutton(p, text="One or more memory locations",
                             variable=self.range_mode, value="locations",
                             command=lambda: self.show(0))
        rb.pack(anchor="w", pady=(6, 0))
        if not self.locations:
            rb.state(["disabled"])
            ttk.Label(p, text="No selection-type memory locations in this session. "
                      "Make a selection, then New Memory Location (Enter on the "
                      "numeric keypad), to add one.", style="Sub.TLabel",
                      wraplength=640).pack(anchor="w", padx=24, pady=4)
        elif self.range_mode.get() == "locations":
            inner = self.scroll_area(p)
            for m in self.locations:
                row = ttk.Frame(inner)
                row.pack(fill="x", padx=24, pady=1, anchor="w")
                ttk.Checkbutton(row, text=m.name, variable=self.loc_on[m.name],
                                width=32).pack(side="left")
                ttk.Label(row, text=f"{m.start_time}  →  {m.end_time}",
                          style="Sub.TLabel").pack(side="left")
        else:
            ttk.Label(p, text=f"The bounce will be named after the session: "
                      f"“{self.session}”.", style="Sub.TLabel").pack(
                anchor="w", padx=24, pady=4)

    # ---------------- step 2: versions ----------------
    def page_versions(self, p):
        self.heading(p, "Which mix versions?",
                     "Each version starts from your mix exactly as it is now. "
                     "Tell the app which tracks are lead and backing vocals and "
                     "it works out the rest.")
        vox = ttk.LabelFrame(p, text="Vocals", padding=10)
        vox.pack(fill="x")
        self._picker_row(vox, "Lead vocals", lambda: self.lead_vox,
                         lambda v: setattr(self, "lead_vox", v), lambda: self.show(1))
        self._picker_row(vox, "Backing vocals", lambda: self.bvs,
                         lambda v: setattr(self, "bvs", v), lambda: self.show(1))

        vf = ttk.LabelFrame(p, text="Versions", padding=10)
        vf.pack(fill="x", pady=10)
        desc = {
            "Main": "the full mix",
            "Instrumental": "lead and backing vocals muted",
            "A Cappella": "lead and backing vocals only",
            "TV": "lead vocals muted, backing vocals kept",
            "Lead Vocal Only": "lead vocals only",
            "No Backing Vocals": "backing vocals muted",
        }
        for i, (name, var) in enumerate(self.ver_on.items()):
            ttk.Checkbutton(vf, text=name, variable=var, width=20).grid(
                row=i, column=0, sticky="w")
            ttk.Label(vf, text=desc[name], style="Sub.TLabel").grid(
                row=i, column=1, sticky="w")

        cf = ttk.LabelFrame(p, text="Custom versions", padding=10)
        cf.pack(fill="x")
        for cv in self.custom_versions:
            row = ttk.Frame(cf)
            row.pack(fill="x", pady=1)
            var = tk.BooleanVar(value=cv.get("on", True))
            var.trace_add("write", lambda *_, c=cv, v=var: c.update(on=v.get()))
            ttk.Checkbutton(row, text=cv["name"], variable=var, width=20).pack(side="left")
            ttk.Label(row, text=f"mutes {len(cv['mute'])} track(s)",
                      style="Sub.TLabel").pack(side="left")
            ttk.Button(row, text="Remove", width=8, command=lambda c=cv: (
                self.custom_versions.remove(c), self.show(1))).pack(side="right")
            ttk.Button(row, text="Tracks…", width=8, command=lambda c=cv: (
                self._edit_custom(c), self.show(1))).pack(side="right", padx=4)
        ttk.Button(cf, text="+ Add version that mutes tracks…",
                   command=self.add_custom_version).pack(anchor="w", pady=(4, 0))

    def _picker_row(self, parent, label, get, set_, refresh, prompt=""):
        row = ttk.Frame(parent)
        row.pack(fill="x", pady=2)
        ttk.Label(row, text=label, width=16).pack(side="left")
        names = get()
        summary = ", ".join(names) if names else "none chosen"
        if len(summary) > 60:
            summary = summary[:57] + "…"
        ttk.Label(row, text=f"{len(names)}  ·  {summary}",
                  style="Sub.TLabel").pack(side="left")

        def pick():
            d = TrackPicker(self, f"Choose {label.lower()}", self.tracks, get(), prompt)
            if d.result is not None:
                set_(d.result)
                refresh()
        ttk.Button(row, text="Choose…", command=pick).pack(side="right")

    def add_custom_version(self):
        name = AskText(self, "New version", "Version name (e.g. “Clean”, "
                       "“No Guitars”):").result
        if not name:
            return
        cv = {"name": name, "mute": [], "on": True}
        if self._edit_custom(cv):
            self.custom_versions.append(cv)
        self.show(1)

    def _edit_custom(self, cv) -> bool:
        d = TrackPicker(self, f"{cv['name']}: tracks to mute", self.tracks,
                        cv["mute"], f"Tick the tracks to mute in “{cv['name']}”.")
        if d.result is None:
            return False
        cv["mute"] = d.result
        return True

    # ---------------- step 3: stems ----------------
    def page_stems(self, p):
        self.heading(p, "Which stems?",
                     "Tick the stem types to bounce. Each stem solos its tracks. "
                     "Tracks were guessed from their names, so check them with "
                     "“Tracks…”. You can also pick buses or VCAs.")
        top = ttk.Frame(p)
        top.pack(fill="x", pady=(0, 6))
        ttk.Button(top, text="Tick all with tracks", command=lambda: (
            [v.set(bool(self.stem_tracks[k])) for k, v in self.stem_on.items()],
            self.show(2))).pack(side="left")
        ttk.Button(top, text="Untick all", command=lambda: (
            [v.set(False) for v in self.stem_on.values()],
            self.show(2))).pack(side="left", padx=4)
        ttk.Button(top, text="Re-guess from names", command=self.reguess).pack(side="left")
        ttk.Button(top, text="+ Add stem type…", command=self.add_stem).pack(side="right")

        rf = ttk.LabelFrame(p, text="Keep audible in every stem", padding=8)
        rf.pack(side="bottom", fill="x", pady=(8, 0))
        self._picker_row(rf, "FX returns", lambda: self.returns,
                         lambda v: setattr(self, "returns", v), lambda: self.show(2),
                         "These tracks (reverb and delay returns) are made solo "
                         "safe during the bounce, so each stem keeps its effects. "
                         "They are restored afterwards.")
        inner = self.scroll_area(p)
        for k in self.stem_types:
            row = ttk.Frame(inner)
            row.pack(fill="x", pady=1, padx=(0, 8))
            ttk.Checkbutton(row, text=k, variable=self.stem_on[k], width=18).pack(side="left")
            names = self.stem_tracks[k]
            s = ", ".join(names) if names else "no tracks"
            if len(s) > 52:
                s = s[:49] + "…"
            ttk.Button(row, text="Tracks…", width=8,
                       command=lambda k=k: self.pick_stem(k)).pack(side="right")
            ttk.Label(row, text=f"{len(names):>2}  ·  {s}",
                      style="Sub.TLabel").pack(side="left", fill="x", expand=True)


    def pick_stem(self, k):
        d = TrackPicker(self, f"{k} stem", self.tracks, self.stem_tracks[k],
                        f"Tick the tracks that make up the {k} stem.")
        if d.result is not None:
            self.stem_tracks[k] = d.result
            self.stem_on[k].set(bool(d.result))
        self.show(2)

    def add_stem(self):
        name = AskText(self, "New stem type", "Stem name (e.g. “Horns”, "
                       "“Lead Synth”):").result
        if not name or name in self.stem_types:
            return
        self.stem_types[name] = []
        self.stem_tracks[name] = []
        self.stem_on[name] = tk.BooleanVar(value=False)
        self.pick_stem(name)

    def reguess(self):
        if not messagebox.askyesno(APP_TITLE, "Replace your stem track choices "
                                   "with a fresh guess from track names?", parent=self):
            return
        g = guess_stems(self.tracks, self.stem_types)
        for k in self.stem_types:
            self.stem_tracks[k] = g.get(k, [])
            self.stem_on[k].set(bool(self.stem_tracks[k]))
        self.show(2)

    # ---------------- step 4: format ----------------
    def page_format(self, p):
        self.heading(p, "Format and destination",
                     "Every mix version is bounced in each ticked file type.")
        ff = ttk.LabelFrame(p, text="File types", padding=10)
        ff.pack(fill="x")
        r = ttk.Frame(ff)
        r.pack(fill="x")
        ttk.Checkbutton(r, text="WAV", variable=self.fmt_wav).pack(side="left")
        ttk.Checkbutton(r, text="AIFF", variable=self.fmt_aif).pack(side="left", padx=12)
        ttk.Checkbutton(r, text="MP3", variable=self.fmt_mp3).pack(side="left")
        r2 = ttk.Frame(ff)
        r2.pack(fill="x", pady=(8, 0))
        ttk.Label(r2, text="Bit depth").pack(side="left")
        ttk.Combobox(r2, textvariable=self.bits, state="readonly", width=12,
                     values=["16-bit", "24-bit", "32-bit float"]).pack(side="left", padx=6)
        ttk.Label(r2, text="Sample rate").pack(side="left", padx=(12, 0))
        ttk.Combobox(r2, textvariable=self.rate, state="readonly", width=14,
                     values=["Session rate", "44100", "48000", "88200", "96000",
                             "176400", "192000"]).pack(side="left", padx=6)
        ttk.Checkbutton(ff, text="Bounce stems as WAV/AIFF only (no MP3 stems)",
                        variable=self.stems_wav_only).pack(anchor="w", pady=(8, 0))

        df = ttk.LabelFrame(p, text="Where", padding=10)
        df.pack(fill="x", pady=10)
        r = ttk.Frame(df)
        r.pack(fill="x")
        ttk.Entry(r, textvariable=self.out_dir).pack(side="left", fill="x", expand=True)
        ttk.Button(r, text="Choose…", command=self.choose_dir).pack(side="left", padx=4)
        r = ttk.Frame(df)
        r.pack(fill="x", pady=(8, 0))
        ttk.Label(r, text="Bounce source").pack(side="left")
        ttk.Combobox(r, textvariable=self.source_type, state="readonly", width=10,
                     values=["Output", "Bus", "Physical"]).pack(side="left", padx=6)
        ttk.Entry(r, textvariable=self.source, width=20).pack(side="left")
        ttk.Label(r, text="as named in Bounce Mix",
                  style="Sub.TLabel").pack(side="left", padx=6)

        nf = ttk.LabelFrame(p, text="File names and options", padding=10)
        nf.pack(fill="x")
        r = ttk.Frame(nf)
        r.pack(fill="x")
        ttk.Label(r, text="Name", width=11).pack(side="left")
        ttk.Entry(r, textvariable=self.template).pack(side="left", fill="x", expand=True)
        r = ttk.Frame(nf)
        r.pack(fill="x", pady=(6, 0))
        ttk.Label(r, text="Stem prefix", width=11).pack(side="left")
        ttk.Entry(r, textvariable=self.stem_prefix, width=16).pack(side="left")
        ttk.Label(nf, text="Tags: {song} {version} {session} {date} {time} {sr} {bits}",
                  style="Sub.TLabel").pack(anchor="w", pady=(6, 0))
        preview = ttk.Label(nf, style="Sub.TLabel")
        preview.pack(anchor="w")

        of = ttk.Frame(nf)
        of.pack(fill="x", pady=(8, 0))
        ttk.Checkbutton(of, text="Offline bounce (faster than real time)",
                        variable=self.offline).pack(side="left")
        ttk.Checkbutton(of, text="Overwrite files with the same name",
                        variable=self.overwrite).pack(side="left", padx=16)

        def upd(*_):
            try:
                n = core.render_name(self.template.get(), song="My Song",
                                     version="Instrumental", session=self.session,
                                     format="wav", sr="48k", bits=24,
                                     date=time.strftime("%Y-%m-%d"),
                                     time=time.strftime("%H%M"))
                preview.configure(text=f"Example: {n}.wav")
            except Exception:
                preview.configure(text="Example: (unknown tag in name)")
        self.template.trace_add("write", upd)
        upd()

    def choose_dir(self):
        d = filedialog.askdirectory(parent=self, initialdir=self.out_dir.get()
                                    if os.path.isdir(self.out_dir.get()) else None,
                                    title="Choose where to save the bounces")
        if d:
            self.out_dir.set(d)

    # ---------------- step 5: review ----------------
    def build_config(self) -> core.Config:
        bits = {"16-bit": 16, "24-bit": 24, "32-bit float": 32}[self.bits.get()]
        rate = 0 if self.rate.get() == "Session rate" else int(self.rate.get())
        cfg = core.Config(
            output_dir=self.out_dir.get().strip(),
            name_template=self.template.get(),
            sources=[(self.source_type.get().lower(), self.source.get().strip())],
            offline=self.offline.get(), overwrite=self.overwrite.get(),
            solo_safe=list(self.returns), pause_between=0.3,
        )
        if self.fmt_wav.get():
            cfg.formats["WAV"] = core.OutputFormat("wav", bits, rate)
        if self.fmt_aif.get():
            cfg.formats["AIFF"] = core.OutputFormat("aiff", bits, rate)
        if self.fmt_mp3.get():
            cfg.formats["MP3"] = core.OutputFormat("mp3", 16, rate or 44100,
                                                   suffix=" (MP3)")
        # Exact names always match first in core.match_tracks.
        exact = list
        lead, bvs = exact(self.lead_vox), exact(self.bvs)
        V = core.Version
        on = {k for k, v in self.ver_on.items() if v.get()}
        table = [
            ("Main", V("Main")),
            ("Instrumental", V("Instrumental", mute=lead + bvs)),
            ("A Cappella", V("A Cappella", solo=lead + bvs)),
            ("TV", V("TV", mute=lead)),
            ("Lead Vocal Only", V("Lead Vocal Only", solo=lead)),
            ("No Backing Vocals", V("No Backing Vocals", mute=bvs)),
        ]
        cfg.versions = [v for k, v in table if k in on]
        cfg.versions += [V(c["name"], mute=exact(c["mute"]))
                         for c in self.custom_versions if c.get("on", True)]
        stem_fmts = [f for f in cfg.formats if f != "MP3"] \
            if self.stems_wav_only.get() else None
        for k in self.stem_types:
            if self.stem_on[k].get() and self.stem_tracks[k]:
                cfg.versions.append(V(f"{self.stem_prefix.get()}{k}",
                                      solo=exact(self.stem_tracks[k]),
                                      formats=stem_fmts or None))
        if self.range_mode.get() == "locations":
            cfg.songs = [core.Song(name=m.name, marker=m.name)
                         for m in self.locations if self.loc_on[m.name].get()]
        return cfg

    def validate(self, step) -> Optional[str]:
        if step == 0 and self.range_mode.get() == "locations" \
                and not any(v.get() for v in self.loc_on.values()):
            return "Tick at least one memory location."
        if step == 1:
            on = {k for k, v in self.ver_on.items() if v.get()}
            if on & {"Instrumental", "A Cappella", "TV", "Lead Vocal Only"} \
                    and not self.lead_vox:
                return "Choose the lead vocal tracks, or untick the versions that need them."
            if "No Backing Vocals" in on and not self.bvs:
                return ("Choose the backing vocal tracks, or untick "
                        "“No Backing Vocals”.")
        if step == 2:
            empty = [k for k, v in self.stem_on.items()
                     if v.get() and not self.stem_tracks[k]]
            if empty:
                return f"These stems have no tracks: {', '.join(empty)}."
        if step == 3:
            if not (self.fmt_wav.get() or self.fmt_aif.get() or self.fmt_mp3.get()):
                return "Tick at least one file type."
            if self.stems_wav_only.get() and not (self.fmt_wav.get() or self.fmt_aif.get()) \
                    and any(v.get() for v in self.stem_on.values()):
                return "Stems are set to WAV/AIFF only. Tick WAV or AIFF too."
            if not self.out_dir.get().strip():
                return "Choose a folder for the bounces."
            if not self.source.get().strip():
                return "Enter the output or bus to bounce."
            try:
                core.render_name(self.template.get(), song="", version="", session="",
                                 format="", sr="", bits="", date="", time="")
            except Exception:
                return "The file name uses an unknown tag."
        if step == 4 and not self.build_config().versions:
            return "Nothing to bounce: tick at least one version or stem."
        return None

    def page_review(self, p):
        cfg = self.build_config()
        songs = cfg.songs or [core.Song(name=self.session)]
        n = sum(len(v.formats or cfg.formats) for v in cfg.versions) * len(songs)
        self.heading(p, "Ready to bounce", f"{n} file(s) to {cfg.output_dir}")
        txt = tk.Text(p, height=18, wrap="none", borderwidth=1, relief="solid",
                      font="TkFixedFont")
        txt.pack(fill="both", expand=True)
        lines = []
        for s in songs:
            lines.append(f"{s.name}")
            for v in cfg.versions:
                detail = []
                if v.mute:
                    detail.append(f"mute {len(v.mute)}")
                if v.solo:
                    detail.append(f"solo {len(v.solo)}")
                fm = "+".join(v.formats or cfg.formats)
                lines.append(f"   {v.name:<28} {fm:<12} {', '.join(detail)}")
            lines.append("")
        if cfg.solo_safe:
            lines.append(f"Solo safe during bounce: {', '.join(cfg.solo_safe)}")
        lines.append("All mutes, solos and solo safes are put back when it finishes.")
        txt.insert("1.0", "\n".join(lines))
        txt.configure(state="disabled")

    # ---------------- run ----------------
    def run_bounce(self):
        self.remember()
        cfg = self.build_config()
        if not self.demo:
            try:
                os.makedirs(cfg.output_dir, exist_ok=True)
            except OSError as e:
                messagebox.showerror(APP_TITLE, f"Can't create the folder:\n{e}",
                                     parent=self)
                return
        ProgressDialog(self, cfg, self.pt, self.demo)


class ConnectFailed(tk.Toplevel):
    def __init__(self, parent, err: str):
        super().__init__(parent)
        self.title(APP_TITLE)
        self.resizable(False, False)
        self.choice = "quit"
        f = ttk.Frame(self, padding=20)
        f.pack()
        ttk.Label(f, text="Can’t reach Pro Tools",
                  font=("TkDefaultFont", 13, "bold")).pack(anchor="w")
        ttk.Label(f, justify="left", wraplength=380, text=(
            "Open Pro Tools with your session loaded, then click Try Again. "
            "If Pro Tools asks whether to allow the connection, allow it.")
        ).pack(anchor="w", pady=(6, 6))
        if err:
            ttk.Label(f, text=_friendly(err), foreground="#a33", wraplength=380,
                      justify="left").pack(anchor="w", pady=(0, 10))
        b = ttk.Frame(f)
        b.pack(fill="x")
        for text, val in (("Try Again", "retry"), ("Open demo session", "demo"),
                          ("Quit", "quit")):
            ttk.Button(b, text=text, command=lambda v=val: self.pick(v)).pack(
                side="right", padx=(6, 0))
        self.protocol("WM_DELETE_WINDOW", lambda: self.pick("quit"))
        _center(self, parent)
        self.grab_set()
        self.wait_window()

    def pick(self, v):
        self.choice = v
        self.destroy()


class ProgressDialog(tk.Toplevel):
    def __init__(self, app: App, cfg: core.Config, pt, demo: bool):
        super().__init__(app)
        self.app = app
        self.title("Bouncing…")
        self.transient(app)
        self.geometry("620x420")
        self.q: "queue.Queue" = queue.Queue()
        self.cancel_evt = threading.Event()
        self.finished = False

        f = ttk.Frame(self, padding=14)
        f.pack(fill="both", expand=True)
        self.status = ttk.Label(f, text="Starting…", font=("TkDefaultFont", 12, "bold"))
        self.status.pack(anchor="w")
        self.bar = ttk.Progressbar(f, mode="determinate")
        self.bar.pack(fill="x", pady=8)
        self.log = tk.Text(f, height=14, wrap="none", borderwidth=1, relief="solid",
                           font="TkFixedFont")
        self.log.pack(fill="both", expand=True)
        b = ttk.Frame(f)
        b.pack(fill="x", pady=(8, 0))
        self.cancel_btn = ttk.Button(b, text="Cancel", command=self.cancel)
        self.cancel_btn.pack(side="right")
        ttk.Label(b, text="Hands off Pro Tools while it bounces.",
                  style="Sub.TLabel").pack(side="left")
        self.protocol("WM_DELETE_WINDOW", self.cancel)
        _center(self, app)
        self.grab_set()

        self.runner = core.Runner(
            cfg, pt, log=lambda m: self.q.put(("log", m)),
            cancelled=self.cancel_evt.is_set,
            progress=lambda d, t: self.q.put(("progress", (d, t))))
        if demo:  # write nothing anywhere
            import tempfile
            cfg.output_dir = os.path.join(tempfile.gettempdir(), "BatchBounceDemo")
            self.runner.write_report = lambda *a: None
        self.result = None
        threading.Thread(target=self.work, daemon=True).start()
        self.after(80, self.poll)

    def work(self):
        try:
            self.result = self.runner.run()
        except BaseException as e:
            self.q.put(("log", f"ERROR: {e}"))
            self.result = 1
        self.q.put(("done", None))

    def poll(self):
        try:
            while True:
                kind, val = self.q.get_nowait()
                if kind == "log":
                    self.log.insert("end", str(val) + "\n")
                    self.log.see("end")
                    m = str(val).strip()
                    if m.startswith("bounce ->"):
                        self.status.configure(text=m.replace("bounce -> ", "Bouncing "))
                elif kind == "progress":
                    d, t = val
                    self.bar.configure(maximum=max(t, 1), value=d)
                elif kind == "done":
                    return self.done()
        except queue.Empty:
            pass
        self.after(80, self.poll)

    def cancel(self):
        if self.finished:
            return self.destroy()
        if messagebox.askyesno(APP_TITLE, "Stop after the current bounce?\n"
                               "Mutes and solos will be put back.", parent=self):
            self.cancel_evt.set()
            self.cancel_btn.state(["disabled"])
            self.status.configure(text="Stopping after this bounce…")

    def done(self):
        self.finished = True
        self.cancel_btn.state(["!disabled"])
        self.cancel_btn.configure(text="Close")
        r = self.runner
        n = len(r.done)
        if self.cancel_evt.is_set():
            self.status.configure(text=f"Stopped. {n} file(s) bounced.")
        elif self.result == 0:
            self.status.configure(text=f"Done. {n} file(s) bounced.")
        else:
            self.status.configure(text=f"Finished with problems. {n} file(s) bounced.")
        out = r.cfg.output_dir
        msg = f"{n} file(s) bounced"
        if self.app.demo:
            msg += " (demo: nothing was written)"
        if r.warnings:
            msg += "\n\nWarnings:\n" + "\n".join(r.warnings[:8])
        if not self.app.demo and os.path.isdir(out) and n:
            if messagebox.askyesno(APP_TITLE, msg + "\n\nOpen the folder?", parent=self):
                open_folder(out)
        else:
            messagebox.showinfo(APP_TITLE, msg, parent=self)


def _friendly(err: str) -> str:
    e = err.lower()
    if "unavailable" in e or "refused" in e or "failed to connect" in e:
        return "Pro Tools isn’t running, or no session is open."
    if "no session" in e or "session" in e and "open" in e:
        return "Pro Tools is running but no session is open."
    if "py-ptsl" in e:
        return "The Pro Tools scripting library is missing: pip install py-ptsl"
    return err.splitlines()[0][:200]


def _connect(address):
    """Like core.ProTools() but raises instead of exiting."""
    try:
        return core.ProTools(address)
    except SystemExit as e:
        raise RuntimeError(str(e.code)) from None


def main():
    demo = "--demo" in sys.argv
    addr = "localhost:31416"
    for a in sys.argv[1:]:
        if a.startswith("--address="):
            addr = a.split("=", 1)[1]
    App(demo=demo, address=addr).mainloop()


if __name__ == "__main__":
    main()
