# nBOX

[English](README.en.md) · 简体中文

在安装了 [Ndless](https://ndless.me/) 的 TI-Nspire CX / CX II 上运行 DOS 游戏和程序。

![nBOX-X 启动画面](docs/screenshots/nBOX-X-start.png) ![nBOX-X 设置](docs/screenshots/nBOX-X-menu.png)

![DOS 命令行](docs/screenshots/nBOX-start.png) ![Sudoku86](docs/screenshots/nBOX-sudoku86.png)
![Doc 快捷键](docs/screenshots/nBOX-visor.png) ![暂停菜单](docs/screenshots/nBOX-menu.png)
![Windows 3.1](docs/screenshots/nBOX-win31-calc.png) ![Windows 3.1 与 OSD](docs/screenshots/nBOX-win31-arm.png)
![Windows 3.1 概览与局部放大](docs/screenshots/nBOX-win31-zoom.png)

## 开始使用

给 DOS 程序的文件名加上 `.tns`，例如 `GAME.EXE.tns`。把它和 `nBOX.tns` 或 `nBOX-X.tns` 放在计算器的同一文件夹，打开模拟器，依次输入：

```dos
MOUNT C .
C:
GAME
```

按住 **Doc** 查看快捷键，按 **Doc + Menu** 打开设置或退出。

- **鼠标**：滑动触摸板，按中心或 `EE` 左击，按 `π` 右击。按住 `EE` 滑动可拖动。
- **放大**：按 `Doc + Z` 切换，按住 `Doc` 用触摸板方向键移动视口。

[常用按键](docs/guide.md#常用操作) · [磁盘镜像](docs/guide.md#运行程序和加载镜像) · [Windows 3.1](docs/guide.md#windows-31)

## 许可证

[GPL-2.0-or-later](COPYING) · [第三方许可](THIRD_PARTY.md)
