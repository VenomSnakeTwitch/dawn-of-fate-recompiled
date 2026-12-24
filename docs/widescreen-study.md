# Native 16:9 camera feasibility study (2026-12-24)

**Status: isolated proof of concept, not a released feature.** Tested on Windows x64 with the European PAL disc (SLES-50922). This study is a retained technical basis for a future widescreen implementation, separate from the current graphics and gameplay milestone and from Test Build 10.

## Approach

Changing just the host output rectangle to 1280 × 720 leaves the original 4:3 camera unchanged. Stretching that image distorts the scene. The tested approach instead widens the original *perspective camera's horizontal bounds* while preserving the original optical center, vertical bounds, near/far planes and the orthographic path.

- PAL camera setup: original guest address `0x355190`; verified insertion points `0x355298` and `0x355448` after the original horizontal bounds are prepared.
- Camera horizontal bounds: offsets `+0x5D4` (left) and `+0x5D8` (right); vertical bounds `+0x5DC` and `+0x5E0` remain unchanged.
- Original perspective builder at `0x3736F0` uses horizontal coefficient `2 × near / (right - left)`. Ensure the original visibility/frustum path (identified at `0x35E570`) sees the same widened bounds. Leave the orthographic builder at `0x373660` unchanged.
- For a baseline 4:3 camera and a 16:9 target, multiply the horizontal half-width by `(16/9)/(4/3) = 4/3`, around the original midpoint. Recompute from the original bounds each setup, never repeatedly from already widened values.

Independent pseudocode for the transformation:

```text
factor = targetAspect / originalAspect
mid = left + (right - left) / 2
half = (right - left) / 2 * factor
newLeft = mid - half
newRight = mid + half
```

Reject invalid or non-finite bounds and factors. The local isolated experiment enables the change only with `DAWN_EXPERIMENT_WIDESCREEN=1`. Its working patch, helper, preparation script and validation fixture are retained locally under `build/dot-widescreen-camera-study-20261224/`. The disc-derived source, binaries, assets and saves are not committed here. These PAL addresses are findings, not a portable NTSC patch.

## Evidence

| Original 4:3 view on 1280 × 720 | Experimental wider camera on 1280 × 720 |
| --- | --- |
| ![Original 4:3, pillarboxed](screenshots/2026-12-24-widescreen-original-4x3.png) | ![Experimental 16:9, wider scene](screenshots/2026-12-24-widescreen-experiment-16x9.png) |

Both are actual native training-scene framebuffer captures presented by a separate GPU comparison harness at 1280 × 720. The baseline uses a centered 960 × 720 rectangle; the experimental projection uses the full 1280 × 720 rectangle. The wider capture was taken at dispatch 11,200,000 during the first training dialogue. Additional world geometry is visible to the sides before presentation, rather than merely stretching the same image. Both source framebuffers are 512 × 511; this is **not** internal 720p rendering yet. These screenshots are not continuous footage or evidence of complete gameplay.

- Exact lifted PAL projection fixture: 45 cases passed, X matrix coefficient 1.0 → 0.75; Y coefficient 1.33333 unchanged; depth and asymmetric center preserved.
- Live trace: measured horizontal camera bounds approximately −0.0767327/+0.0767327 → −0.10231/+0.10231, across 24 logged updates.
- Isolated build and 700,000-dispatch smoke test completed successfully; the original save was unchanged. The later training run was intentionally stopped after capturing the evidence to resume the main graphics work.

## Integration checklist for the final port

1. Reapply the opt-in camera transformation to the current validated PAL runtime; verify the insertion points against the actual rebuilt game.
2. Keep the 4:3 mode available and make 16:9 a selectable option. Keep projection and frustum synchronized and guard against cumulative widening.
3. Decouple internal rendering resolution from the output surface, test real 1280 × 720 and other supported resolutions, and preserve proportions.
4. Adapt HUD, dialogue, menus and other 2D layers separately: the prototype still stretches HUD/2D overlays. Preserve safe areas and avoid distortion.
5. Test actual gameplay, all levels, camera transitions, culling, effects, cutscenes, menus, performance and saving with both modes. Revalidate each disc revision before supporting it.

No change to the main release, existing saves or public test binaries is implied by this documentation.
