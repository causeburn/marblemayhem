# Marble Mayhem

A retro pixel-art marble-merging game for the **Shanling Q2** running [Q2 Pod](https://github.com/DiamondBond/q2-pod).

Drop marbles into the jar. Two of the same kind merge into the next size up, all the way to the Sunset. Chain merges together for bigger scores, shake the jar when things get stuck, and don't let the jar overflow past the red line.

<p align="center">
  <img src="docs/screenshots/title.png" alt="Title screen: the Marble Mayhem logo over a starburst, with pixel marbles of every size around it" width="49%">
  <img src="docs/screenshots/game.png" alt="Playing: the jar of marbles, with score, best, chain and shakes on the left and the next marble at the top right" width="49%">
</p>
<p align="center">
  <img src="docs/screenshots/game-over.png" alt="Game over with the top 5 scores" width="32%">
  <img src="docs/screenshots/paused.png" alt="The game paused" width="32%">
</p>

## Install

1. Download **[marblemayhem.zip](https://github.com/causeburn/marblemayhem/releases/latest/download/marblemayhem.zip)** from the latest release and unzip it.
2. Inside is a folder named `.marblemayhem`. The dot makes it hidden: on a Mac press **Cmd+Shift+.** in Finder, and on Windows turn on **View → Hidden items**.
3. Plug the Q2 into your computer and copy the `.marblemayhem` folder to the root of the microSD card. To update, copy it over the old one. Your scores are kept.

   Had v0.9 or earlier? Those used a folder named `.marbles`. To keep your scores, copy `.marbles/userdata` into `.marblemayhem/`, then delete `.marbles`.
4. Eject, unplug, and open **Library → Games → Marble Mayhem**.

## Controls

| Control | Action |
| --- | --- |
| Wheel | Move the dropper left and right |
| Prev / Next (side buttons) on the start screen | Choose SOUND ON, MUSIC OFF or SOUND OFF |
| Centre | Drop the marble, start a game, or resume |
| Play/Pause | Shake the jar, when you have a Shake |
| Tap Return | Pause (on the game over screen: back to the title) |
| Hold Return | Quit |

## How to play

- **Merge:** two marbles of the same kind that touch become the next size up. The sizes go from Jellyfish up to Sunset (see the table below).
- **Chains:** merges within half a second of each other build a multiplier, x2, x3 and up to x9.
- **Sunsets:** when two Sunsets touch, they vanish in a flash of light and a rainbow, for 1,000 points times the chain.
- **Shakes:** you earn your first Shake at 4,000 points, then at 10,000, 18,000 and so on. You can store up to 3.
- **Aim:** a ghost marble shows where your drop will land, and the aim line turns green when it's lined up with a matching marble.
- **Danger:** the red line glows and the jar trembles when the pile gets close. A marble resting above the line for half a second ends the game.
- **Scores:** your top 5 are kept on the card in `.marblemayhem/userdata/scores`.

The sky has its own life too: random twinkles and shooting stars, never more than two every 30 seconds.

### Sound

A chill chiptune loop plays quietly in the background, every marble you drop makes a soft tick, and chains of x2 and up play a little rising jingle that climbs higher with each step. The music fades out while the game is paused. On the start screen, press the Prev and Next side buttons to pick **SOUND ON** (music and effects), **MUSIC OFF** (effects only) or **SOUND OFF**. Your choice is saved in `.marblemayhem/userdata/settings`. Marble Mayhem takes over the Q2's sound while it runs, so any song you were playing stops when the game starts (Q2 Pod's `audio=1`). The Q2's volume and its Mono Audio and Swap L/R settings apply as usual, through headphones, Bluetooth or a USB DAC.

## The marbles

| Size | 1 | 2 | 3 | 4 | 5 | 6 | 7 | 8 | 9 | 10 | 11 |
| --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- |
| Marble | Jellyfish | Lemon | Fire Fighter | Blue Tang | Troll | Koi | Mermaid | Neptune | Earth | Galaxy | Sunset |
| Points for making it | | 30 | 60 | 100 | 150 | 210 | 280 | 360 | 450 | 550 | 660 |

Only the five smallest are ever dropped.

## Building

You need python3 with [Pillow](https://pypi.org/project/pillow/) and [NumPy](https://numpy.org/), `clang` and `ld.lld`. The game links against the Q2's own glibc and alsa-lib for its sound, so the first build runs `tools/q2libs.sh`, which takes them from a pinned [Q2 Pod](https://github.com/DiamondBond/q2-pod) release (needs `curl`, `tar` and `unsquashfs` from squashfs-tools) and keeps them in `~/.cache/q2/libs`.

```sh
./build.sh            # writes dist/marblemayhem.zip
tools/preview.sh      # plays a scripted game on your computer and saves PNG frames to build/preview/
tools/selftest.sh     # runs the device build under qemu-mipsel with the Q2's libraries
```

`tools/preview.sh` also writes `*_q2.png` copies of each frame, masked to the Q2 screen's rounded corners. `tools/selftest.sh` writes the game's mixed sound to `build/selftest_mix.raw` (44100 Hz stereo, 16-bit) and checks that it plays through alsa-lib.

### How it fits together

- `src/marbles.c` is the whole game in one file: physics, merging, scoring, drawing, and the device layer. On the Q2 it draws straight to `/dev/fb0` (a 375×320 landscape view, stored turned clockwise on the 320×375 panel) and reads input from Q2 Pod as text datagrams on `/tmp/q2-marblemayhem.input.sock`. Built with `-DHOST`, it plays a scripted game and writes frames instead.
- `tools/gen_assets.py` bakes all the art (background, logo, title screen, marbles, font) into `build/assets.bin`, which is embedded in the binary. The drawing code is in `tools/mockup_art.py`.
- `tools/gen_sounds.py` bakes the sound into `build/sounds.bin`, also embedded: the music loop rendered by `tools/music.py`, the drop sound from `sounds/marble_drop.wav`, and the combo jingles it makes itself. The game mixes them on its own audio thread.
- `q2app` is the Q2 Pod manifest. `audio=1` hands the game the Q2's sound output and the Play/Pause key for the Shake.

## Credits

The music is a chiptune built from Causeburn's own sung and beatboxed tune, and the drop sound is Causeburn's recording. The device layer is adapted from DiamondBond's [Buddy](https://github.com/DiamondBond/q2-fidget) card game (MIT). The fonts are Bungee and Press Start 2P (SIL OFL). See [THIRD_PARTY.md](THIRD_PARTY.md). The gameplay is inspired by Suika-style merge games such as Cosmic Collapse.
