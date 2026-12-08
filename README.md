# CL0N3 · SWTD AUDIO

**Your hardware synth as a sample instrument.** CL0N3 plays every note of your synth in several velocity
layers, records the answers, cuts and loops them and builds a finished instrument: SFZ, Decent Sampler,
MPC keygroup or Digitakt one-shots. Take your Juno along on the laptop.

Free, offline, no account, no tracking. VST3 (Windows, macOS, Linux), AU (macOS), LV2 (Linux) and a standalone app.

![CL0N3](docs/screenshot.png)

## How it works

1. **Connect:** synth audio out → your audio interface. MIDI from the computer → synth.
2. **In a DAW:** put CL0N3 on the audio track your synth is plugged into, with monitoring on (CL0N3 records
   what comes into its track). **Standalone app:** pick the audio input under *Options → Audio/MIDI settings*.
3. **Send MIDI to:** the MIDI port your synth is on, and its channel. *Test note* plays C3 once; the input
   meter should move. (In DAWs that route plugin MIDI to external instruments you can also pick *DAW*.)
4. **Synth / Patch:** the names become the instrument's name and folder. *Program change* loads the
   patch first (bank select MSB/LSB + program).
5. **Sampling:** range, every key or every 2nd/3rd/4th/6th key or octave, up to 8 velocity layers,
   up to 4 round robins, hold and release time.
6. **Start.** CL0N3 listens to the noise floor first (keep the synth quiet), then plays note by note.
   Each note waits for silence before the next one, so long releases are not cut.
7. At the end the instrument is built in the chosen formats. Change formats, loop or normalize and press
   *Build instrument* to write it again from the same recording.

Stop any time, *Go on* later. Add layers or notes and only the new takes are recorded. Right-click a take
to record it again.

## What CL0N3 does to every take

- **Latency gone:** the sample starts at the first sound, not at the note-on (MIDI, synth and interface latency).
- **Tail** cut where it falls into the noise floor (or below the *Tail cut* level), short fade-out.
- **Loop sustain:** finds a seamless loop in the held part and crossfades it, so notes can be held longer
  than they were recorded. Decaying sounds (plucks) are left without a loop. In SFZ the loop is `loop_sustain`:
  the real release plays after the key is let go.
- **Normalize:** *Keep dynamics* (one gain for the whole instrument, soft layers stay soft) or *Each sample*.
- **Release:** the synth's own release time is measured and put into the instrument's envelope.
- **Silent takes** (note out of the synth's range, wrong channel) are shown and left out; **clipped** takes are marked.

## Formats

| Format | What you get |
|---|---|
| SFZ | `<name>.sfz` + `Samples/` (24-bit WAV). sforzando, Sitala, TAL-Sampler, Bitwig, Logic (import) and many more. |
| Decent Sampler | `<name>.dspreset` with attack, release, tone and reverb knobs, same `Samples/`. |
| MPC keygroup | `MPC/<name>/<name>.xpm` with its samples, up to 4 velocity layers, first round robin. |
| Digitakt | `Digitakt/<name>/`: one 48 kHz 16-bit mono sample per note (loudest layer), for Elektron Transfer. |
| Korg KMP/KSF | `Korg KMP/<NAME000>.KMP` + `<NAME000>/MS000000.KSF …`: multisample for Kronos, Nautilus, Triton, M3. Mono 16-bit, one sample per note (loudest layer), with loop. Copy both to a USB stick and load the KMP in Disk mode. |

Every WAV carries its root note (and loop) in the file, so other samplers map it by themselves too.
The raw recordings stay in `CL0N3 takes/` next to the instrument.

## BR41NROD and 0MN1

*From BR41NROD* lists the devices of your [BR41NROD](https://github.com/swtdr34mz-afk/BR41NROD) rig: one click sets
the port, the channel and the program of the current song. Patch names come from `SWTD Patch Names.json` in the
shared SWTD AUDIO settings folder when a librarian (such as [0MN1](https://github.com/swtdr34mz-afk/0MN1)) has written it.

**Windows:** a MIDI port works in one app at a time. Switch the port off in your DAW's MIDI settings (or close
BR41NROD) while CL0N3 uses it.

## Install

- **macOS:** open the `.pkg`. When macOS says it cannot check it: *System Settings → Privacy & Security* → *Open Anyway*.
- **Windows:** unzip, `CL0N3.vst3` to `C:\Program Files\Common Files\VST3\`.
- **Linux:** unpack; VST3 to `~/.vst3`, LV2 to `~/.lv2`, or run the app `CL0N3`.
- Or with one click in [P0RT4L](https://swtdr34mz-afk.github.io/#p0rt4l).

Bugs and ideas: [Discord](https://discord.gg/38wPnGZb7) · Support: [Ko-fi](https://ko-fi.com/swtdr34mz) ·
More tools: [SWTD AUDIO](https://swtdr34mz-afk.github.io/SWTD.audio/)

## Build

```
cmake -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release
ctest --test-dir build -C Release
```

JUCE 8 is fetched automatically (or `-DSWTD_JUCE_PATH=...`). `-DCL0N3_SELFTEST=ON` adds `ProcessorTest`: a whole
sampling session against a simulated synth, through the plugin as a DAW drives it.

```
core/        plain C++: take plan, cleaning and looping, SFZ / Decent Sampler / MPC writers (tested in tests/CoreTests.cpp)
app/         JUCE plugin: recorder (audio thread), MIDI sender, writer thread, instrument build, interface
```

The version is in `VERSION`, the changes in `CHANGES.md`. A new version on `main` is released by itself.
