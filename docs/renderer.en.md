# Renderer design

[Deutsch](renderer.md) · **English**

**Status:** Planned. Native startup has produced visible PAL frames. The shared renderer interface and D3D11 and Vulkan acceptance checks are pending.

## Shared interface

The runtime processes GS registers, GIF packets and VU geometry. It manages textures, VRAM and framebuffers, including pixel formats, and describes depth tests, alpha tests, blending and other render states independently of the graphics API. Texture replacement and graphics mods use shared resource management. Shader semantics and tests are shared.

The backend receives render state, uploads, drawing and copying operations and presentation data. D3D11 and Vulkan manage their own devices, resources, shaders and swapchains. Display modes and scaling use shared settings and device-specific validation. Keeping Windows and D3D11 types inside the backend supports later Linux and Steam Deck work.

## Timing and settings

EE execution, DMA, interrupts, VU/GS, PAL timers, VBlank, audio and MPEG run independently of the presentation cap. The presentation layer can display completed frames on its own schedule. Telemetry counts presentations, new render frames and simulation steps separately.

Read graphics settings from the Windows user profile. Report device capabilities and restart requirements in the UI. Save a newly selected configuration as working only after successful device initialization. Report Vulkan initialization failures and fall back to D3D11 where available. Offer Vulkan once it is implemented and verified.

See the [graphics and performance roadmap](roadmap-graphics-performance.md) for frame rates, resolutions and acceptance requirements.
