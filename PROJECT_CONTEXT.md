# PROJECT_CONTEXT – lz-transition-designer
Stand 2026-12-16 · erzeugt aus Issues, PRs, Doku, git log, Memory (keine Chats) · Verifikationsstatus je Punkt: getestet / nur gebaut / unklar

## Zweck, Zielgruppe, Reife, Version
- Sounddesign für den Videoschnitt: Swoosh, Riser, Impacts usw. in der Wellenform formen, mit Musik abhören, Höhepunkt auf den Bildschnitt setzen (README).
- Zielgruppe: Editoren, v. a. in DaVinci Resolve Studio; Standalone läuft ohne Resolve (README).
- Drei Wege: Standalone (macOS/Windows), VST3/AU-Plugin, Resolve-Skript mit FFmpeg (README). Kern ist das Skript, Plugin nur für Feinarbeit (Memory: lz-transition-designer).
- Reife: junges Repo (10 Commits seit 2026-12-08, Mac-Build lokal signiert, nicht notarisiert; Windows unsigniert) (README, git log).
- Version: neuestes Release v0.7.0 vom 2026-12-12 (gh release). Öffentlich, keine LICENSE-Datei im Repo (Memory, Dateiliste).

## Entscheidungen (Datum, Quelle, wer: Nutzer/KI)
- 2026-12-08: Repo mit ChatGPT angelegt, zunächst nur VST3 mit Sidechain-„Learn“ (Memory; Commit de77680, d2314e6).
- 2026-12-09: Hauptweg ist das Resolve-Skript, weil VST3 in Fairlight keine Nachbarclips lesen kann; neue Funktionen zuerst im Skript/CLI (Memory; Nutzer-Vorgabe, Umsetzung KI).
- 2026-12-09: Hall und Ducking werden NICHT eingebaut, das macht lz-defeedback (Memory: Nutzer Lars; Commit e6d1285 „Research notes: reverb and ducking stay in lz-defeedback“).
- 2026-12-09: Eigene Implementierung ohne GPL-Code; GPL/AGPL-Quellen nur als Konzept, MIT/ISC/BSD mit Nennung nutzbar (docs/RESEARCH.md; KI).
- 2026-12-09: Umstimmen per Signalsmith Stretch 1.4.0 (MIT, third_party/), Blockgröße 0,5 s (Memory; Commit bba6cd9).
- 2026-12-09: Tempo wird erst ab Konfidenz 0,40 übernommen (Memory; KI).
- Export-Format: Stereo-WAV 48 kHz / 24 Bit; Dateiname `hit1240ms` kodiert den Versatz zum Schnitt (README).

## Abgelehnt oder verworfen (mit Grund)
- Hall/Ducking im Tool: gehört zu lz-defeedback (Memory, Commit e6d1285).
- Resolves Clip-Pitch für Sub-Töne <70 Hz: verschiebt diese nicht (Render gemessen); stattdessen Varispeed-Kopie (Memory).
- GPL-Quellen (Apex, Surge XT, libkeyfinder, Essentia, Chordino u. a.) nicht übernommen, nur Konzepte (docs/RESEARCH.md).
- Keine geschlossenen Issues oder PRs vorhanden (gh).

## Bekannte Bugs und Grenzen
- Grundton, Akkord, Tempo sind Schätzungen; Tonart in dichten Mischungen oft „unsicher“ (Abstand <0,05), Landeton verlässlicher (README, Memory).
- Tonart-Treffsicherheit ohne Datensatz mit bekannten Tonarten unbelegt (GiantSteps nicht geladen) (Memory).
- Plugin braucht für Analyse einen Wiedergabedurchlauf im Host; speichert nur die Lautstärkekurve, Audio und Platzierung gelten pro Sitzung (README).
- Skript kann vorhandene Effekte am selben Schnitt ersetzen (Präfix LZT_/LZP_) (README, Memory).
- Fusion-UI-TextEdit hat kein Clear(); Skriptfenster erscheinen in app_list_windows erst, wenn Resolve vorn war (Memory).
- Schließe Resolve vor einem Plugin-Update (README).

## Verifikationsstand je Kernfunktion
| Funktion | Stand | Beleg |
| --- | --- | --- |
| DSP-Kern (Tonerkennung, Retune, Pad, Riser) | getestet | Tests/dsp_test.cpp, TEST-RESULTS.txt (PASS-Liste, Linux-CLI-Smoketest) |
| CI Mac/Win/Linux Build und Test | getestet | letzte drei Läufe auf main grün (gh run list, 2026-12-12) |
| Resolve-Skript, automatische Platzierung (macOS, Resolve Studio 21.2.1) | getestet | README, Memory (Projekt „LZT Test“) |
| Resolve-Skript unter Windows | nur gebaut | README: „noch nicht vollständig geprüft“ |
| Plugin-Sidechain-Analyse in Fairlight | unklar | README, Memory: ungeprüft |
| Standalone-App (Shape, Draw volume, Export, Drag WAV) | unklar | README beschreibt, kein Testbeleg im Repo |
| Tonartverlauf (HPCP, Viterbi) | nur gebaut | Commit bba6cd9; Treffsicherheit unbelegt |
| Praxiseinsatz | behauptet | Memory: Projekt 20261207_Weihnachten_KfO_01 |

## Abhängigkeiten zu anderen LZ-Repos
- lz-defeedback: übernimmt Hall und Ducking (Memory, Commit e6d1285).
- Externe: JUCE, Signalsmith Stretch (third_party), FFmpeg, DaVinci Resolve Studio (README).

## Offene Punkte (Issues)
- Keine offenen Issues (gh issue list). Offene Punkte nur aus Doku: Windows-Ablauf in Resolve und Sidechain-Analyse prüfen (README); Datensatz für Tonart-Treffsicherheit (Memory).

## Widersprüche Doku/Code
- Memory nennt als Stand v0.5.0 und „v0.4 in main ohne Tag“; tatsächlich existieren Releases bis v0.7.0 (gh release). Memory veraltet, kein Fehler im Repo.
- Memory: „Repo hat keine LICENSE“, RESEARCH.md erwähnt Namensnennung für MIT-Quellen; eine Drittlizenz-Datei im Repo wurde nicht gefunden (unbelegt).
