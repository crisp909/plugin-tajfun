Tajfun 0.1.3
============

A monophonic analog-style synthesizer for the TORAIZ SP-16, as a CLAP plug-in (sp16plugins standard). Two
oscillators with seven WAVE modes (FM, TRI+TRI, SAW+SAW, SQR+SQR, SQR+TRI, SQR+SAW, SAW+TRI), TUNE 2 up to two
octaves, a 24 dB low-pass ladder filter with saturation, amp and filter envelopes with TIME macros, glide, and three
modulators (LFO, envelope, random, step) with eight destinations. Effects come in a later version.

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
envelope the ENV sliders edit. Right, the display shows the last parameter touched or turned. The tabs choose what the
sliders edit: ENV, OSC (mix, FM, drift, glide, key track, drive), MOD1-3 (mode, rate,
amount, shape, destination; tap SYNC/FREE in the display).

Encoder pages: Sound, Voice, Amp EG, Filter EG, Mod 1, Mod 2, Mod 3.

Presets: Deep Bass, Acid Line, Fifth Lead, FM Bell, Wobble, Step Riff.

Licences: see LICENSES.txt.
