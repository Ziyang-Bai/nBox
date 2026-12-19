# nBOX

在安装了 [Ndless](https://ndless.me/) 的 TI-Nspire CX / CX II 上运行 DOS 游戏和程序。

**[下载已发布的 nBOX.tns](https://github.com/Ziyang-Bai/nBox/releases/download/nightly/nBOX.tns)** · [自行构建 nBOX-X](#build)

nBOX-X 是基于 DOSBox-X 的实验版。新版二进制下载暂缓开放，详见[第三方许可](THIRD_PARTY.md)。

![nBOX-X 启动画面](docs/screenshots/nBOX-X-start.png) ![nBOX-X 设置](docs/screenshots/nBOX-X-menu.png)

![DOS 命令行](docs/screenshots/nBOX-start.png) ![Sudoku86](docs/screenshots/nBOX-sudoku86.png)
![Doc 快捷键](docs/screenshots/nBOX-visor.png) ![暂停菜单](docs/screenshots/nBOX-menu.png)
![Windows 3.1](docs/screenshots/nBOX-win31-calc.png) ![Windows 3.1 与 OSD](docs/screenshots/nBOX-win31-arm.png)
![Windows 3.1 概览与局部放大](docs/screenshots/nBOX-win31-zoom.png)

<details>
<summary>Windows 95 启动盘和安装向导</summary>

![启动盘](docs/screenshots/nBOX-win95-boot.png) ![安装向导](docs/screenshots/nBOX-win95-setup.png)

</details>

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

[常用按键](feasibility.md#常用操作) · [磁盘镜像](feasibility.md#运行程序和加载镜像) · [Windows 3.1](feasibility.md#windows-31)

## nBOX-X 测试提示

- 首次启动会生成 `nBOX-X.conf.tns`。按 `Doc + Menu`，在 **Main** 修改内存或 CPU 核心，保存后重启。启动失败时按住 `Esc` 使用默认设置。
- `dynamic` 启用 ARM JIT。详细 OSD 中的 `ARM+PG` 表示分页代码正在混合执行。遇到兼容性问题可改用 `normal`。
- 可用内存取决于机型和系统状态。Windows 95 建议从 8 MiB 和 `normal` 开始。使用镜像副本，先在客机内关机，再按 `Ctrl + Esc` 退出；写入时强退可能丢失数据。

## Build

安装 [Ndless SDK](https://github.com/ndless-nspire/Ndless/tree/master/ndless-sdk) 后运行 `make`。`vendor/dosbox` 包含基于 [DOSBox 0.74-3](https://deb.debian.org/debian/pool/main/d/dosbox/dosbox_0.74-3.orig.tar.gz) 修改的核心源码。

运行 `make nBOX-X.tns` 构建 [DOSBox-X](https://github.com/joncampbell123/dosbox-x/tree/9a9f97e98453ffc8fa5f270ad6a30b57c6f0a4fc) 实验版。

`make bench` 生成两版独立的 CPU 基准程序。分别在计算器上打开，结果写入同目录的 `*-bench.csv.tns`，单位为毫秒。

## License

nBOX 和 nBOX-X 采用 [GNU GPL 第 2 版或后续版本](COPYING)。第三方组件保留[各自的许可](THIRD_PARTY.md)。
