# Credits

*SpongeBob SquarePants: SuperSponge* was developed by Climax and published by
THQ. SpongeBob SquarePants belongs to Nickelodeon.

`patches/wii-port.patch` quotes lines of the original game source. The licenses
here do not cover those lines or the game.

## Libraries and tools

| What | Used for | License |
| --- | --- | --- |
| [devkitPPC](https://devkitpro.org) | Compiler | GPL (the toolchain itself) |
| [libogc](https://github.com/devkitPro/libogc), with wiiuse | Video, audio, input | See the license files in the libogc repository |
| [libfat](https://github.com/devkitPro/libfat) | SD card access | See the license file in the libfat repository |
| [Pillow](https://python-pillow.org) and [NumPy](https://numpy.org) | `tools/make_screens.py` | MIT-CMU and BSD-3-Clause |

## Code taken from elsewhere

- `source/wii_pal/wii_mdec.cpp` uses the AC code table values, quantizer matrix
  and code lengths from FFmpeg's `libavcodec/mpeg12data.c`, licensed under the
  [LGPL 2.1 or later](https://www.gnu.org/licenses/old-licenses/lgpl-2.1.html).

## Format references

- nocash PlayStation specifications (GPU, SPU ADPCM, MDEC, CD-XA)
- FastTracker 2 XM file format documentation

## Art

- "Wii Remote icons" pack, CC0 1.0 Universal (`tools/icons/`, and scaled down in
  `source/wii_pal/wii_button_art.h`).
