Tajfun 0.4.0
============

A monophonic analog-style synthesizer for the TORAIZ SP-16, as a CLAP plug-in (sp16plugins standard),
inspired by the Dreadbox Typhon. https://github.com/crisp909/plugin-tajfun

Voice: two oscillators with seven WAVE positions that fade into one another (FM, TRI+TRI, SAW+SAW, SQR+SQR,
SQR+TRI, SQR+SAW, SAW+TRI), TUNE 2 up to two octaves, VCF FFM (oscillator 2's triangle on the cutoff), a 24 dB
low-pass ladder filter with saturation, amp and filter envelopes whose TIME knobs go from 10 times slower to 6
times faster, glide (ON, or AUTO: only between overlapping notes), LEGATO on/off, drift and master tune.

Three modulators, each with three routes (A, B, C) to 29 destinations:

  LFO   RATE, WAVE (triangle, square, 25 % pulse, trapezoid, chaos saw), FADE (in, out; -100 = one shot)
  ENV   A, D/R, S
  RND   RATE, LAG, PROB
  STEP  LEN (1-16), STEP (the step VAL edits; or tap its bar), VAL; one step per 1/16 note
  Sync: FREE, KEY (restart on each note), BPM, BPM KEY. DEST and LVL edit the route chosen in the display.

Three effect slots in a row:

  FX1  high-pass filter (CUT; 0 = off), then Hard Clip, Foldback, S-Curve, Tri Clip, Shred or Bit Crush
       (GAIN, LVL, MIX; for the crusher GAIN is the sample rate and LVL the bits)
  FX2  Chorus, Ensemble, Flanger (DEPTH, SPEED, WIDTH, FEEDBACK), Phaser (a barber-pole frequency shifter:
       SPEED, WIDTH, FEEDBACK), Pitch (SEMI L, SEMI R, DAMP, FEEDBACK); and MIX
  FX3  Delay (L, R, DAMP, FEEDBACK), Ping Pong (TIME, DAMP, FEEDBACK), Large and Soft Reverb (PRE, SIZE, DAMP,
       DECAY), Cloud, a granular reverb (TUNE, SIZE, GRAINS: negative plays them backwards, FEEDBACK); and MIX.
       Delay times follow the tempo when SYNC is on, up to one second.

A tribute
---------
Tajfun is a tribute to the Dreadbox Typhon, a little desktop monosynth with a big sound, and to the Sinevibes
effects inside it. It is inspired by them, not a copy: the sound engine, the effects and the page are written from
scratch after the Typhon's published manual and the sound of the instrument, and none of Dreadbox's or Sinevibes'
code, samples or graphics are used. Tajfun is not made, endorsed or supported by Dreadbox or Sinevibes. Dreadbox,
Typhon and Sinevibes are names of their owners. If you like Tajfun, go and play the real thing.

Installing
----------
Unzip this file at the root of the USB stick you start your host app from with the boot menu. It adds

  Plugins/tajfun.clap
  PluginDocs/Tajfun-docs/   (this folder)

The page
--------
The page has two halves; touch one to select it (a white bar marks it, the push of the big knob switches).
Left selected: the encoders show the Sound page (Wave, Tune 2, Cutoff, Reson, EG level, Volume) and the big knob
turns WAVE. Right selected: the encoders show the page of the current tab and the big knob steps through the tabs
(in hosts that follow clap.remote-controls page suggestions).

Left, the panel: drag a knob up or down. Tap a WAVE icon to pick that wave; drag around the ring, or turn the
big knob (tenths of a step), to fade between neighbours. F / A chooses which envelope the ENV sliders edit.

Right, the display shows the last parameter touched or turned, and the tabs choose what the sliders edit:
  ENV     attack, decay, sustain, release, velocity
  OSC     mix, FM, FFM, glide, key track, drive; LEGATO and GLIDE AUTO in the display
  MOD1-3  the source's three parameters, then DEST and LVL of the route chosen in the display; tap "< LFO >"
          left or right to change the source, the top right to change the sync
  FX1-3   the slot's type and parameters; on FX3 with a delay, tap SYNC/FREE in the display
With the right half selected, the big knob steps through ENV, OSC, MOD1-3, FX1-3.

Encoder pages: Sound, Voice (SHIFT: drift, master tune), Amp EG, Filter EG, Mod 1-3 (source, routes A and
B), FX1, FX2, FX3. On freesp16 the page uses the PLUGIN page's full height (780 x 300).

Presets: Deep Bass, Acid Line, Fifth Lead, FM Bell, Wobble, Step Riff, Cloud Pad.

Licences: see LICENSES.txt.
