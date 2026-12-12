# Contributing to The Terminator™: Dawn of Fate – Recompiled

[Deutsch](CONTRIBUTING.de.md) · **English**

Thank you for your interest in helping develop this unofficial native Windows x64 port of the PlayStation 2 PAL edition of Terminator: Dawn of Fate (SLES-50922). Contributions from developers, reverse-engineering specialists, technical testers and documentation writers are welcome.

> [!IMPORTANT]
> This is an experimental project, not a playable release. Current builds are intended for diagnostics and development. Start with the [README](README.md) and [current milestone](docs/milestone-3-progress.md). Do not expect the full campaign to work yet.

## 1. Find a task

Browse the [open issues](https://github.com/VenomSnakeTwitch/dawn-of-fate-recompiled/issues). Before starting a large change, open an issue or comment on an existing one to discuss the problem, your approach and the expected result with the maintainer, [VenomSnakeTwitch](https://github.com/VenomSnakeTwitch).

Useful areas to investigate include:

- Boot and menu behavior, save creation and reloading, and reaching the first playable mission.
- EE control flow, indirect jumps and recompilation correctness.
- VU execution, VIF1/DMA, GIF/GS behavior and graphics correctness.
- Audio DMA, PCM output and audible Windows playback.
- IOP/SIF RPC, file I/O, controller input and runtime stability.
- Focused regression tests, diagnostic tools and reproducible build instructions.
- Launcher UI and future RecompLauncher integration. Do not treat planned features as implemented.

Compare behavior against the same PAL edition in PCSX2 when appropriate. Record observations instead of assuming that reaching a menu or generating audio samples proves gameplay or audible output works.

## 2. Prepare your development environment

You need:

- Windows x64, PowerShell 7 (`pwsh`), Git and Python 3.14.
- CMake 3.21 or newer (additional dependencies may have higher requirements), Ninja and a Windows-targeting Clang toolchain, including the C/C++ runtime and Windows resource tools.
- An internet connection for fetching build dependencies.
- Your own legally obtained PAL PS2 game disc dump with serial **SLES-50922**. NTSC and other serials are currently unsupported.

Make sure the tools are on PATH. Check the commands in a new terminal:

```powershell
git --version
pwsh --version
python --version
cmake --version
ninja --version
clang --version
clang++ --version
```

If your Clang toolchain uses shared runtime DLLs, keep its DLL directory on PATH when running the resulting executables. The optional `DAWN_ROMVER` environment variable may point to a locally extracted 16-byte ROMVER file for hardware matching; never upload BIOS data.

## 3. Fork and clone

1. [Fork the repository](https://github.com/VenomSnakeTwitch/dawn-of-fate-recompiled/fork) into your own GitHub account.
2. Replace YOUR_USERNAME below with your GitHub username and run:

```powershell
git clone https://github.com/YOUR_USERNAME/dawn-of-fate-recompiled.git
cd dawn-of-fate-recompiled
git remote add upstream https://github.com/VenomSnakeTwitch/dawn-of-fate-recompiled.git
git fetch upstream
git switch -c fix/describe-your-change upstream/main
```

Keep each contribution focused on one issue. For subsequent tasks, fetch upstream again and create a fresh branch from upstream/main.

## 4. Generate the local game sources and build

From the repository root, replace the example ISO path with your own local PAL disc dump:

```powershell
python tools/inspect_disc.py 'D:/games/Dawn of Fate PAL.iso'
pwsh -NoProfile -File tools/build-ee.ps1
cmake -S . -B build/ee -DDAWN_BUILD_GAME=ON
cmake --build build/ee --target DawnOfFate check_vif1 check_asp_rpc check_fileio
./build/ee/DawnOfFate.exe --probe=700000 extracted/SLES_509.22
```

Run each step only after the previous one succeeds. The extraction tool checks the expected PAL boot file. The build script compiles PS2Recomp tools, generates EE/VU sources locally and builds the runtime components. The final command runs a diagnostic probe, not a complete gameplay test.

Do not download or commit generated game sources from someone else; generate them locally from your own disc. If a generator needs fixing, contribute the generator or its configuration rather than the generated output. See the [README build instructions](README.md#build-from-your-own-pal-disc) for updates.

## 5. Understand the repository

| Path | Purpose |
| --- | --- |
| `runtime/runner/` | Native executable entry point and diagnostic runner |
| `runtime/vu/` | VU execution, VIF1, DMA and EE integration |
| `third_party/PS2Recomp-0.4/` | Vendored PS2Recomp tools and runtime, including local modifications |
| `tools/` | Disc extraction, analysis, EE/VU generation and verification scripts |
| `tests/` | VIF1, ASP RPC and SIF file I/O regression checks |
| `resources/launcher/` | Independent launcher UI preview |
| `docs/` | Architecture, renderer design, progress and roadmaps |
| `CMakeLists.txt` | Build and test target definitions |

Read the [architecture notes](docs/architecture.md), [renderer design](docs/renderer.en.md) and [graphics/performance roadmap](docs/roadmap-graphics-performance.md) before modifying those areas.

## 6. Make and test changes

- Follow the existing C++/Python/PowerShell style and keep changes small, readable and documented where needed.
- Preserve guest behavior and timing assumptions. Do not hide failures by skipping guest code or disabling checks without explaining why.
- Record a baseline on the unmodified commit when possible. Repeat the same test after your change.
- Add focused regression tests using synthetic test data where feasible.
- Run the relevant targets, and run all three checks when practical:

```powershell
cmake --build build/ee --target DawnOfFate
cmake --build build/ee --target check_vif1 check_asp_rpc check_fileio
```

Re-run the generation script if your change affects recompilation output. For boot/runtime changes, repeat the diagnostic probe and any relevant longer local run. A successful build or passing regression test does not alone establish that a mission is playable.

Record Windows version, CPU/GPU, toolchain versions, disc serial, commit, exact commands, expected and actual behavior, and whether each test passed, failed or was not run. Include a short sanitized log excerpt if useful.

AI-assisted contributions are welcome under the same standards: review generated code, understand what it changes, and provide reproducible evidence. Do not present untested suggestions as verified fixes.

## 7. Commit only appropriate material

**Allowed:** source changes you have the right to contribute, build definitions, configuration, scripts, documentation, focused tests and synthetic fixtures.

**Keep local:** original disc/ISO, PS2 BIOS/ROMVER, extracted original assets (textures, models, audio, video, executables), generated EE/VU game sources, personal saves, build output, diagnostic logs, credentials and personal information. Only share sanitized excerpts or screenshots when needed and safe to share. Do not attach prohibited material to issues or pull requests either.

The [existing .gitignore](.gitignore) is a starting point, not a guarantee. Review every staged file. Respect the [vendored PS2Recomp GPLv3 license](third_party/PS2Recomp-0.4/LICENSE) and preserve applicable notices. The project does not currently have a separate root-level license; discuss licensing of new contributions with the maintainer rather than assuming all material may be redistributed.

Stage specific files only (replace the example paths with the actual files you changed):

```powershell
git status --short
git diff
git add -- runtime/vu/vif1_stream.cpp tests/vif1_stream_check.cpp
git diff --cached --stat
git diff --cached
git commit -m "fix: describe the verified change"
git push -u origin HEAD
```

Avoid blanket staging with `git add .` or forcing ignored files into Git.

## 8. Submit a pull request

Open a [pull request](https://github.com/VenomSnakeTwitch/dawn-of-fate-recompiled/pulls) from your fork/branch against the upstream main branch. Link the related issue. A draft pull request is welcome for incomplete work.

Use the following checklist in your description:

- Problem and relevant issue:
- What changed and why:
- Base commit / tested commit:
- PAL serial, Windows and hardware/toolchain:
- Reproduction steps:
- Tests performed and actual results:
- Known limitations or remaining work:
- Confirmation that no original game data, generated game code, BIOS, secrets or local build output is included:

Be prepared to discuss feedback and update your branch. The maintainer reviews changes before merging; a contribution is not automatically accepted.

## 9. Help without writing code

You can report reproducible bugs, compare the native diagnostic behavior with PCSX2, review documentation or test an official diagnostic pre-release from the [Releases page](https://github.com/VenomSnakeTwitch/dawn-of-fate-recompiled/releases) using your own PAL copy. Include the build version or commit and exact reproduction steps. Please do not report the lack of a playable campaign as a new bug unless you have a specific diagnostic finding.

Thank you for helping bring this project forward!
