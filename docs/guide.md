# nBOX 使用指南

[English](guide.en.md) · 简体中文

[安装和运行 DOS 程序](../README.md#开始使用) · [磁盘镜像](#运行程序和加载镜像) · [Windows 3.1](#windows-31)

## 常用操作

按住 `Doc` 查看快捷键。按 `Doc + Menu` 打开设置，左右切页，上下选项，`+` / `−` 调值，`Enter` 打开，`Esc` 返回。

| 想做什么 | 操作 |
| --- | --- |
| 输入 F1 到 F12 | 按住 `Doc`，配合 `1` 至 `9`、`0`、`−`、`+` |
| Windows 微标键 | 按小房子打开开始菜单，按住小房子再按 `R` 打开“运行” |
| 特殊键和符号 | `Scratchpad` 或 `Doc + K`，方向键选择，`Enter` 添加，`Tab` 发送 |
| Num Lock、Caps Lock、Break、Insert | 分别按 `10ˣ`、`x²`、`eˣ`、目录键 |
| `?` / `!` | `?!` / `Shift + ?!` |
| 切换屏幕状态显示（OSD） | 按 `Doc + H` 在关闭、简洁和详细之间切换 |
| 输入 `:`、`\`、`/` | 分别按 `Trig`、模板键、`÷` |
| 调整鼠标速度 | `Doc + ×` 加速，`Doc + ÷` 减速，`Doc + =` 恢复配置值 |
| 放大后跟随鼠标或光标 | 在 **Display → Zoom follow** 中选择跟随方式 |
| 调整画面两侧留白 | 在 **Display → Side margin** 中调整 |

## 运行程序和加载镜像

把游戏文件夹或镜像传到计算器。按 `Doc + Menu`，打开 **Tools → Drives**，选择盘符，再选择文件夹或镜像。软盘通常用 `A:`，硬盘用 `C:`，光盘用 `D:`。

默认只读。需要保存进度时，先备份文件夹或 FAT 镜像，再用左右键或 `+` / `−` 将 **Access** 切换到 **Read / write**。ISO 固定只读。返回 DOS 后输入盘符，再用 `DIR` 查看文件。

要换盘或卸载，先退出游戏并切到其他盘符，再进入 **Drives**。重新选择文件即可换盘，按 `Del` 卸载。

nBOX-X 可用 `BOOT disk.img` 直接引导镜像。已知硬盘几何参数时，可先挂载再引导，例如：

```dos
imgmount 2 WIN95.IMG -t hdd -fs none -size 512,63,16,26
boot -l c
```

请把 `-size` 后的参数换成镜像实际的每扇区字节数、每磁道扇区数、磁头数和柱面数。

## 保存和恢复设置

按 `Doc + 0`（F10）或选 **Exit → Exit Saving Changes** 保存并返回 DOS。按 `Esc` 放弃修改，有改动时会先询问。挂载操作即时生效。

nBOX-X 的 **Main → Cycle mode → Auto** 会根据负载调节速度，`Start cycles / ms` 设置起始值。对速度敏感的游戏可选 `Fixed`。

经典版的 **More** 可调整 CPU 型号、缩放器、声卡和串口等。该页和带 `*` 的选项重启后生效。

选 **Exit → Load Setup Defaults** 恢复界面中的默认值，保存后生效。配置导致启动失败时，在启动提示出现时按 `Esc` 临时使用默认值。

## Windows 3.1

准备一份已安装 Windows 3.1 的 FAT16 硬盘镜像副本，命名为 `WIN31.IMG.tns`，与 `nBOX.tns` 放在一起。以下示例假设镜像中的 `C:\W31.BAT` 会设置 `PATH` 和 `TEMP`，再运行 `WIN.COM /S`。

首次运行 nBOX 后，在电脑上编辑 `nBOX.conf.tns`，修改对应配置项，并将 `[autoexec]` 的内容替换为以下挂载命令：

```ini
[dosbox]
machine=vgaonly
memsize=4

[cpu]
core=normal
cycles=fixed 3000

[render]
frameskip=1

[dos]
xms=true
ems=false
umb=true

[autoexec]
imgmount c win31.img -t hdd
c:
```

将配置传回原目录，重启 nBOX。在 `C:\>` 输入 `W31` 进入 Windows，或输入 `EXIT` 返回计算器。

退出时，在程序管理器中选择 **File → Exit Windows**，回到 DOS 后输入 `EXIT`。程序卡住时可按 `Ctrl + Esc` 强制退出，未保存的进度会丢失。
