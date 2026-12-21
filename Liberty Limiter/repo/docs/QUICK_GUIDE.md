# Liberty Limiter quick guide

## Install

1. Close your DAW.
2. Copy the `LibertyLimiter.vst3` folder from the `Liberty Limiter/VST` folder to `C:\Program Files\Common Files\VST3\` (Windows asks for permission).
3. Open your DAW and rescan plugins. In Ableton Live: Preferences, Plug-ins, Rescan.
4. Add "Liberty Limiter" to a track (or the master).

## The window

- **Top bar:** preset name with arrows, Save, A/B, Undo, Redo, the History slider, Bypass.
- **Graph (top left):** the sound going in (magenta) and coming out (cyan). With Multiband on, the colored regions are the four bands and the bars hanging from the top are how much each band is being squeezed.
- **Level history:** about eight seconds of input, output and gain reduction.
- **Meters (right):** input, output and gain reduction, true peak, and loudness in LUFS (momentary, short-term, integrated).
- **Bottom rows:** Limiter, Color, Duck, Multiband, Advanced.

## The basic limiter

1. **Input** pushes the signal in. **Squeeze** is how hard the optical limiter works. **Output** brings the level back up into the **Ceiling**, which nothing gets past (it is a true-peak ceiling).
2. **Compress** is gentler (3:1). **Limit** is harder (10:1).
3. **Auto gain** keeps the loudness the same with the effect on or off so you judge the sound, not the volume. Turning Input up still makes things louder, and Output stacks on top.
4. **Delta** plays only what the plugin is removing.

## Multiband

Turn Multiband on to squeeze four ranges separately: 20-50 Hz, 50-100 Hz, 100-250 Hz and 250 Hz up (the defaults). Drag the white split lines in the graph, right-click a line to type a frequency, double-click to reset it. Each band has its own Squeeze knob.

## Color

Pick a color and use Amount to add it. It runs oversampled, so it stays clean. Higher oversampling costs more CPU and adds delay, which your DAW compensates.

- **Tube, Tape, Transformer, Fold:** harmonic distortion, from warm to heavy.
- **Crystalize:** a metallic shimmer. The highs (above about 2.5 kHz) are ring-modulated by a slowly drifting carrier and run through a tiny resonating delay, which gives bell-like, inharmonic sparkle. The lows are left alone, and left and right shimmer slightly differently.
- **Ripple:** makes the bass fill the room. Everything below about 100 Hz stays identical on both sides (mono-safe). The bass body above it gets extra harmonics and a slowly moving delay that runs opposite on left and right, so the sound seems to roll around you. Ripple is a stereo effect, so check it in mono: the movement shows up as a slow sweeping in the bass body.

## Duck (sidechain)

Duck makes another track push chosen parts of this one out of the way, for example the kick clearing the sub.

1. Put the Limiter on the track you want to duck (the bass).
2. In your DAW, choose the kick track in the plugin's Sidechain dropdown. In Ableton Live this is in the plugin's title bar.
3. Click **Duck** so its orange light is on, with **Key: Sidechain**.
4. **Depth** is the most it pulls down. **Thresh** is how loud the kick must be to trigger it. **Attack** and **Release** shape the movement.
5. **Key HPF / LPF** filter the kick signal so only the part you want triggers the duck. Click **Listen** (light on) to hear the filtered key.
6. With Multiband on, the **Duck** chip on each band decides which bands get ducked. Bands 1 and 2 are on by default. Turning on band 4 only is the idea behind a riddim high-end duck.
7. **Look 1 ms / 2 ms** lets the duck land just before the kick (this adds a tiny delay that your DAW compensates).
8. **Key: Internal** uses the track's own signal as the trigger, so no sidechain is needed.

## Advanced

Attack, Release and Oversampling are always visible. Press **More** to show Knee, Link, Side HPF, Ceiling Release, and the duck's Hold.

## Knobs

- Drag up or down to change. Hold Shift for fine control.
- Double-click to reset to the default.
- Right-click to type an exact value.
- Mouse wheel works too.

## Presets

16 factory presets ([list](PRESETS.md)). Save your own with the Save button. A and B hold two settings to compare, and the History slider steps back through your last changes.

VST is a registered trademark of Steinberg Media Technologies GmbH.
