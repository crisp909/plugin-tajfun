Tajfun 0.2.1
============

A monophonic analog-style synthesizer for the TORAIZ SP-16, as a CLAP plug-in (sp16plugins standard). Two
oscillators with seven WAVE modes (FM, TRI+TRI, SAW+SAW, SQR+SQR, SQR+TRI, SQR+SAW, SAW+TRI), TUNE 2 up to two
octaves, a 24 dB low-pass ladder filter with saturation, amp and filter envelopes with TIME macros, glide, and three
modulators (LFO, envelope, random, step) with twelve destinations, and three effect slots in a row:

  FX1  high-pass filter (CUT; 0 = off), then Hard Clip, Foldback, S-Curve, Tri Clip, Shred or Bit Crush
       (GAIN, LVL, MIX; for the crusher GAIN is the sample rate and LVL the bits)
  FX2  Chorus, Ensemble, Flanger (DEPTH, SPEED, WIDTH, FEEDBACK), Phaser (a barber-pole frequency shifter:
       SPEED, WIDTH, FEEDBACK), Pitch (SEMI L, SEMI R, DAMP, FEEDBACK); and MIX
  FX3  Delay (L, R, DAMP, FEEDBACK), Ping Pong (TIME, DAMP, FEEDBACK), Large and Soft Reverb (PRE, SIZE, DAMP,
       DECAY), Cloud, a granular reverb (TUNE, SIZE, GRAINS: negative plays them backwards, FEEDBACK); and MIX.
       Delay times follow the tempo when SYNC is on, up to one second.

The effect algorithms are this plug-in's own, written after the published descriptions of the effects in a
well-known desktop synth; they are not that synth's code.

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

Left, the panel: drag a knob up or down; tap or drag around WAVE. F / A chooses which
envelope the ENV sliders edit. Right, the display shows the last parameter touched or turned. The tabs (ENV, OSC, MOD1-3, FX1-3) choose what
the sliders edit: ENV, OSC (mix, FM, drift, glide, key track, drive), MOD1-3 (mode, rate,
amount, shape, destination; tap SYNC/FREE in the display), FX1-FX3 (on FX3 with a delay, tap SYNC/FREE in
the display). With the right half selected, the big knob steps through ENV, OSC, M1-M3, FX1-FX3.

Encoder pages: Sound, Voice, Amp EG, Filter EG, Mod 1, Mod 2, Mod 3, FX1, FX2, FX3.

Presets: Deep Bass, Acid Line, Fifth Lead, FM Bell, Wobble, Step Riff, Cloud Pad.

Licences: see LICENSES.txt.
