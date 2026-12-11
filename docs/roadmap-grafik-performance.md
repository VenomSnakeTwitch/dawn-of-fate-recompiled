# Roadmap für Spielkompatibilität, Grafik und Performance

**Deutsch** · [English](roadmap-graphics-performance.md)

Die folgenden Anforderungen sind geplant. Die verifizierten Teilstände stehen in den Meilensteindokumenten und im Projektprotokoll.

Setze die Entwicklung der nativen Windows-x64-Portierung von Terminator: Dawn of Fate (PAL SLES-50922) auf Grundlage des bisherigen Projektstands fort. Ergänze die bestehende Architektur, Roadmap und die Abnahmekriterien um folgende Anforderungen.

1. Entwicklungspriorität

Priorisiere zunächst die korrekte, vollständige und stabile native Spielausführung gegenüber der Performance-Optimierung.

Die nächsten Ziele sind:

- Vollständige Wiedergabe der Startlogos und Intro-Videos.
- Erreichen des originalen Hauptmenüs.
- Vollständig bedienbares Hauptmenü.
- Funktionierende Audioausgabe.
- Start einer Mission.
- Erstes stabiles und steuerbares Gameplay.
- Anschließende Performance-Optimierung.

Die bereits abgeschlossenen Meilensteine und funktionierenden Runtime-Komponenten sollen erhalten bleiben. Vermeide unnötige Änderungen an bereits erfolgreich getesteten Komponenten.

2. FPS und Performance

Für die erste spielbare native Windows-Version soll zunächst ein stabiles Bildausgabeziel von 30 FPS angestrebt werden.

Das langfristige Standardziel der fertigen PC-Portierung bleibt eine stabile Ausführung mit mindestens 60 FPS bei 1920 × 1080 Pixeln.

Implementiere eine vom Nutzer konfigurierbare Bildratenbegrenzung mit folgenden Optionen:

- 30 FPS
- 50 FPS
- 60 FPS
- 75 FPS
- 90 FPS
- 120 FPS
- 144 FPS
- 165 FPS
- 240 FPS
- Unbegrenzt

Höhere Bildraten sollen angeboten werden, sofern diese technisch korrekt unterstützt werden.

Trenne die Bildausgabe möglichst frühzeitig von der internen Spiellogik und den ursprünglichen PS2-Zeitgebern.

Folgende Komponenten dürfen durch eine Änderung des FPS-Limits nicht beschleunigt, verlangsamt oder beschädigt werden:

- Spiellogik
- Charakterbewegungen
- Gegner-KI
- Physik und Kollisionen
- Animationen
- Kamerabewegungen
- Waffenverhalten
- Missionsskripte
- Zwischensequenzen
- MPEG-Videowiedergabe
- Audio und Musik
- DMA-Verarbeitung
- Interrupt-Verarbeitung
- VU- und GS-Synchronisation
- VBlank- und PAL-Halbbildwechsel
- Spielinterne Timer

Der ursprüngliche interne PAL-Takt muss zunächst erhalten bleiben. Eine spätere Unterstützung tatsächlich neu berechneter 60 oder mehr Spielbilder pro Sekunde soll erst nach erfolgreicher Prüfung der zeitabhängigen Spiellogik erfolgen.

Eine reine Wiederholung bereits gerenderter Bilder darf nicht als echte Steigerung der internen Spielbildrate gewertet werden.

3. Modulare Renderer-Architektur

Erweitere die Grafikarchitektur um eine gemeinsame, API-unabhängige Renderer-Schnittstelle.

Die PC-Portierung soll langfristig zwei vollständig unterstützte Grafik-Backends anbieten:

- Direct3D 11 (DirectX 11)
- Vulkan

Direct3D 11 bleibt zunächst der primäre Renderer und besitzt während der aktuellen Entwicklung von Meilenstein 3 höchste Priorität.

Bereite die Architektur bereits jetzt so vor, dass Vulkan später integriert werden kann, ohne die bestehende PS2-GS-Runtime, den rekompilierten Spielcode oder andere zentrale Komponenten grundlegend umschreiben zu müssen.

Trenne insbesondere folgende Bereiche von der jeweiligen Grafik-API:

- PS2-GS-Registerverarbeitung
- GIF-Paketverarbeitung
- VU-Geometriedaten
- Texturverwaltung
- Grafikspeicherverwaltung
- Framebuffer-Verwaltung
- Pixelformate
- Tiefentests
- Alpha-Blending
- Alpha-Tests
- Shader-Logik
- Renderzustände
- Bildausgabe und Skalierung
- Texturersetzung
- Grafische Modifikationen

Beide Renderer sollen dieselben Spiel- und Grafikdaten verarbeiten und möglichst identische grafische Ergebnisse erzeugen.

Vermeide unnötige Duplizierung gemeinsamer Runtime-Logik.

4. Direct3D-11-Renderer

Entwickle Direct3D 11 zunächst als vollständigen primären Windows-Renderer.

Dieser Renderer dient als Grundlage für:

- Startlogos und Intro-Videos.
- Originales Hauptmenü.
- Vollständige 2D- und 3D-Spielgrafik.
- Texturen und Beleuchtung.
- Schatten und Transparenzeffekte.
- Partikeleffekte.
- Post-Processing.
- HUD und Benutzeroberfläche.
- HD-Texturpakete.
- Grafische Mods.
- Höhere interne Renderauflösungen.

Optimiere den Renderer nach erfolgreicher Herstellung der vollständigen Spielkompatibilität.

5. Vulkan-Renderer

Implementiere nach erfolgreicher Stabilisierung des Direct3D-11-Renderers einen zusätzlichen nativen Vulkan-Renderer.

Vulkan soll ein eigenständiges Grafik-Backend darstellen und nicht lediglich eine Übersetzungsschicht für Direct3D 11 sein.

Der Vulkan-Renderer soll langfristig dieselben Funktionen und dieselbe Spielkompatibilität wie der Direct3D-11-Renderer erreichen.

Berücksichtige bei der Architektur auch eine mögliche spätere Portierung auf Linux und Steam Deck. Eine vollständige Linux-Portierung ist jedoch kein Bestandteil der aktuellen Entwicklungspriorität.

6. Grafikeinstellungen

Erweitere die geplante native PC-Benutzeroberfläche um folgende Grafikeinstellungen:

- Renderer: Automatisch, Direct3D 11 oder Vulkan
- Bildschirmauflösung
- Interne Renderauflösung
- Auflösungsskalierung
- Fensterbetrieb
- Randloser Fenstermodus
- Vollbildmodus
- Bildwiederholfrequenz
- FPS-Limit
- VSync
- Texturfilterung
- Anisotropische Filterung
- Kantenglättung, sofern technisch kompatibel
- Seitenverhältnis
- HD-Texturpakete
- Grafische Mods
- Optionale FPS-Anzeige

Unterstütze insbesondere folgende Ausgabeauflösungen:

- 1280 × 720
- 1920 × 1080
- 2560 × 1440
- 3840 × 2160

Weitere vom Monitor und Grafikgerät unterstützte Auflösungen sollen automatisch erkannt werden.

Grafikeinstellungen müssen nach dem Kompilieren über die Benutzeroberfläche veränderbar sein. Für Änderungen an Auflösung, FPS-Limit, Renderer oder Texturpaketen darf keine erneute Rekompilierung des Spiels erforderlich sein.

7. Renderer-Wechsel und Fehlerbehandlung

Die Auswahl des Renderers soll dauerhaft im Windows-Nutzerprofil gespeichert werden.

Ein Wechsel zwischen Direct3D 11 und Vulkan soll über die Grafikeinstellungen möglich sein.

Falls ein Renderer-Wechsel einen Neustart des Spiels erfordert, muss die Benutzeroberfläche darauf hinweisen.

Implementiere außerdem:

- Automatische Erkennung unterstützter Grafik-APIs.
- Erkennung des verwendeten Grafikgeräts.
- Prüfung der erforderlichen Treiberfunktionen.
- Verständliche Fehlermeldungen bei nicht unterstützten Renderern.
- Rückfall auf Direct3D 11, sofern Vulkan nicht initialisiert werden kann und Direct3D 11 verfügbar ist.
- Wiederherstellung funktionierender Grafikeinstellungen nach einem fehlgeschlagenen Renderer-Start.

Die Benutzeroberfläche darf Vulkan erst als vollständig nutzbare Option anbieten, wenn das Backend tatsächlich implementiert und erfolgreich getestet wurde.

8. Referenzhardware

Verwende folgende Hardware als erste Referenzkonfiguration für Performance-Tests:

- Prozessor: AMD Ryzen 5 4600H
- Grafikkarte: NVIDIA GeForce GTX 1650
- Arbeitsspeicher: 40 GB RAM
- Zielauflösung: 1920 × 1080
- Anfängliches Performance-Ziel: stabile 30 FPS
- Langfristiges Performance-Ziel: stabile 60 FPS

Auf dieser Hardware ist das Originalspiel bereits über PCSX2 mit einer angezeigten Bildrate von 60 FPS ausführbar.

Nutze dies als zusätzlichen Anhaltspunkt für das Performance-Potenzial der nativen Portierung, jedoch nicht als Ersatz für tatsächliche native Benchmarks.

Die Anwendung soll nicht ausschließlich für diese Hardware optimiert werden, sondern auch auf kompatiblen AMD-, NVIDIA- und Intel-Grafikgeräten funktionieren.

9. Performance-Tests und Diagnose

Ergänze geeignete Diagnose- und Benchmark-Funktionen zur Überprüfung folgender Werte:

- Durchschnittliche FPS
- Minimale FPS
- 1%-Low-FPS
- Framezeiten
- CPU-Auslastung
- GPU-Auslastung
- RAM-Verbrauch
- VRAM-Verbrauch
- Shader-Kompilierungszeiten
- Renderzeiten
- Frame-Pacing
- Audio-Synchronisation
- Videowiedergabe-Synchronisation

Vergleiche Direct3D 11 und Vulkan später anhand identischer Spielszenen, Auflösungen und Grafikeinstellungen.

Bewerte nicht ausschließlich die durchschnittliche Bildrate, sondern auch die Stabilität, grafische Korrektheit und Gleichmäßigkeit der Bildausgabe.

10. Kompatibilität mit bestehenden Projektanforderungen

Alle bisher festgelegten Anforderungen bleiben weiterhin bestehen, insbesondere:

- Native Windows-x64-Ausführung.
- Statische Rekompilierung des PS2-Spielcodes.
- Keine Abhängigkeit von einem externen PS2-Emulator.
- Verwendung der originalen PAL-ISO als schreibgeschützte Datenquelle.
- Native Windows-Spielstandverwaltung.
- Entfernung der Memory-Card-Hinweise aus der PC-Benutzeroberfläche.
- Maus- und Tastatursteuerung.
- Xbox- und PlayStation-Controller-Unterstützung.
- Dynamische Tasten- und Controller-Symbole.
- Unterstützung aller fünf vorhandenen PAL-Sprachen.
- Eigene native PC-Startoberfläche.
- Individuell auswählbarer Installationsordner.
- HD-Texturpakete.
- Mod-Verwaltung.
- Dauerhafte Speicherung persönlicher Einstellungen.
- Kompatibilität mit einer späteren Integration in den Recomp Launcher.
- Vorbereitung einer Open-Source-Veröffentlichung auf GitHub unter Berücksichtigung der verwendeten Lizenzen und urheberrechtlich geschützten Originaldaten.

11. Dokumentation und Verifikation

Ergänze sämtliche neuen Anforderungen in den vorhandenen Projektunterlagen, insbesondere:

- README.md
- docs/architektur.md
- docs/meilenstein-3.md
- Projekt-Roadmap
- Abnahmechecklisten
- Projektprotokoll
- Technische Renderer-Dokumentation
- Test- und Performance-Berichte

Dokumentiere weiterhin jeden erfolgreichen Entwicklungsschritt, aufgetretene Fehler, deren Ursachen, implementierte Lösungen und reproduzierbare Testergebnisse.

Führe nach relevanten Änderungen einen Windows-x64-Build und die vorhandenen Regressionstests durch.

Kennzeichne klar, welche Funktionen lediglich geplant, bereits implementiert, isoliert getestet oder tatsächlich im laufenden Originalspiel erfolgreich nachgewiesen wurden.

Aktualisiere die geschätzten Fortschrittswerte der Meilensteine ausschließlich anhand tatsächlich erreichter und überprüfter Ergebnisse.

12. Reihenfolge der weiteren Entwicklung

Halte folgende Entwicklungsreihenfolge ein:

1. Aktuellen MPEG-/IPU-Blocker beheben.
2. Vollständige Startsequenz ermöglichen.
3. Originales Hauptmenü erreichen.
4. Hauptmenü vollständig bedienbar machen.
5. Audioausgabe vervollständigen.
6. Erstes funktionierendes Gameplay erreichen.
7. Stabile native Ausführung mit zunächst 30 FPS sicherstellen.
8. Direct3D-11-Renderer vervollständigen.
9. Spiellogik und Bildausgabe auf stabile 60 FPS vorbereiten und überprüfen.
10. Vulkan-Renderer implementieren.
11. Beide Renderer auf grafische Korrektheit und Performance prüfen.
12. Erweiterte Grafikeinstellungen und höhere Bildraten vervollständigen.
13. Abschließende Kompatibilitäts- und Regressionstests durchführen.

Die neuen Anforderungen dürfen die laufende Fehlerbehebung nicht unnötig verzögern. Bereite die modulare Architektur frühzeitig vor, entwickle aber nicht beide Renderer gleichzeitig, solange die grundlegende Spielausführung noch nicht vollständig funktioniert.

Setze die Arbeit anschließend am letzten erfolgreich dokumentierten Projektstand fort. Überspringe keine notwendigen Originalspielfunktionen lediglich zur künstlichen Erhöhung des Entwicklungsfortschritts.

Das endgültige Ziel ist eine vollständige, stabile, native und moderne PC-Portierung von Terminator: Dawn of Fate mit auswählbarem Direct3D-11- und Vulkan-Renderer sowie einer echten, stabilen Spielbildrate von mindestens 60 FPS, sofern die Hardware und die überprüfte Spiellogik dies ermöglichen.
