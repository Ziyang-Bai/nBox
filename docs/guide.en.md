# nBOX user guide

English · [简体中文](guide.md)

[Run a DOS program](../README.en.md#getting-started) · [Disk images](#mounting-folders-and-disk-images) · [Windows 3.1](#windows-31)

## Controls

Hold `Doc` to see shortcuts. Press `Doc + Menu` to open Setup. Use the left and right arrows to switch tabs and the up and down arrows to select an option. Press `+` or `−` to change a value, `Enter` to open an item, or `Esc` to go back.

| Action | Controls |
| --- | --- |
| F1–F12 | Hold `Doc` and press `1` through `9` for F1–F9, `0` for F10, `−` for F11, or `+` for F12. |
| Windows key | Press Home (the house key) to open Start. Hold Home and press `R` to open Run. |
| Special keys and symbols | Press `Scratchpad` or `Doc + K`. Use the arrows to select a key, `Enter` to add it, and `Tab` to send the sequence. |
| Num Lock, Caps Lock, Break, Insert | Press `10ˣ`, `x²`, `eˣ`, or Catalog, respectively. |
| `?` or `!` | Press `?!` or `Shift + ?!`. |
| On-screen display (OSD) | Press `Doc + H` to cycle through off, compact, and detailed views. |
| `:`, `\`, or `/` | Press `Trig`, the Math Templates key, or `÷`, respectively. |
| Mouse speed | `Doc + ×` speeds up the pointer, `Doc + ÷` slows it down, and `Doc + =` restores the configured speed. |
| Follow the mouse pointer or text cursor while zoomed in | Choose a mode under **Display → Zoom follow**. |
| Left and right margins | Adjust **Display → Side margin**. |

## Mounting folders and disk images

Copy a game folder or disk image to your calculator. Press `Doc + Menu` and open **Tools → Drives**. Select a drive letter, then a folder or image. Typically, `A:` is a floppy drive, `C:` a hard drive, and `D:` a CD-ROM drive.

Drives are read-only by default. To save your progress, back up the folder or FAT image first. Use the left and right arrows or `+` and `−` to set **Access** to **Read / write**. ISO images are always read-only. Back in DOS, type the drive letter followed by a colon, then run `DIR` to list the files.

To swap or eject a disk, exit the game and switch to another drive in DOS. Open **Drives** again and select a different image to swap disks, or press `Del` to unmount the drive.

In nBOX-X, use `BOOT disk.img` to boot an image directly. If you know the hard disk geometry, you can mount the image first:

```dos
imgmount 2 WIN95.IMG -t hdd -fs none -size 512,63,16,26
boot -l c
```

Replace the four values after `-size` with the image’s bytes per sector, sectors per track, heads, and cylinders, in that order.

## Saving and restoring settings

Press `Doc + 0` (F10) or select **Exit → Exit Saving Changes** to save and return to DOS. Press `Esc` to discard changes. Setup asks for confirmation if you have unsaved changes. Drive mounts take effect immediately.

In nBOX-X, **Main → Cycle mode → Auto** adjusts the emulation speed to the workload. Set the initial speed with `Start cycles / ms`. Choose `Fixed` for games that depend on a specific CPU speed.

In classic nBOX, the **More** tab lets you select the CPU model, graphics scaler, sound card, and serial port settings. Restart the emulator to apply changes on this tab or to any option marked `*`.

Select **Exit → Load Setup Defaults** to reset the values in Setup, then save to apply them. If a configuration prevents startup, press `Esc` at the startup prompt to use the defaults for that session.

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
