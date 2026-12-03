# Batch Bounce

Batch Bounce bounces every mix version and stem out of Pro Tools in one go:
Main, Instrumental, A Cappella, TV, Clean, and stems such as Drums, Bass and
Vocals, in several formats, all named automatically. It talks to Pro Tools
directly through Avid's **Pro Tools Scripting SDK (PTSL)**, which is built into
Pro Tools 2022.12 and later. It needs no SoundFlow, Keyboard Maestro or any
other macro host.

There are two ways to use it:

- **`bounce_app.py`** is a desktop app that walks you through each step.
- **`pt_batch_bounce.py`** is a command-line version driven by a settings
  file, for repeat jobs.

## The app

Open Pro Tools with your session loaded, then launch **Batch Bounce**. A
"Connecting to Pro Tools…" window appears. If Pro Tools isn't reachable, a
dialog offers **Try Again**, **Open demo session** or **Quit**. The app then
has five steps:

1. **Song**: bounce the current selection, or tick one or more memory
   locations. Each location is bounced as its own song.
2. **Versions**: choose your lead and backing vocal tracks, then tick the
   versions you want:
   - Main
   - Instrumental
   - A Cappella
   - TV
   - Lead Vocal Only
   - No Backing Vocals

   You can also add custom versions, such as "Clean" or "No Guitars", by
   choosing which tracks they mute.
3. **Stems**: tick the stem types to bounce:
   - Drums, Percussion, Bass
   - Guitars, Keys, Synths, Strings, Brass
   - Lead Vocals, Backing Vocals, FX
   - **+ Add stem type…** for your own

   The app guesses each stem's tracks from the track names. Click
   **Tracks…** on any stem to check or change them in a searchable dialog.
   Buses and VCAs work too. Under **FX returns**, pick your reverb and delay
   returns. They are made solo-safe during the bounce, so every stem keeps
   its effects.
4. **Format**: choose any of WAV, AIFF and MP3, plus bit depth, sample rate,
   destination folder, file naming, the output or bus to bounce, and whether
   to bounce offline.
5. **Review**: see every file that will be made, then click **Bounce**.

A progress window shows each bounce as it happens, and you can cancel. When it
finishes, every mute, solo and solo-safe goes back to how it was, even after a
cancel or an error. Then the app offers to open the folder.

The app remembers your choices for each session in `~/.batch_bounce.json`.

### Getting the app

**Built for you on GitHub:** each push to this folder runs the workflow in
`.github/workflows/batch-bounce-app.yml`. It builds these downloads, which you
find under the repository's **Actions** tab, in the latest run's
**Artifacts**:

- `Batch-Bounce-macOS-AppleSilicon.zip`
- `Batch-Bounce-macOS-Intel.zip`
- `Batch-Bounce-Windows.zip`

The app is not signed. On macOS, the first time you open it, right-click it
and choose **Open**. If macOS still refuses, run
`xattr -dr com.apple.quarantine "/Applications/Batch Bounce.app"`.

**Build it yourself:** install Python 3.11, 3.12 or 3.13 from python.org, which includes
Tk, then run:

```bash
./build_app.sh          # macOS: makes dist/Batch Bounce.app
build_app.bat           # Windows: makes dist\Batch Bounce.exe
```

**Run from source:** `pip install py-ptsl`, then `python3 bounce_app.py`.
Add `--demo` to try it without Pro Tools.

## Command-line version

```bash
python3 pt_batch_bounce.py --list-tracks
python3 pt_batch_bounce.py --list-markers
cp bounce.example.toml mysong.toml                # edit to match the session
python3 pt_batch_bounce.py mysong.toml --dry-run  # print the plan, change nothing
python3 pt_batch_bounce.py mysong.toml --only "Main,Instrumental"
```

See `bounce.example.toml` for every option.

## Notes

- Make each song range a **selection** memory location. A plain marker has no
  length.
- The bounce source must match the name in Pro Tools' Bounce Mix window
  exactly, for example `Out 1-2` or a bus name.
- While it bounces, keep your hands off Pro Tools.

Tests: `python3 -m unittest discover -s tests`
