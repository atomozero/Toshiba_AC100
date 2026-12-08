# Installing RenkuOS on the Toshiba AC100

This guide is for the image published on the
[releases page](https://github.com/atomozero/Toshiba_AC100/releases). It starts RenkuOS
from a microSD card and leaves the internal memory (eMMC) and Android as they are.

## What you need

- A Toshiba AC100 (Compal PAZ00) with its charger.
- A microSD card of 8 GB or more. Everything on it is erased.
- A mini-USB cable and a PC with Linux. A virtual machine works if it can take over a
  USB device; on Windows, WSL with [usbipd-win](https://github.com/dorssel/usbipd-win)
  works too.
- From the release: `renkuos-ac100-<version>.img.xz` and `u-boot-ac100.bin`, with their
  `.sha256` files.

Check the downloads:

```sh
sha256sum -c renkuos-ac100-*.img.xz.sha256 u-boot-ac100.bin.sha256
```

## 1. Write the microSD card

With [balenaEtcher](https://etcher.balena.io/) or [Rufus](https://rufus.ie/): choose the
`.img.xz` file as it is (no need to unpack it), then the card, then write.

From a Linux terminal, after finding the card with `lsblk` (here `/dev/sdX`; choosing
the wrong disk erases it):

```sh
xz -dc renkuos-ac100-*.img.xz | sudo dd of=/dev/sdX bs=4M conv=fsync status=progress
```

Put the card in the slot of the AC100.

## 2. Install tegrarcm on the PC

The AC100 cannot start from the microSD card by itself: its boot ROM only starts the
bootloader of the eMMC. `tegrarcm` sends U-Boot to it over USB instead, and U-Boot starts
RenkuOS from the card.

```sh
sudo apt install tegrarcm        # Debian, Ubuntu
```

On other systems build it from [NVIDIA/tegrarcm](https://github.com/NVIDIA/tegrarcm).

## 3. Put the AC100 in recovery mode

1. Switch the AC100 off and connect the mini-USB cable to the PC.
2. Hold **Ctrl** and **Esc**, press the **power button**, then let go after a second.

The screen stays black. The PC now sees a USB device `0955:7820` (NVIDIA APX); check
with `lsusb`. If nothing appears, switch the AC100 off by holding the power button for
ten seconds and try again.

## 4. Read the boot configuration (first time only)

The boot configuration table (BCT) describes the memory of your AC100; U-Boot needs it to
start. Read it once and keep the file:

```sh
sudo tegrarcm --bct=ac100.bct readbct
```

This only reads: nothing is written to the AC100. If the next command does not find the
AC100, put it in recovery mode again (step 3).

## 5. Start RenkuOS

```sh
sudo tegrarcm --bct=ac100.bct --bootloader=u-boot-ac100.bin --loadaddr=0x108000
```

U-Boot shows a menu for three seconds and then starts RenkuOS from the microSD card. The
arrow keys and Enter choose another entry:

| Entry | What it does |
|---|---|
| Boot (SD card if present, then internal eMMC) | the default |
| Boot from SD card / from internal eMMC | only that one |
| Internal eMMC / SD card as USB disk | shows the memory to the PC over the mini-USB cable, to back it up; any key stops it |
| Reboot | restarts the AC100 |

The first start takes longer: the system sets itself up. Repeat steps 3 and 5 every time
you start the AC100; the cable can be removed once U-Boot is running.

## After the first start

- **Wi-Fi**: Preferences > Network.
- **Games**: SalaGiochi comes without games. Drop the game files you own on "Add games",
  on the desktop.
- **Bluetooth**: pair keyboards, mice and gamepads in Preferences > Bluetooth. A gamepad
  appears in Preferences > Input with its battery level.
- **Restarting** does not come back by itself while U-Boot is loaded over USB (the original
  bootloader starts): switch the AC100 off and start it again from step 3 (with U-Boot on
  the eMMC a restart works).
- **SSH**: the server starts by itself, but lets nobody in until you set a password with
  `passwd` in the Terminal.

## Installing on the internal memory

Once RenkuOS runs well from the microSD card, it can be copied to the internal memory
(eMMC). **This replaces Android**, or whatever is installed there.

### Before you start

1. **Back up the whole eMMC.** Start U-Boot as in step 5, choose "Internal eMMC as USB
   disk" and copy the disk that appears on the PC to a file (on Linux
   `sudo dd if=/dev/sdX of=ac100-emmc.img bs=4M status=progress`). With that copy the
   AC100 can always be brought back as it was.
2. Keep the charger connected.
3. **Do not write the image straight to the eMMC** (for example to the eMMC shown as a
   USB disk). The system partition would then stay as large as the image, a few GB,
   whatever the size of the eMMC, and the NVIDIA boot data in its first 16 MB would be
   overwritten. The installer recognizes such an eMMC and stops: write the backup back
   first (or Android), then use the installer.

### Step by step

1. Start RenkuOS from the microSD card (steps 3 and 5) and open **Install to internal
   memory** on the desktop. It looks at the eMMC first and writes nothing: it shows its
   size (8, 16 or 32 GB, depending on the AC100) and how much of it RenkuOS gets, that is
   all of it after the first 48 MB. If something does not fit or is not as expected, it
   says why and stops.
2. If you want the AC100 to start with the power button, without the PC, tick **Also
   install U-Boot on the internal memory** (see [U-Boot on the eMMC](#u-boot-on-the-emmc)
   below).
3. **Over Android (first time): two steps.**
   - "Prepare the memory…" asks for confirmation and writes the new partition table. The
     first 16 MB of the eMMC, with the NVIDIA boot data and the original bootloader, are
     never written: the installer checks them before and after.
   - Haiku reads the partition table only when it starts: switch the AC100 off, start it
     from the microSD card again (steps 3 and 5), open the installer again and choose
     "Install…".
4. **Over an earlier RenkuOS: one step.** "Install…" goes straight to the copy, without
   the restart.
5. The installer formats the two partitions, copies the system and the home folder
   (settings, Wi-Fi networks and your files come along) and the boot files. It takes a
   few minutes; the window shows each phase. At the end it shows how large the RenkuOS
   volume came out and how much of it is free.
6. Switch the AC100 off and **remove the microSD card**. "Install to internal memory"
   stays on the card: the system on the eMMC does not have it.
7. Start the AC100:
   - **without U-Boot on the eMMC**: as before, with tegrarcm (steps 3 and 5), without
     the card; U-Boot then starts RenkuOS from the eMMC;
   - **with the U-Boot box ticked**: once more with tegrarcm, without the card. U-Boot
     finds the request the installer left, installs itself (see below), shows how it went
     and waits for a key. From then on the power button is enough.

The 32 GB eMMC has not been tried on a real AC100 yet: if you have one, please report how
it went.

## U-Boot on the eMMC

### Why a modified U-Boot

The Tegra 2 chip of the AC100 starts the first bootloader listed in its boot
configuration table (BCT), stored in a hidden part of the eMMC. From the factory that is
Toshiba's bootloader, which only starts Android. RenkuOS needs U-Boot instead, adapted to
the AC100:

- it starts RenkuOS from the microSD card or from the eMMC (the card first, if present);
- it has a **keyboard driver for the AC100**, whose keyboard is behind the NVIDIA embedded
  controller: without it the boot menu could not be used;
- its **boot menu** can also show the eMMC or the card to the PC as a USB disk, for
  backups, without opening the AC100;
- it can install itself on the eMMC (below).

Its sources are the U-Boot patches in [u-boot/](u-boot/).

### Over USB or from the eMMC

Sent over USB with tegrarcm (step 5), U-Boot lives only until the AC100 is switched off:
every start needs the PC, and "Restart" in RenkuOS cannot come back by itself: it starts
the original bootloader (Android, if it is still there). To have a restart switch the AC100
off instead, add the line `arm_reboot_resets false` to
`~/config/settings/kernel/drivers/kernel`.

Installed on the eMMC, the AC100 starts U-Boot by itself: the **power button** is enough,
and a restart comes back to RenkuOS (since hrev60107+2268; earlier images switched the
AC100 off). Recovery mode and tegrarcm keep working as before.

### What the installation of U-Boot does

Haiku cannot reach the hidden boot partitions of the eMMC, so U-Boot does it: the
installer leaves U-Boot and a request on the small EFI partition of the eMMC, and the
U-Boot of this release does the rest the next time it is started with tegrarcm. It:

1. checks U-Boot's file (size and checksum) against the request;
2. reads the boot partitions and checks the signature of the BCT of this AC100 and of
   the bootloader it lists: the BCT also describes the memory chips, which differ between
   AC100s, so it is not replaced but changed;
3. saves the boot partitions as they were (`ac100-uboot/boot0.bin` and `boot1.bin` on the
   EFI partition of the eMMC);
4. writes U-Boot at the start of the second boot partition and reads it back;
5. writes the changed BCT, which lists U-Boot first and **keeps the original bootloader
   as the fallback**, and reads it back;
6. checks everything again as the chip will read it, shows the outcome and waits for a
   key.

If any check fails, it writes nothing and says why. Only the first copy of the BCT is
changed: the chip keeps further copies, with the original bootloader, and goes to them if
the first one cannot be read. Should anything still go wrong, the AC100 keeps starting
with tegrarcm as before: recovery mode is in the chip and cannot be overwritten.

This installation is new and has not been tried on a real AC100 yet: its logic was checked
on a PC against the boot partitions of an AC100 (`tools/ac100-uboot-install`). If you try
it, please report how it went; if you prefer to wait, leave the box unticked.

## If something goes wrong

- **Black screen after U-Boot**: check that the card is fully inserted and that the image
  was written completely (write it again and compare the checksum).
- **The PC does not see 0955:7820**: try another cable or port; the combination is
  Ctrl+Esc held while pressing the power button, with the AC100 switched off.
- **The log of the last start** is written to `AC100LOG.TXT` on the small FAT partition
  of the card, readable from any PC.

Problems and questions: [issues](https://github.com/atomozero/Toshiba_AC100/issues).
