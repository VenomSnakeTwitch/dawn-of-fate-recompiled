# Architecture and milestones

[Deutsch](architektur.md) · **English**

## Static recompilation

The lifter reads verified EE code from the PAL ELF and translates it into C++ blocks that compile natively on Windows x64. Each block retains its guest address. Direct jumps are resolved statically, while indirect jumps, returns and jump tables use an address table with diagnostics for unresolved targets. The lifter models MIPS delay slots and annuls the slot on an untaken branch-likely instruction. Function boundaries are inferred from the entry point, calls and control flow because the ELF lacks a symbol table.

R5900 and MMI use 128-bit guest registers with explicit lane access and packed operation rules. COP0 represents system registers, exceptions and interrupt state. COP1 uses helpers for PS2-specific floating-point and accumulator behavior. COP2 handles VU0 macro instructions in the EE stream. VU0 and VU1 microprograms use paired instruction words, VIF uploads and overlays. Verify program activation against actual uploads and calls.

## Runtime and hardware

The ELF loader maps the load segment into EE RAM and zeroes the remaining region. The HAL routes MMIO by device. BIOS HLE covers threads, semaphores, interrupts and alarms. SIF/RPC connects EE and IOP. Use disc modules and the IOP reboot image as interface references. CDVD supports both ISO9660 paths and sector reads. Windows saves map into a local save directory.

DMAC processes channels and chained tags. VIF feeds the vector units and GIF forwards packets to the GS model. D3D11 is the first planned Windows renderer. Verify GS memory, pixel formats, textures, blending and depth tests with reference scenes. Disc-specific audio and SPU2 are integrated through RPC and DMA, with XAudio2 planned for output. Input feeds action states to PAD HLE. Verify PAL VBlank, timers and audio timing independently.

## Windows input and prompts

Map mouse, keyboard and controllers to shared actions. Use relative mouse movement for camera and aim. Display the bound key or active controller layout in menus, HUD and tutorials. Provide Xbox, PlayStation and neutral layouts, automatic switching and manual override when device detection reports a different model. Use thresholds for deliberate axis movement and verify connection, disconnection, reconnection, remapping and switching during play.

## Launcher and Skynet HUD

The planned launcher uses matte graphite, brushed metal, amber indicators, clear focus cues and a T-800 Endo motif. The primary action changes from Install to Play after verifying the installation. Settings cover graphics, audio, controls, language and mods. Support mouse, keyboard and controllers, scalable text, and windowed and full-screen operation. The local Windows icon uses the supplied T-800 design where available.

The preview loops the supplied FLAC at 30% initial volume with a separate saved slider and a manual play button when autoplay is blocked. The native launcher is intended to pause music when the game starts and resume after exit or failed launch while the launcher is open. The preview simulates those events.

The supplied Skynet video is a silent ten-second H.264 loop at 1536 × 720 and 30 FPS. The wide hero preserves aspect ratio, the title and the Endo motif. It uses a still image when animation is disabled or playback fails. The dark command bar below the video keeps controls independent of the loop. The settings view uses a smaller header and the launcher stacks controls on narrow windows. Local artwork and media are optional in the public preview.

## Installation

The launcher accepts the user's PAL ISO and a writable destination, including another drive. Show the path and validate write access and free space. Read the ISO once and install resources and disc metadata. Map sector reads to installed data so the game can start without the original ISO. Verify installation into a path containing spaces and non-ASCII characters on another drive and test after moving the original disc image. Saves and personal settings belong in the Windows user profile.

## In-game pause and settings

Esc and the active controller menu button open the PC pause menu during play. Pause single-player simulation and offer Resume, Settings and Main Menu. Support mouse, keyboard and Xbox and PlayStation controllers with active-device prompts. Use the same profile as the launcher for display, audio, input, language, texture packs and mods. Apply immediate changes on confirmation and label restart or reload requirements. Provide a way to confirm or revert a display-mode change.

Use the launcher’s graphite, metal, amber and red visual style over a dimmed game frame. Verify opening and closing during gameplay, pausing and resuming simulation, changing audio and graphics and persisting settings after restart.

## Language and saves

Offer German, English, French, Italian and Spanish before launch and in settings. Persist the choice and pass it to the game. Validate menus, HUD, mission objectives and subtitles for every PAL language. Voice and video follow the choice where distinct disc resources exist. Verify saved language settings and localized save errors.

Save, load and delete in a local Windows directory. Use PC terminology for saves, free space and actual read or write errors. Remove memory-card insertion, slot and formatting prompts from the PC UI. Verify the full save lifecycle, empty lists and messages across PAL languages.

## PS2Recomp baseline

The vendored GPLv3 [PS2Recomp](https://github.com/ran-j/PS2Recomp) includes the analyzer, R5900 decoder, C++ generator and runtime. Direct JAL targets help recover missing symbols. Verify indirect calls and jump tables separately. Reproducible builds require pinned CMake dependencies. Compatibility depends on symbol-free function discovery, MMI and COP coverage, DVP overlays and IOP support.

## Acceptance criteria

| Milestone | Expected result |
| --- | --- |
| 1 · Recompilation | Reproducible extraction and ELF analysis, versioned lifter setup, documented EE and VU coverage and generated C++ building with CMake/Ninja. Resolve unhandled instructions and branch targets with guest addresses and supporting evidence. |
| 2 · Bootstrap | A native x64 executable loads game data, executes startup and reaches GS/VU initialization. Verify memory, syscalls, threads and disc access against traces. |
| 3 · Rendering and input | Verify logos, original menu and playable sections with GS/VU graphics and SPU2 audio, PAL timing, five languages and Windows saves without memory-card prompts. Test supported input devices and device-specific prompts in the launcher, menus and gameplay. |

Keep recompiler configuration in `tools/`, generated code in `generated/` and device/service implementations in `runtime/`.

See the [renderer design](renderer.en.md) and [graphics roadmap](roadmap-graphics-performance.md) for the shared GS/GIF/VU pipeline and D3D11 and Vulkan plans.
