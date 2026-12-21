# How Liberty Limiter works and what is tested

## How it is built

Signal path: Input gain, then the sidechain duck, then the optical squeeze stage (one band, or four bands split at 50 / 100 / 250 Hz), then colour (Tube, Tape, Transformer, Fold, Crystalize, Ripple) at 1x/2x/4x/8x oversampling, then Output gain (the makeup), then the true-peak ceiling with look-ahead, Delta, Key Listen and Bypass are applied at the very end.

- Auto Gain makes up only what the squeeze and colour stages take away (it measures loudness after the Input knob), so turning Input up still gets louder. Output stacks on top as an offset.
- Squeeze is a program-dependent optical-style cell. Compress is 3:1, Limit is 10:1. Squeeze lowers the level, so Output gain brings it back up into the ceiling. Auto Gain matches loudness for fair A/B listening.
- Ceiling is a look-ahead true-peak limiter (8x detector, 0.1 dB safety margin).
- Splits are 0-50, 50-100, 100-250 and 250 Hz up. Drag the white lines in the graph; right-click a line to type a frequency; double-click resets.
- Duck: another track's level (the kick, say) pulls chosen bands down. In Live, pick the track or group in the plugin's Sidechain dropdown. Depth is the most it pulls down; Threshold is where the key starts to bite (full depth 6 dB above it); Attack, Release and Hold shape it; Key HPF / LPF filter the key so only the kick (or only the snare) triggers it. Key Listen lets you hear the key. Duck and Listen have an orange LED that lights when on. Look-ahead (Off, 1 ms, 2 ms) delays the audio so the duck lands just before the key; it changes the plugin latency, so Live re-aligns the track. Each band has a Duck chip in the Multiband panel (bands 1 and 2 are on by default); with Multiband off the duck acts on the whole signal. Auto Gain does not undo the duck.
- Meters: peak in/out, true peak (held until Reset peak), gain reduction, momentary / short-term / integrated LUFS.
- Latency (look-ahead plus oversampling) is reported to the host, so Live compensates automatically. It is shown in the meter panel.

## What is checked automatically

- Sound engine: 108 offline tests pass. LUFS reads -23.0 for a -23 dBFS 997 Hz sine at 44.1/48/96 kHz. True-peak ceiling holds within 0.02 dB on band-limited material and within 0.7 dB on full-band white noise (a known limit of 8x detection with energy at Nyquist). Latency is exact for 1x/2x/4x/8x. Crossover bands sum flat. All six colour types, delta, bypass, NaN/inf/huge-input robustness, block-size independence, 44.1/96/192 kHz. CPU worst case (4 bands + 8x + colour) about 6-8% of one core.
- 16 factory presets use valid parameters, give finite audio and stay under their ceiling.
- Plugin wrapper: built on Linux and passed the SDK validator (47 tests, 0 failures).
- Window: drawn to PNG with a development-only backend and exercised there (split-line drag, no crossing, knobs, chips, typed entry, presets, history slider, A/B names). The Windows Direct2D window is checked by hand on Windows.
- Parameter budget: far under Live's 128-lane limit.

The plugin was also tested by hand by the author in Ableton Live 12 on Windows. Other hosts are not tested yet.
