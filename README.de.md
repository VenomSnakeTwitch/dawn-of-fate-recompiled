# The Terminator™: Dawn of Fate – Recompiled

**Deutsch** · [English](README.md)

> [!WARNING]
> ## ⚠️ Frühe Entwicklungsphase – Technische Vorschau
>
> Terminator: Dawn of Fate Recomp ist ein inoffizielles natives
> Windows-x64-Rekompilierungsprojekt auf Basis der originalen
> PlayStation-2-Version (PAL – SLES-50922).
>
> - 🚧 Das Projekt befindet sich in aktiver Entwicklung
> - ❌ Noch kein spielbarer Build verfügbar
> - 🧪 Aktuelle Releases dienen ausschließlich technischen Tests
>   und der Fehleranalyse
> - ✅ Im RecompLauncher gelistet
> - ✅ Verifizierter Entwickler im RecompLauncher
> - 💿 Eine legal erworbene Kopie des Originalspiels wird benötigt
>
> Die aktuellen Releases stellen nicht das fertige Spiel dar.
> Funktionen, Kompatibilität und Performance können sich im
> Laufe der Entwicklung erheblich ändern.
>
> Vielen Dank für dein Interesse, deine Geduld und deine Unterstützung!
>
> **Entwickelt von VenomSnake_Twitch**

Inoffizielle native Windows-x64-Portierung der PlayStation-2-PAL-Ausgabe von Terminator: Dawn of Fate (SLES-50922). Das Projekt übersetzt das PS2-Hauptprogramm statisch nach C++ und stellt eine native Laufzeit für PS2-Hardware und Systemdienste bereit.

## Entwicklungsstand

**Meilenstein 3 ist in Arbeit – geschätzt 70,0 % (24. Dezember 2026).** Dies ist eine technische Schätzung, kein gemessener Anteil spielbarer Missionen. **Eine vollständig spielbare Version ist noch nicht verfügbar.**

- Nativer PAL-Start, Intros, Titel, Menü, Speichern/Laden und Eintritt in Basic Combat Training sind in isolierten Windows-Tests bestätigt.
- Testbuild 9 erzielte den großen Textur- und HUD-Durchbruch durch Freigabe maskierter GIF-DMA-Daten an gültigen Paketgrenzen. Die vorherige Regressionsserie bestand 178 Prüfungen und sieben Paket-Fixtures.
- **Neuer Entwicklungsstand:** Zwei Trainingsdialoge wurden bestätigt, und die originale Spielfigur reagierte auf Analogstick-Eingaben. Sie gelangte durch eine Tür in das nächste Trainingsareal und lief einen Korridor weiter; Kameraperspektiven, Geometrie und Texturen blieben sichtbar.
- Dieser Bewegungstest nutzte die Testbuild-9-EXE und endete bei 17.113.506 Dispatches vor dem Levelabschluss mit fehlenden Funktionszuordnungen. Der ursprüngliche Spielstand blieb unverändert.
- **Testbuild 10** stellt 18 identifizierte Funktions-Einsprungstellen anhand der bereits im generierten Code vorhandenen PAL-Originalinstruktionen wieder her. Die neue EXE wurde kompiliert und bestand einen isolierten 700.000-Dispatch-Starttest. Der erneute Trainingslauf, die bisherige Abbruchstelle und der Missionsabschluss werden noch geprüft.
- Vollständige Grafiktreue, Beleuchtung und Schatten, langfristige Stabilität, weitere Missionen, hörbare Audioausgabe und Performance bleiben offen.

### Aktuelle native Entwicklungsbilder

Die Bilder sind unveränderte native Windows-x64-PAL-Framebuffer-Aufnahmen aus den Bewegungstests mit der **Testbuild-9-EXE**, keine Emulator-Screenshots und keine Präsentationsrenderings. Sie dokumentieren den erreichten Entwicklungsstand; sie belegen noch keinen vollständigen Spieltest von Testbuild 10.

| Trainingsraum in Third-Person | Nächstes Trainingsareal erreicht |
| --- | --- |
| ![Nativer Third-Person-Trainingsraum](docs/screenshots/2026-12-24-training-third-person.png) | ![Nächstes natives Trainingsareal](docs/screenshots/2026-12-24-training-next-room.png) |

![Weiterer nativer Trainingskorridor nach Bewegung](docs/screenshots/2026-12-24-training-corridor.png)

[Vollständigen Meilensteinverlauf einschließlich des Grafikdurchbruchs von Testbuild 9 ansehen](docs/meilenstein-3-fortschritt.md).

### 16:9-Breitbild: Machbarkeitsnachweis

[Technische Studie und echte Vorher-Nachher-Screenshots](docs/breitbild-studie.md). Der isolierte PAL-Test bestätigt eine breitere Perspektivkamera im Trainingsdialog; interne Auflösung und HUD-Anpassung folgen später.

## Windows-Testbuild

Die [Windows-x64-Vorabversion](../../releases/tag/v0.0.1-test.10) dient lokalen Diagnosetests. Verwende für deine eigene PAL-Disc die Anleitung zur Extraktion weiter unten. Windows-ZIP: dawn-of-fate-win-x64-test-build-10.zip.

| PS2-Ausgabe | Disc-Kennung | Kompatibilität |
| --- | --- | --- |
| Europa (PAL) | `SLES-50922` | Voraussetzung für Testbuild 10. Eine spielbare Version ist in Entwicklung. |
| USA (NTSC-U) | `SLUS-20391` | Von einem RecompLauncher-Nutzer gewünscht. Disc-Revision 1.02 identifiziert. Unterstützung für Installation und nativen Start steht aus. |

Die Disc-Ausgabe kannst du mit `python tools/inspect_disc.py --identify-only <Pfad-zur-ISO>` prüfen. Dabei werden keine Spieldateien extrahiert. Entpacke eine ZIP-Datei bei Bedarf zuerst lokal.

**RecompLauncher-Eintrag:** Technische Vorschau für Windows x64. Erforderliche Disc ist PAL `SLES-50922`. Unterstützung für USA `SLUS-20391` steht aus.

Der Download ist ein lokaler Diagnose-Zwischenstand; der öffentliche Quellstand und der RecompLauncher-Katalog können hinter diesem Release liegen.

## Mithelfen

**Neu im Projekt?** Lies die [deutsche Anleitung zur Mitarbeit](CONTRIBUTING.de.md) oder die [englische Anleitung](CONTRIBUTING.md) zur Entwicklungsumgebung, zum Kompilieren, Testen und Einreichen von Pull Requests.

Melde dich über die [Issues](https://github.com/VenomSnakeTwitch/dawn-of-fate-recompiled/issues), wenn du den PAL-Start mit PCSX2 vergleichen, VIF1/DMA und GS untersuchen oder Windows-Änderungen testen möchtest. Gib Disc-Kennung, Build oder Commit, Schritte zur Reproduktion und einen kurzen Logauszug an.

Du kannst das Repository gerne [forken](https://github.com/VenomSnakeTwitch/dawn-of-fate-recompiled/fork) und Fortschritte mit [VenomSnakeTwitch](https://github.com/VenomSnakeTwitch) teilen. Öffne für fertige Änderungen einen Pull Request. Für Zwischenstände eignen sich ein Entwurfs-Pull-Request oder ein Issue mit einem Link zu deinem Fork, Branch oder Commit und kurzen Prüfschritten. Das Repository enthält Laufzeit, Recompiler-Konfiguration und -Skripte, PS2Recomp-Quellen, Build-Dateien und Regressionstests. Halte Original-Disc, BIOS, extrahierte Assets und Testbinärdateien aus Issues und Pull Requests heraus.

**Was in einen Beitrag gehört.** Reiche relevante Quellcodeänderungen, gezielte Regressionstests mit synthetischen Testdaten, nötige Build- oder Testkonfiguration und reproduzierbare Prüfschritte ein. Teile bereinigte Diagnoseauszüge oder Screenshots nur, wenn sie nötig und sicher teilbar sind. Disc- und BIOS-Abbilder, Originaldateien und Medien, persönliche Spielstände, generierte Recompilation-Dateien, lokale Build-Ausgaben, temporäre Diagnosedaten, Zugangsdaten und personenbezogene Informationen gehören weder in Commits noch in Issues oder Pull Requests.

## Aus der eigenen PAL-Disc bauen

Benötigt werden Windows x64, PowerShell 7, Python 3.14, CMake, Ninja, Git und eine Windows-Clang-Toolchain mit C/C++-Laufzeit und Windows-Ressourcenwerkzeugen im PATH. Der eingebundene PS2Recomp-Quellstand enthält lokale Änderungen und die Lizenz des Ursprungsprojekts. CMake lädt benötigte Abhängigkeiten nach.

Führe die Befehle im Repository-Stamm aus und passe den ISO-Pfad an.

```powershell
python tools/inspect_disc.py 'D:/games/Dawn of Fate PAL.iso'
pwsh -NoProfile -File tools/build-ee.ps1
cmake -S . -B build/ee -DDAWN_BUILD_GAME=ON
cmake --build build/ee --target DawnOfFate check_vif1 check_asp_rpc check_fileio
./build/ee/DawnOfFate.exe --probe=700000 extracted/SLES_509.22
```

Extrahierte Spieldateien und aus der Disc erzeugte EE- und VU-Quellen bleiben lokal. Windows-Testprogramme werden separat angeboten. Bei einer Clang-Toolchain mit gemeinsam genutzten DLLs muss deren Verzeichnis beim Start im PATH liegen. Optional kann `DAWN_ROMVER` auf eine lokal extrahierte 16-Byte-ROMVER-Datei zeigen.

[Architektur](docs/architektur.md) · [Renderer-Konzept](docs/renderer.md) · [Grafik- und Performance-Roadmap](docs/roadmap-grafik-performance.md)

Für eine Live-Diagnose setze `DAWN_PROBE_PAD_FILE` auf eine lokale Textdatei mit genau vier ASCII-Hexziffern ohne Zeilenumbruch. `FFF7` steht für Start, `FFBF` für Abwärts, `BFFF` für Kreuz und `FFFF` für Loslassen. Die Datei wird nach Abschluss etwaiger Skripteingaben gelesen. Mit `DAWN_TRACE_PAL_PAD_READ=1` zeigt das Log, wann das Spiel eine geänderte Maske liest.

## Launcher-Vorschau

Öffne die [deutsche Launcher-Vorschau](resources/launcher/launcher.html) oder die [englische Launcher-Vorschau](resources/launcher/launcher.html?lang=en) im Browser. Die Medien sind optionale lokale Dateien. Die Vorschau läuft unabhängig von der nativen EXE.

## KI-gestützte Entwicklung

Das Projekt nutzt KI-Werkzeuge wie OpenAI Codex für Code, Reverse Engineering, Tests und Dokumentation. Bitte prüfe vorgeschlagene Änderungen und lege deinen Beiträgen reproduzierbare Testergebnisse bei.

