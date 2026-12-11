# Milestone 3 progress

[Deutsch](meilenstein-3-fortschritt.md) · **English**

**2026-12-11 · About 30% complete**

These frames were exported from the native Windows x64 PAL build using local SLES-50922 game files. They show checkpoints from multiple diagnostic runs.

| Atari intro | Paradigm intro |
| --- | --- |
| ![Atari logo in the PAL intro](screenshots/atari-intro.png) | ![Orange Paradigm logo animation](screenshots/paradigm-intro.png) |

| Title screen | Original game selection |
| --- | --- |
| ![Title screen with Press Start Button](screenshots/title-screen.png) | ![Select Game with New Game highlighted and Load Game below](screenshots/select-game.png) |

The game read the injected Start input and displayed **SELECT GAME**. A later run also sampled Cross while **NEW GAME** was highlighted. The 2.4-million-dispatch checkpoint after that input was black. Playable mission entry, audible Windows audio, and full graphics and input verification remain open.
