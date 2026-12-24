# Milestone 3 progress

[Deutsch](meilenstein-3-fortschritt.md) · **English**

**2026-12-24 — Estimated 70.0% complete**

These frames were exported from the native Windows x64 PAL build using local SLES-50922 game files. They show checkpoints from multiple diagnostic runs. Earlier entries below preserve their historical state.

## December 24, 2026 — Test Build 10: movement and camera transitions (estimated 70.0%)

With the Test Build 9 executable, the player confirmed two training dialogues, moved with the analog stick through an open door and continued into the next area and along a corridor. These are native framebuffer captures from that movement test. It stopped at 17,113,506 dispatches from missing guest-function entries; all nine menu transitions were confirmed, and the original save SHA-256 remained unchanged.

| Third-person view | Next training area |
| --- | --- |
| ![Third-person training scene](screenshots/2026-12-24-training-third-person.png) | ![Next training area reached](screenshots/2026-12-24-training-next-room.png) |

![Training corridor](screenshots/2026-12-24-training-corridor.png)

Test Build 10 restores 18 diagnosed guest-function entry points using existing PAL-generated instruction bodies. It compiled and passed a 700,000-dispatch startup smoke test. The gameplay replay, previous failure point and full mission completion are unverified at publication. This is a technical preview, not a fully playable release. Shadows, lighting, further missions, audio playback and performance remain open.

[Download Test Build 10 (Windows x64 PAL technical preview)](../../releases/tag/v0.0.1-test.10).

## December 24, 2026 — Test Build 9: graphics breakthrough (estimated 63.5%)

| Before — earlier local diagnostic | After — Test Build 9 |
| --- | --- |
| ![Corrupted textures before packet-boundary release](screenshots/2026-12-23-training-before-eop.png) | ![Corrected training textures and HUD](screenshots/2026-12-24-test9-training.png) |

Masked GIF DMA groups previously overwrote many texture generations at the first unmask. The new isolated build releases valid GIF packets individually at end-of-packet boundaries. Character faces and clothing, room surfaces, HUD and readable training dialogue are now visible. The 12-million-dispatch training run completed without crashing, with nine confirmed UI transitions; the original save SHA-256 remained unchanged. In the observed texture buffers, the count of unused generations overwritten in the same dispatch dropped to zero. The 178 existing graphics regression checks and seven new packet fixtures passed. This is a significant rendering milestone, **not** proof of full fidelity or playable gameplay. Movement, audible output, additional scenes and performance remain unverified.

[Download Test Build 9 (Windows x64 PAL technical preview)](../../releases/tag/v0.0.1-test.9).

## December 22, 2026 — the training scene renders

![Main menu with Training selected](screenshots/2026-12-22-main-menu.png)

![Basic Combat Training loading screen](screenshots/2026-12-22-bct-loading.png)

| Character and room at 6,450,000 dispatches | Later frame at 8,550,000 dispatches |
| --- | --- |
| ![Early training scene](screenshots/2026-12-22-training-character.png) | ![Later training scene](screenshots/2026-12-22-training-later.png) |

The local diagnostic run entered Basic Combat Training at 3.2 million dispatches. A recognizable player model and parts of the room appeared after the loading transition. Severe geometry, texture, color and HUD defects remain. The run stopped at 8,567,788 dispatches due to an unregistered guest function entry; a targeted fix is under test. Character control and stable playability are not established. All images are unaltered native framebuffer captures, not part of the public test build available at that checkpoint.

The original save hash was unchanged. The runtime transferred 3,807 PCM blocks in this run; audible output remains unverified. Targeted VU0 clipping checks passed 14/14. The percentage is an engineering estimate rather than a checklist tally.

## Earlier checkpoints (December 13, 2026)

| Atari intro | Paradigm intro |
| --- | --- |
| ![Atari logo in the PAL intro](screenshots/atari-intro.png) | ![Orange Paradigm logo animation](screenshots/paradigm-intro.png) |

| Title screen | Original game selection |
| --- | --- |
| ![Title screen with Press Start Button](screenshots/title-screen.png) | ![Select Game with New Game highlighted and Load Game below](screenshots/select-game.png) |

The game read Start, displayed **SELECT GAME** and read Cross on **NEW GAME**. A follow-up run reached the original **SAVE NAME** screen with the suggested name **T1** and **DONE** highlighted. The guest read Cross while **DONE** was highlighted. Save creation, playable mission entry, audible Windows audio and full graphics and input verification remain open.

![Save Name screen with T1 and DONE highlighted](screenshots/save-name.png)

After DONE, the original game reports that it found no game data in the fresh test profile and asks the player to press Cross to continue.

![Original no-save-data prompt after DONE](screenshots/no-save-data.png)

The VIF1 runtime now handles signed and unsigned unmasked V4-8 data. The updated Windows build showed the 640×512 PAL intro at 1,000,000 dispatches and returned to the title screen at 1,600,000 in the same run. Continuous playback and mission entry are still being verified.

![PAL intro frame from the V4-8 build](screenshots/v4-8-pal-intro.png)

The native VIF1 runtime now handles V2-32 and MSCNT. The 3.5-million-dispatch run showed the original save-slot screen after the saving prompt. A synthetic test also passed for creating, reopening, reading and deleting a file through the native save backend. At that checkpoint, saving and mission entry were still unverified.

![Original PAL save-slot screen](screenshots/pal-save-slots.png)

The PAL trace reached a previously unsupported MCSERV open call. The native runtime now routes directory creation, file open, read, write, close and delete through the Windows save backend. Packet-level tests cover a complete file lifecycle with a synthetic payload. Full PAL save and reload from the original menu are being tested with isolated profiles.

The original PAL menu wrote a 6,672-byte save and four companion files in an isolated Windows profile. The native runtime confirmed the write length and close. At that checkpoint, reloading the save in a separate process and entering a mission were still open.

## Windows PAL save and reload (2026-12-13)

In isolated Windows tests, **LOAD GAME** read the full 6,672-byte PAL save and showed **LOAD COMPLETED**. Continuing opened the original load-slot menu. **NEW GAME** then saved **T1** in the first empty slot and showed **SAVE COMPLETED**. The next menu now displays **TRAINING**. Entering a playable training scene and in-game controls remain unverified. Audible Windows playback is still unverified.

The native directory-listing regression checks names, sizes, wildcard filtering and continuation across multiple result pages. The Windows build and file-I/O regression passed. These checks do not establish that the game is playable. The [Windows x64 diagnostic pre-release (test build 6)](../../releases/tag/v0.0.1-test.6) includes this menu checkpoint.

## 16:9 feasibility study (2026-12-24)

See the [isolated PAL widescreen proof of concept and screenshots](widescreen-study.md). This is separate from the current milestone and not part of Test Build 10.
