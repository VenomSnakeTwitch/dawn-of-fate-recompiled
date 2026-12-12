# Mitarbeit an The Terminator™: Dawn of Fate – Recompiled

**Deutsch** · [English](CONTRIBUTING.md)

Vielen Dank für dein Interesse an der Entwicklung dieser inoffiziellen nativen Windows-x64-Portierung der PlayStation-2-PAL-Ausgabe von Terminator: Dawn of Fate (SLES-50922). Entwickler, Reverse-Engineering-Spezialisten, technische Tester und Mitwirkende an der Dokumentation sind willkommen.

> [!IMPORTANT]
> Das Projekt befindet sich in einer experimentellen Entwicklungsphase. Es gibt noch keine spielbare Veröffentlichung. Aktuelle Builds dienen der Diagnose und Entwicklung. Lies zunächst die [README](README.de.md) und den [aktuellen Meilenstein](docs/meilenstein-3-fortschritt.md). Die vollständige Kampagne ist noch nicht spielbar.

## 1. Eine Aufgabe finden

Schau dir die [offenen Issues](https://github.com/VenomSnakeTwitch/dawn-of-fate-recompiled/issues) an. Besprich größere Änderungen vorab in einem neuen oder bestehenden Issue mit dem Projektverantwortlichen [VenomSnakeTwitch](https://github.com/VenomSnakeTwitch): Welches Problem möchtest du lösen, wie gehst du vor und welches Ergebnis erwartest du?

Interessante Arbeitsbereiche sind:

- Spielstart und Menüs, Erstellen und Wiederladen von Spielständen sowie der Einstieg in die erste spielbare Mission.
- EE-Kontrollfluss, indirekte Sprünge und korrekte Rekompilierung.
- VU-Ausführung, VIF1/DMA, GIF/GS-Verhalten und Grafikfehler.
- Audio-DMA, PCM-Ausgabe und hörbare Windows-Wiedergabe.
- IOP/SIF-RPC, Dateizugriffe, Controller-Eingaben und Laufzeitstabilität.
- Gezielte Regressionstests, Diagnosewerkzeuge und reproduzierbare Build-Anleitungen.
- Launcher-Oberfläche und zukünftige RecompLauncher-Integration. Geplante Funktionen dürfen nicht als fertig dargestellt werden.

Vergleiche das Verhalten bei Bedarf mit derselben PAL-Ausgabe in PCSX2. Dokumentiere konkrete Beobachtungen: Ein sichtbares Menü oder erzeugte Audio-Samples beweisen noch kein spielbares Gameplay bzw. keine hörbare Audioausgabe.

## 2. Entwicklungsumgebung vorbereiten

Du benötigst:

- Windows x64, PowerShell 7 (`pwsh`), Git und Python 3.14.
- CMake ab Version 3.21 (einzelne Abhängigkeiten können neuere Versionen benötigen), Ninja und eine Windows-Clang-Toolchain mit C/C++-Laufzeit und Windows-Ressourcenwerkzeugen.
- Eine Internetverbindung zum Abrufen von Build-Abhängigkeiten.
- Ein eigenes, legal erworbenes PS2-PAL-Spiel als lokal erstelltes Disc-Abbild mit der Kennung **SLES-50922**. NTSC und andere Kennungen werden derzeit nicht unterstützt.

Die Werkzeuge müssen im PATH verfügbar sein. Prüfe dies in einem neu geöffneten Terminal:

```powershell
git --version
pwsh --version
python --version
cmake --version
ninja --version
clang --version
clang++ --version
```

Falls deine Clang-Toolchain gemeinsam genutzte Laufzeit-DLLs benötigt, muss deren Verzeichnis beim Start im PATH stehen. Optional kann die Umgebungsvariable `DAWN_ROMVER` für den Hardwareabgleich auf eine lokal extrahierte 16-Byte-ROMVER-Datei zeigen. BIOS-Daten niemals hochladen.

## 3. Repository forken und klonen

1. Erstelle einen [Fork des Repositorys](https://github.com/VenomSnakeTwitch/dawn-of-fate-recompiled/fork) in deinem eigenen GitHub-Konto.
2. Ersetze YOUR_USERNAME durch deinen GitHub-Benutzernamen und führe aus:

```powershell
git clone https://github.com/YOUR_USERNAME/dawn-of-fate-recompiled.git
cd dawn-of-fate-recompiled
git remote add upstream https://github.com/VenomSnakeTwitch/dawn-of-fate-recompiled.git
git fetch upstream
git switch -c fix/describe-your-change upstream/main
```

Beschränke jeden Beitrag möglichst auf ein Problem. Hole für weitere Aufgaben den aktuellen Stand von upstream und lege einen neuen Branch auf Basis von upstream/main an.

## 4. Lokale Spielquellen generieren und kompilieren

Führe die folgenden Befehle im Repository-Stamm aus. Ersetze den Beispielpfad durch den Pfad zu deinem eigenen lokalen PAL-Disc-Abbild:

```powershell
python tools/inspect_disc.py 'D:/games/Dawn of Fate PAL.iso'
pwsh -NoProfile -File tools/build-ee.ps1
cmake -S . -B build/ee -DDAWN_BUILD_GAME=ON
cmake --build build/ee --target DawnOfFate check_vif1 check_asp_rpc check_fileio
./build/ee/DawnOfFate.exe --probe=700000 extracted/SLES_509.22
```

Führe den nächsten Schritt erst aus, wenn der vorherige erfolgreich war. Das Extraktionswerkzeug prüft die erwartete PAL-Startdatei. Das Build-Skript kompiliert die PS2Recomp-Werkzeuge, erzeugt die EE/VU-Quellen lokal und baut die Laufzeitkomponenten. Der letzte Befehl startet einen Diagnoselauf, keinen vollständigen Gameplay-Test.

Lade keine generierten Spielquellen anderer Personen herunter oder ins Repository hoch. Erzeuge sie lokal aus deiner eigenen Disc. Wenn ein Generator korrigiert werden muss, reiche die Änderung am Generator oder seiner Konfiguration statt seiner generierten Ausgabe ein. Beachte auch die aktuellen [Build-Anweisungen der README](README.de.md#aus-der-eigenen-pal-disc-bauen).

## 5. Projektstruktur verstehen

| Pfad | Zweck |
| --- | --- |
| `runtime/runner/` | Einstiegspunkt des nativen Programms und Diagnoseläufe |
| `runtime/vu/` | VU-Ausführung, VIF1, DMA und EE-Integration |
| `third_party/PS2Recomp-0.4/` | Eingebundene PS2Recomp-Werkzeuge und Laufzeit einschließlich lokaler Änderungen |
| `tools/` | Disc-Extraktion, Analyse, EE/VU-Generierung und Verifikation |
| `tests/` | Regressionstests für VIF1, ASP-RPC und SIF-Dateizugriffe |
| `resources/launcher/` | Unabhängige Launcher-Oberflächenvorschau |
| `docs/` | Architektur, Renderer-Konzept, Fortschritt und Roadmaps |
| `CMakeLists.txt` | Definition der Build- und Testziele |

Lies vor Änderungen in diesen Bereichen die [Architektur](docs/architektur.md), das [Renderer-Konzept](docs/renderer.md) und die [Grafik- und Performance-Roadmap](docs/roadmap-grafik-performance.md).

## 6. Änderungen entwickeln und testen

- Orientiere dich am vorhandenen C++-, Python- und PowerShell-Stil. Halte Änderungen klein, verständlich und bei Bedarf dokumentiert.
- Bewahre das Verhalten und die Timing-Annahmen des Gastprogramms. Überspringe keinen Gastcode und deaktiviere keine Prüfungen, um Fehler ohne Begründung zu verdecken.
- Erfasse möglichst einen Ausgangstest auf dem unveränderten Commit. Wiederhole denselben Test nach deiner Änderung.
- Ergänze gezielte Regressionstests möglichst mit synthetischen Testdaten.
- Führe die relevanten Tests aus, nach Möglichkeit alle drei:

```powershell
cmake --build build/ee --target DawnOfFate
cmake --build build/ee --target check_vif1 check_asp_rpc check_fileio
```

Starte das Generierungsskript erneut, wenn deine Änderung die Rekompilierungsausgabe betrifft. Wiederhole bei Änderungen am Spielstart oder an der Laufzeit den Diagnoselauf und gegebenenfalls relevante längere lokale Tests. Ein erfolgreicher Build oder Regressionstest allein beweist noch keine spielbare Mission.

Dokumentiere Windows-Version, CPU/GPU, Toolchain-Versionen, Disc-Kennung, Commit, genaue Befehle, erwartetes und tatsächliches Verhalten sowie bestandene, fehlgeschlagene und nicht ausgeführte Tests. Füge bei Bedarf einen kurzen bereinigten Logauszug hinzu.

KI-gestützte Beiträge sind unter denselben Voraussetzungen willkommen: Prüfe erzeugten Code, verstehe seine Auswirkungen und liefere reproduzierbare Nachweise. Ungetestete Vorschläge dürfen nicht als bestätigte Fehlerbehebung dargestellt werden.

## 7. Nur geeignete Dateien committen

**Erlaubt:** Quellcode, den du beitragen darfst, Build-Definitionen, Konfigurationen, Skripte, Dokumentation, gezielte Tests und synthetische Testdaten.

**Lokal behalten:** Original-Disc/ISO, PS2-BIOS/ROMVER, extrahierte Original-Assets (Texturen, Modelle, Audio, Videos, ausführbare Dateien), generierte EE/VU-Spielquellen, persönliche Spielstände, Build-Ausgaben, Diagnoselogs, Zugangsdaten und personenbezogene Informationen. Teile bereinigte Auszüge oder Screenshots nur, wenn sie nötig und sicher teilbar sind. Nicht zulässige Dateien gehören auch nicht in Issues oder Pull Requests.

Die [vorhandene .gitignore](.gitignore) ist eine Grundlage, aber keine Garantie. Prüfe jede zum Commit vorgemerkte Datei. Beachte die [GPLv3-Lizenz des eingebundenen PS2Recomp](third_party/PS2Recomp-0.4/LICENSE) und erhalte die zugehörigen Lizenz- und Urheberrechtshinweise. Eine separate Projektlizenz im Repository-Stamm existiert derzeit nicht; kläre die Lizenzierung neuer Beiträge mit dem Projektverantwortlichen, statt eine allgemeine Weiterverbreitungserlaubnis vorauszusetzen.

Füge nur gezielt Dateien hinzu (ersetze die Beispielpfade durch die tatsächlich geänderten Dateien):

```powershell
git status --short
git diff
git add -- runtime/vu/vif1_stream.cpp tests/vif1_stream_check.cpp
git diff --cached --stat
git diff --cached
git commit -m "fix: describe the verified change"
git push -u origin HEAD
```

Vermeide pauschales `git add .` oder das erzwungene Hinzufügen ignorierter Dateien.

## 8. Pull Request einreichen

Öffne einen [Pull Request](https://github.com/VenomSnakeTwitch/dawn-of-fate-recompiled/pulls) aus deinem Fork/Branch gegen den main-Branch des Original-Repositorys. Verlinke das zugehörige Issue. Für unfertige Änderungen ist ein Entwurfs-Pull-Request willkommen.

Nutze diese Checkliste für deine Beschreibung:

- Problem und zugehöriges Issue:
- Was wurde geändert und warum?
- Ausgangscommit / getesteter Commit:
- PAL-Kennung, Windows und Hardware/Toolchain:
- Reproduktionsschritte:
- Ausgeführte Tests und tatsächliche Ergebnisse:
- Bekannte Einschränkungen oder offene Arbeiten:
- Bestätigung, dass keine Originalspieldaten, generierter Spielcode, BIOS-Daten, Zugangsdaten oder lokalen Build-Ausgaben enthalten sind:

Gehe auf Rückmeldungen ein und aktualisiere deinen Branch bei Bedarf. Der Projektverantwortliche prüft Änderungen vor dem Zusammenführen; Beiträge werden nicht automatisch übernommen.

## 9. Ohne Programmierkenntnisse helfen

Du kannst reproduzierbare Fehler melden, das native Diagnoseverhalten mit PCSX2 vergleichen, die Dokumentation prüfen oder eine offizielle Diagnose-Vorabversion von der [Releases-Seite](https://github.com/VenomSnakeTwitch/dawn-of-fate-recompiled/releases) mit deiner eigenen PAL-Ausgabe testen. Nenne die Build-Version oder den Commit und die genauen Reproduktionsschritte. Melde die noch nicht spielbare Kampagne nicht als neuen Fehler, sofern du keine konkrete diagnostische Erkenntnis hast.

Vielen Dank für deine Unterstützung bei der Weiterentwicklung des Projekts!
