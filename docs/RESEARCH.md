# Research and roadmap — 2026-12-08

## Product direction
A cinematic sound-design workstation for editors: selectable transition types, tonal matching to music or pads, and a non-destructive multi-lane waveform timeline. Drag clips to position them, drag edges to trim, drag fade handles, set a frame-accurate hit marker, audition, and export a 48 kHz/24-bit WAV or individual stems. Standalone export is the reliable route to Resolve; host integration needs testing.

## Candidate sources (not yet integrated)
- [Apex by DSK](https://www.dskmusic.com/apex/) / [source](https://github.com/dskmusic/apex-by-dsk): GPLv3; useful competitive reference, 9 transition types, layered synthesis, hit point, drag-out WAV.
- [RVRSE](https://github.com/SamuFL/rverse): MIT; reverse reverb rise into an imported impact; iPlug2.
- [Signalsmith Stretch](https://github.com/Signalsmith-Audio/signalsmith-stretch): MIT; polyphonic pitch/time scaling.
- [PADsynth](https://zynaddsubfx.sourceforge.io/doc/PADsynth/PADsynth.htm): public domain reference algorithm and C++ class. Supply a compatible inverse FFT instead of assuming FFTW is suitable for proprietary distribution.
- [AudioQ](https://github.com/Szunias/AudioQ): MIT; JUCE granular synthesis, waveform regions and sample loading.
- [Granade](https://github.com/Audio-Builders-Foundry/granular_synth): MIT; granular synthesis.
- [LayerEngine](https://github.com/samplaman/layerengine): MIT; multilayer granular synthesis.
- [Waveform Playlist](https://github.com/naomiaro/waveform-playlist): MIT; web-based multitrack editing, waveform clip movement, fades, trim and render. Reference for native editor or web frontend.
- [PaulXStretch](https://github.com/essej/paulxstretch): GPLv3 with App Store exception; reference for spectral textures.
- [Surge XT](https://github.com/surge-synthesizer/surge): GPLv3; synth design reference.
- [libkeyfinder](https://github.com/mixxxdj/libkeyfinder): GPLv3; musical key estimation reference.
- [Cine SFX Studio](https://github.com/workmanl/Cine-SFX-Studio): layered browser synthesis; verify license before reuse.
- [UVI Whoosh FX](https://www.uvi.net/index.php/whoosh-fx) and [Krotos Weaponiser](https://krotos.studio/weaponiser): commercial UI/workflow references.

## Proposed implementation order
1. Transition types: tonal/noise riser, whoosh, reverse impact, downer, braam, sub drop, swell and pad transition. Parameterize transition shape separately from pad mode.
2. Non-destructive clip model with source samples, position, in/out, gain, fade-in/out, and time-stretch. Cache waveform peaks; drag previews must not render DSP on the audio thread. Preview and export must use exactly the same arrangement.
3. Independent hit-point marker, frame snapping (23.976/24/25/29.97/30/50/59.94/60), overlap and crossfade.
4. Automatic pitch analysis with a confidence threshold, end-tone matching that preserves the glide, and chord/key candidates for references; noise stays untuned.
5. High-quality pads: PADsynth, granular and spectral techniques; root/chord, loop, envelope, shimmer, stereo and mood.
6. Signalsmith Stretch evaluation for polyphonic pitch/time correction. Keep permissive dependencies where possible and check all transitive licenses, including the selected plugin framework.

No third-party source has been imported in this research step. Native plugin build and Fairlight behavior still require verification.
