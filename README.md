# Digimon Rumble Arena for 3DS

> **Version 0.4.** Tested on a New 3DS.

The PlayStation game, recompiled to run directly on the New 3DS. It is not an emulator. No recompilation or decompilation of this game was found, so the recompiler and the PlayStation runtime were written for this port.

![cover](images/cover.png)

## Support

Donations are very much appreciated, but never required: ☕ [ko-fi.com/mercuryuwu](https://ko-fi.com/mercuryuwu)

## Download

- [Download 0.4 (.zip)](downloads/DigimonRumbleArena-3DS-v0.4.zip): `.cia` for FBI and `.3dsx` for the Homebrew Launcher.

**No game data is included.** You need your own copy: Digimon Rumble Arena (USA, SLUS-01404), the `.bin` file, md5 `8fcbdeb16de13f9644dec6c17a94cd3f`. The `.cue` is not needed.

## Install

Your New 3DS, New 3DS XL or New 2DS XL needs custom firmware (Luma3DS).
1. Unzip the download.
2. Put your disc image (any file name) in `/3ds/DigimonRumbleArena/` on the SD card.
3. Install `DigimonRumbleArena.cia` with FBI, or start `DigimonRumbleArena.3dsx` from the Homebrew Launcher.

## New in 0.4

- More of the 3DS's cores help with drawing, against small frame drops in battles.
- Since 0.3: digivolving takes about 1.6 seconds instead of 6.3.

## Controls

| 3DS | Game |
|---|---|
| D-Pad or Circle Pad | D-Pad |
| B / A / Y / X | Cross / Circle / Square / Triangle |
| L / R / ZL / ZR | L1 / R1 / L2 / R2 |
| START / SELECT | the same |
| SELECT + R | Wide picture on or off |

Bottom screen: pick a slot, then Save or Load.

## Report a bug

Open a [bug report](../../issues/new?template=bug_report.yml) with your 3DS model, the app version, `/3ds/DigimonRumbleArena/log.txt` and a photo of the screen.

## Build it yourself

See [source/BUILD.txt](source/BUILD.txt). It needs your own disc image. Code made from it is not in this repository.

## More 3DS ports

- [Beetle Adventure Racing! (N64)](https://github.com/MercuryUwU/beetle-adventure-racing-3ds)
- [Ogre Battle 64: Person of Lordly Caliber (N64)](https://github.com/MercuryUwU/ogre-battle-64-3ds)
- [Quest 64 (N64)](https://github.com/MercuryUwU/quest-64-3ds)
- [Blast Corps (N64)](https://github.com/MercuryUwU/blast-corps-3ds)
- [Hybrid Heaven (N64)](https://github.com/MercuryUwU/hybrid-heaven-3ds)
- [Chase H.Q. II (Genesis)](https://github.com/MercuryUwU/chase-hq-2-3ds)
- [007 The World Is Not Enough (N64)](https://github.com/MercuryUwU/007-the-world-is-not-enough-3ds)
- [1080 Snowboarding (N64)](https://github.com/MercuryUwU/1080-snowboarding-3ds)
- [Super Robot Taisen 64 (N64)](https://github.com/MercuryUwU/super-robot-taisen-64-3ds)
- [Final Fantasy (NES)](https://github.com/MercuryUwU/final-fantasy-3ds)
- [Sonic The Hedgehog (Genesis)](https://github.com/MercuryUwU/sonic-the-hedgehog-3ds)
- [Sonic The Hedgehog 2 (Genesis)](https://github.com/MercuryUwU/sonic-the-hedgehog-2-3ds)
- [Metroid Zero Mission (GBA)](https://github.com/MercuryUwU/metroid-zero-mission-3ds)
- [Metroid Fusion (GBA)](https://github.com/MercuryUwU/metroid-fusion-3ds)
- **Digimon Rumble Arena (PS1)** ⬅ this repo

## Credits and licenses

- 3DS port and testing: [MercuryUwU](https://github.com/MercuryUwU)
- Sound interpolation table from RecompOne (MIT)
- Text glyphs from [GNU Unifont](https://unifoundry.com/unifont/) (SIL OFL 1.1)
- [devkitPro](https://github.com/devkitPro), libctru and citro2d
- Icon and banner: original artwork made for this project

No license has been chosen for the port code yet. Other licenses are in [licenses](licenses).

Digimon Rumble Arena is a trademark of its owners. This is a free fan project, not made, approved or supported by the game's publishers. Please don't ask for ROMs or share them.
