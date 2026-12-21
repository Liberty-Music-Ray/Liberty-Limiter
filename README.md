<p align="center"><img src="images/liberty-music-ray-logo.png" alt="Liberty Music Ray" width="180"></p>

# Liberty Limiter

A free limiter plugin (VST3, Windows) made for bass music: an optical-style squeeze into a true-peak ceiling, optional four-band mode, a sidechain duck for kick-and-bass work, and four colors. Clean neon window with a before/after spectrum and loudness meters.

> Tested in Ableton Live 12 on Windows. Other hosts should work but are untested. Please report what you find.

![Liberty Limiter window](images/liberty-limiter-window.png)

**[Download Liberty Limiter 1.0.0 (Windows VST3, zip)](https://github.com/Liberty-Music-Ray/Liberty-Limiter/raw/main/LibertyLimiter-1.0.0-Windows-VST3.zip)**: unzip it and follow `INSTALL.txt` inside.

Music, presets and more from Liberty Music Ray: <https://hyperfollow.com/LibertyMusicRay>

Questions, bug reports or collaboration: libertymediaart@gmail.com (or open an issue here).

## Get just the plugin

You do not need the source code. The finished plugin is in the folder [`Liberty Limiter/VST`](Liberty%20Limiter/VST).

**Option 1: download only that folder with git** (needs git 2.25 or newer):

```
git clone --filter=blob:none --sparse https://github.com/Liberty-Music-Ray/Liberty-Limiter.git
cd Liberty-Limiter
git sparse-checkout set "Liberty Limiter/VST"
```

**Option 2:** click the green Code button on GitHub, then Download ZIP, and open `Liberty Limiter/VST` inside it.

**New to git?** [Git for beginners](Liberty%20Limiter/repo/docs/GIT_FOR_BEGINNERS.md) shows where to download Git and how to use it, step by step.

Then follow `INSTALL.txt` in that folder. Short version: copy `LibertyLimiter.vst3` into `C:\Program Files\Common Files\VST3\` and rescan plugins in your DAW.

New to it? Read the [Quick Guide](Liberty%20Limiter/repo/docs/QUICK_GUIDE.md). It takes five minutes.

## What it does

- **Optical squeeze** limiter with Compress (3:1) and Limit (10:1) modes, into a look-ahead **true-peak ceiling**.
- **Multiband:** four bands (split at 50, 100 and 250 Hz by default) with their own Squeeze. Drag the split lines right in the graph.
- **Sidechain duck:** let the kick (or any track or group) pull chosen bands down. Key filters, Key Listen, and a look-ahead option. Duck only the highs for riddim and brostep crossover moves.
- **Color:** Tube, Tape, Transformer and Fold distortion, plus **Crystalize** (metallic shimmer) and **Ripple** (bass body spread around the stereo field, sub kept mono). Oversampled up to 8x.
- **Auto Gain** for fair on/off comparison, **Delta** to hear what is being removed.
- Two spectrum analyzers at once (input magenta, output cyan), a level history graph, gain reduction per band.
- Peak, true peak and LUFS (momentary, short-term, integrated) meters.
- 16 factory presets ([list](Liberty%20Limiter/repo/docs/PRESETS.md)), your own saved presets, A/B compare, undo/redo and a History slider.

## Where it works

| Host | Status |
|------|--------|
| Ableton Live 12 (Windows) | Tested by the author. |
| Other VST3 hosts on Windows (FL Studio, Reaper, Bitwig, Cubase and others) | Should load, since this is a standard VST3 plugin, but **not tested yet**. Sidechain routing differs by host. |
| macOS and Linux | Not supported yet. See [docs/BUILDING.md](Liberty%20Limiter/repo/docs/BUILDING.md), "Other platforms". |

## Build it yourself, or fork it

See [docs/BUILDING.md](Liberty%20Limiter/repo/docs/BUILDING.md). It covers building, the code layout, and the rules for forks. How the sound engine works and what the automatic tests cover: [docs/HOW_IT_WORKS.md](Liberty%20Limiter/repo/docs/HOW_IT_WORKS.md).

If you fork this project, please keep the `NOTICE` file and credit this repository (https://github.com/Liberty-Music-Ray/Liberty-Limiter) as the original source in your README.

## Also from Liberty Music Ray

[Liberty EQ](https://github.com/Liberty-Music-Ray/Liberty-EQ): a free 12-band dynamic EQ.

## Credits

- **Liberty Music Ray:** creative direction, design, testing and every idea in the plugin.
- **Claude** (an AI model made by Anthropic): wrote nearly all of the code. This project was "vibe coded": Liberty Music Ray directed and tested, Claude wrote the code.

## License

Liberty Limiter's own code is under the Apache License 2.0 (`LICENSE`). It uses the Steinberg VST3 SDK, which is MIT licensed. See `Liberty Limiter/repo/THIRD_PARTY_NOTICES.md`.

<img src="Liberty%20Limiter/repo/docs/licenses/artwork/VST_Compatible_Logo_Steinberg_with_TM.png" alt="VST Compatible logo" width="110">

VST is a registered trademark of Steinberg Media Technologies GmbH.
