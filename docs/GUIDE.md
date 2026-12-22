# LZ Transition Designer · Bedienung

[Zurück zur Übersicht](../README.md)

## Standalone und Plugin

**Schnellstart** — In „Quick presets“ zum Beispiel „Fast swipe“ wählen. Das Preset spielt sofort. Die Leertaste startet, pausiert und spielt an derselben Stelle weiter. Stop oder Esc springt an den Anfang. Mit Fokus auf der Wellenform springen die Pfeiltasten links und rechts eine Sekunde, Home zum Anfang. „Loop“ wiederholt die Vorschau. Im Plugin muss der Host die Tastatureingabe durchreichen. Die Wellenform aktualisiert sich automatisch. „Store A“ merkt sich Klangregler, Länge, Tempo, Zielton und Schnittversatz. „New variation“ verändert Klangfarbe, Bewegung und Raum bei gleicher Länge und Tonart. „Swap A/B“ wechselt zwischen den Einstellungen. Beide verwenden dieselben aktuell geladenen Samples. Der Vergleich gilt bis zum Schließen des Editors.

### Swoosh direkt in der Wellenform gestalten

„Quick presets“ → „Fast swipe“ oder „Sound“ → „Swoosh“ wählen, dann **Shape**. Den gelben Punkt seitlich zum gewünschten Höhepunkt ziehen. Nach oben wird der Klang heller und der Swoosh durchläuft einen größeren Tonhöhenbereich. Die weißen IN- und OUT-Punkte formen Anstieg und Abklingen unabhängig voneinander. Je näher die Griffe am Höhepunkt liegen, desto kürzer ist die betonte Bewegung. Die Linie bewegt sich beim Ziehen. Beim Loslassen wird der Klang neu berechnet. „Undo“, „Redo“ und „Reset shape“ gelten im Shape-Modus für die Klangform.

Das Zeitlineal **Drag to seek** über der Wellenform bewegt den Abspielkopf per Klick oder Ziehen. Bei gestoppter Wiedergabe setzt es die Startposition für die Leertaste. Die CUT-Markierung folgt bei Swoosh und Swell automatisch dem Höhepunkt, solange der Schnitt nicht manuell verschoben wurde. „Auto hit“ stellt diese Kopplung wieder her.

Shape verändert den zeitlichen Ablauf und die Filterbewegung der synthetisierten FX. Bei einem Riser oder Impact markiert der mittlere Griff die Mitte der Klangbewegung. Der eigentliche Schnitt bleibt am Ende bzw. Anfang. Bei eigenen FX-Samples und reinen Pads bleibt die Lautstärkelinie verfügbar. Die gesonderte Form der Synthese ist dort deaktiviert.

### Lautstärke mit der Maus zeichnen

„Draw volume“ zeigt den ganzen Clip. Die gelbe Linie startet bei 0 dB. Direkt in der Wellenform nach unten zeichnen senkt die Lautstärke bis zur Stille, nach oben hebt sie bis +6 dB an. Beim Überfahren zeigt der Punkt Zeit und Pegel. Die graue Wellenform bleibt als Vergleich sichtbar. Die türkise folgt der Kurve. Der Effekt lässt sich während der Solo-Wiedergabe bearbeiten. Die Vorschau mit Referenzmusik nach einer Änderung neu starten.

- Mit gedrückter Umschalttaste eine Gerade ziehen, etwa für einen Fade. Rechts ziehen setzt nur den überstrichenen Bereich auf 0 dB zurück.
- Undo und Redo gehen jeweils einen Strich zurück oder vor. Im Zeichenmodus funktionieren auch Cmd+Z und Cmd+Shift+Z (Windows mit Strg). „Reset line“ oder Doppelklick setzt die ganze Linie zurück.
- „Align cut“ verschiebt die Wellenform, ohne die Lautstärke zu ändern. Die Linie folgt der relativen Cliplänge und bleibt auch beim Wechsel des Sounds erhalten. „Store A“ nimmt sie in den Vergleich auf.
- Die Kurve wirkt auf beide Kanäle, die Platzierung im Host und die WAV. Das Plugin speichert sie im Projektzustand. Die musikalische Referenz bleibt unverändert. Spitzen über 0,97 werden weich begrenzt.

**Musik als Referenz** — In der App einen Song unten auf „Music“ ziehen oder „Open music“ wählen. Den Schnitt in Sekunden einstellen und „Match at cut“ klicken. Die App liest bis zu vier Sekunden auf jeder Seite, auch aus langen Dateien. Bei unsicherem Puls bleibt das eingestellte Tempo erhalten. „With music“ spielt den Übergang zusammen mit diesem Ausschnitt. Bei langen Effekten ist daher nur ein Teil mit Musik unterlegt. In Fairlight steht diese Vorschau nach dem Lernen zur Verfügung. Beim Export bleibt die Referenz stumm.

**Timing und Klang** — „Length“ setzt die synthetische FX-Länge auf 1, 2, 4, 8 oder 16 Schläge bei 40 bis 240 BPM. FX Time von Hand ändern für freie Dauer. PAN L / R bewegt den Klang im Stereobild (positiv nach rechts, negativ nach links). Space mischt kurze, versetzte Reflexionen innerhalb der Cliplänge dazu. Beide Regler sind bei null neutral.

**Eigene Samples** — FX oder Pad auf die jeweilige Zeile ziehen (bis 60 Sekunden). FX lädt „Tune sample“, Pad lädt „FX + Pad transition“. In der Kombination ersetzt ein geladenes FX den Generator und ein geladenes Pad das synthetische Pad. „Clear FX“ und „Clear pad“ entfernen die Samples. „Pad“ allein ist der Synthesizer. Bei einem eigenen FX dient FX Shape als Orientierung für die Schnittmarke.

**In den Schnitt** — Wellenform am festen CUT ausrichten. „Auto hit“ setzt die Markierung zurück. „Drag WAV out“ auf den Zielordner oder in einen Editor ziehen, der Datei-Drops unterstützt. Die WAV bleibt in Music/LZ Transitions liegen. Beim Archivieren ins Projekt übernehmen. „Export WAV“ öffnet die freie Zielwahl. Der Dateiname enthält die Position von CUT in Millisekunden ab Dateianfang. Bei hit1500ms beginnt die Datei 1,5 s vor dem Schnitt. Die App setzt keine Resolve-Clips automatisch. Dafür gibt es das Resolve-Skript.

Die Bedienentscheidungen orientieren sich an [Erfahrungen mit der Resolve-Soundbibliothek](https://www.reddit.com/r/davinciresolve/comments/1vpgmfg/how_to_have_media_storage_open_in_edit_page/) und den Krotos-Beispielen für [WAV-Drag-and-drop](https://krotos.studio/blog/whoosh-sound-effects-krotos-studio) und [Varianten bei gleichem Timing](https://krotos.studio/blog/premiere-plugin-getting-started).

## Schnellstart (Resolve)
1. Installer ausführen: macOS „Plugins und Resolve installieren.pkg“ aus `LZ-Transition-Designer-macOS.dmg`, Windows `LZ-Transition-Designer-Windows-Setup.exe` mit „Resolve-Skript“. Analyseprogramm und ffmpeg (LGPL) sind dabei. Benötigt DaVinci Resolve Studio (Scripting). Aus dem Quelltext geht es weiter mit `install-resolve.sh` bzw. `install-resolve.ps1` und einem eigenen ffmpeg.
2. In Resolve die Timeline öffnen, Playhead in die Nähe des Schnitts stellen.
3. **Workspace › Scripts › LZ Transition Designer** öffnen, Typ und Länge wählen, **Erzeugen und platzieren**.
4. Der Effekt liegt orange auf der Spur `LZ FX`; der Hit sitzt auf dem Schnittframe. Typ oder Länge ändern und erneut erzeugen ersetzt ihn. Verschieben, Trimmen und Blenden wie bei jedem Clip in Resolve.

### Optionen im Fenster
- **Wo:** Schnitt am Playhead (nächster Videoschnitt innerhalb ±2 s, sonst die Playhead-Position) · alle Timeline-Marker · alle Schnitte auf V1.
- **Musikspuren:** leer = alle aktiven Audiospuren außer `LZ FX`, sonst Nummern wie `2,3`.
- **Länge auf Beats:** rundet die Länge auf 1/2/4/8/16 Schläge, wenn vor dem Schnitt ein klarer Puls erkannt wird. Ohne klaren Puls bleibt die eingestellte Länge.
- **Pad danach:** legt nach dem Effekt ein Pad in der Tonart der Musik nach dem Schnitt.
- **Neue Variante:** neuer Zufallswert, gleiche Einstellungen.

**Vorhandene Clips stimmen:** Audioclips in der Timeline auswählen, Zielton wählen (Standard G), **Ausgewählte stimmen**. Das Tool misst, auf welchem Ton der Clip landet (lautester Ton im letzten hörbaren halben Sekunde), und verschiebt ihn auf den Zielton:
- **Automatisch:** Landeton ab 70 Hz über die Pitch-Einstellung des Clips in Resolve (Länge bleibt); darunter über Signalsmith, weil Resolves Clip-Pitch so tiefe Töne stehen lässt.
- **Signalsmith (Kopie, gleiche Länge):** polyphones Umstimmen mit Signalsmith Stretch: Akkorde, Pads und Sub-Töne wandern gemeinsam, die Länge bleibt exakt. Abweichung in Tests ≤ 5,4 Cent von 46 bis 290 Hz.
- **Varispeed (Kopie, wie Tonband):** alle Frequenzen wandern, die Länge ändert sich um denselben Faktor.
- Kopien ersetzen den Clip auf derselben Spur, übernehmen Lautstärke und Blenden, das Ende bleibt auf demselben Frame.

Analyse: 4 s Musik vor und nach dem Schnitt, gemischt aus allen gewählten Spuren. Ein Riser startet im Grundton davor und landet im Grundton danach. Clips mit Tempoänderung werden für die Analyse übersprungen. Die erzeugten WAVs liegen in `~/Documents/LZ Transition Designer/<Projekt>/` und im Media-Pool-Ordner `LZ Transitions`.

**Nur messen:** ändert nichts. Mit ausgewählten Audioclips misst es jeden Clip (mit seiner Pitch-Einstellung), ohne Auswahl die Musik 4 s vor und 4 s nach dem Playhead (alle Musikspuren gemischt, mit Pitch und Lautstärke der Clips). Bei Material ab 20 s zeigt es auch den Tonartverlauf. Angezeigt werden Landeton mit Abweichung in Cent und Verschiebung bis zum Zielton (✓ unter 0,1 Halbton), Tonart mit Einstufung sicher/wahrscheinlich/unsicher und den nächsten Kandidaten, Akkord, Stimmung gegen A = 440 Hz, Pegel und Tempo.

**Tonerzeuger (Pads):** legt Pads in der Tonart der Musik unter einen Bereich (In/Out-Punkte, ausgewählte Clips oder ganze Timeline). Drei Schichten, jede auf einer eigenen Spur: `LZ Pad Grund` (Grundton und Quinte tief), `LZ Pad Akkord` (offene Lage), `LZ Pad Glanz` (zwei Oktaven höher, hell). Mit „Einzeln je Schnitt“ wird jede Schicht an den Schnitten auf V1 in einzelne Clips geteilt, die nahtlos aneinander liegen; jeder lässt sich löschen, stummschalten oder im Pegel ändern.
- Tonart: automatisch gemessen (Bereichsmitte, höchstens 60 s) oder von Hand. „Stimmung der Musik übernehmen“ stimmt die Pads auf die gemessene Abweichung von 440 Hz.
- Akkorde: Grundakkord halten · **Tonart folgt der Musik** (misst den Tonartverlauf im Bereich, bis 300 s, und legt je Abschnitt den Grundakkord; Wechsel rutschen auf einen Schnitt auf V1, wenn einer höchstens 1,5 s entfernt ist) · Akkordfolge mit Wechsel an den Schnitten (Moll i–VI–III–VII, Dur I–V–vi–IV) · eigene Akkorde, z. B. `Gm Eb Bb F`, `i VI III VII`, `Gm:4 Eb:2` (Sekunden nach dem Doppelpunkt; ohne Sekunden wechseln sie an den Schnitten). Deutsche Namen wie `Es`, `Fis`, `Hm7` gehen auch; `B` ist H, für B-Dur `Bb` schreiben.
- Klang: Warm, Luftig, Chor, Glanz, Grundton (Drone), Glas. Pegel (Spitze der Summe aller Schichten), Bewegung, Ein- und Ausblenden. Neu erzeugen ersetzt die Pads im Bereich; „Neue Variante“ würfelt neu.
- Klangerzeugung: PADsynth-Verfahren (jede Teilschwingung als schmales Rauschband, zufällige Phasen, eine inverse FFT, nahtlose Schleife), Akkordwechsel mit Equal-Power-Überblendung. Die Schichten addieren sich exakt zur Summe.

### Kommandozeile

`lz_transition keys music.wav --window 8 --hop 2` (Tonartverlauf als Abschnitte), `lz_transition measure clip.wav G` (alles, was „Nur messen“ zeigt, als JSON), `lz_transition pad --chords "Gm Eb Bb F" --seconds 30 --preset warm --stems --cuts 8,16,24 --out pad.wav`, `lz_transition landing clip.wav G` (Landeton + nötige Verschiebung), `lz_transition retune in.wav 0.9 out.wav --varispeed --fps 25`, `lz_transition auto --before a.wav --after b.wav --type riser --duration 3 --snap --fps 25 --out fx.wav` prints a JSON line with the analysis, `hit` (seconds) and `hitFrames`.

## Fairlight plugin
1. Add the plugin to a stereo audio track or bus that is processed throughout the cut. For a dedicated FX track, use a silent audio clip across the whole region if the host suspends empty tracks.
2. Select **Main input** to learn the music on this track/bus, or enable Fairlight's external sidechain and send the music track/bus to **Music Reference**, then select **Music sidechain**. The plugin does not mix the sidechain into the output.
3. Enter the cut in host-relative timeline seconds, or use **Mark playhead** after the host has delivered a transport position. Check the displayed value: the last processed position may be stale when the host is stopped, and host time need not equal displayed timecode.
4. Click **Learn +/- 4s**, play the timeline from at least four seconds before to four seconds after the cut. The plugin captures both sides by host sample position, not wall-clock time; repeated blocks do not inflate coverage. It learns a root candidate, a tentative major/minor chord, and reference energy. It rejects weak/noisy candidates. Capture completion automatically adapts the target and renders. A generated riser starts in the previous root class and lands in the next root class when reliable; the pad uses the destination root/chord. A pre-existing FX sample is still shifted as a whole; its internal pitch contour is not independently reharmonized.
5. Choose Riser, Swoosh, Downer, Impact, Sub drop, Swell, Braam, Reverse impact, Pad, Tune sample, or FX + Pad transition. Use FX Shape to choose the generator in FX + Pad mode. Import your own samples if desired.
6. Select **Align cut** and drag the rendered waveform left/right against the fixed CUT marker to position the FX. Press **Place at cut** to overlay it on host playback at the chosen sample position. Preview mixes with the main audio rather than replacing it. Editing settings disarms stale placement.
7. For permanent project delivery, export stereo 48 kHz/24-bit WAV, align it to the cut using the shown relative start, or bounce the active FX track in Fairlight. Placement/captured audio are currently session-memory only; the rendered waveform's position is not saved with the project. Standard VST3 does not read arbitrary past/future media without a playback pass or host integration.
