#!/usr/bin/env python3
"""
pt_batch_bounce -- batch "versions & stems" bouncer for Pro Tools.

Talks to Pro Tools directly through Avid's Pro Tools Scripting SDK (PTSL,
built into Pro Tools 2022.12 and later) over its local gRPC port. No macro
host (SoundFlow, Keyboard Maestro, ...) is needed.

For every song (a memory location, the current selection, or explicit times)
and every version defined in a TOML config (Main, Instrumental, A cappella,
TV, Lead Up, stems, ...) it:

  1. returns all tracks to the mix's original mute/solo state,
  2. applies the version's mutes / unmutes / solos (wildcards allowed),
  3. selects the song's range,
  4. bounces it once per output format, with a templated file name,

and at the end (also on error or Ctrl-C) restores every track's original
mute/solo state and writes a log of what was bounced.

    python3 pt_batch_bounce.py --list-tracks
    python3 pt_batch_bounce.py --list-markers
    python3 pt_batch_bounce.py bounce.toml --dry-run
    python3 pt_batch_bounce.py bounce.toml
"""
from __future__ import annotations

import argparse
import datetime as _dt
import fnmatch
import os
import re
import sys
import time
from dataclasses import dataclass, field
from typing import Dict, Iterable, List, Optional, Tuple

try:
    import tomllib  # Python 3.11+
except ModuleNotFoundError:  # pragma: no cover
    try:
        import tomli as tomllib  # type: ignore
    except ModuleNotFoundError:
        tomllib = None  # type: ignore

APP_COMPANY = "mixedbyandrea"
APP_NAME = "pt_batch_bounce"

# --------------------------------------------------------------------------
# Config model
# --------------------------------------------------------------------------


@dataclass
class OutputFormat:
    file_type: str = "wav"          # wav | aiff | mp3
    bit_depth: int = 24             # 16 | 24 | 32 (float)
    sample_rate: int = 0            # 0 = session rate
    channels: str = "interleaved"   # interleaved | multiple_mono | mono
    suffix: str = ""                # appended to the file name, e.g. "_MP3"


@dataclass
class Version:
    name: str
    mute: List[str] = field(default_factory=list)
    unmute: List[str] = field(default_factory=list)
    solo: List[str] = field(default_factory=list)
    unsolo: List[str] = field(default_factory=list)
    enabled: bool = True
    formats: Optional[List[str]] = None   # restrict to named formats


@dataclass
class Song:
    name: str
    marker: Optional[str] = None     # memory location name (selection type)
    start: Optional[str] = None      # explicit in time
    end: Optional[str] = None        # explicit out time
    time_format: str = "timecode"    # timecode | samples | bars_beats | min_secs


@dataclass
class Config:
    output_dir: str = ""                  # "" = <session folder>/Bounced Files
    name_template: str = "{song}_{version}"
    sources: List[Tuple[str, str]] = field(default_factory=list)  # (type, name)
    offline: bool = True
    formats: Dict[str, OutputFormat] = field(default_factory=dict)
    versions: List[Version] = field(default_factory=list)
    songs: List[Song] = field(default_factory=list)
    restore_state: bool = True
    overwrite: bool = False
    pause_between: float = 0.5
    solo_safe: List[str] = field(default_factory=list)  # e.g. reverb returns


def _as_list(v) -> List[str]:
    if v is None:
        return []
    if isinstance(v, str):
        return [v]
    return [str(x) for x in v]


def load_config(path: str) -> Config:
    if tomllib is None:
        sys.exit("Python 3.11+ is required (or `pip install tomli`).")
    with open(path, "rb") as f:
        raw = tomllib.load(f)

    g = raw.get("bounce", {})
    cfg = Config(
        output_dir=os.path.expanduser(g.get("output_dir", "")),
        name_template=g.get("name_template", "{song}_{version}"),
        offline=bool(g.get("offline", True)),
        restore_state=bool(g.get("restore_state", True)),
        overwrite=bool(g.get("overwrite", False)),
        pause_between=float(g.get("pause_between", 0.5)),
        solo_safe=_as_list(g.get("solo_safe")),
    )

    for s in g.get("sources", [{"type": "output", "name": "Out 1-2"}]):
        if isinstance(s, str):
            cfg.sources.append(("output", s))
        else:
            cfg.sources.append((s.get("type", "output"), s["name"]))

    for name, f in raw.get("format", {}).items():
        cfg.formats[name] = OutputFormat(
            file_type=f.get("file_type", "wav").lower(),
            bit_depth=int(f.get("bit_depth", 24)),
            sample_rate=int(f.get("sample_rate", 0)),
            channels=f.get("channels", "interleaved").lower(),
            suffix=f.get("suffix", ""),
        )
    if not cfg.formats:
        cfg.formats["wav"] = OutputFormat()

    for v in raw.get("version", []):
        cfg.versions.append(Version(
            name=v["name"],
            mute=_as_list(v.get("mute")),
            unmute=_as_list(v.get("unmute")),
            solo=_as_list(v.get("solo")),
            unsolo=_as_list(v.get("unsolo")),
            enabled=bool(v.get("enabled", True)),
            formats=_as_list(v["formats"]) if "formats" in v else None,
        ))

    # [stems] shortcut: one solo-version per entry.
    stems = raw.get("stems", {})
    prefix = stems.get("prefix", "STEM ")
    for stem_name, patterns in stems.get("tracks", {}).items():
        cfg.versions.append(Version(
            name=f"{prefix}{stem_name}",
            solo=_as_list(patterns),
            enabled=bool(stems.get("enabled", True)),
            formats=_as_list(stems["formats"]) if "formats" in stems else None,
        ))

    for s in raw.get("song", []):
        cfg.songs.append(Song(
            name=s["name"],
            marker=s.get("marker"),
            start=s.get("start"),
            end=s.get("end"),
            time_format=s.get("time_format", "timecode"),
        ))

    if not cfg.versions:
        sys.exit("Config has no [[version]] or [stems] entries.")
    for v in cfg.versions:
        for fn in v.formats or []:
            if fn not in cfg.formats:
                sys.exit(f"Version '{v.name}' uses unknown format '{fn}'.")
    return cfg


# --------------------------------------------------------------------------
# Track matching / state
# --------------------------------------------------------------------------

# Track types that can be muted/soloed through PTSL.
_MUTABLE_TYPE_NAMES = {
    "AudioTrack", "Aux", "Midi", "Instrument", "Vca",
    "BasicFolder", "RoutingFolder",
}


@dataclass
class TrackState:
    name: str
    type_name: str
    muted: bool
    soloed: bool
    solo_safe: bool = False


def match_tracks(patterns: Iterable[str], tracks: List[TrackState],
                 warn=None) -> List[str]:
    """Expand glob patterns (`Vox*`, `BV ?`, `re:^Gtr`) to track names.

    Exact names always win; matching is case-insensitive for globs.
    """
    out: List[str] = []
    names = [t.name for t in tracks]
    for pat in patterns:
        if pat.startswith("re:"):
            rx = re.compile(pat[3:], re.IGNORECASE)
            hits = [n for n in names if rx.search(n)]
        elif pat in names:
            hits = [pat]
        else:
            hits = [n for n in names if fnmatch.fnmatchcase(n.lower(), pat.lower())]
        if not hits and warn:
            warn(f"pattern '{pat}' matched no tracks")
        for h in hits:
            if h not in out:
                out.append(h)
    return out


def target_state(base: Dict[str, TrackState], version: Version,
                 tracks: List[TrackState], warn=None
                 ) -> Tuple[Dict[str, bool], Dict[str, bool]]:
    """Return the mute/solo state every track should have for `version`."""
    mute = {n: t.muted for n, t in base.items()}
    solo = {n: t.soloed for n, t in base.items()}
    for n in match_tracks(version.unmute, tracks, warn):
        mute[n] = False
    for n in match_tracks(version.mute, tracks, warn):
        mute[n] = True
    solos = match_tracks(version.solo, tracks, warn)
    if solos:
        # A solo version solos exactly these tracks, nothing else.
        for n in solo:
            solo[n] = n in solos
    for n in match_tracks(version.unsolo, tracks, warn):
        solo[n] = False
    return mute, solo


def render_name(template: str, **tokens) -> str:
    name = template.format(**tokens)
    # Strip characters Pro Tools / file systems reject.
    name = re.sub(r'[\\/:*?"<>|]+', "-", name).strip()
    return re.sub(r"\s+", " ", name)


# --------------------------------------------------------------------------
# Pro Tools session wrapper
# --------------------------------------------------------------------------


class ProTools:
    """Thin layer over py-ptsl so the bounce logic can be tested offline."""

    def __init__(self, address: str = "localhost:31416"):
        try:
            from ptsl import Engine, PTSL_pb2 as pt  # noqa: F401
        except ImportError:
            sys.exit("py-ptsl is not installed: pip install py-ptsl")
        self.pt = pt
        try:
            self.engine = Engine(company_name=APP_COMPANY,
                                 application_name=APP_NAME,
                                 address=address)
        except Exception as e:  # grpc errors etc.
            sys.exit(f"Could not connect to Pro Tools at {address}: {e}\n"
                     "Is Pro Tools 2022.12+ running with a session open?")

    def close(self):
        self.engine.close()

    # --- session info -------------------------------------------------
    def session_name(self) -> str:
        return self.engine.session_name()

    def session_path(self) -> str:
        return self.engine.session_path()

    def session_sample_rate(self) -> int:
        return self.engine.session_sample_rate() or 48000

    def tracks(self) -> List[TrackState]:
        pt = self.pt
        out = []
        for t in self.engine.track_list():
            tname = pt.TrackType.Name(t.type)
            tname = tname.replace("TType_", "").replace("TT_", "")
            if tname == "Audio":
                tname = "AudioTrack"
            if tname not in _MUTABLE_TYPE_NAMES:
                continue
            a = t.track_attributes
            out.append(TrackState(t.name, tname, bool(a.is_muted),
                                  bool(a.is_soloed),
                                  bool(a.is_soloed_safe)))
        return out

    def memory_locations(self):
        return list(self.engine.get_memory_locations())

    # --- state --------------------------------------------------------
    def set_mute(self, names: List[str], state: bool):
        if names:
            self.engine.set_track_mute_state(names, state)

    def set_solo(self, names: List[str], state: bool):
        if names:
            self.engine.set_track_solo_state(names, state)

    def set_solo_safe(self, names: List[str], state: bool):
        if names:
            self.engine.set_track_solo_safe_state(names, state)

    # --- range --------------------------------------------------------
    def select_song(self, song: Song):
        pt = self.pt
        if song.marker:
            loc = next((m for m in self.memory_locations()
                        if m.name == song.marker), None)
            if loc is None:
                raise RuntimeError(f"memory location '{song.marker}' not found")
            self.engine.select_memory_location(loc.number)
        elif song.start and song.end:
            fmt = {
                "timecode": pt.TLType_TimeCode,
                "samples": pt.TLType_Samples,
                "bars_beats": pt.TLType_BarsBeats,
                "min_secs": pt.TLType_MinSecs,
            }[song.time_format]
            self.engine.set_timeline_selection(
                in_time=song.start, out_time=song.end, location_type=fmt)
        # else: bounce whatever is currently selected.
        sel = self.engine.get_timeline_selection()
        if not sel[0] or sel[0] == sel[1]:
            raise RuntimeError("empty timeline selection - nothing to bounce")
        return sel

    # --- bounce -------------------------------------------------------
    def bounce(self, base_name: str, fmt: OutputFormat, directory: str,
               sources: List[Tuple[str, str]], offline: bool):
        pt = self.pt
        ftype = {"wav": pt.EM_WAV, "aiff": pt.EM_AIFF, "aif": pt.EM_AIFF,
                 "mp3": pt.EM_MP3}[fmt.file_type]
        bits = {16: pt.Bit16, 24: pt.Bit24, 32: pt.Bit32Float}[fmt.bit_depth]
        rate = fmt.sample_rate or self.session_sample_rate()
        srate = getattr(pt, f"SR_{rate}")
        chans = {"interleaved": pt.EF_Interleaved,
                 "multiple_mono": pt.EF_MultipleMono,
                 "mono": pt.EF_Mono}[fmt.channels]
        stype = {"output": pt.EMSType_Output, "bus": pt.EMSType_Bus,
                 "physical": pt.EMSType_PhysicalOut,
                 "renderer": pt.EMSType_Renderer}
        src = [pt.EM_SourceInfo(source_type=stype[t.lower()], name=n)
               for t, n in sources]
        audio = pt.EM_AudioInfo(
            compression_type=pt.CT_PCM,
            export_format=chans,
            bit_depth=bits,
            sample_rate=srate,
            pad_to_frame_boundary=pt.TB_False,
            delivery_format=pt.EM_DF_FilePerMixSource,
        )
        loc = pt.EM_LocationInfo(
            import_after_bounce=pt.TB_False,
            file_destination=pt.EM_FD_Directory,
            directory=directory,
        )
        video = pt.EM_VideoInfo(include_video=pt.TB_False)
        self.engine.export_mix(
            base_name=base_name, file_type=ftype, sources=src,
            audio_info=audio, video_info=video, location_info=loc,
            dolby_atmos_info=None,
            offline_bounce=pt.TB_True if offline else pt.TB_False,
        )


# --------------------------------------------------------------------------
# Runner
# --------------------------------------------------------------------------


class Runner:
    def __init__(self, cfg: Config, pt: ProTools, dry_run=False,
                 only: Optional[List[str]] = None, log=print,
                 cancelled=lambda: False, progress=lambda done, total: None):
        self.cfg, self.pt, self.dry, self.log = cfg, pt, dry_run, log
        self.cancelled, self.progress = cancelled, progress
        self.written: List[str] = []   # full paths of bounced files
        self.only = [o.lower() for o in only] if only else None
        self.warnings: List[str] = []
        self.done: List[str] = []

    def warn(self, msg):
        if msg not in self.warnings:
            self.warnings.append(msg)
            self.log(f"  ! {msg}")

    def apply(self, mute: Dict[str, bool], solo: Dict[str, bool],
              current: Dict[str, TrackState]):
        """Push only the differences to Pro Tools, batched per state."""
        def diff(want, attr):
            on = [n for n, v in want.items() if v and not getattr(current[n], attr)]
            off = [n for n, v in want.items() if not v and getattr(current[n], attr)]
            return on, off
        m_on, m_off = diff(mute, "muted")
        s_on, s_off = diff(solo, "soloed")
        if self.dry:
            for label, lst in (("mute", m_on), ("unmute", m_off),
                               ("solo", s_on), ("unsolo", s_off)):
                if lst:
                    self.log(f"    {label}: {', '.join(lst)}")
            return
        # Unsolo first so we never pass through an "everything soloed" state.
        self.pt.set_solo(s_off, False)
        self.pt.set_mute(m_off, False)
        self.pt.set_mute(m_on, True)
        self.pt.set_solo(s_on, True)
        for n, v in mute.items():
            current[n].muted = v
        for n, v in solo.items():
            current[n].soloed = v

    def output_dir(self) -> str:
        d = self.cfg.output_dir
        if not d:
            sp = self.pt.session_path()
            d = os.path.join(os.path.dirname(sp), "Bounced Files")
        return d

    def unique(self, directory: str, base: str, ext: str) -> str:
        if self.cfg.overwrite:
            return base
        cand, i = base, 2
        while os.path.exists(os.path.join(directory, cand + ext)):
            cand = f"{base}_{i}"
            i += 1
        return cand

    def run(self) -> int:
        cfg, pt = self.cfg, self.pt
        tracks = pt.tracks()
        base = {t.name: TrackState(t.name, t.type_name, t.muted, t.soloed)
                for t in tracks}
        current = {t.name: TrackState(t.name, t.type_name, t.muted, t.soloed)
                   for t in tracks}
        session = os.path.splitext(pt.session_name())[0]
        now = _dt.datetime.now()
        out_dir = self.output_dir()
        if not self.dry:
            os.makedirs(out_dir, exist_ok=True)

        songs = cfg.songs or [Song(name=session)]
        versions = [v for v in cfg.versions if v.enabled and
                    (self.only is None or v.name.lower() in self.only)]
        if not versions:
            self.log("No versions selected.")
            return 1

        self.log(f"Session : {session}")
        self.log(f"Output  : {out_dir}")
        self.log(f"Songs   : {', '.join(s.name for s in songs)}")
        self.log(f"Versions: {', '.join(v.name for v in versions)}")
        if self.dry:
            self.log("DRY RUN - nothing will be changed or bounced.\n")

        total = sum(len(v.formats or cfg.formats) for v in versions) * len(songs)
        count = 0
        self.progress(0, total)
        failures = 0
        safe_added: List[str] = []
        if cfg.solo_safe:
            safe_added = [n for n in match_tracks(cfg.solo_safe, tracks, self.warn)
                          if not base[n].solo_safe]
            if safe_added:
                self.log(f"Solo safe on: {', '.join(safe_added)}")
                if not self.dry:
                    pt.set_solo_safe(safe_added, True)
        try:
            for song in songs:
                if self.cancelled():
                    raise KeyboardInterrupt
                self.log(f"\n=== {song.name}")
                if not self.dry:
                    sel = pt.select_song(song)
                    self.log(f"  range {sel[0]} -> {sel[1]}")
                for v in versions:
                    self.log(f"  -- {v.name}")
                    mute, solo = target_state(base, v, tracks, self.warn)
                    self.apply(mute, solo, current)
                    fmt_names = v.formats or list(cfg.formats)
                    for fn in fmt_names:
                        if self.cancelled():
                            raise KeyboardInterrupt
                        fmt = cfg.formats[fn]
                        rate = fmt.sample_rate or (
                            48000 if self.dry else pt.session_sample_rate())
                        tokens = dict(
                            song=song.name, version=v.name, session=session,
                            format=fn, sr=f"{rate // 1000}k" if rate % 1000 == 0
                            else f"{rate / 1000:g}k",
                            bits=fmt.bit_depth,
                            date=now.strftime("%Y-%m-%d"),
                            time=now.strftime("%H%M"),
                        )
                        name = render_name(cfg.name_template, **tokens) + fmt.suffix
                        ext = ".mp3" if fmt.file_type == "mp3" else (
                            ".aif" if fmt.file_type.startswith("aif") else ".wav")
                        name = self.unique(out_dir, name, ext)
                        self.log(f"    bounce -> {name}{ext}  ({fn})")
                        count += 1
                        if self.dry:
                            self.progress(count, total)
                            continue
                        t0 = time.time()
                        try:
                            pt.bounce(name, fmt, out_dir, cfg.sources,
                                      cfg.offline)
                            self.done.append(f"{name}{ext}")
                            self.written.append(os.path.join(out_dir, name + ext))
                            self.log(f"       done in {time.time() - t0:.1f}s")
                        except Exception as e:
                            failures += 1
                            self.log(f"       FAILED: {e}")
                        self.progress(count, total)
                        time.sleep(cfg.pause_between)
        except KeyboardInterrupt:
            self.log("\nCancelled." if self.cancelled() else "\nInterrupted.")
            failures += 1
        except Exception as e:
            self.log(f"\nERROR: {e}")
            failures += 1
        finally:
            if cfg.restore_state:
                self.log("\nRestoring original mute/solo state...")
                self.apply({n: t.muted for n, t in base.items()},
                           {n: t.soloed for n, t in base.items()}, current)
                if safe_added and not self.dry:
                    try:
                        pt.set_solo_safe(safe_added, False)
                    except Exception as e:
                        self.log(f"Could not clear solo safe: {e}")
            if not self.dry:
                self.write_report(out_dir, session, now)

        self.log(f"\n{len(self.done)} file(s) bounced, {failures} failure(s).")
        return 1 if failures else 0

    def write_report(self, out_dir: str, session: str, now):
        path = os.path.join(out_dir, f"{session}_bounce_log_"
                                     f"{now.strftime('%Y%m%d-%H%M%S')}.txt")
        try:
            with open(path, "w", encoding="utf-8") as f:
                f.write(f"Session: {session}\nDate: {now:%Y-%m-%d %H:%M}\n\n")
                f.write("Bounced:\n")
                for d in self.done:
                    f.write(f"  {d}\n")
                if self.warnings:
                    f.write("\nWarnings:\n")
                    for w in self.warnings:
                        f.write(f"  {w}\n")
            self.log(f"Log written to {path}")
        except OSError as e:
            self.log(f"Could not write log: {e}")


# --------------------------------------------------------------------------
# CLI
# --------------------------------------------------------------------------


def main(argv=None) -> int:
    ap = argparse.ArgumentParser(
        description="Batch-bounce mix versions and stems from Pro Tools "
                    "via the Pro Tools Scripting SDK (no SoundFlow needed).")
    ap.add_argument("config", nargs="?", help="TOML config file")
    ap.add_argument("--dry-run", action="store_true",
                    help="show what would happen without touching the session")
    ap.add_argument("--only", help="comma-separated version names to bounce")
    ap.add_argument("--list-tracks", action="store_true")
    ap.add_argument("--list-markers", action="store_true")
    ap.add_argument("--address", default="localhost:31416",
                    help="PTSL server address (default %(default)s)")
    args = ap.parse_args(argv)

    if not (args.config or args.list_tracks or args.list_markers):
        ap.error("give a config file, --list-tracks or --list-markers")

    cfg = load_config(args.config) if args.config else None
    pt = ProTools(args.address)
    try:
        if args.list_tracks:
            for t in pt.tracks():
                flags = ("M" if t.muted else "-") + ("S" if t.soloed else "-")
                print(f"{flags}  {t.type_name:<13} {t.name}")
        if args.list_markers:
            for m in pt.memory_locations():
                print(f"{m.number:>3}  {m.name:<30} {m.start_time} -> {m.end_time}")
        if cfg:
            only = [s.strip() for s in args.only.split(",")] if args.only else None
            return Runner(cfg, pt, dry_run=args.dry_run, only=only).run()
        return 0
    finally:
        pt.close()


if __name__ == "__main__":
    sys.exit(main())
