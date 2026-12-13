# Fortschritt von Meilenstein 3

**Deutsch** · [English](milestone-3-progress.md)

**13.12.2026 · Rund 38 % abgeschlossen**

Die Bilder stammen aus mehreren Diagnoseläufen des nativen Windows-x64-Builds mit lokalen Spieldateien der PAL-Ausgabe SLES-50922.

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
