<p align="center"><img src="logo.png" alt="SpongeBob SquarePants: SuperSponge" width="512"></p>

# SuperSponge for Wii

A native Wii port of *SpongeBob SquarePants: SuperSponge* (PlayStation, 2001). Unofficial fan project, still in beta.

**No game files are included.** You need your own copy of the SBSPSS source tree with its data folders (commit 585d9af). Retail discs are not supported yet.

## You need

- Windows, for the data tools.
- devkitPro with the `wii-dev` group.
- Python 3 with Pillow and NumPy.
- A Wii with the Homebrew Channel and an SD card.

## Building

1. Copy `source`, `include`, `Utils`, `tools`, `Makefile.wii` and the two `.bat` files into your source tree.
2. In the source tree, run `git apply --unidiff-zero --ignore-whitespace <path to>/wii-port.patch`
3. Run `Utils/lznp/build_lznp.bat` (needs MinGW-w64 g++).
4. Run `build_data_wii.bat`.
5. Run `build_wii.bat`, or `make -f Makefile.wii` in the devkitPro shell.
6. Pack the speech clips with `Utils/wii_speech/pack_speech.cpp` (usage is at the top of the file).
7. Run `python3 tools/make_screens.py out/USA sd/supersponge`

## SD card

    apps/supersponge/boot.dol        (supersponge.dol, renamed)
    apps/supersponge/meta.xml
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

| Action | Wii Remote (sideways) | GameCube pad |
| --- | --- | --- |
| Move | D-pad | Stick or D-pad |
| Confirm, jump | 2 | A |
| Square | 1 | B |
| Circle | B | Y |
| Triangle | A | X |
| Start | + | Start |
| Quit | HOME or RESET | RESET |

A Classic Controller also works.

Credits: [CREDITS.md](CREDITS.md).

## AI disclosure

Most of the Wii port code was written with the help of Claude, an AI assistant. Some of the documentation and on-screen text was also drafted with AI help.
