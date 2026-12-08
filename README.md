# LZ Transition Designer — v0.1.0

Native audio-effect plugin source project (VST3, AU on macOS, Standalone) for video postproduction. No subscription, account, cloud service or commercial sound libraries are required. The C++ DSP engine has no third-party dependency. The native wrapper uses JUCE 8.0.6 (downloaded by CMake on first configure).

**Status:** DSP and standalone WAV command-line tool built and tested on Linux. Native JUCE wrapper, macOS/Windows binaries, DAW plugin scanning, Gatekeeper and Fairlight interoperability have NOT been built or validated in the current environment. No installers or signed binaries included. Native CI build status is available in the repository Actions tab.

## What it does

- Load or capture an FX sample (up to 60 seconds). Automatic end-pitch estimation based on a YIN-style periodicity detector; short, bounded extrapolation for consistent sweeps. No pitch shifting if no reliable periodic pitch is found.
- Load a pad as reference. Bass-weighted chroma analysis proposes a root and automatically selects it when the margin passes the heuristic threshold. It is not a full chord/key detector and can be wrong for inversions, polyphonic or noisy sources.
- Tune sample: constant pitch shift to the closest octave of the target note. Offline phase-vocoder stretch plus windowed-sinc resampling retains duration and the rise/fall curve; quality is basic, without transient or formant preservation, and stereo phase coherence is not guaranteed.
- Riser: ascending oscillator glide ending at the chosen root with evolving filtered noise. Swoosh: mainly filtered noise with a descending tonal layer. Pad: additive detuned stereo root or major/minor chord with slow modulation. New variation changes the noise seed.
- FX + Pad transition: uses imported FX when present, tunes it to the target, and applies an equal-power crossfade into an imported pad or a synthesized pad. Imported sample lengths are retained; generator length controls apply only to generated sounds. Imported pad audio itself is not transposed. The root must be selected correctly for harmonic matching.
- Waveform preview, in-plugin audition, 24-bit PCM stereo WAV export at 48 kHz. Preview temporarily substitutes the insert's input. Normal plugin playback passes input through unmodified; no automatic replacement of Resolve timeline clips and no real-time autotune insert in v0.1.
- Host capture is manual start/stop (automatic pitch analysis thereafter), limited to 60 seconds. Audio generation and analysis currently run synchronously in the editor; long files can briefly freeze UI. UI settings save in plugin state, loaded/captured audio and rendered previews do not survive project reload. Export your WAVs before closing the project.

## Build on Apple Silicon Mac

Requirements: Xcode command line tools, CMake >= 3.22, git and internet access to download JUCE. The script does not install plugins or change system settings automatically.

```sh
xcode-select --install  # only if not installed yet
brew install cmake      # only if missing
bash build-mac.sh
```

Expected artifacts under `build/LZTransitionDesigner_artefacts/Release/`: `VST3/LZ Transition Designer.vst3`, `AU/LZ Transition Designer.component`, and `Standalone/LZ Transition Designer.app`.

Copy the VST3 into your user plugin folder (macOS, no sudo):

```sh
mkdir -p "$HOME/Library/Audio/Plug-Ins/VST3"
cp -R 'build/LZTransitionDesigner_artefacts/Release/VST3/LZ Transition Designer.vst3' "$HOME/Library/Audio/Plug-Ins/VST3/"
```

Or install the AU in `~/Library/Audio/Plug-Ins/Components/`. Builds are unsigned/not notarized for distribution; macOS security checks and host scanning may need attention. Do not disable system security globally. If Fairlight does not scan the VST3, try the AU or standalone first, and inspect the host's plugin scan result.

Windows: with Visual Studio C++ desktop workload, git and CMake installed, `cmake -S . -B build` then `cmake --build build --config Release --parallel 4`. Copy the VST3 from the artifacts folder to the normal Windows VST3 location if the build succeeds. CI: push this source to a repo you control and run the Build and test workflow; macOS and Windows build artifacts will be attached to a successful run. CI artifacts are unsigned and not notarized. See the [GitHub Actions workflow](https://github.com/larszu/lz-transition-designer/actions) for build results and downloadable artifacts.

## Fairlight workflow

1. Add the effect to a track or use the standalone app. If importing from disk, click Load FX; for a clip already in the timeline, solo the appropriate track, click Capture input, play the desired clip and click Finish capture. Avoid capturing unrelated audio.
2. Load an existing musical pad with Load pad, or choose target root (e.g. G) and chord (e.g. Minor). Pad analysis is automatic; uncertain estimates are not applied. The display reports the detected source end tone and proposed semitone shift.
3. Choose Tune sample for the original sound with unchanged duration, Riser/Swoosh/Pad to synthesize, or FX + Pad transition for an assembled transition.
4. Click Preview (the host must be processing the audio insert; otherwise start transport or use standalone), Render or Export WAV. Import the generated WAV into Resolve and align it at the intended edit. The original source is untouched.

## Testable without JUCE (macOS, Windows, Linux)

```sh
cmake -S . -B build-dsp -DLZ_BUILD_PLUGIN=OFF -DCMAKE_BUILD_TYPE=Release
cmake --build build-dsp --config Release
ctest --test-dir build-dsp -C Release --output-on-failure
mkdir -p Examples
./build-dsp/lz_dsp_tests Examples
./build-dsp/lz_transition analyze Examples/C-original-test.wav
./build-dsp/lz_transition tune Examples/C-original-test.wav G tuned.wav
./build-dsp/lz_transition transition Examples/C-original-test.wav Examples/G-minor-pad.wav combined.wav
./build-dsp/lz_transition generate transition G minor 5 generated.wav
```

On Windows use `build-dsp/Release/lz_transition.exe` for multi-config generators. The CLI accepts mono/stereo RIFF WAV PCM 16/24/32-bit or 32-bit float; native GUI supports additional file types through JUCE. `TEST-RESULTS.txt` records the synthetic DSP test output. Generate the actual WAV examples in `Examples/` using the test command above, or download the WAV examples artifact from GitHub Actions. The C and G files are test tones, not cinematic assets. The other files demonstrate a generated G-minor pad and a short riser-to-pad transition.

## Related open-source projects (research, not bundled)

- RVRSE — https://github.com/SamuFL/rverse — MIT project for reverse-reverb riser + impact transitions; good reference for future reverse mode.
- Signalsmith Stretch — https://github.com/Signalsmith-Audio/signalsmith-stretch — MIT polyphonic time/pitch engine; a strong upgrade candidate for v0.2. Not included or called by the current DSP.
- HelixTune — https://github.com/GPTmadeit/HelixTune — pitch detection, stabilisation, key detection and pitch-correction UI; MIT source with separately licensed JUCE dependency. Not used.
- Surge XT — https://github.com/surge-synthesizer/surge — GPL-3 synthesizer, inspiration for richer pad generation, not included.
- ZynAddSubFX — https://github.com/zynaddsubfx/zynaddsubfx — includes PAD synthesis, not included.
- iPlug2 — https://github.com/iPlug2/iPlug2 — permissively licensed plugin framework (zlib-like), attractive if a commercial release needs an alternative to JUCE.

## Licensing and next steps

No third-party source from the researched projects is copied into this project. A distribution license for the original project code has not been selected on the user's behalf. JUCE 8 is dual-licensed (AGPLv3 or JUCE commercial terms). See https://juce.com/legal/juce-8-licence/ and https://github.com/juce-framework/JUCE/tree/8.0.6 before public distribution. The free JUCE 8 Starter commercial tier has eligibility/revenue conditions; unrestricted closed-source redistribution is not promised. The DSP can run independently without JUCE.

Priorities: validate native builds and Fairlight host capture, switch pitch shifting to a mature stereo/transient-aware engine, add loopable pads, more envelopes and sound design layers, transient/impact/reverse FX, reference chord/scale estimation, batch render and background jobs, plugin state portability, signed releases. The v0.1 is intentionally an offline sound designer rather than a full DAW instrument or real-time pitch-correction effect.
