# pt_batch_bounce

Batch-bounces mix versions and stems out of Pro Tools in one go: Main,
Instrumental, A Cappella, TV, Clean, stems, in several formats, all named
automatically. It is a standalone Python script. It talks to Pro Tools through
Avid's own **Pro Tools Scripting SDK (PTSL)**, so it needs no SoundFlow,
Keyboard Maestro or other macro host.

## Requirements

- Pro Tools **2022.12 or later** (2023.6 or later is best), running with the session open
- Python 3.11+
- `pip install py-ptsl`

## Usage

```bash
python3 pt_batch_bounce.py --list-tracks          # exact track names + mute/solo state
python3 pt_batch_bounce.py --list-markers         # memory locations
cp bounce.example.toml mysong.toml                # edit to match the session
python3 pt_batch_bounce.py mysong.toml --dry-run  # print the plan, change nothing
python3 pt_batch_bounce.py mysong.toml            # bounce everything
python3 pt_batch_bounce.py mysong.toml --only "Main,Instrumental"
```

## What it does

For each song and each version, it:

1. Resets every track to the mix's original mute/solo state, so versions never
   leak into each other.
2. Applies that version's `mute`, `unmute`, `solo` and `unsolo` lists. These
   take exact names, globs (`BV*`) or regexes (`re:^Gtr`), and VCAs and
   folders work too.
3. Selects the song range: a selection memory location, explicit start/end
   times, or the current selection.
4. Bounces once for each format (WAV, AIFF or MP3, with any bit depth and
   sample rate) to the chosen bus or output. It runs offline by default.
5. Names the file from a template:
   `{song} {version} {session} {format} {sr} {bits} {date} {time}`.
   If a file already exists it adds `_2`, `_3` and so on.

When it finishes, it restores every mute and solo, even after an error or
Ctrl-C. It also writes a `*_bounce_log_*.txt` file next to the bounces.

`[stems]` is a shortcut that turns each entry into a version that solos only
those tracks.

## Notes

- Make the song range a **selection** memory location. A marker has no length.
- A solo version solos exactly the listed tracks. Use solo-safe on the reverb
  and FX returns that should stay audible, as you would by hand.
- If your Pro Tools version rejects a command, update Pro Tools and py-ptsl.
  Each PTSL command needs a minimum Pro Tools version.

Tests (offline, using a fake Pro Tools): `python3 -m unittest discover -s tests`
