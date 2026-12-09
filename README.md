# Leviathan: Bass Polish From The Deep

A Castle Danger Music Company insert effect (VST3 / AU, built with JUCE). Put it **first on a bass track** (after an amp sim, if any): it polishes the bass for the mix, and **The Oracle** tells you what to fix at the amp, the DI or the instrument. The bass sibling of [Kraken](https://github.com/etoney/kraken) (guitar) and [Siren](https://github.com/etoney/siren) (vocals).

![Leviathan](https://raw.githubusercontent.com/etoney/leviathan/screenshots/gui.png)

## The chain (in signal order)
| Stage | What it does |
|---|---|
| **Cleanup** | **Sub Cut** (24 dB/oct, 20-80 Hz) and **Noise**: a string / fret noise tamer. 5 ms sub-frames, decided 30 ms late: a jump above 2.5 kHz with no rise in the band under 200 Hz is a squeak, not a note, and a 2 kHz high shelf dips only then (applied after the STFT delay, so the cut lines up with the squeak). Each with its own switch |
| **Split** | Linkwitz-Riley 4 crossover at **Freq** (60-400 Hz). The lows pass clean (or folded to mono with **Mono Lows**); the top gets **Grit** (tanh drive + 5.5 kHz smoothing, level matched) and **Squash** (RMS compressor with make-up) |
| **Resonance** | STFT suppressor (linked L/R). **Depth**: ducks narrow peaks that stand out of a fine vs broad spectral envelope, 150 Hz-5 kHz. **Boom**: a 4 s long-term average of 28-330 Hz; a bin that sits above the octave around it is a room / cab mode, and it is pulled back only while a note sounds there. **Sharp** sets the fine envelope's width |
| **Leveler** | Note leveler: RMS compressor keyed from the band over 50 Hz, threshold riding the long-term level (**Squeeze**); **Punch** sets the attack (2-32 ms), automatic make-up |
| **Sculpt** | Sub (45 Hz shelf), Thump (100 Hz bell), Growl (700 Hz bell), Clank (2.5 kHz bell), +-6 dB |
| **Kick Space** | Optional sidechain input "Kick": the kick's envelope (low-passed, lined up 2 ms early against the delayed bass) dips a 140 Hz low shelf by up to 14 dB (**Duck**), released over **Length** (30-400 ms) |
| **Polish** | **Harmonics**: the lows under 110 Hz, level-normalised, through an odd + even waveshaper, band-passed 160 Hz-1.5 kHz and added back (so small speakers show the low notes). **Heat**: unity-gain soft saturation with a little asymmetry |
| **In / Out** | Input, Mix, Output, meters, and **Hear Removed** (only what Sub Cut + Noise + Resonance take out) |

Latency: 2048 samples at 44.1/48 kHz, 4096 at 88.2/96 kHz, 8192 above (reported to the host). With every stage off Leviathan is a clean delay (nulls at -130 dB).

## The Oracle
It measures the raw input and lights eight lamps, each with what it heard and the usual fix at the source:

| Lamp | Measured from |
|---|---|
| **Level** | Clipping (3+ samples at full scale) and the average playing level |
| **Sub** | The 31 Hz octave vs 63-125 Hz |
| **Mud** | 250-500 Hz vs its neighbours |
| **Flab** | Distortion on the whole bass: how much each note's attack stands above its sustain (a fuzzed bass has none), plus too few separate notes |
| **Even** | Note-to-note level spread (onsets found by a low-band jump), and Boom's standing bump (a room / cab mode). Ignored when Phase's comb is the cause |
| **Strings** | High-frequency jumps with no low-band rise (squeaks and clank), per 10 s |
| **Mono** | Stereo tracks only: side level and L/R correlation under 150 Hz |
| **Phase** | Comb notches in the long-term spectrum, 200 Hz-4 kHz (a DI + amp blend out of time or polarity) |

The **Low End** gauge shows 63-125 Hz against 500 Hz-1 kHz, thin to heavy. **Auto-Set** listens for 8 s of playing, then sets Sub Cut, Noise, Resonance depth and boom, Leveler squeeze, Mono Lows and Sculpt.

The thresholds were set on a simulated bass (`test/bass_sim.h`: a Karplus-Strong string playing a riff, finger or pick, with switchable sub, rumble, mud, fuzz, uneven notes, a cab / room mode, string squeaks, stereo lows, DI + amp blends, hiss and clipping) and should be checked on real recordings, especially Flab and Strings.

## Building
```
cmake -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release --target Leviathan_VST3   # Leviathan_AU on macOS
cmake --build build --target leviathan_dsp_test && ./build/leviathan_dsp_test      # DSP + Oracle checks (no JUCE)
cmake --build build --target LeviathanSnapshot                                 # plugin checks + gui.png
```
CI (`.github/workflows/build.yml`) builds universal macOS VST3 + AU and Windows VST3, runs the tests, builds the signed + notarized `.pkg` (when the Apple secrets are set) and the Windows `.exe` installer, test-installs both, and on `main` publishes them to the `downloads-macos` / `downloads-windows` branches. No standalone app.

Castle Danger Music Company. We make music.
