# The Terminator™: Dawn of Fate – Recompiled

[Deutsch](README.de.md) · **English**

> [!WARNING]
> ## ⚠️ Early Development – Technical Preview
>
> Terminator: Dawn of Fate Recomp is an unofficial native
> Windows x64 recompilation project based on the original
> PlayStation 2 release (PAL – SLES-50922).
>
> - 🚧 Currently under active development
> - ❌ No playable build available yet
> - 🧪 Current releases are intended for technical testing
>   and debugging only
> - ✅ Listed on RecompLauncher
> - ✅ Verified developer on RecompLauncher
> - 💿 A legally obtained copy of the original game is required
>
> Current releases do not represent the finished game.
> Features, compatibility and performance may change
> significantly during development.
>
> Thank you for your interest, patience and support!
>
> **Developed by VenomSnake_Twitch**

An unofficial native Windows x64 port in development for the PlayStation 2 PAL edition of Terminator: Dawn of Fate (SLES-50922). The project statically recompiles the PS2 executable to C++ and supplies a native runtime for PS2 hardware and system services.

## Development status

**Milestone 3 is in progress — estimated 63.5% (December 24, 2026).** This is an engineering estimate, not a measured percentage of playable missions. **There is no playable release yet.**

- The native PAL build reaches the publisher and developer intros, title screen, original **SELECT GAME** menu and main menu. **TRAINING** launches Basic Combat Training.
- Isolated Windows tests verified that the original menu reads a full 6,672-byte PAL save, displays **LOAD COMPLETED** and creates a new save with **SAVE COMPLETED**. The original source save remained unchanged.
- **Major graphics breakthrough (Test Build 9):** character faces, hair, clothing and equipment, room surfaces, the HUD and readable training dialogue are now displayed much more correctly.
- Fixed masked GIF DMA packet processing: large groups are released at valid end-of-packet boundaries instead of overwriting successive texture data in one burst.
- The Test Build 9 executable passed a 700,000-dispatch smoke test and a complete 12,000,000-dispatch training run without crashing. The 178 existing graphics regression checks and seven new packet fixtures passed.
- Full graphics accuracy in additional scenes, character movement, stable gameplay, mission completion, audible Windows audio and performance are still unverified.

### Latest native screenshots (Test Build 9)

These are unaltered framebuffer captures from native Windows x64 PAL diagnostic runs, not emulator screenshots or promotional renders. The main menu, loading screen and improved training frame were captured with the same executable distributed as **Test Build 9**; the before image is from an earlier local diagnostic build.

| Main menu — Training selected | Basic Combat Training loading |
| --- | --- |
| ![Test Build 9 main menu with Training selected](docs/screenshots/2026-12-24-test9-main-menu.png) | ![Test Build 9 Basic Combat Training loading screen](docs/screenshots/2026-12-24-test9-bct-loading.png) |

| Before — corrupted textures (earlier diagnostic) | After — Test Build 9 |
| --- | --- |
| ![Earlier training scene with incorrect texture atlas](docs/screenshots/2026-12-23-training-before-eop.png) | ![Test Build 9 training characters with clothes, faces, room textures and HUD](docs/screenshots/2026-12-24-test9-training.png) |

[View the complete milestone history and screenshots](docs/milestone-3-progress.md).

## Windows test build

The [Windows x64 diagnostic pre-release](../../releases/tag/v0.0.1-test.9) is for local testing. Use the extraction instructions below with your own PAL disc.

| PS2 edition | Disc serial | Compatibility |
| --- | --- | --- |
| Europe (PAL) | `SLES-50922` | Required by Test Build 9. A playable release is still in development. |
| USA (NTSC-U) | `SLUS-20391` | Requested by a RecompLauncher user. Disc revision 1.02 identified. Installation and native execution support are pending. |

To identify your edition without extracting any game files, run `python tools/inspect_disc.py --identify-only <path-to-iso>`. If your ISO is in a ZIP archive, unpack it locally first.

**RecompLauncher listing:** Windows x64 technical preview. Disc requirement: PAL `SLES-50922`. USA `SLUS-20391` support is pending.

The downloadable diagnostic is a local development snapshot; the public source tree and RecompLauncher catalog may lag this release.

## How to help

**New contributors:** Read the [English contribution guide](CONTRIBUTING.md) or the [German contribution guide](CONTRIBUTING.de.md) for environment setup, building, testing and submitting pull requests.

Open an [issue](../../issues) if you can help compare PAL boot behavior with PCSX2, inspect VIF1/DMA and GS behavior, or test Windows runtime changes. For a report, include the PAL serial, the build or commit, the reproduction steps and a short trace excerpt. Feel free to [fork the repository](https://github.com/VenomSnakeTwitch/dawn-of-fate-recompiled/fork), experiment in your own copy, and share what you find.

If you make progress in your fork, please share it with the maintainer, [VenomSnakeTwitch](https://github.com/VenomSnakeTwitch), so development can continue from your work. Open a pull request for changes you would like reviewed or merged. Work in progress is welcome too. Open a draft pull request or an [issue](../../issues) with a link to your fork, branch, or commit and a short note on what works and how to reproduce it.

This repository contains the runtime, recompiler configuration and scripts, vendored PS2Recomp sources, build definitions, and regression tests needed to contribute. The game disc, PS2 BIOS, extracted assets and test binaries are kept outside the repository. Please keep those files out of issues and pull requests as well.

**What to submit.** Include relevant source changes, focused regression tests with synthetic fixtures, required build or test configuration, and reproducible instructions. Share a sanitized diagnostic excerpt or screenshot only when it is needed and safe to share. Keep disc and BIOS images, original game files and media, personal saves, generated recompilation files, local build output, temporary diagnostics, credentials and personal information out of commits, issues and pull requests.

## Build from your own PAL disc

Use Windows x64, PowerShell 7, Python 3.14, CMake, Ninja, Git and a Windows-targeting Clang toolchain with the C/C++ runtime and Windows resource tools on PATH. The vendored PS2Recomp tree includes local changes and its upstream license. CMake fetches upstream build dependencies as needed.

Run from the repository root. Replace the ISO path with your local disc dump.

```powershell
python tools/inspect_disc.py 'D:/games/Dawn of Fate PAL.iso'
pwsh -NoProfile -File tools/build-ee.ps1
cmake -S . -B build/ee -DDAWN_BUILD_GAME=ON
cmake --build build/ee --target DawnOfFate check_vif1 check_asp_rpc check_fileio
./build/ee/DawnOfFate.exe --probe=700000 extracted/SLES_509.22
```

The extracted game files and EE/VU sources generated directly from the disc stay local. Windows diagnostics are distributed separately from the source tree. If Clang uses shared runtime DLLs, keep the toolchain's DLL directory on PATH when running its binaries. For hardware matching, the optional DAWN_ROMVER variable points to a locally extracted 16-byte ROMVER file.

See [architecture notes](docs/architecture.md), the [renderer design](docs/renderer.en.md) and the [graphics and performance roadmap](docs/roadmap-graphics-performance.md).

For a live diagnostic, set `DAWN_PROBE_PAD_FILE` to a local text file and write exactly four ASCII hexadecimal digits without a newline. Use `FFF7` for Start, `FFBF` for Down, `BFFF` for Cross, and `FFFF` to release. Input from the file is read after any scripted steps finish. Set `DAWN_TRACE_PAL_PAD_READ=1` to log when the guest reads a changed mask.

## Launcher preview

Open the [English launcher preview](resources/launcher/launcher.html?lang=en) or the [German launcher preview](resources/launcher/launcher.html) in a browser to inspect the UI prototype. Its audiovisual references are optional local files. The preview is independent of the native executable.

## AI-assisted development

This project uses AI tools, including OpenAI Codex, to assist with code, reverse-engineering analysis, testing and documentation. Please review proposed changes and include reproducible test results with contributions.

