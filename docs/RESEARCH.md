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

## Update 2026-12-09 (v0.5.0)
Umgesetzt, jeweils eigene Implementierung ohne fremden Code:
- Tonart: Chroma aus interpolierten Spektralspitzen (50–2000 Hz, Bass stärker gewichtet), vorher Stimmungsschätzung als zirkulärer Mittelwert der Cent-Abweichungen; Pearson-Korrelation mit Krumhansl-Kessler- (1982) und Temperley-Profilen (2007, Kostka-Payne), gemittelt. Konfidenz = Abstand zur zweitbesten Tonart; ab 0,05 „wahrscheinlich“, ab 0,12 „sicher“.
- Akkord: Kosinus-Ähnlichkeit mit Dreiklang-, sus- und Septakkord-Schablonen, Grundton höher gewichtet.
- Pads: PADsynth nach der gemeinfreien Beschreibung von Nasca Octavian Paul; Tabelle 2^18, Bandbreite 6–60 Cent je Klang.

Lizenzprüfung der Kandidaten (GitHub-API, Dezember 2026; LICENSE-Texte nicht einzeln gelesen):
- Nur Konzepte (GPL/AGPL/ohne Lizenz): Apex by DSK (GPL-3.0), Surge XT (GPL-3.0), libkeyfinder (GPL-3.0), PaulXStretch (GPL mit Ausnahme), Essentia (AGPL-3.0), QM Vamp Plugins und NNLS-Chroma/Chordino (GPL-2.0), Cine SFX Studio (keine Lizenz = alle Rechte vorbehalten), PadSynthJUCE (keine Lizenz).
- Übernehmbar mit Namensnennung (MIT/ISC/BSD): rverse, Signalsmith Stretch und Signalsmith DSP, AudioQ, granular_synth, layerengine, waveform-playlist, librosa (ISC, Referenz für Chroma und Stimmung), sevagh/pitch-detection (YIN/MPM), Dattorro-Plate-Umsetzungen (el-visio/dattorro-verb u. a.). madmom: Code BSD, Modelle getrennt und vermutlich nicht kommerziell nutzbar.

Nächste Schritte:
1. Hall für die Pads (Dattorro-Plate, 4–8 s) statt nur PADsynth-Breite; Shimmer mit Rückkopplung über Oktave.
2. HPCP-Gewichtung (Obertöne 1–8, 0,6^(h−1)) und Verwerfen perkussiver Frames für die Tonart in dichten Mischungen.
3. Tonart über die Zeit (Segmentierung), damit Pads Modulationen der Musik folgen.
4. Ducking der Pads unter Sprache (Dialogspur erkennen, −3 dB).
5. Signalsmith Stretch (MIT) für polyphones Stimmen statt Phasenvocoder.
