# 第三方代码与许可

两个版本都使用修改过的 DOSBox 代码。核心源码中的 GPL 声明允许按 GNU GPL 第 2 版或后续版本使用，且不提供担保；第 2 版全文见 [COPYING](COPYING)。以下声明不改变各组件的许可，也不授予额外的链接或分发许可。

## 模拟器核心

- `nBOX.tns`：[DOSBox 0.74-3](https://deb.debian.org/debian/pool/main/d/dosbox/dosbox_0.74-3.orig.tar.gz)，Copyright (C) 2002–2018 [The DOSBox Team](vendor/dosbox/AUTHORS)。动态重编译核心的贡献者包括 crazyc、gulikoza 和 M-HT。
- `nBOX-X.tns`：[DOSBox-X 2026.12.01](https://github.com/joncampbell123/dosbox-x/tree/9a9f97e98453ffc8fa5f270ad6a30b57c6f0a4fc)，Copyright (C) 2002–2021 The DOSBox Team、2011–2026 [The DOSBox-X Team](vendor/dosbox-x/AUTHORS)。另见[上游贡献名单](https://github.com/joncampbell123/dosbox-x/blob/9a9f97e98453ffc8fa5f270ad6a30b57c6f0a4fc/CREDITS.md)。`vendor/dosbox-x/src/` 中的 `dos/dev_con.h`、`dos/dos_programs.cpp`、`dos/drive_local.cpp` 和 `shell/shell_misc.cpp` 的输入处理使用了 DOSBox 0.74-3 的实现。

`nBOX.tns` 还包含：

- MAME 的 SAA1099（Juergen Buchmueller、Manuel Abadia）和 SN76496（Nicola Salmoria）模拟代码，见 [BSD 三条款声明](licenses/MAME-BSD-3-Clause.txt)。
- DOSBox OPL2/OPL3 模拟库，Copyright (C) 2002–2010 The DOSBox Team，源自 Ken Silverman 的 ADLIBEMU.C，Copyright (C) 1998–2001。[LGPL 2.1 或后续版本](licenses/LGPL-2.1.txt)；源码见 [opl.cpp](vendor/dosbox/src/hardware/opl.cpp) 和 [opl.h](vendor/dosbox/src/hardware/opl.h)。
- Henrique Peron 的 FreeDOS [代码页](vendor/dosbox/src/dos/dos_codepages.h)和[键盘布局](vendor/dosbox/src/dos/dos_keyboard_layout_data.h)（GPL 2 或后续版本）。生成工具 CPIadd、UPX 和 FreeDOS KC 的署名保留在文件头。

DOSBox-X 的 [CRC32 表](vendor/dosbox-x/src/dos/crc32.h)由 Gary S. Brown 提供（1986，允许不受限制地使用）。源码树另保留 Google 的 [GoogleTest](vendor/dosbox-x/include/gtest/gtest.h)、Aaron Giles 的 [CHD](vendor/dosbox-x/src/libs/libchdr/chd.h)（均为 BSD 三条款）及 Ryan C. Gordon 的 [SDL_sound](vendor/dosbox-x/src/libs/decoders/SDL_sound.h)（LGPL 2.1 或后续版本）头文件；这三个库不随程序链接。

## 两版共用的运行库

- **nSDL 1.1.1**：两版均静态链接 SDL，Copyright (C) 1997–2012 Sam Lantinga。TI-Nspire 移植由 Christoffer Rehn 完成，CI 使用 Fabian Vogt 维护的[分支源码](https://github.com/Vogtinator/nSDL/tree/cf4c07a6c8ae3c75e058d460763587307d5683cb)。该库及其使用受 [LGPL 2.1 或后续版本](licenses/LGPL-2.1.txt)约束。
- **Ndless SDK**：[运行库及 Zehn 加载器源码](https://github.com/ndless-nspire/Ndless/tree/37d61aa22762171ffc9b0abf2565f13d09aec70f/ndless-sdk)按[上游许可声明](https://github.com/ndless-nspire/Ndless/blob/37d61aa22762171ffc9b0abf2565f13d09aec70f/README.md#legal-stuff)提供。`libndls` 中 Olivier ARMAND、Goplat、hoffa、Fabian Vogt 等人的代码适用 [MPL 1.1](licenses/MPL-1.1.txt)。加载器使用 [zlib 1.2.11](https://github.com/madler/zlib/blob/cacf7f1d4e3d44d871b605da3b647f07d718623f/zlib.h)，Copyright (C) 1995–2017 Jean-loup Gailly and Mark Adler。
- **工具链**：[newlib 4.5.0.20241231 许可与署名](licenses/COPYING.NEWLIB)；GCC 的 libgcc 和 libstdc++ 适用 [GCC 运行库例外](https://www.gnu.org/licenses/gcc-exception-3.1.html)。

## 修改并重新链接 nSDL

安装上面指定的 Ndless SDK，在全新的 nBOX 源码目录中解压 [nSDL.tar.gz](https://codeload.github.com/Vogtinator/nSDL/tar.gz/cf4c07a6c8ae3c75e058d460763587307d5683cb)。编辑库源码后运行：

```sh
sdl=nSDL-cf4c07a6c8ae3c75e058d460763587307d5683cb
make -C "$sdl" -f Makefile.nsp
make NSDL="$sdl" nBOX.tns nBOX-X.tns
```

`NSDL` 指向包含 `include/` 和 `libSDL.a` 的目录。省略时使用 SDK 自带的 nSDL。LGPL 2.1 第 6 条要求允许用户为自己修改程序，并为调试这些修改进行逆向工程。

## 再分发

[Ndless 的显示实现](https://github.com/ndless-nspire/Ndless/blob/37d61aa22762171ffc9b0abf2565f13d09aec70f/ndless-sdk/libndls/lcd_blit.cpp)采用 MPL 1.1。[Mozilla FAQ 第 14 条](https://www.mozilla.org/en-US/MPL/2.0/FAQ/#mpl-and-lgpl)指出，单独按 MPL 1.1 授权的代码即使升级到 MPL 2.0，仍需另行解决 GPL 兼容性。公开二进制前，需确认所链接的 Ndless 运行库和随程序打包的加载器具有兼容授权或适用的链接例外，或替换受限实现。

仓库变量 `BINARY_DISTRIBUTION_APPROVED` 默认关闭。授权核清后，发布时应在同一下载处提供 `nBOX-source.tar.gz`、`Ndless.tar.gz`、`nSDL.tar.gz`、本声明和许可全文。源码包中的 `Makefile` 和上述步骤用于重建和重新链接。
