# Architektur und Meilensteine

**Deutsch** · [English](architecture.md)

## Statische Übersetzung

Der Lifter liest die ELF und übersetzt belegte EE-Codebereiche in C++-Blöcke. Der native Compiler baut diese Blöcke für Windows x64. Jeder Block behält seine originale Gastadresse. Direkte Sprünge werden statisch aufgelöst. Indirekte Sprünge, Rücksprünge und Sprungtabellen nutzen eine Adresstabelle mit Diagnose für unbekannte Ziele. MIPS-Verzögerungsslots und das Auslassen des Slots bei einem nicht genommenen Branch-Likely werden explizit abgebildet. Funktionsgrenzen werden aus Entry-Point, Aufrufen und Kontrollfluss rekonstruiert, da die ELF keine Symboltabelle enthält.

Für R5900 und MMI erhält der Gastzustand 128-Bit-Register mit expliziten Teilzugriffen und Regeln für die gepackten Operationen. COP0 führt die relevanten Systemregister, Ausnahmen und Interruptzustände über die Runtime. COP1 bekommt eigene Hilfsfunktionen für die PS2-spezifischen Gleitkomma- und Akkumulatorregeln. VU0-Makro-Instruktionen im EE-Strom werden über COP2 übersetzt. VU0/VU1-Mikroprogramme bilden eine eigene Eingabe mit doppelten Befehlsworten, VIF-Uploads und austauschbaren Overlays. Die VU-Zuordnung und Aktivierung einzelner Programme wird an den tatsächlichen Uploads und Aufrufen geprüft.

## Runtime und Hardware

- Ein ELF-Loader kopiert das Load-Segment in die EE-Speicherkarte und initialisiert den verbleibenden Bereich mit Nullen. Die HAL leitet MMIO an die zuständigen Geräte weiter.
- Die HLE implementiert BIOS-Syscalls für Threads, Semaphoren, Interrupts und Alarme mit beobachtbarer Reihenfolge und Rückgabewerten. SIF/RPC verbindet EE und IOP. Die Disc-Module und das IOP-Neustartimage liefern dafür die Schnittstellen, gegen die geprüft wird.
- CDVD stellt sowohl Dateinamen aus ISO9660 als auch sektorbasierte Lesezugriffe bereit. Die PS2-Speicheraufrufe werden intern auf ein lokales Windows-Spielstandverzeichnis abgebildet.
- DMAC verarbeitet Kanäle und verkettete DMA-Tags. VIF speist die VUs und GIF führt die Pakete dem GS-Modell zu. Für Windows ist D3D11 der erste geplante Renderer. GS-Speicher, Pixelformate, Texturen, Blending und Tiefentests werden in Vergleichsszenen geprüft.
- SPU2 und der Disc-spezifische Audiotreiber werden anhand von RPC- und DMA-Abläufen eingebunden. Für die Ausgabe ist XAudio2 vorgesehen. Die Windows-Eingabe liefert den auf Spielaktionen abgebildeten Zustand an die Pad-HLE. Für PAL bleiben VBlank-/Timer- und Audio-Taktung eigene Prüfpunkte.

## Windows-Eingabe und Tastenanzeigen

- Maus und Tastatur sowie Controller steuern dieselben Spielaktionen. Relative Mausbewegung steuert die Kamera und das Zielen. Die Zuordnung von Maus-, Tastatur- und Controller-Eingaben wird im Menü und im Spiel geprüft.
- Die Tastenhinweise zeigen die aktuell belegte Taste oder das Symbol der aktiven Controllerfamilie. Bei einem Wechsel während des Spiels aktualisieren sich Menü, HUD und Tutorials automatisch. Xbox und PlayStation erhalten eigene Layouts. Weitere erkennbare Familien können eigene Layouts erhalten. Für unbekannte Controller steht ein neutrales Layout bereit.
- Die zuletzt genutzte Eingabe zählt bei einem Tastendruck, Mausklick oder einer bewussten Achsenbewegung. Kleine Stick- und Mausbewegungen unterhalb der jeweiligen Schwelle lösen keinen Wechsel aus. Anschluss, Trennung und Wiederanschluss eines Controllers werden im laufenden Spiel geprüft.
- Die Eingabeebene erhält die Gerätefamilie, soweit Windows und das Eingabe-Backend sie melden. Wenn ein Treiber den Controller als anderes Modell ausgibt, soll das Layout manuell wählbar sein. Die Anzeigetests prüfen auch Änderungen der Tastenbelegung und einen Wechsel ohne Neustart.

## Startoberfläche der Windows-Portierung

Die native Startoberfläche erhält eine eigene Gestaltung mit mattem Graphit, gebürstetem Metall und zurückhaltenden bernsteinfarbenen Statusanzeigen. Klare Typografie und gut erkennbare Fokusmarkierungen unterstützen die Bedienung aus der Nähe und am Fernseher. Die Gestaltung nimmt die Industrieästhetik des Spiels auf. Der T‑800 Endo ist als Hauptmotiv auf der rechten Seite vorgesehen. Seitenlicht hebt die Metallsilhouette hervor, die roten Augen setzen einen Akzent. Links bleibt Platz für Spieltitel, Menü und Fokusmarkierung. Für die spätere Umsetzung ist vorhandenes, für diesen Zweck freigegebenes Bildmaterial vorgesehen.

- Die Startseite bietet „Spielen“, „Einstellungen“ und „Beenden“. Beim ersten Start kann der Nutzer seine PAL-ISO auswählen. Die Oberfläche zeigt den erkannten Spielstandort und erklärt konkret, wenn die Datei fehlt oder die Ausgabe abweicht.
- In den Einstellungen stehen Anzeige, Audio, Eingabe und Sprache zur Verfügung. Maus, Tastatur und Controller können alle Menüpunkte erreichen. Die Tastensymbole folgen dem aktiven Gerät.
- Beim Start werden Vorbereitung und Fehler nur angezeigt, wenn der Nutzer auf sie reagieren muss oder die Vorbereitung länger dauert. Die Oberfläche unterstützt Fenster- und Vollbildbetrieb sowie skalierbare Schrift.

Das Fenstersymbol und das Windows-EXE-Icon verwenden das vom Nutzer bereitgestellte T‑800-Motiv. Die Ressource liegt in `resources/windows/dawn-of-fate.rc` mit einem ICO von 16 bis 256 Pixeln. Sie wird beim ersten Windows-Spiel-Target eingebunden.
 
## Skynet-HUD-Video im Launcher

Die Launcher-Vorschau spielt die bereitgestellte FLAC-Datei in einer Endlosschleife mit 30 Prozent Startlautstärke. Unter Audio lässt sich die Launcher-Musik separat regeln. Die Einstellung bleibt gespeichert und gilt auch in den Einstellungen. Bei gesperrtem Autoplay erscheint „Musik starten“. Für die native Anbindung pausiert der Launcher die Musik vor dem Prozessstart und setzt sie nach Prozessende oder einem fehlgeschlagenen Start fort, sofern das Launcherfenster noch geöffnet ist. Die Vorschau prüft diese Übergänge mit simulierten Spielereignissen.

Das vom Nutzer bereitgestellte Video liegt als verifizierte Kopie unter resources/launcher/Terminator_Dawn_of_Fate_Skynet_HUD.mp4. Es enthält zehn Sekunden H.264 in 1.536 × 720 bei 30 Bildern pro Sekunde und besitzt keine Audiospur. Der FFmpeg-Dekodiertest war erfolgreich. Der rote und blaue Spieltitel füllt den linken Bildbereich. Rechts steht das blau beleuchtete T-800-Endoskelett mit rotem Auge. Unten zeigt das Skynet-HUD einen animierten Zielscan. Titel und HUD sind Teil des Videos.

Das Video läuft als Endlosschleife im oberen, breitformatigen Bildbereich der Launcher-Startseite. Erster und letzter Frame sind visuell ähnlich. Beim Einbau wird der Übergang im tatsächlichen Player geprüft. Das Bild behält seine Proportionen, damit Titel und T-800 sichtbar bleiben. Die Standbildansicht greift bei deaktivierter Animation und bei einem Wiedergabefehler.

Direkt unter dem Video liegt eine feste dunkle Bedienleiste. Links ist „Spielen“ als Hauptaktion hervorgehoben. „Einstellungen“ steht daneben und „Beenden“ am rechten Rand. Beim ersten Start zeigt eine Statuszeile unter der Leiste den ISO- und Installationsstatus. „Einstellungen“ öffnet darunter eine eigene Ansicht mit Bereichen für Grafik, Audio, Steuerung, Sprache und Mods. In dieser Ansicht schrumpft das Video zu einem Kopfbereich, damit die Optionen Platz haben. Bei schmalen Fenstern stehen die Hauptaktionen untereinander. Maus, Tastatur und Controller erreichen die Aktionen unabhängig von der Position im Loop.

Die Grafik resources/launcher/launcher-konzept.png ist die freigegebene visuelle Referenz. Ihre Schaltfläche „Spielen“ zeigt den Zustand nach der Installation. Die lokale Vorschau unter resources/launcher/Launcher-Vorschau.cmd und der Mitschnitt resources/launcher/launcher-vorschau.mp4 zeigen den Erststart mit „Installieren“. Die Vorschau speichert Einstellungen im Browser. Native Installation, Controllerprüfung und Spielanbindung gehören zur finalen Implementierung.

## Installationsordner

Beim ersten Start lautet die Hauptaktion „Installieren“. Nutzer wählen ihre PAL-ISO und einen frei wählbaren Zielordner, auch auf einem anderen Laufwerk. Der Launcher zeigt vor der Installation den Zielpfad und prüft Schreibzugriff und freien Speicher. Die ISO wird zur einmaligen Einrichtung schreibgeschützt gelesen.

Die Installation übernimmt sämtliche benötigten Ressourcen und ihre Disc-Zuordnung in den Zielordner. Die installierte Version läuft danach ohne ursprüngliche ISO und ohne ISO-Datei als Laufzeitvoraussetzung. Für die weiterhin benötigten sektorbasierten Leseaufrufe bildet die Runtime die ursprünglichen Sektoren auf installierte Daten und Metadaten ab. Die Prüfung umfasst Disc-Zugriffe, die allein mit dem entpackten Dateibaum nicht bedient werden können.

Nach erfolgreicher Prüfung der installierten Daten wechselt die Hauptaktion zu „Spielen“. Spielstände und persönliche Einstellungen bleiben im Windows-Nutzerprofil. Die Abnahme verwendet einen Zielpfad mit Leerzeichen und Umlauten auf einem anderen Laufwerk. Nach der Installation wird die Original-ISO für den Test vom bisherigen Pfad verschoben und das Spiel nach einem Launcher-Neustart aus dem Zielordner gestartet.


## Pausen- und Konfigurationsmenü im Spiel

Die spielbare Windows-Version erhält ein eigenes Pausenmenü. Esc und die Menütaste des aktiven Controllers öffnen es während des Spiels. Die Einzelspielersimulation pausiert, und das Menü bietet „Fortsetzen“, „Einstellungen“ und „Zum Hauptmenü“. Das Menü ist mit Maus, Tastatur sowie Xbox- und PlayStation-Controllern bedienbar. Hinweise und Symbole folgen dem aktiven Gerät.

Im Menü lassen sich Grafik und Anzeige, Audio, Eingabe, Sprache sowie Texturpakete und Mods für die fertige Windows-Version konfigurieren. Die Einstellungen verwenden dasselbe Profil wie der Launcher. Änderungen mit unmittelbarer Wirkung greifen beim Anwenden. Änderungen, die einen Neustart oder das erneute Laden eines Abschnitts benötigen, zeigen das vor dem Anwenden an. Bei einer Änderung des Anzeigemodus kann der Nutzer die neue Einstellung bestätigen oder zur vorherigen zurückkehren.

Die Gestaltung greift die Industrieästhetik von Dawn of Fate auf und folgt der grafischen Linie der Startoberfläche mit Graphit, Metall, bernsteinfarbenen Anzeigen und roten Akzenten. Das Spielbild bleibt als abgedunkelter Hintergrund sichtbar. Gut erkennbare Fokusmarkierungen und skalierbare Schrift halten die Einstellungen auch über Controller oder am Fernseher bedienbar.

Die Abnahme für Meilenstein 3 umfasst das Öffnen und Schließen mitten im Spiel, das Anhalten und Fortsetzen der Simulation, Änderungen an Grafik und Audio im Spiel sowie das Wiederherstellen der Einstellungen nach einem Neustart.

## Sprachauswahl

Die PC-Einstellungen bieten Deutsch, Englisch, Französisch, Italienisch und Spanisch an. Für diese fünf Sprachen sind Hauptmenü- und Trainingsdateien in der extrahierten PAL-Ausgabe vorhanden. Die Auswahl ist vor dem ersten Spielstart erreichbar, wird im Windows-Nutzerprofil gespeichert und kann später in den Einstellungen geändert werden.

Die Runtime gibt die gewählte Sprache an die Sprachauswahl des Spiels weiter und lädt die passenden Ressourcen von der PAL-ISO. Menüs, HUD, Missionsziele und Untertitel werden je Sprache geprüft. Sprachaufnahmen und Videos folgen der Auswahl, soweit die vorhandenen Disc-Ressourcen dafür getrennte Fassungen bereitstellen. Die Prüfung umfasst auch gespeicherte Spracheinstellungen nach einem Neustart und Fehlermeldungen für lokale Spielstände.

## Spielstände auf Windows

- Speichern, Laden und Löschen verwenden ein lokales Windows-Spielstandverzeichnis. Die Oberfläche spricht von „Spielstand“ und „Speicherplatz“. Speicherstände werden nach einem Neustart wieder erkannt.
- Hinweise auf Memory Card, Kartensteckplätze, Einlegen, Entfernen und Formatieren entfallen in der PC-Oberfläche. Tritt ein tatsächlicher Fehler auf, wird der passende Grund angezeigt, etwa fehlender Speicherplatz oder ein Fehler beim Lesen oder Schreiben des Spielstands.
- Die Abnahme prüft Speichern, Laden und Löschen in allen von der PAL-Disc unterstützten Sprachen. Sie umfasst Menüs, Bestätigungen, leere Spielstandlisten und Fehlermeldungen.

## Auswahl der Basis

[PS2Recomp](https://github.com/ran-j/PS2Recomp) ist der erste Kandidat. Der vendorte GPLv3-Quellstand enthält Analyzer, R5900-Decoder, C++-Generator und Runtime. Der ELF-Parser des lokalen Archivs kann fehlende Funktionssymbole mit einer Suche nach direkten JAL-Zielen auffangen. Indirekte Aufrufe und Sprungtabellen brauchen eine eigene Abdeckungsprüfung. Der Recompiler lädt CMake-Abhängigkeiten nach. Für einen reproduzierbaren Build werden die Versionen einschließlich des beweglichen toml11-Refs vor der Integration festgelegt. Die Eignung für dieses Spiel hängt an der Funktionsfindung ohne Symbole, der Abdeckung von MMI und COPs, der Behandlung der zahlreichen DVP-Overlays und der Runtime-Abdeckung für den IOP. Der lokale Analyzer und Recompiler sind für den ersten EE-Build integriert. 

## Abnahmekriterien

| Meilenstein | Ergebnis |
| --- | --- |
| 1 · Übersetzung | Extraktion und ELF-Befunde sind reproduzierbar. Das Lifter-Setup ist versioniert. Die EE-Codebereiche der PAL-ELF sind erfasst, die Behandlung der VU-Bereiche ist dokumentiert und der generierte C++-Code baut mit CMake/Ninja. Unbekannte Opcodes und offene Sprungziele werden mit Gastadresse gemeldet und vor der Abnahme geklärt. |
| 2 · Bootstrap | Eine native x64-EXE lädt das Spiel, führt den Startcode aus und erreicht die GS/VU-Initialisierung. Speicher, Syscalls, Threads und Disc-Zugriff werden anhand eines Startprotokolls und geeigneter Vergleichstraces überprüft. |
| 3 · Darstellung und Eingabe | Logos, Hauptmenü und spielbare Ingame-Abschnitte laufen mit GS/VU-Grafik und SPU2-Audio. Maus und Tastatur sowie Xbox- und PlayStation-Controller sind in Menü und Spiel nutzbar. Tastenanzeigen wechseln mit der aktiven Eingabe. Die Startoberfläche ist mit allen vorgesehenen Eingabegeräten bedienbar. Tests decken auch PAL-Taktung, die Sprachauswahl für alle fünf PAL-Textfassungen und die PC-Spielstandverwaltung ohne Memory-Card-Hinweise ab. |

Recompiler-Konfigurationen kommen zu `tools/`. Der generierte Code erhält bei der ersten Ausgabe das Verzeichnis `generated/`, die Geräte und Dienste kommen mit ihrer Implementierung nach `runtime/`.


## API-unabhängige Grafikarchitektur

GS-Register, GIF, VU-Daten, Ressourcen, Pixelregeln und Renderzustände bleiben in der gemeinsamen Runtime. Das Renderer-Konzept beschreibt die Schnittstelle, die Zeitgeber und die schrittweise Einführung von D3D11 und Vulkan. Die bestehende Runtime bleibt die Referenz für den aktuellen Startpfad. [Renderer-Konzept](renderer.md) · [Roadmap](roadmap-grafik-performance.md)
