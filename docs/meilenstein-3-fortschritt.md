# Fortschritt von Meilenstein 3

**Deutsch** · [English](milestone-3-progress.md)

**12.12.2026 · Rund 32 % abgeschlossen**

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

Die native VIF1-Laufzeit verarbeitet jetzt V2-32 und MSCNT. Der Lauf über 3,5 Millionen Dispatches zeigte nach dem Speicherhinweis die originale Speicherplatzauswahl. Ein synthetischer Test bestätigte Anlegen, Wiederöffnen, Lesen und Löschen über die native Speicherschicht. Speichern aus dem Originalmenü und der Missionseinstieg bleiben offen.

![Originale PAL-Speicherplatzauswahl](screenshots/pal-save-slots.png)

Der PAL-Trace erreichte einen bislang fehlenden MCSERV-Öffnungsaufruf. Die native Laufzeit leitet Ordneranlage, Öffnen, Lesen, Schreiben, Schließen und Löschen an das Windows-Speicherbackend weiter. Tests auf Paketebene decken den vollständigen Dateizyklus mit Testdaten ab. Speichern und Laden aus dem Originalmenü werden mit getrennten PAL-Profilen geprüft.
