# Tajfun

A monophonic analog-style synthesizer for the Pioneer TORAIZ SP-16, as a CLAP plug-in for hosts that follow the
[sp16plugins](https://github.com/hdslave/sp16plugins) standard, such as [freesp16](https://github.com/freesp16/freesp16).

**Tajfun is a tribute to the Dreadbox Typhon**, a small desktop monosynth with a huge, hairy sound, and to the
Sinevibes effects that live inside it. "Tajfun" is Polish for typhoon. The plug-in is *inspired by* the Typhon: the
same kind of voice, the same layout ideas, the same joy of three modulators and three effects in a box you can hold
in one hand. It is not a copy and not an emulation of its code. See [A tribute, not a copy](#a-tribute-not-a-copy).

![The page: the panel on the left, the display, tabs and sliders on the right](docs/images/page-env.png)

## What is in it

- **Two oscillators, one WAVE knob.** Seven positions that fade smoothly into each other: FM, TRI+TRI, SAW+SAW,
  SQR+SQR, SQR+TRI, SQR+SAW, SAW+TRI. TUNE 2 detunes oscillator 2 by up to two octaves; FM and VCF FFM (oscillator
  2's triangle on the cutoff) add the grit.
- **A 24 dB ladder low-pass filter** with resonance, drive and saturation, run at twice the sample rate.
- **Two envelopes** (amp and filter) with TIME knobs that make them 10 times slower or 6 times faster.
- **Glide** (ON, or AUTO for overlapping notes only), **legato**, analog-style **drift** and master tune.
- **Three modulators**, each an LFO (5 waves, fade in / out), an envelope, a random source or a 16-step sequence,
  free-running, restarted per note, or in time with the tempo. Each has three routes to 29 destinations, including
  the other modulators.
- **Three effect slots in a row:**
  - FX1: high-pass filter, then Hard Clip, Foldback, S-Curve, Tri Clip, Shred or Bit Crush;
  - FX2: Chorus, Ensemble, Flanger, Phaser (a barber-pole frequency shifter) or Pitch shifter;
  - FX3: Delay, Ping Pong, Large and Soft Reverb, or Cloud, a granular reverb. Delays can follow the tempo.
- **Its own page** on the SP-16 screen: a panel with the main knobs, a display, eight tabs (ENV, OSC, MOD1–3,
  FX1–3) and sliders. The encoders and the big knob follow the half of the page you touch.
- **Seven presets:** Deep Bass, Acid Line, Fifth Lead, FM Bell, Wobble, Step Riff, Cloud Pad.

| | |
|---|---|
| ![OSC tab](docs/images/page-osc.png) | ![MOD1 tab](docs/images/page-mod1.png) |
| ![FX1 tab](docs/images/page-fx1.png) | ![FX3 tab](docs/images/page-fx3.png) |

The full guide to the page and the encoder pages is in [`release-docs/README.txt`](release-docs/README.txt); it
ships in the release ZIP too.

## Installing on the SP-16

Download the ZIP from [Releases](https://github.com/crisp909/plugin-tajfun/releases) and unzip it at the root of the
USB stick you start your host app from. It adds `Plugins/tajfun.clap` and `PluginDocs/Tajfun-docs/`. Then load
Tajfun on a PLUGIN track.

On freesp16 the page uses the full height of the PLUGIN page (780 × 300). The per-step PITCH lock on plug-in tracks
needs a freesp16 build that sends it to the plug-in as the note.

## Building

On the desktop (Linux or macOS, CMake 3.16+ and a C++17 compiler), for testing:

```sh
cmake -S . -B build && cmake --build build
```

For the SP-16 (32-bit ARM), with the toolchain image from sp16plugins (`docker build -t sp16plugins-toolchain sp16plugins/toolchain` in a clone of it):

```sh
docker run --rm -v "$PWD":/work -w /work sp16plugins-toolchain \
  sh -c 'cmake -S . -B build-unit -DCMAKE_TOOLCHAIN_FILE=cmake/sp16plugins-unit.cmake && cmake --build build-unit'
./package.sh --name Tajfun build-unit/tajfun.clap release-docs tajfun-0.4.0.zip
```

On Windows in Git Bash, run `export MSYS_NO_PATHCONV=1` first and use `"$(pwd -W)"` instead of `"$PWD"`.

## Checking a change

```sh
# the sp16plugins conformance checker (build it from hdslave/sp16plugins: target sp16plugins-check)
sp16plugins-check -j 3 build/tajfun.clap
# every preset rendered to WAV; fails on silence, clipping or NaN
tools/check-presets.sh build/tajfun-render build/tajfun.clap renders
# the page as an image (PPM)
RENDER_H=300 build/tajfun-render build/tajfun.clap /tmp/x.wav 0.1 --screen page.ppm
```

CI runs all three on every push. Rules for changes:

- Keep parameter ids and preset keys stable: hosts store them in projects.
- Keep the plug-in id (`org.example.tajfun`) and the file name `tajfun.clap`.
- Keep the checker at zero FAIL.

## A tribute, not a copy

Tajfun was made out of love for the Dreadbox Typhon. Everything in it is written from scratch: the oscillators,
filter, envelopes, modulators and effects follow the Typhon's published manual, the effect descriptions in it and
the sound of the instrument, and the page is our own design with our own colours. No code, samples, graphics or
firmware of Dreadbox or Sinevibes are used, and Tajfun does not try to pass for them.

Tajfun is not made, endorsed or supported by Dreadbox or Sinevibes. Dreadbox, Typhon and Sinevibes are names and
trademarks of their owners, used here only to say what inspired this plug-in. If you enjoy Tajfun, go and play the
real Typhon: it is a wonderful instrument.

## Licence

MIT, see [`LICENSE`](LICENSE). Third-party parts are listed in [`THIRD_PARTY.md`](THIRD_PARTY.md).
