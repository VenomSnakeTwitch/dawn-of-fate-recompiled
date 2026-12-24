# Fortschritt von Meilenstein 3

**Deutsch** · [English](milestone-3-progress.md)

**24.12.2026 — Geschätzt 70,0 % abgeschlossen**

Die Bilder stammen aus mehreren Diagnoseläufen des nativen Windows-x64-Builds mit lokalen Spieldateien der PAL-Ausgabe SLES-50922. Ältere Einträge dokumentieren den jeweiligen historischen Stand.

## 24. Dezember 2026 — Testbuild 10: Figurensteuerung und Kamerawechsel (geschätzt 70,0 %)

Mit der Testbuild-9-EXE wurden zwei Trainingsdialoge bestätigt, die Spielfigur mit dem Analogstick durch eine offene Tür bewegt und ein weiterer Korridor erreicht. Die Bilder sind native Framebuffer-Aufnahmen dieses Bewegungstests. Er endete bei 17.113.506 Dispatches aufgrund fehlender Funktionseinstiege; alle neun Menüwechsel wurden bestätigt, der SHA-256 des ursprünglichen Spielstands blieb unverändert.

| Third-Person-Ansicht | Nächstes Trainingsareal |
| --- | --- |
| ![Third-Person-Trainingsszene](screenshots/2026-12-24-training-third-person.png) | ![Nächstes Trainingsareal erreicht](screenshots/2026-12-24-training-next-room.png) |

![Trainingskorridor](screenshots/2026-12-24-training-corridor.png)

Testbuild 10 stellt 18 diagnostizierte Funktionseinstiege anhand bereits erzeugter PAL-Instruktionskörper wieder her. Der Build wurde kompiliert und bestand einen 700.000-Dispatch-Starttest. Der erneute Spieltest, die vorherige Abbruchstelle und der vollständige Missionsabschluss sind zum Zeitpunkt der Veröffentlichung noch unbestätigt. Technische Vorschau, keine vollständig spielbare Version. Schatten, Beleuchtung, weitere Missionen, Audioausgabe und Performance bleiben offen.

[Testbuild 10 herunterladen (technische Windows-x64-PAL-Vorschau)](../../releases/tag/v0.0.1-test.10).

## 24. Dezember 2026 — Testbuild 9: Grafikdurchbruch (geschätzt 63,5 %)

| Vorher – ältere lokale Diagnose | Nachher – Testbuild 9 |
| --- | --- |
| ![Fehlerhafte Texturen vor der paketweisen Freigabe](screenshots/2026-12-23-training-before-eop.png) | ![Verbesserte Trainingstexturen und HUD](screenshots/2026-12-24-test9-training.png) |

Maskierte GIF-DMA-Datengruppen überschrieben zuvor beim ersten Freigabewechsel zahlreiche Texturgenerationen. Der neue isolierte Build gibt gültige GIF-Pakete einzeln an Paketgrenzen frei. Gesichter und Kleidung, Raumoberflächen, HUD und der lesbare Trainingsdialog sind jetzt erkennbar. Der Trainingslauf über 12 Millionen Dispatches wurde ohne Absturz mit neun bestätigten Menüwechseln abgeschlossen; die SHA-256-Prüfsumme des ursprünglichen Spielstands blieb unverändert. In den beobachteten Texturpuffern sank die Zahl unreferenzierter, im selben Dispatch überschriebener Generationen auf null. 178 bestehende Grafik-Regressionsprüfungen und sieben neue Paket-Fixtures bestanden. Das ist ein erheblicher Grafikmeilenstein, **kein** Nachweis vollständig korrekter Grafik oder Spielbarkeit. Steuerung, hörbare Audioausgabe, weitere Szenen und Performance sind noch offen.

[Testbuild 9 herunterladen (technische Vorschau für Windows x64 PAL)](../../releases/tag/v0.0.1-test.9).

## 22. Dezember 2026 – die Trainingsszene wird dargestellt

![Hauptmenü mit ausgewähltem Training](screenshots/2026-12-22-main-menu.png)

![Basic-Combat-Training-Ladebildschirm](screenshots/2026-12-22-bct-loading.png)

| Figur und Raum bei 6.450.000 Dispatches | Späteres Bild bei 8.550.000 Dispatches |
| --- | --- |
| ![Frühe Trainingsszene](screenshots/2026-12-22-training-character.png) | ![Spätere Trainingsszene](screenshots/2026-12-22-training-later.png) |

Der lokale Diagnoselauf erreichte Basic Combat Training bei 3,2 Millionen Dispatches. Nach dem Ladevorgang wurden eine erkennbare Spielfigur und Teile des Raums dargestellt. Erhebliche Fehler bei Geometrie, Texturen, Farben und HUD bleiben bestehen. Der Lauf endete bei 8.567.788 Dispatches aufgrund eines fehlenden Funktionseinstiegs; ein gezielter Fix wird getestet. Die Figurensteuerung und stabile Spielbarkeit sind noch nicht nachgewiesen. Alle Bilder sind unveränderte native Framebuffer-Aufnahmen und stammen nicht aus dem zu diesem Zeitpunkt veröffentlichten Testbuild.

Der Hash des ursprünglichen Spielstands blieb unverändert. Die Laufzeit übertrug in diesem Lauf 3.807 PCM-Blöcke; eine hörbare Ausgabe ist noch nicht bestätigt. Gezielte VU0-Clipping-Prüfungen bestanden zu 14/14. Der Prozentwert ist eine technische Schätzung, keine vollständige Abnahmecheckliste.

## Ältere Prüfpunkte (13. Dezember 2026)

| Atari-Intro | Paradigm-Intro |
| --- | --- |
| ![Atari-Logo im PAL-Intro](screenshots/atari-intro.png) | ![Orangefarbene Animation des Paradigm-Logos](screenshots/paradigm-intro.png) |

| Titelbildschirm | Originale Spielauswahl |
| --- | --- |
| ![Titelbildschirm mit Press Start Button](screenshots/title-screen.png) | ![Select Game mit markiertem New Game und Load Game darunter](screenshots/select-game.png) |

Das Spiel las Start, zeigte **SELECT GAME** und las Kreuz auf **NEW GAME**. Ein Folgelauf erreichte die originale Namenseingabe **SAVE NAME** mit dem Vorschlag **T1** und markiertem **DONE**. Das Spiel las Kreuz, während **DONE** markiert war. Das Anlegen eines Spielstands, der Missionsstart, hörbare Windows-Audioausgabe und die vollständige Prüfung von Grafik und Eingaben bleiben offen.

![Namenseingabe mit T1 und markiertem DONE](screenshots/save-name.png)

Nach DONE meldet das Originalspiel, dass es im frischen Testprofil keine Spieldaten gefunden hat, und fordert zum Fortsetzen mit Kreuz auf.

![Originalhinweis auf fehlende Spielstände nach DONE](screenshots/no-save-data.png)

Die VIF1-Laufzeit verarbeitet jetzt unmaskierte V4-8-Daten mit und ohne Vorzeichen. Der aktualisierte Windows-Build zeigte bei 1.000.000 Dispatches das PAL-Intro in 640 × 512 und kehrte im selben Lauf bei 1.600.000 zum Titelbild zurück. Durchgängige Wiedergabe und Missionseinstieg werden weiter geprüft.

![PAL-Introframe aus dem V4-8-Build](screenshots/v4-8-pal-intro.png)

Die native VIF1-Laufzeit verarbeitet jetzt V2-32 und MSCNT. Der Lauf über 3,5 Millionen Dispatches zeigte nach dem Speicherhinweis die originale Speicherplatzauswahl. Ein synthetischer Test bestätigte Anlegen, Wiederöffnen, Lesen und Löschen über die native Speicherschicht. Zu diesem Zeitpunkt waren Speichern und Missionseinstieg noch offen.

![Originale PAL-Speicherplatzauswahl](screenshots/pal-save-slots.png)

Der PAL-Trace erreichte einen bislang fehlenden MCSERV-Öffnungsaufruf. Die native Laufzeit leitet Ordneranlage, Öffnen, Lesen, Schreiben, Schließen und Löschen an das Windows-Speicherbackend weiter. Tests auf Paketebene decken den vollständigen Dateizyklus mit Testdaten ab. Speichern und Laden aus dem Originalmenü werden mit getrennten PAL-Profilen geprüft.

Das PAL-Originalmenü hat einen Spielstand mit 6.672 Byte und vier Begleitdateien in einem isolierten Windows-Profil gespeichert. Die native Laufzeit bestätigte die Schreiblänge und das Schließen der Datei. Zu diesem Zeitpunkt standen das Laden in einem separaten Prozess und der Missionseinstieg noch aus.

## PAL-Spielstand unter Windows speichern und laden (13.12.2026)

In isolierten Windows-Tests hat **LOAD GAME** die vollständige 6.672-Byte-PAL-Speicherdatei gelesen und **LOAD COMPLETED** angezeigt. Danach erschien das originale Ladeplatzmenü. Über **NEW GAME** wurde anschließend **T1** im ersten leeren Platz gespeichert; das Spiel zeigte **SAVE COMPLETED**. Im nächsten Menü erscheint jetzt **TRAINING**. Eine spielbare Trainingsszene und die Steuerung im Spiel sind noch nicht bestätigt. Hörbare Windows-Audioausgabe ist weiterhin nicht bestätigt.

Der Regressionstest für die native Verzeichnisabfrage prüft Namen, Größen, Wildcard-Filter und die Fortsetzung über mehrere Ergebnisseiten. Windows-Build und Datei-I/O-Regression sind bestanden. Das belegt keine Spielbarkeit. Der [Windows-x64-Diagnosebuild (Testbuild 6)](../../releases/tag/v0.0.1-test.6) enthält diesen Menüstand.

## 16:9-Machbarkeitsstudie (24.12.2026)

Siehe den [isolierten PAL-Breitbildversuch mit Beweisbildern](breitbild-studie.md). Der Versuch ist vom aktuellen Meilenstein getrennt und nicht Teil von Testbuild 10.
