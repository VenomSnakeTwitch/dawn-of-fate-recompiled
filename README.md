# The Terminator™: Dawn of Fate – Recompiled

An unofficial native Windows x64 port in development for the PlayStation 2 PAL edition of Terminator: Dawn of Fate (SLES-50922). The project statically recompiles the PS2 executable to C++ and supplies a native runtime for PS2 hardware and system services.

## Development status

**Milestone 3 is in progress (around 25%). There is no playable release yet.**

- The Windows build passes the 700,000-dispatch startup probe and runtime regression checks for file I/O and LIBASPS2 startup RPC.
- The original game renders visible intro imagery, including an Infogrames frame at 640 × 512. The game has also read simulated controller input in a diagnostic run.
- The current boot investigation focuses on a stalled VIF1 DMA transfer after the intro. The original main menu, audible game audio and playable missions remain to be verified.

## How to help

Open an [issue](../../issues) if you can help compare PAL boot behavior with PCSX2, inspect VIF1/DMA and GS behavior, or test Windows runtime changes. For a report, include the PAL serial, the build or commit, the reproduction steps and a short trace excerpt. Pull requests are welcome for the materials tracked here.

The repository currently tracks development progress. The game disc, PS2 BIOS, extracted assets and test binaries are kept outside the repository. Please keep those files out of issues and pull requests as well.
