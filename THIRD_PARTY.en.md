# Third-party code and licenses

English · [简体中文](THIRD_PARTY.md)

Both editions include modified DOSBox code. The core source files permit use under the GNU GPL version 2 or later, without warranty. See [COPYING](COPYING) for version 2. These notices do not change the component licenses or grant additional permission to link or distribute the software.

## Emulator cores

- `nBOX.tns`: [DOSBox 0.74-3](https://deb.debian.org/debian/pool/main/d/dosbox/dosbox_0.74-3.orig.tar.gz), Copyright (C) 2002–2018 [The DOSBox Team](vendor/dosbox/AUTHORS). Contributors to the dynamic recompiler include crazyc, gulikoza, and M-HT.
- `nBOX-X.tns`: [DOSBox-X 2026.12.01](https://github.com/joncampbell123/dosbox-x/tree/9a9f97e98453ffc8fa5f270ad6a30b57c6f0a4fc), Copyright (C) 2002–2021 The DOSBox Team and 2011–2026 [The DOSBox-X Team](vendor/dosbox-x/AUTHORS). See also the [upstream credits](https://github.com/joncampbell123/dosbox-x/blob/9a9f97e98453ffc8fa5f270ad6a30b57c6f0a4fc/CREDITS.md). Under `vendor/dosbox-x/src/`, `dos/dev_con.h`, `dos/dos_programs.cpp`, `dos/drive_local.cpp`, and the input handling in `shell/shell_misc.cpp` use code from DOSBox 0.74-3.

`nBOX.tns` also includes:

- MAME’s SAA1099 emulation by Juergen Buchmueller and Manuel Abadia and SN76496 emulation by Nicola Salmoria. See the [BSD 3-Clause notice](licenses/MAME-BSD-3-Clause.txt).
- The DOSBox OPL2/OPL3 emulation library, Copyright (C) 2002–2010 The DOSBox Team, derived from Ken Silverman’s ADLIBEMU.C, Copyright (C) 1998–2001. See [LGPL 2.1 or later](licenses/LGPL-2.1.txt), [opl.cpp](vendor/dosbox/src/hardware/opl.cpp), and [opl.h](vendor/dosbox/src/hardware/opl.h).
- FreeDOS [code pages](vendor/dosbox/src/dos/dos_codepages.h) and [keyboard layouts](vendor/dosbox/src/dos/dos_keyboard_layout_data.h) by Henrique Peron (GPL 2 or later). The file headers credit CPIadd, UPX, and FreeDOS KC.

DOSBox-X uses Gary S. Brown’s [CRC32 table](vendor/dosbox-x/src/dos/crc32.h) (1986, unrestricted use). The source tree also contains headers for Google’s [GoogleTest](vendor/dosbox-x/include/gtest/gtest.h), Aaron Giles’s [CHD](vendor/dosbox-x/src/libs/libchdr/chd.h) (both BSD 3-Clause), and Ryan C. Gordon’s [SDL_sound](vendor/dosbox-x/src/libs/decoders/SDL_sound.h) (LGPL 2.1 or later). Neither executable links these three libraries.

## Runtime components in both editions

- **nSDL 1.1.1:** Both editions statically link the SDK’s copy of SDL, Copyright (C) 1997–2012 Sam Lantinga. Christoffer Rehn ported SDL to the TI-Nspire. See [Fabian Vogt’s fork](https://github.com/Vogtinator/nSDL/tree/cf4c07a6c8ae3c75e058d460763587307d5683cb). The library and its use are covered by [LGPL 2.1 or later](licenses/LGPL-2.1.txt).
- **Ndless SDK:** The [runtime and Zehn loader](https://github.com/ndless-nspire/Ndless/tree/37d61aa22762171ffc9b0abf2565f13d09aec70f/ndless-sdk) are subject to the [upstream license notice](https://github.com/ndless-nspire/Ndless/blob/37d61aa22762171ffc9b0abf2565f13d09aec70f/README.md#legal-stuff). Code in `libndls` by Olivier ARMAND, Goplat, hoffa, Fabian Vogt, and others is covered by [MPL 1.1](licenses/MPL-1.1.txt). The loader uses [zlib 1.2.11](https://github.com/madler/zlib/blob/cacf7f1d4e3d44d871b605da3b647f07d718623f/zlib.h), Copyright (C) 1995–2017 Jean-loup Gailly and Mark Adler.
- **Toolchain:** See the [newlib 4.5.0.20241231 licenses and credits](licenses/COPYING.NEWLIB). The [GCC Runtime Library Exception](https://www.gnu.org/licenses/gcc-exception-3.1.html) applies to libgcc and libstdc++.

## Modifying and relinking nSDL

Install the Ndless SDK revision listed above. Extract [nSDL.tar.gz](https://codeload.github.com/Vogtinator/nSDL/tar.gz/cf4c07a6c8ae3c75e058d460763587307d5683cb) into a fresh copy of the nBOX source tree. Edit the library source, then run these commands from the nBOX root:

```sh
sdl=nSDL-cf4c07a6c8ae3c75e058d460763587307d5683cb
make -C "$sdl" -f Makefile.nsp
make NSDL="$sdl" nBOX.tns nBOX-X.tns
```

`NSDL` points to the directory containing `include/` and `libSDL.a`. Omit it to use the SDK’s copy. Section 6 of LGPL 2.1 requires that users be allowed to modify the program for their own use and reverse engineer it to debug those modifications.

## Redistribution

The [Ndless display code](https://github.com/ndless-nspire/Ndless/blob/37d61aa22762171ffc9b0abf2565f13d09aec70f/ndless-sdk/libndls/lcd_blit.cpp) uses MPL 1.1. As [Mozilla’s FAQ, question 14](https://www.mozilla.org/en-US/MPL/2.0/FAQ/#mpl-and-lgpl) explains, upgrading MPL 1.1-only code to MPL 2.0 does not by itself establish GPL compatibility. Before distributing binaries, confirm that the linked Ndless runtime and bundled loader have compatible license terms or an applicable linking exception, or replace the affected implementations.
