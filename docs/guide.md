# nBOX 使用指南

[English](guide.en.md) · 简体中文

[安装和运行 DOS 程序](../README.md#开始使用) · [磁盘镜像](#运行程序和加载镜像) · [Windows 3.1](#windows-31)

## 常用操作

按住 `Doc` 查看快捷键，按 `Doc + Menu` 打开设置。

| 想做什么 | 操作 |
| --- | --- |
| 输入 F1 到 F12 | 按住 `Doc`，配合 `1` 至 `9`、`0`、`−`、`+` |
| Windows 微标键 | 按小房子打开开始菜单，按住小房子再按 `R` 打开“运行” |
| 特殊键和符号 | `Scratchpad` |
| Num Lock、Caps Lock、Break、Insert | 分别按 `10ˣ`、`x²`、`eˣ`、目录键 |
| `?` / `!` | `?!` / `Shift + ?!` |
| 切换屏幕状态显示（OSD） | 按 `Doc + H` 在关闭、简洁和详细之间切换 |
| 输入 `:`、`\`、`/` | 分别按 `Trig`、模板键、`÷` |
| 调整鼠标速度 | `Doc + ×` 加速，`Doc + ÷` 减速，`Doc + =` 恢复配置值 |

## 运行程序和加载镜像

把游戏文件夹或镜像传到计算器。按 `Doc + Menu`，打开 **Tools → Drives**，选择盘符，再选择文件夹或镜像。软盘通常用 `A:`，硬盘用 `C:`，光盘用 `D:`。

默认只读。需要保存进度时，先备份文件夹或 FAT 镜像，再用左右键或 `+` / `−` 将 **Access** 切换到 **Read / write**。ISO 固定只读。返回 DOS 后输入盘符，再用 `DIR` 查看文件。

要换盘或卸载，先退出游戏并切到其他盘符，再进入 **Drives**。重新选择文件即可换盘，按 `Del` 卸载。

### 在 nBOX-X 中制作游戏盘

`Z:` 是只读系统盘。要安装游戏或保存进度，先在电脑上给游戏文件加上 `.tns`（如 `DATA.DAT.tns`），再把整个游戏目录传到计算器。

1. 在 **Tools → Drives** 选 `C:`，按 `Enter`，进入存放镜像的目录。选 **New FAT16 image**，用 `+` / `−` 选择容量，按 `Enter` 创建并以读写方式挂载 `DISK1.IMG.tns`。重名时编号递增。
2. 在 `C:` 上按 `Tab`，选 **Import folder into image**，进入游戏目录，选 **Import this folder**。目录内容复制到 `C:\`，文件名去掉一层 `.tns`。使用 DOS 8.3 文件名，如 `GAME.EXE`。
3. 按 `Tab` 选 **Save C: for startup**，保存路径和读写模式。下次启动时，nBOX-X 会先挂载 C 盘，再运行 `[autoexec]`。选 **Clear startup drive** 可取消自动挂载。
4. 返回 DOS，输入 `C:`，再输入 `DIR` 查看文件。要备份存档，退出游戏后按 `Tab` 打开该盘的选项，选 **Export image files**，进入空目录并选 **Export here**。导出的文件会加上 `.tns`。

导入和导出会合并子目录，跳过已有文件。需要更新备份时，请选择新的空目录。

### 光盘与内置工具

在 nBOX-X 中，输入 `imgmount d DISC.ISO -t iso` 挂载同目录的 `DISC.ISO.tns`。使用 CUE 时，把音轨文件一起传入，保留原文件名并加上 `.tns`。输入 `DIR Z:\DOS` 或 `DIR Z:\BIN` 查看内置工具。

### 引导镜像

nBOX-X 可用 `BOOT disk.img` 直接引导镜像。已知硬盘几何参数时，可先挂载再引导，例如：

```dos
imgmount 2 WIN95.IMG -t hdd -fs none -size 512,63,16,26
boot -l c
```

请把 `-size` 后的参数换成镜像实际的每扇区字节数、每磁道扇区数、磁头数和柱面数。

## 保存和恢复设置

按 `Doc + 0` 保存。**More** 和带 `*` 的选项重启后生效。若无法启动，在启动提示出现时按 `Esc` 临时使用默认配置。

nBOX-X 可在 **Tools** 中修改按键映射和启动命令。**More → DOS → Country,CP** 使用“国家编号,代码页”格式，例如简体中文为 `86,936`。

每套配置和镜像可单独放在 `VMs` 的子目录中，如 `VMs/Win95/`。各虚拟机独立存档。`Doc + S` 存档，`Doc + L` 读档；读档不会回滚磁盘文件。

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
