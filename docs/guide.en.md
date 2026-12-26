# nBOX user guide

English · [简体中文](guide.md)

[Run a DOS program](../README.en.md#getting-started) · [Disk images](#mounting-folders-and-disk-images) · [Windows 3.1](#windows-31)

## Controls

Hold `Doc` to see shortcuts. Press `Doc + Menu` to open Setup.

| Action | Controls |
| --- | --- |
| F1–F12 | Hold `Doc` and press `1` through `9` for F1–F9, `0` for F10, `−` for F11, or `+` for F12. |
| Windows key | Press Home (the house key) to open Start. Hold Home and press `R` to open Run. |
| Special keys and symbols | `Scratchpad` |
| Num Lock, Caps Lock, Break, Insert | Press `10ˣ`, `x²`, `eˣ`, or Catalog, respectively. |
| `?` or `!` | Press `?!` or `Shift + ?!`. |
| On-screen display (OSD) | Press `Doc + H` to cycle through off, compact, and detailed views. |
| `:`, `\`, or `/` | Press `Trig`, the Math Templates key, or `÷`, respectively. |
| Mouse speed | `Doc + ×` speeds up the pointer, `Doc + ÷` slows it down, and `Doc + =` restores the configured speed. |

## Mounting folders and disk images

Copy a game folder or disk image to your calculator. Press `Doc + Menu` and open **Tools → Drives**. Select a drive letter, then a folder or image. Typically, `A:` is a floppy drive, `C:` a hard drive, and `D:` a CD-ROM drive.

Drives are read-only by default. To save your progress, back up the folder or FAT image first. Use the left and right arrows or `+` and `−` to set **Access** to **Read / write**. ISO images are always read-only. Back in DOS, type the drive letter followed by a colon, then run `DIR` to list the files.

To swap or eject a disk, exit the game and switch to another drive in DOS. Open **Drives** again and select a different image to swap disks, or press `Del` to unmount the drive.

### Creating a game disk in nBOX-X

`Z:` is the read-only system drive. To install a game or save progress, append `.tns` to each game file on your computer (for example, `DATA.DAT.tns`) and transfer the game folder to your calculator.

1. In **Tools → Drives**, select `C:` and press `Enter`. Open the folder where you want to store the image. Select **New FAT16 image**, choose a size with `+` or `−`, and press `Enter`. nBOX-X creates `DISK1.IMG.tns` and mounts it for reading and writing. If the name is taken, it uses the next available number.
2. Press `Tab` on `C:` and select **Import folder into image**. Open your game folder and select **Import this folder**. nBOX-X copies its contents to `C:\` and strips one `.tns` suffix from each filename. Use DOS 8.3 filenames such as `GAME.EXE`.
3. Press `Tab` and select **Save C: for startup** to save the path and access mode. On the next launch, nBOX-X mounts C before running `[autoexec]`. Select **Clear startup drive** to disable this.
4. Return to DOS, type `C:`, then run `DIR` to list the files. To back up your saves, exit the game and press `Tab` on the drive in **Drives**. Select **Export image files**, open an empty folder, and select **Export here**. Exported files get a `.tns` suffix.

Both operations merge subfolders and skip existing files. Choose a new empty folder for each backup.

### CD images and built-in tools

In nBOX-X, run `imgmount d DISC.ISO -t iso` to mount `DISC.ISO.tns` from the program folder. For CUE images, transfer the track files alongside the cue sheet, appending `.tns` to each original name. Run `DIR Z:\DOS` or `DIR Z:\BIN` to list the built-in tools.

### Booting an image

In nBOX-X, use `BOOT disk.img` to boot an image directly. If you know the hard disk geometry, you can mount the image first:

```dos
imgmount 2 WIN95.IMG -t hdd -fs none -size 512,63,16,26
boot -l c
```

Replace the four values after `-size` with the image’s bytes per sector, sectors per track, heads, and cylinders, in that order.

## Saving and restoring settings

Press `Doc + 0` to save. Restart to apply changes under **More** or to options marked `*`. If startup fails, press `Esc` at the startup prompt to use defaults for that session.

In nBOX-X, **Tools** lets you edit key bindings and startup commands. **More → DOS → Country,CP** takes a country number and code page, such as `1,437` for US English.

Keep each machine’s configuration and images in a separate folder, such as `VMs/Win95/`. Each machine has its own save slots. `Doc + S` saves a state and `Doc + L` loads it. Loading a state does not roll back disk files.

## Windows 3.1

Make a copy of a FAT16 hard disk image with Windows 3.1 installed. Name it `WIN31.IMG.tns` and put it alongside `nBOX.tns`. This example assumes that `C:\W31.BAT` on the image sets `PATH` and `TEMP`, then runs `WIN.COM /S`.

Run nBOX once to create `nBOX.conf.tns`. Edit the file on your computer. Update the settings shown below and replace the contents of `[autoexec]` with the two commands at the end:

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

Copy the configuration back to the original folder and restart nBOX. At the `C:\>` prompt, type `W31` to start Windows or `EXIT` to return to the calculator.

To shut down, choose **File → Exit Windows** in Program Manager, then type `EXIT` at the DOS prompt. If the emulator stops responding, press `Ctrl + Esc` to force it to quit. You’ll lose any unsaved work.
