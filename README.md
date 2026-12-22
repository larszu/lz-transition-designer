# LZ Transition Designer

**Sounddesign für den Videoschnitt.** Forme einen Swoosh direkt in der Wellenform, hör ihn mit deiner Musik ab und setze seinen Höhepunkt auf den Bildschnitt.

[**Für macOS laden**](https://github.com/larszu/lz-transition-designer/releases/latest/download/LZ-Transition-Designer-macOS.dmg) · [**Für Windows laden**](https://github.com/larszu/lz-transition-designer/releases/latest/download/LZ-Transition-Designer-Windows-Setup.exe) · [Alle Releases](https://github.com/larszu/lz-transition-designer/releases) · [Anleitung](docs/GUIDE.md)

[![LZ Transition Designer im Shape-Modus. Der Swoosh dauert zwei Sekunden, die gelbe Kurve erreicht ihren Höhepunkt bei 1,24 Sekunden.](docs/screenshots/shape.webp)](docs/screenshots/shape.webp)

**[Diesen Swoosh anhören ↗](https://raw.githubusercontent.com/larszu/lz-transition-designer/main/Examples/swoosh.mp3)** · 2 Sekunden · MP3<br>
Der Ton im Beispiel stammt direkt aus der abgebildeten Einstellung. Der Schnitt liegt bei 1,24 Sekunden. Ziehst du den gelben Punkt nach links, kommt der Höhepunkt früher. Die Gesamtlänge bleibt gleich.

## Dein erster Übergang

Die App läuft ohne DaVinci Resolve. Homebrew, ein Terminal oder ein eigenes ffmpeg brauchst du nicht.

- **Mac** (Apple-Chip und Intel): Öffne `LZ-Transition-Designer-macOS.dmg` und ziehe die App auf „Programme“. Für die Plugins (VST3, AU) und das Resolve-Skript doppelklickst du im selben Fenster **Plugins und Resolve installieren.pkg**; es fragt einmal nach dem Admin-Passwort.
- **Windows**: Starte `LZ-Transition-Designer-Windows-Setup.exe`. Es installiert ohne Administratorrechte für dich, legt Verknüpfungen im Startmenü und auf dem Desktop an und richtet auf Wunsch das VST3-Plugin und das Resolve-Skript ein. Entfernen über Einstellungen › Apps.
- **Noch nicht signiert**: Der Mac meldet beim ersten Start, dass er den Entwickler nicht prüfen kann. Öffne die App (und das .pkg) dann mit Rechtsklick › Öffnen › Öffnen oder wähle unter Systemeinstellungen › Datenschutz & Sicherheit „Dennoch öffnen“. Windows SmartScreen zeigt „Der Computer wurde durch Windows geschützt“: „Weitere Informationen“ › „Trotzdem ausführen“.

1. Wähle **Quick presets → Fast swipe**. Mit der **Leertaste** pausierst du die Vorschau und hörst an derselben Stelle weiter.
2. Öffne **Shape**. Ziehe den gelben Griff seitlich für das Timing und nach oben für einen helleren Klang. Mit **IN** und **OUT** formst du Anstieg und Ausklang.
3. Wechsle zu **Draw volume** und zeichne die Lautstärke ein. Halte **Shift** für eine Gerade. Mit der rechten Maustaste radierst du einzelne Stellen zurück auf 0 dB.
4. Ziehe **Drag WAV out** in deinen Schnitt oder wähle **Export WAV**. Du bekommst eine Stereo-WAV mit 48 kHz und 24 Bit.

> **Tipp zum Anlegen**<br>
> Steht im Dateinamen `hit1240ms`, beginnt die WAV 1,24 Sekunden vor dem Schnitt. In **Align cut** verschiebst du die Wellenform unter der festen CUT-Marke. **Auto hit** richtet sie wieder automatisch aus.

## Mit deiner Musik arbeiten

Ziehe einen Song auf **Music**, stelle die Schnittzeit ein und klicke auf **Match at cut**. Die App analysiert bis zu vier Sekunden vor und nach dem Schnitt. Bei einem klaren Puls kannst du die Länge in Beats wählen. **With music** spielt beides zusammen. Im Export hörst du nur den Effekt.

| Was du vorhast | Wo du anfängst |
| --- | --- |
| Einen Übergang ohne Schnittprogramm bauen | **Standalone** für macOS und Windows |
| Eigene Samples stimmen oder den Effekt auf einer Spur hören | **VST3** für macOS und Windows oder **AU** für macOS |
| Effekte automatisch an Schnitten oder Markern platzieren | **Resolve-Skript** für DaVinci Resolve Studio (ffmpeg ist im Installer dabei) |

Zum Vergleichen speicherst du einen Klang mit **Store A**, erzeugst mit **New variation** eine zweite Fassung und wechselst mit **Swap A/B** zwischen beiden. Neben Swooshes gibt es Riser, Downer, Impacts, Sub Drops, Swells, Braams, Reverse Impacts und Pads.

## Installation und Hilfe

- [Bedienung, Tastenkürzel und eigene Samples](docs/GUIDE.md) · [Resolve-Skript einrichten](docs/GUIDE.md#schnellstart-resolve) · [Fairlight walkthrough in English](docs/GUIDE.md#fairlight-plugin)
- [Fehler melden oder eine Funktion vorschlagen](https://github.com/larszu/lz-transition-designer/issues) · [Weitere Software von Lars Zumpe](https://zumpelars.de/software-preview/#weitere)

Solange die Signatur-Zertifikate fehlen, ist die Mac-Version nur lokal signiert und nicht von Apple notarisiert und die Windows-Version unsigniert; die Release-Pipeline signiert und notarisiert automatisch, sobald sie eingerichtet sind. Das mitgelieferte ffmpeg ist ein LGPL-Bau ohne GPL-Teile ([Quellen](https://github.com/larszu/lz-scopes/releases/tag/ffmpeg-9.0.2-lgpl1)). Schließe Resolve vor einem Plugin-Update. Das Skript kann vorhandene Effekte am selben Schnitt ersetzen. Sichere bei wichtigen Projekten vorher eine Kopie der Timeline.

<details>
<summary><strong>Technische Hinweise und Grenzen</strong></summary>

- Grundton, Akkord und Tempo sind Schätzungen. Bei komplexen Mischungen lohnt sich der Vergleich mit einer manuell gewählten Tonart.
- Die Standalone-App liest Musik aus einer Datei. Das Plugin braucht für die Analyse einen Wiedergabedurchlauf im Host. Das Resolve-Skript liest die Quelldateien der Timeline.
- Das Plugin speichert die Lautstärkekurve. Aufgenommene Audiodaten und die Platzierung in der Timeline gelten für die laufende Sitzung. Exportiere für die Übergabe eine WAV.
- Die automatische Platzierung per Skript wurde unter macOS in Resolve Studio 21.2.1 getestet. Die Sidechain-Analyse im Plugin und der Windows-Ablauf in Resolve sind noch nicht vollständig geprüft.

</details>

<details>
<summary><strong>Selbst bauen und testen</strong></summary>

Für die Audio-Engine und das Kommandozeilenprogramm brauchst du CMake ab 3.22 und einen C++17-Compiler.

```sh
cmake -S . -B build-dsp -DLZ_BUILD_PLUGIN=OFF -DCMAKE_BUILD_TYPE=Release
cmake --build build-dsp --config Release --parallel
ctest --test-dir build-dsp -C Release --output-on-failure
```

Das App-Symbol liegt in `packaging/icon/` und stammt aus
[larszu/lz-icons](https://github.com/larszu/lz-icons) – von dort kopieren, nicht neu zeichnen.

Für App und Plugins unter macOS genügt `bash build-mac.sh`. Unter Windows mit installiertem Visual Studio und C++-Werkzeugen funktioniert dieser Aufruf.

```sh
cmake -S . -B build -DLZ_BUILD_PLUGIN=ON
cmake --build build --config Release --parallel
ctest --test-dir build -C Release --output-on-failure
```

Die Ergebnisse liegen in `build/LZTransitionDesigner_artefacts/Release/`. CMake lädt JUCE 8.0.6, sofern kein lokaler Ordner `JUCE/` vorhanden ist.

[Builds und Tests](https://github.com/larszu/lz-transition-designer/actions/workflows/build.yml) · [WAV-Beispiele erzeugen](Examples/README.md) · [Technische Recherche](docs/RESEARCH.md)

</details>

### Verwendete Bibliotheken

[JUCE 8](https://github.com/juce-framework/JUCE/blob/8.0.6/LICENSE.md) steht unter AGPLv3 oder kommerzieller Lizenz. Für die Tonhöhenkorrektur verwendet das Projekt Signalsmith Stretch 1.4.0 und Signalsmith linear 0.6.6 von Geraint Luff / Signalsmith Audio Ltd. Die MIT-Lizenztexte liegen im Repository für [Stretch](third_party/signalsmith-stretch/LICENSE.txt) und [linear](third_party/signalsmith-linear/LICENSE.txt).
