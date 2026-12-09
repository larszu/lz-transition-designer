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
Hall und Ducking gehören nicht hierher: dafür gibt es lz-defeedback.
1. HPCP-Gewichtung (Obertöne 1–8, 0,6^(h−1)) und Verwerfen perkussiver Frames für die Tonart in dichten Mischungen.
2. Tonart über die Zeit (Segmentierung), damit Pads Modulationen der Musik folgen.
3. Signalsmith Stretch (MIT) für polyphones Stimmen statt Phasenvocoder.

## Update 2026-12-09 (v0.6.0)
- Tonart in dichten Mischungen: HPCP-artige Chroma je Frame (Whitening gegen den Pegel der Umgebung ±1/6 Oktave, nur herausragende Spitzen, Obertonsummation 0,6^(h−1) bis h=6, Wurzelkompression, perkussive Frames mit Spektralfluss > 3× Median zählen 0,3, verrauschte Frames gar nicht).
- Gegenprobe an 6 echten Stücken (Projekt KfO, je 60 s, Original und um +2/+5 Halbtöne verschoben, keine Grundwahrheit vorhanden): neue Methode klarer (mittlerer Abstand ~0,16 statt ~0,08) und beide Hälften stimmen öfter überein (12/18 statt 10/18); Transpositionskonsistenz alt 6/6, neu 5/6 (orchestrales Suspense-Stück). Synthetische Kadenzen mit Schlagzeug: beide 6/6. Für eine echte Treffermessung fehlt ein Datensatz mit bekannten Tonarten (z. B. GiantSteps Key, CC-Lizenz) – nicht heruntergeladen.
- Tonartverlauf: Fenster 8 s, Schritt 2 s, Viterbi mit Wechselstrafe 0,35, Abschnitte unter max(4 s, Fenster/2) werden den Nachbarn zugeschlagen.
- Signalsmith Stretch 1.4.0 (MIT) eingebunden; Blockgröße 0,5 s statt 0,12 s, weil die Voreinstellung tiefe Töne bis 42 Cent falsch verschob.
