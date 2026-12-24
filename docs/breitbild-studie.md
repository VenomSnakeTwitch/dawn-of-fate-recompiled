# Native 16:9-Kamera: Machbarkeitsstudie (24.12.2026)

**Status: isolierter Machbarkeitsnachweis, keine veröffentlichte Funktion.** Getestet unter Windows x64 mit der europäischen PAL-Version (SLES-50922). Der Versuch ist die gesicherte technische Grundlage für die spätere Breitbildintegration, getrennt vom aktuellen Grafik-/Gameplay-Meilenstein und Testbuild 10.

## Technischer Ansatz

Eine reine Änderung des Ausgabefensters auf 1280 × 720 verändert die ursprüngliche 4:3-Kamera nicht. Einfaches Strecken verzerrt das Bild. Der getestete Ansatz verbreitert stattdessen die *horizontalen Grenzen der ursprünglichen Perspektivkamera*. Optischer Mittelpunkt, vertikale Grenzen, Nah-/Fernebene und orthografischer Pfad bleiben unverändert.

- PAL-Kamerainitialisierung: Gastadresse `0x355190`; geprüfte Einfügepunkte `0x355298` und `0x355448` nach Berechnung der ursprünglichen horizontalen Grenzen.
- Horizontale Kamera-Grenzen: Offsets `+0x5D4` (links) und `+0x5D8` (rechts); vertikale Grenzen `+0x5DC` und `+0x5E0` unverändert.
- Ursprüngliche Perspektivmatrix bei `0x3736F0`: X-Koeffizient `2 × near / (right - left)`. Der originale Sichtbarkeits-/Frustumpfad (bei `0x35E570` identifiziert) muss dieselben verbreiterten Grenzen verwenden. Orthografische Matrix bei `0x373660` nicht ändern.
- Für 4:3 → 16:9 die horizontale Halbbreite um den ursprünglichen Mittelpunkt mit `(16/9)/(4/3) = 4/3` multiplizieren. Bei jeder Initialisierung mit den Originalwerten rechnen, nicht mehrfach bereits verbreiterte Werte skalieren.

Unabhängiger Pseudocode:

```text
factor = targetAspect / originalAspect
mid = left + (right - left) / 2
half = (right - left) / 2 * factor
newLeft = mid - half
newRight = mid + half
```

Ungültige oder nicht endliche Grenzen und Faktoren abweisen. Im isolierten lokalen Versuch ist die Änderung nur mit `DAWN_EXPERIMENT_WIDESCREEN=1` aktiv. Arbeitspatch, Hilfsfunktion, Vorbereitungsskript und Prüfvorrichtung sind lokal unter `build/dot-widescreen-camera-study-20261224/` gesichert. Aus der Disc erzeugte Quellen, Binärdateien, Assets und Spielstände werden hier nicht veröffentlicht. Die PAL-Adressen sind Untersuchungsergebnisse, kein universeller NTSC-Patch.

## Beweis-Screenshots

| Original 4:3 bei 1280 × 720 | Experimentelle breitere Kamera bei 1280 × 720 |
| --- | --- |
| ![Original 4:3 mit Seitenbalken](screenshots/2026-12-24-widescreen-original-4x3.png) | ![Experimentelles 16:9 mit breiterem Bildausschnitt](screenshots/2026-12-24-widescreen-experiment-16x9.png) |

Beide Bilder stammen aus echten nativen Trainingsszenen-Framebuffer-Aufnahmen, die ein separates GPU-Vergleichsprogramm bei 1280 × 720 dargestellt hat. Das Original nutzt mittig 960 × 720; die verbreiterte Projektion nutzt die vollständigen 1280 × 720. Die breite Aufnahme entstand während des ersten Trainingsdialogs bei 11.200.000 Dispatches. Seitlich wird bereits vor der Ausgabe zusätzliche Weltgeometrie sichtbar: Es ist nicht bloß dasselbe gestreckte Bild. Beide Quellframebuffer messen 512 × 511; das ist **noch keine interne 720p-Renderauflösung**. Die Bilder belegen weder eine durchgängige Wiedergabe noch vollständige Spielbarkeit.

- Prüfvorrichtung mit der tatsächlichen PAL-Projektionsfunktion: 45 Fälle bestanden, X-Matrixkoeffizient 1,0 → 0,75; Y-Koeffizient 1,33333 unverändert, Tiefe und asymmetrischer Mittelpunkt erhalten.
- Live-Trace: horizontale Kameragrenzen ungefähr −0,0767327/+0,0767327 → −0,10231/+0,10231, über 24 protokollierte Aktualisierungen.
- Isolierter Build und Kurztest mit 700.000 Dispatches erfolgreich; ursprünglicher Spielstand unverändert. Der spätere Trainingslauf wurde bewusst nach Sicherung der Beweisbilder beendet, um die Hauptgrafikentwicklung fortzusetzen.

## Checkliste für die finale Integration

1. Opt-in-Kameratransformation auf den aktuellen geprüften PAL-Runtime-Stand übertragen; Einfügepunkte im tatsächlichen neu gebauten Spiel erneut kontrollieren.
2. 4:3 beibehalten, 16:9 als auswählbare Option ergänzen. Projektion und Sichtbarkeitsprüfung synchron halten und kumulative Verbreiterung verhindern.
3. Interne Renderauflösung von der Ausgabeauflösung trennen, echtes 1280 × 720 sowie weitere Auflösungen prüfen; Proportionen erhalten.
4. HUD, Dialoge, Menüs und andere 2D-Ebenen separat anpassen: Im Prototyp sind diese teilweise gestreckt. Sichere Bildschirmränder einhalten.
5. Echtes Gameplay in allen Leveln, Kameraübergänge, Sichtbarkeit, Effekte, Zwischensequenzen, Menüs, Leistung und Spielstände in beiden Modi prüfen. Andere Disc-Revisionen separat validieren.

Diese Dokumentation verändert weder den Hauptrelease noch vorhandene Spielstände oder öffentliche Test-Binärdateien.
