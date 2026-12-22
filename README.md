# SuperSponge for Wii

The 2001 PlayStation game *SpongeBob SquarePants: SuperSponge*, running
natively on a Wii. It uses libogc directly, with no emulator involved.

It's an unofficial fan project, not connected to Nickelodeon, THQ, Climax or
Nintendo, and it's still a beta. It plays well on a real Wii,
though there's some stuff on Dolphin that needs fixing, such as sprite glitches.

**No game files are included.** You bring your own copy of the SBSPSS source
tree, and this repository adds the Wii side: the new code, a patch for the
original files and a few small tools.

## What you need

- Your own copy of the SBSPSS source tree, including its data folders (the patch is made
  against commit 585d9af). The port does not yet read a retail PlayStation
  disc.
- Windows, to run the original data tools.
- devkitPro with the `wii-dev` group.
- Python 3 with Pillow and NumPy, for the notice screens.
- A Wii with the Homebrew Channel and an SD card.

## Building

1. Copy `source`, `include`, `Utils`, `tools`, `Makefile.wii` and the two
   `.bat` files from this repository into your source tree.
2. In the source tree, apply the changes:
   `git apply --unidiff-zero --ignore-whitespace <path to>/wii-port.patch`
3. Build the compressor with `Utils/lznp/build_lznp.bat` (needs MinGW-w64 g++).
4. Build the game data with `build_data_wii.bat`.
5. Run `build_wii.bat`, or `make -f Makefile.wii` in the devkitPro shell.
6. Pack the speech clips with `Utils/wii_speech/pack_speech.cpp` (usage is at
   the top of the file).
7. Draw the notice screens:
   `python3 tools/make_screens.py out/USA sd/supersponge`

## SD card layout

    apps/supersponge/boot.dol        (supersponge.dol, renamed)
    apps/supersponge/meta.xml        (in this repository)
    supersponge/BIGLUMP.BIN
    supersponge/SPEECH.BIN
    supersponge/thq.str
    supersponge/climax.str
    supersponge/intro.str
    supersponge/notice.img
    supersponge/quit_no.img
    supersponge/quit_yes.img

The `apps` and `supersponge` folders here have placeholder text files showing
where each file goes.

Saves go in `supersponge/saves/`.

## Controls

| Action | Wii Remote (sideways) | GameCube pad |
| --- | --- | --- |
| Move | D-pad | Stick or D-pad |
| Confirm, jump | 2 | A |
| PlayStation Square | 1 | B |
| PlayStation Circle | B | Y |
| PlayStation Triangle | A | X |
| Start | + | Start |
| Quit (asks first) | HOME or console RESET | console RESET |

A Classic Controller plugged into the Wii Remote also works.

## License

The code written for this port is under the MIT license (`LICENSE`), except
`source/wii_pal/wii_mdec.cpp`, which is LGPL 2.1 or later because it uses tables
from FFmpeg. Neither license covers the original game or the original lines
quoted in the patch. The Wii Remote icons are CC0.

Libraries and references are listed in [CREDITS.md](CREDITS.md).
