# The Terminator™: Dawn of Fate – Recompiled

An unofficial native Windows x64 port in development for the PlayStation 2 PAL edition of Terminator: Dawn of Fate (SLES-50922). The project statically recompiles the PS2 executable to C++ and supplies a native runtime for PS2 hardware and system services.

## Development status

**Milestone 3 is in progress (around 25%). There is no playable release yet.**

- The Windows build passes the 700,000-dispatch startup probe and runtime regression checks for file I/O and LIBASPS2 startup RPC.
- The original game renders visible intro imagery, including an Infogrames frame at 640 × 512. The game has also read simulated controller input in a diagnostic run.
- The current boot investigation focuses on a stalled VIF1 DMA transfer after the intro. The original main menu, audible game audio and playable missions remain to be verified.

## Windows test build

The [Windows x64 diagnostic pre-release](../../releases/tag/v0.0.1-test.1) requires your own PlayStation 2 **PAL** copy of Terminator: Dawn of Fate, serial **SLES-50922**. NTSC and other serials are unsupported. Extract the disc using the instructions below before running the test build.

## How to help

Open an [issue](../../issues) if you can help compare PAL boot behavior with PCSX2, inspect VIF1/DMA and GS behavior, or test Windows runtime changes. For a report, include the PAL serial, the build or commit, the reproduction steps and a short trace excerpt. Feel free to [fork the repository](https://github.com/VenomSnakeTwitch/dawn-of-fate-recompiled/fork), experiment in your own copy, and share what you find.

If you make progress in your fork, please share it with the maintainer, [VenomSnakeTwitch](https://github.com/VenomSnakeTwitch), so development can continue from your work. Open a pull request for changes you would like reviewed or merged. Work in progress is welcome too. Open a draft pull request or an [issue](../../issues) with a link to your fork, branch, or commit and a short note on what works and how to reproduce it.

The repository currently tracks development progress. The game disc, PS2 BIOS, extracted assets and test binaries are kept outside the repository. Please keep those files out of issues and pull requests as well.

## Build from your own PAL disc

Use Windows x64, PowerShell 7, Python 3.14, CMake, Ninja, Git and a Windows-targeting Clang toolchain with the C/C++ runtime and Windows resource tools on PATH. The vendored PS2Recomp tree includes local changes and its upstream license. CMake fetches upstream build dependencies as needed.

Run from the repository root. Replace the ISO path with your local disc dump.

```powershell
python tools/inspect_disc.py 'D:/games/Dawn of Fate PAL.iso'
pwsh -File tools/build-ee.ps1
cmake -S . -B build/ee -DDAWN_BUILD_GAME=ON
cmake --build build/ee --target DawnOfFate check_vif1 check_asp_rpc check_fileio
build/ee/DawnOfFate.exe --probe=700000 extracted/SLES_509.22
```

The extracted game files and EE/VU sources generated directly from the disc stay local. Windows diagnostics are distributed separately from the source tree. If Clang uses shared runtime DLLs, keep the toolchain's DLL directory on PATH when running its binaries. For hardware matching, the optional DAWN_ROMVER variable points to a locally extracted 16-byte ROMVER file.

See [architecture notes](docs/architektur.md) and the [graphics and performance roadmap](docs/roadmap-grafik-performance.md).

## Launcher preview

Open [launcher.html](resources/launcher/launcher.html) in a browser to inspect the UI prototype. Its audiovisual references are optional local files. The preview is independent of the native executable.

## AI-assisted development

This project uses AI tools, including OpenAI Codex, to assist with code, reverse-engineering analysis, testing and documentation. Please review proposed changes and include reproducible test results with contributions.
