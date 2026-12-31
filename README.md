<p align="center"><img src="logo.png" alt="SpongeBob SquarePants: SuperSponge" width="512"></p>

A native Wii port of *SpongeBob SquarePants: SuperSponge* (PlayStation, 2001). Unofficial fan project, still in beta.

**No game files are included.** You need your own copy of the SBSPSS source tree with its data folders (commit 585d9af). Retail discs are not supported yet.

## You need

- Windows.
- devkitPro with the `wii-dev` group.
- MSYS2 with the MinGW-w64 compiler.
- Git, and Python 3 with Pillow and NumPy.
- A Wii with the Homebrew Channel and an SD card.

## Building

From this repository's folder:

    python build_all.py <your source tree>

When it finishes, copy what is inside the `sd` folder of your source tree to the root of your SD card. If it says a movie file is missing, add it from your own copy of the game.

## SD card

    apps/supersponge/boot.dol        (supersponge.dol, renamed)
    apps/supersponge/meta.xml
    apps/supersponge/icon.png
    supersponge/BIGLUMP.BIN
    supersponge/SPEECH.BIN
    supersponge/thq.str
    supersponge/climax.str
    supersponge/intro.str
    supersponge/notice.img
    supersponge/quit_no.img
    supersponge/quit_yes.img

Saves go in `supersponge/saves/`.

## Controls

| Action | Wii Remote (sideways) | Classic or Wii U Pro Controller | GameCube controller |
| --- | --- | --- | --- |
| Move | D-pad | D-pad or left stick | D-pad or stick |
| Look up and down | D-pad | Right stick | C-stick |
| Confirm, jump | 2 | a | A |
| Square | 1 | b | B |
| Circle | B | y | Y |
| Triangle | A | x | X |
| Start | + | + | Start |
| Quit | HOME or RESET | HOME or RESET | RESET |

The Classic Controller Pro works the same as the Classic Controller. All four
Wii Remote slots and all four GameCube ports control the same player.

Credits: [CREDITS.md](CREDITS.md).

## AI disclosure

Most of the Wii port code was written with the help of Claude, an AI assistant. Some of the documentation and on-screen text was also drafted with AI help.
