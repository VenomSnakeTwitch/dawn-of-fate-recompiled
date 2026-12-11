# Renderer-Konzept

**Deutsch** · [English](renderer.en.md)

**Status** · Geplant. Der native Start hat einen sichtbaren PAL-Introframe erzeugt. Die nachstehende Backend-Schnittstelle und die vollständige D3D11- und Vulkan-Abnahme stehen aus.

## Gemeinsame Schnittstelle

Die Runtime verarbeitet GS-Register und GIF-Pakete und übernimmt VU-Geometrie. Sie verwaltet Texturen, Grafikspeicher und Framebuffer einschließlich Pixelformaten und beschreibt Tiefentests, Alpha-Tests, Alpha-Blending und weitere Renderzustände API-neutral. Texturersetzung und Grafikmods greifen an der gemeinsamen Ressourcenverwaltung an. Shadersemantik und Testfälle werden gemeinsam gepflegt.

Das Backend erhält Renderzustände, Uploads, Zeichen- und Kopieroperationen sowie Informationen zur Bildausgabe. D3D11 und Vulkan stellen daraus ihre eigenen Geräte, Ressourcen, Shader und Ausgabeketten her. Skalierung und Bildschirmmodi sind gemeinsame Konfiguration mit gerätespezifischer Validierung. Die Schnittstelle selbst setzt Windows-Typen und D3D11-Ressourcen außerhalb des Backends nicht voraus. Das erleichtert später die Arbeit an Linux und Steam Deck.

## Zeitgeber und Einstellungen

EE, DMA und Interrupts, VU/GS, ursprüngliche PAL-Timer, VBlank, Audio und MPEG laufen unabhängig vom Ausgabe-Limit. Die Ausgabeschicht darf fertige Bilder passend zur Ausgabezeit präsentieren. Telemetrie unterscheidet Präsentationen, neue Renderbilder und Simulationsschritte.

Renderer- und Grafikeinstellungen liegen im Windows-Nutzerprofil und werden zur Laufzeit gelesen. Die Oberfläche zeigt Modi und Fähigkeiten des erkannten Grafikgeräts. Rendererwechsel kennzeichnen einen erforderlichen Neustart. Die zuletzt erfolgreich gestartete Konfiguration wird erst nach erfolgreicher Geräteinitialisierung ersetzt. Bei einem Vulkan-Fehler kann die Runtime auf verfügbares D3D11 zurückfallen und meldet das Ergebnis verständlich. Vulkan erscheint erst nach Implementierung und Verifikation als nutzbare Auswahl.

Die vollständigen FPS-Limits, Monitorauflösungen, Grafikoptionen und Funktionsanforderungen stehen in der [Roadmap](roadmap-grafik-performance.md).
