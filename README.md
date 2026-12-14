# nBOX

在安装了 [Ndless](https://ndless.me/) 的 TI-Nspire CX / CX II 上运行 DOS 游戏和程序。

**[下载 nBOX.tns](https://github.com/Ziyang-Bai/nBox/releases/download/nightly/nBOX.tns)**

![Sudoku86](docs/screenshots/nBOX-sudoku86.png) ![Windows 3.1](docs/screenshots/nBOX-win31-calc.png)

## 开始使用

给 DOS 程序的文件名加上 `.tns`，例如 `GAME.EXE.tns`。把它和 `nBOX.tns` 传到计算器上的同一文件夹，打开 `nBOX.tns`，依次输入：

```dos
MOUNT C .
C:
GAME
```

按住 **Doc** 查看快捷键，按 **Doc + Menu** 打开设置或退出。

- **鼠标**：滑动触摸板，按中心或 `EE` 左击，按 `π` 右击。按住 `EE` 滑动可拖动。
- **放大**：按 `Doc + Z` 切换，按住 `Doc` 用触摸板方向键移动视口。

[磁盘镜像](feasibility.md#运行程序和加载镜像) · [Windows 3.1](feasibility.md#windows-31) · [更多截图](docs/screenshots)

## Build

安装 [Ndless SDK](https://github.com/ndless-nspire/Ndless/tree/master/ndless-sdk) 后运行 `make`。
