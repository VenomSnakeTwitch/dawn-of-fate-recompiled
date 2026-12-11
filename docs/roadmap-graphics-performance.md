# Game compatibility, graphics and performance roadmap

[Deutsch](roadmap-grafik-performance.md) · **English**

These are planned requirements. See the [milestone status](milestone-3-progress.md) for verified results.

## 1. Development priority

Prioritize correct, complete and stable native execution of the Windows x64 PAL build (SLES-50922). Verify all boot logos and intros, the original main menu and its controls, audio, mission startup and stable controllable gameplay. Optimize performance after compatibility is established. Preserve working runtime components and completed milestone results.

## 2. Frame rate and performance

Target stable 30 FPS presentation for the first playable build. The long-term target is stable native gameplay at 60 FPS or higher at 1920 × 1080. Offer limits of 30, 50, 60, 75, 90, 120, 144, 165 and 240 FPS, plus unlimited and higher rates where they work correctly.

Separate presentation from original PS2 timing early. Changing the cap must preserve gameplay logic, character movement, enemy AI, physics and collisions, animations, camera movement, weapons, mission scripts, cutscenes, MPEG playback, audio and music, DMA, interrupts, VU/GS synchronization, VBlank, PAL field changes and in-game timers. Preserve the original PAL timing until higher simulation rates are validated. Measure newly rendered game frames independently from repeated presentations.

## 3. Shared renderer architecture

Define an API-independent interface shared by Direct3D 11 and Vulkan. Prioritize Direct3D 11 in Milestone 3. Prepare the interface so Vulkan can be integrated without major changes to the GS runtime, recompiled game code or other core components.

Keep GS register handling, GIF packet processing, VU geometry, textures, graphics memory, framebuffers, pixel formats, depth and alpha tests, alpha blending, shader semantics, render states, presentation and scaling, texture replacement and graphics mods independent of the selected API. Both backends should consume the same data and produce equivalent output, with shared runtime logic.

## 4. Direct3D 11

Build Direct3D 11 as the primary Windows renderer. Cover logos, intros, the original main menu, 2D and 3D gameplay, textures, lighting, shadows, transparency, particles, post-processing, HUD and UI, HD texture packs, graphics mods and higher internal rendering resolutions. Optimize after full compatibility is verified.

## 5. Vulkan

Start Vulkan after Direct3D 11 is stable. Implement it as an independent native backend with equivalent features and game compatibility. Account for a future Linux and Steam Deck port in the design. A complete Linux port is outside the current development priority.

## 6. Graphics settings

Expose renderer selection (Automatic, Direct3D 11 or Vulkan), output resolution, internal resolution and scaling, windowed, borderless and full-screen modes, refresh rate, frame-rate cap, VSync, texture and anisotropic filtering, compatible anti-aliasing, aspect ratio, HD texture packs, graphics mods and an optional FPS counter.

Support 1280 × 720, 1920 × 1080, 2560 × 1440 and 3840 × 2160. Detect additional display and device modes automatically. Users should be able to change resolution, FPS, renderer and texture packs from the UI after the build.

## 7. Renderer switching and recovery

Save the renderer selection in the Windows user profile. The settings UI should allow switching between Direct3D 11 and Vulkan and clearly identify when a restart is required. Detect supported graphics APIs, the device and required driver capabilities. Report unsupported configurations clearly, fall back to Direct3D 11 when Vulkan initialization fails and Direct3D 11 is available, and restore the last working settings after startup failure. Offer Vulkan as a usable option once it is implemented and tested.

## 8. Reference hardware

Use the AMD Ryzen 5 4600H, NVIDIA GeForce GTX 1650 and 40 GB RAM at 1920 × 1080 for initial tests. The initial target is stable 30 FPS and the long-term target is stable 60 FPS. PCSX2 displays 60 FPS for the original game on this machine. Use that result as a reference and measure the native build separately. Support compatible AMD, NVIDIA and Intel graphics devices.

## 9. Performance tests and diagnostics

Measure average, minimum and 1% low FPS, frame times, CPU and GPU utilization, RAM and VRAM use, shader compilation and render times, frame pacing, audio synchronization and video synchronization. Compare Direct3D 11 and Vulkan in identical scenes at matching resolutions and settings. Assess stability, visual correctness and pacing alongside average FPS.

## 10. Existing project requirements

Preserve native Windows x64 execution and static recompilation with no external emulator dependency. Read the original PAL ISO without modifying it. Provide Windows saves without memory-card prompts, mouse and keyboard, Xbox and PlayStation controller support, dynamic prompts and all five PAL languages. Provide a native launcher, selectable installation directory, HD texture packs, mod management and persistent user settings. Prepare for future Recomp Launcher integration and open-source publication on GitHub with the applicable licenses and original game data accounted for.

## 11. Documentation and verification

Record requirements in the README, architecture, milestone documentation, roadmap, acceptance checklists, project log, renderer documentation and test and performance reports. Document results, bugs, causes, fixes and reproducible tests. Run Windows x64 builds and regression checks after relevant changes. Distinguish planned, implemented, tested in isolation and verified in the original game. Update milestone estimates using verified results.

## 12. Development order

1. Resolve the MPEG/IPU blocker.
2. Complete the boot sequence.
3. Reach the original main menu.
4. Verify full main-menu interaction.
5. Complete audio output.
6. Reach working gameplay.
7. Stabilize native execution with a 30 FPS presentation target.
8. Complete Direct3D 11.
9. Prepare and verify game logic and presentation at stable 60 FPS.
10. Implement Vulkan.
11. Verify both renderers for visual accuracy and performance.
12. Complete advanced graphics settings and higher frame rates.
13. Run final compatibility and regression checks.

Prepare the shared interface early and develop the backends in sequence. Continue from the latest verified project state and preserve the original game functionality. The long-term goal is a complete native PC port with selectable graphics backends and at least 60 FPS of actual gameplay where hardware and verified timing behavior support it.
