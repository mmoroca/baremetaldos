# BM-DOS

**DOSBox on bare metal Raspberry Pi — with native Ethernet/Wi-Fi IPX LAN multiplayer and a built-in BIOS Setup.**

by [@mmoroca](https://github.com/mmoroca) with the help of AI, 2026

<table>
  <tr>
    <td align="center" width="50%"><img src="images/SHOT0001.png" alt="BM-DOS welcome screen and DOS prompt"></td>
    <td align="center" width="50%"><img src="images/SHOT0002.png" alt="DOOM 3-player IPX LAN match running on Raspberry Pi 400 with the PetSis status panel"></td>
  </tr>
  <tr>
    <td align="center" width="50%"><img src="images/SHOT0003.png" alt="The Secret of Monkey Island running on BM-DOS"></td>
    <td align="center" width="50%"><img src="images/SHOT0004.png" alt="Leisure Suit Larry running on BM-DOS"></td>
  </tr>
</table>

BM-DOS turns a Raspberry Pi into a period-correct DOS machine. There is no Linux,
no desktop and no window manager: the Pi boots straight into the DOSBox command
prompt, and DOS programs run on it. The same source tree builds for the Pi 3, the
Pi 4 family (including the 400 and the CM4) and the Pi 5.

**Built for classic DOS LAN gaming over IPX:** BM-DOS brings up Ethernet or Wi-Fi
in the background (DHCP or static IP) and implements full **IPX-over-UDP
networking** (`IPXNET STARTSERVER` / `IPXNET CONNECT`), so multiple bare-metal
Raspberry Pis — or Pis alongside PCs running DOSBox — can join classic LAN
matches such as *DOOM* (`IPXSETUP.EXE`) straight from the DOS prompt. Every
setting, from Wi-Fi credentials and IPX tunneling to CPU cycles, video, MIDI
SoundFonts and `[autoexec]`, can be configured directly on the Pi through the
built-in BIOS-style **[BM-DOS Setup Utility](#bm-dos-setup-utility)** (`F2`/`DEL`
at boot or `Ctrl+F1` in DOS) — see [Networking and IPX](#networking-and-ipx).

<table>
  <tr>
    <td align="center" width="50%"><img src="images/SHOT0006.png" alt="BM-DOS Setup Utility — System tab"><br><sub><b>BM-DOS Setup Utility — System</b></sub></td>
    <td align="center" width="50%"><img src="images/SHOT0011.png" alt="BM-DOS Setup Utility — Save &amp; Exit tab"><br><sub><b>BM-DOS Setup Utility — Save &amp; Exit</b></sub></td>
  </tr>
</table>

---

## Quick start (no compiling needed)

1. Download `bm-dos-<date>.img.zip` from the [latest release](https://github.com/mmoroca/baremetaldos/releases/latest). One image boots Raspberry Pi 3, 4/400/CM4 and 5/500/CM5.
2. Write it to a microSD card (8 GB or more) with Raspberry Pi Imager ("Use custom"), balenaEtcher, or on Linux:

   ```bash
   unzip -p bm-dos-<date>.img.zip | sudo dd of=/dev/sdX bs=4M status=progress conv=fsync
   ```

   **Check the device with `lsblk` first: a wrong letter erases the wrong disk.**
3. Copy your DOS games into the `dos/` folder on the card (it is plain FAT32, any computer can do it).
4. Put the card in the Pi, plug in HDMI and a USB keyboard, and power on. It boots straight to DOS. Press **`F2`** or **`DEL`** at boot for the Setup utility (Wi-Fi, IPX, CPU speed, MIDI), and **`Ctrl+F9`** to shut down safely before cutting power.

Want to build it yourself? See [Building from scratch](#building-from-scratch).

---

## Contents

- [What it is](#what-it-is)
- [Hardware](#hardware)
- [Quick rebuild](#quick-rebuild)
- [Build environment](#build-environment)
- [Building from scratch](#building-from-scratch)
- [Putting it on a card](#putting-it-on-a-card)
- [BM-DOS Setup Utility](#bm-dos-setup-utility)
- [Configuration: `boot.conf`](#configuration-bootconf)
- [Configuration: `cmdline.txt`](#configuration-cmdlinetxt)
- [Configuration: `config.txt` and `dosbox.conf`](#configuration-configtxt-and-dosboxconf)
- [MIDI with a SoundFont](#midi-with-a-soundfont)
- [Networking and IPX](#networking-and-ipx)
- [USB CD-ROM and disc images (`IMGMOUNT`)](#usb-cd-rom-and-disc-images-imgmount)
- [Keys](#keys)
- [USB gamepads](#usb-gamepads)
- [The status panel](#the-status-panel)
- [How it works](#how-it-works)
- [Tests](#tests)
- [Troubleshooting](#troubleshooting)
- [Repository layout](#repository-layout)
- [Licence](#licence)
- [Credits](#credits)
- [Acknowledgements](#acknowledgements)

---

## What it is

A Raspberry Pi boots the Circle bare metal environment, which brings up the
framebuffer, USB, the SD card and an audio device. On top of that runs
**DOSBox-core** - the libretro fork of DOSBox - driven by a frontend written for
this port. The kernel image is a single file of about 6 MB, named after the board
it targets (`kernel8-rpi4.img` on a Pi 4).

What works today:

| Feature | State |
|---|---|
| DOS shell, `C:`/`D:` drives from the card | works |
| `dosbox.conf` read from the card, `[autoexec]` honoured | works |
| VGA text and graphics modes, scaling and aspect ratio | works |
| Sound Blaster, Adlib, PC speaker (HDMI or 3.5 mm jack) | works |
| Dynamic recompiler (JIT), selectable from `dosbox.conf` | works |
| USB keyboard, mouse, gamepads (HID) | works |
| ARM clock governor, 600 MHz at the DOS prompt | works |
| Status panel, screenshots, safe shutdown | works |
| MIDI with a SoundFont (`.sf2`) over MPU-401 | works |
| Ethernet & Wi-Fi networking (DHCP / static IP) and IPX over UDP | works |
| Built-in BIOS-style Setup utility (`F2`/`DEL` at boot, `Ctrl+F1` in DOS) | works |
| MT-32 / MT-32 ROM | not implemented (no MT-32 emulation on bare metal) |
| CD and floppy images on the card (`IMGMOUNT`) | works |
| USB CD-ROM drive | ISO 9660 data discs, audio CDs and mixed-mode CD audio |
| USB flash drive | FAT12/FAT16/FAT32 files mounted as a DOS hard drive |
| Dial-up modem | not implemented |
| Voodoo / 3dfx | not implemented |

The emulated machine is a 486DX2-66 (24000 cycles, 0.5 % above 23880) unless
changed at runtime or in `[autoexec]`.

## Hardware

Any Raspberry Pi from the 3 onwards, and later models as Circle supports them.
The board is chosen at build time with `RASPPI`, and the same source tree covers
all of them:

| `RASPPI` | Boards | Kernel image |
|---|---|---|
| `3` | Pi 3, Pi 3+, Zero 2 W | `kernel8.img` |
| `4` | **default**: Pi 4, Pi 400, CM4 | `kernel8-rpi4.img` |
| `5` | Pi 5, Pi 500, CM5 | `kernel_2712.img` |

The minimum is a board with 1 GB of RAM; 2 GB or more is comfortable, because the
frame buffer and the emulator's memory come out of the same pool.

Beyond the board:

* A microSD card, 2 GB or more, FAT32, single partition. **Once written, the card
  is plain FAT32**, so games, `dosbox.conf` and `boot.conf` can be edited from any
  computer - Windows, macOS or Linux - with no special tools. The Linux host is
  only needed to *build* the kernel and to *write* the card the first time.
* An HDMI display and a USB keyboard. A mouse and a gamepad are optional.
* No fan required: the governor keeps the SoC at 600 MHz whenever nothing is
  being emulated.

Tested on **Raspberry Pi 3**, **Raspberry Pi 4B** and **Raspberry Pi 400** with
a 1080p HDMI panel (and built for Raspberry Pi 5).

## Quick rebuild

If everything is already set up on this machine:

```bash
make                       # build kernel8-rpi4.img
make card-check            # show what a card update would change
make card-update           # write a card that already boots, keeping dos/
```

From an empty checkout, the whole sequence is [Building from
scratch](#building-from-scratch) below. It takes between 30 and 90 minutes, most
of it compiling libc++.

## Build environment

### Host

A Linux x86_64 machine. Tested on CachyOS/Arch; the Debian/Ubuntu commands are
given alongside.

| Package | Why |
|---|---|
| `git` | fetching Circle, circle-stdlib and DOSBox-core |
| `make` | the build itself |
| `python3` | the source-list check and the generated host tests |
| `mtools`, `dosfstools` | writing the FAT32 card |
| `parted` | partitioning the card |
| `curl` | downloading the toolchain |

```bash
# Arch / CachyOS
sudo pacman -S --needed base-devel git python mtools dosfstools parted curl

# Debian / Ubuntu
sudo apt install build-essential git python3 mtools dosfstools parted curl
```

About 8 GB of disk for the build trees and the toolchain.

### Cross toolchain

**Arm GNU Toolchain for the AArch64 ELF bare-metal target**, prefix
`aarch64-none-elf-`, version **15.2 or newer**. This is not negotiable: the
libc++ that circle-stdlib builds uses compiler builtins (`__is_array`,
`__has_feature`, `__builtin_operator_new`) that GCC 13 and 14 do not have, and
the build fails thousands of lines deep inside libc++ with errors that look like
a broken library.

From <https://developer.arm.com/downloads/-/arm-gnu-toolchain-downloads>, or:

```bash
mkdir -p opt && cd opt
curl -LO https://developer.arm.com/-/media/Files/downloads/gnu/15.2.rel1/binrel/arm-gnu-toolchain-15.2.rel1-x86_64-aarch64-none-elf.tar.xz
tar -xf arm-gnu-toolchain-15.2.rel1-x86_64-aarch64-none-elf.tar.xz
```

It lives **inside the project**, in `opt/`, which is in `.gitignore`. Nothing is
written to `$HOME` and `$PATH` is not modified: the `Makefile` prepends
`opt/arm-gnu-toolchain-*/bin` for its own invocation, and `make version` prints
which compiler it is using. To use a toolchain from somewhere else:

```bash
make TOOLCHAIN_DIR=/path/with/arm-gnu-toolchain-*
```

Do **not** use the `gcc-aarch64-linux-gnu` package or the `aarch64-none-elf-gcc`
from most distributions: those are GCC 13/14 and the build will fail.

## Building from scratch

```bash
git clone https://github.com/mmoroca/baremetaldos.git
cd baremetaldos          # the directory is named after the repository
chmod +x scripts/*.sh scripts/hostcheck/*.sh
```

The `chmod` is not optional and it is worth knowing why: git only keeps the
executable bit on the files that were committed with it, and a checkout that
lost it produces scripts that answer `Permission denied` - or, on a filesystem
that does not store the bit at all, scripts that do not start. Doing it once
after cloning costs nothing and removes a class of confusing failures.

**1. Fetch and build Circle, newlib and libc++** (30-60 minutes, the long part):

```bash
./scripts/setup.sh              # Pi 3, 4 family or 5 by RASPPI, default 4
RASPPI=3 ./scripts/setup.sh     # Pi 3 / Zero 2 W
RASPPI=5 ./scripts/setup.sh     # Pi 5
```

The script checks the toolchain, clones `circle-stdlib` with its submodules into
`third_party/`, configures it with libc++, a 64 MB kernel and multi-core support,
and builds it. If the toolchain is missing it prints the two commands that fetch
one into `opt/` and stops.

**2. Fetch DOSBox-core** at the pinned revision:

```bash
make fetch
make check-rev        # confirms the revision the port expects
```

**3. Build the kernel image:**

```bash
rm -rf build
make -j"$(nproc)"
```

The result is `kernel8-rpi4.img` in the repository root (on `RASPPI=3` it is
`kernel8.img`, on `RASPPI=5` it is `kernel_2712.img`). `make version` prints the
snapshot stamp, the Makefile hash and the state of `third_party/`.

For the 3.5 mm jack instead of HDMI audio:

```bash
make AUDIO_DEVICE=pwm
```

### The Pi 4 ARM stub

Circle needs `armstub8-rpi4.bin` next to `config.txt` on a Pi 4. `make-sd.sh`
fetches the firmware, builds the stub and copies it, so a card written with that
script needs nothing else. If you are assembling a card by hand:

```bash
make -C third_party/circle-stdlib/libs/circle/boot armstub64
cp third_party/circle-stdlib/libs/circle/boot/armstub8-rpi4.bin sd/
```

## Putting it on a card

Two paths, and the order matters: **first write a card from nothing, then update
it** without destroying anything. Both need the card inserted in the computer and
**mounted** - the scripts take a block device (`/dev/sdX`) or a mount point, and
on Windows use a tool such as Rufus, balenaEtcher or Win32DiskImager for the first
write.

> **Find the right device first.** `/dev/sdX` in the commands below is the card,
> not your hard disk. `lsblk` (Linux) or `diskutil list` (macOS) before, always;
> a wrong letter here destroys the wrong disk.

### 1. A card from nothing

**Destructive: partitions and formats the device.** It is deliberately not a
`make` goal, so it can never be one keystroke away from `make`.

```bash
./scripts/make-sd.sh --stage ./sdcard     # assemble the tree first, look at it
sudo ./scripts/make-sd.sh /dev/sdX        # then write it to the card
```

`--stage` is worth the extra step: it produces exactly the files a card needs in
a local directory, so you can check them before anything is partitioned.

The script partitions the card as **one FAT32 partition**, copies the kernel, the
firmware files and the contents of `sd/`, and leaves it ready to boot. The layout
is:

```
/                      boot.conf, config.txt, cmdline.txt, kernel*.img, firmware
/dosbox/               dosbox.conf, saves/, system/soundfonts/
/dos/                  games and programs - empty; put them here yourself
/firmware/             optional Broadcom brcmfmac* blobs (only for Wi-Fi)
/wpa_supplicant.conf   optional; if present, selects Wi-Fi instead of Ethernet
```

Unmount the card, put it in the Pi and power it on. The emulator starts at the
`C:` prompt.

### 2. A card that already boots

This is the everyday path after a new kernel has been built. It replaces the
kernel, adds anything missing, and **never deletes** `dos/`, `dosbox/saves` or
anything edited by hand:

```bash
make card-check      # print the plan, write nothing
make card-update     # do it
```

or directly, with the card mounted:

```bash
./scripts/update-sd.sh --dry-run
./scripts/update-sd.sh
./scripts/update-sd.sh --sdcard /run/media/$USER/DOSBOX
```

A card can also carry the kernel of **every** board: `config.txt` selects one per
model (`[pi3]`, `[pi4]`, `[pi5]`), so a single card boots a Pi 3, a Pi 4/400 and
a Pi 5 if all three images (`kernel8.img`, `kernel8-rpi4.img`, `kernel_2712.img`)
are placed in the root. `scripts/make-sd.sh` stages the kernel for the board you
built (`RASPPI=3|4|5`); to build a multi-board card, copy the extra `kernel*.img`
files built in their own board trees into the card root.

Each kernel has to come from a build of its own board: Circle is board-specific
at compile time (`-DRASPPI` and `-mcpu` come from `Rules.mk`, and
`circle-stdlib`'s `configure -r` decides the same in `Config.mk`), so one build
cannot produce another board's kernel. `make-sd.sh` checks that the `kernel=`
line in `config.txt` for the active board names a file that is on the card.

### 3. After that, any computer will do

The card is plain FAT32 with no special structure, so once it has been written it
can be edited from **any** machine - Windows, macOS or Linux:

* `boot.conf`, `config.txt` and `cmdline.txt` live in the root and are text;
* `dosbox.conf` is plain text in `/dosbox/`, and its `[autoexec]` section is where
  the drives are mounted;
* games and programs are files and directories in `/dos/`, copied like any other
  file.

No Linux host, no toolchain and no scripts are needed for any of that. The Linux
machine is only needed to build the kernel and to write a card the first time.

## BM-DOS Setup Utility

You do not need a PC to configure BM-DOS. Press **`F2`** or **`DEL`** during the
boot prompt (`Press F2 or DEL to enter Setup...`), or press **`Ctrl+F1`** from
inside DOS, to open the built-in AMI-style blue-and-grey **BM-DOS Setup Utility**.

It scales cleanly across every supported resolution (`640x480` 1:1 up to
`1920x1080`) and organises the safe, everyday settings across six tabs:

* **System:** Display Resolution (updates both `boot.conf` and `cmdline.txt`),
  Disable Overscan (`config.txt`), Boot Log (`off`/`quiet`/`auto`), Keyboard
  Layout (updates both `cmdline.txt` and `KEYB` in `[autoexec]`), CPU Max Clock
  and SoC Thermal Limit (`65`–`78` °C).
* **Hardware:** CPU Core (`dynamic`/`auto`/`normal`), CPU Cycles (`6000`–`60000`),
  Cycle Step (`Ctrl+F11`/`Ctrl+F12`), Memory Size (`4`–`64` MB), XMS, EMS and UMB.
* **Video/Audio:** Video Card (`svga_s3`, `vgaonly`, `ega`, `cga`, `tandy`,
  `hercules`, `vesa_nolfb`, `vesa_oldvbe`), Joystick (`none`/`auto`/`2axis`/`4axis`),
  Sound Blaster (plus read-only Port/IRQ/DMA display), PC Speaker, Gravis
  Ultrasound (plus read-only Port/IRQ/DMA display), Tandy Sound, and automatic
  `.sf2` MIDI SoundFont picker from `/dosbox/system/soundfonts/`.
* **Network:** DHCP / Static IP / Off, Ethernet vs Wi-Fi (`country`, `SSID`,
  `PSK` written to `/wpa_supplicant.conf`, or renamed to `.disabled` when
  switching back to Ethernet so credentials are kept), and IPX Tunneling.
* **Autoexec:** toggle `Run C:\AUTOEXEC.BAT` and add, edit, delete or reorder
  commands in `[autoexec]`.
* **Save & Exit:** **F10** writes only the modified files non-destructively
  (preserving comments and advanced keys), flushes the SD card and reboots;
  **F9** loads board-tuned defaults (Pi 3, Pi 4/400 or Pi 5) while keeping your
  Network, Wi-Fi, Keyboard Layout and Autoexec; **ESC** exits without saving.

<table>
  <tr>
    <td align="center" width="50%"><img src="images/SHOT0006.png" alt="BM-DOS Setup Utility — System"><br><sub><b>System</b></sub></td>
    <td align="center" width="50%"><img src="images/SHOT0007.png" alt="BM-DOS Setup Utility — Hardware"><br><sub><b>Hardware</b></sub></td>
  </tr>
  <tr>
    <td align="center" width="50%"><img src="images/SHOT0008.png" alt="BM-DOS Setup Utility — Video/Audio"><br><sub><b>Video/Audio</b></sub></td>
    <td align="center" width="50%"><img src="images/SHOT0009.png" alt="BM-DOS Setup Utility — Network"><br><sub><b>Network</b></sub></td>
  </tr>
  <tr>
    <td align="center" width="50%"><img src="images/SHOT0010.png" alt="BM-DOS Setup Utility — Autoexec"><br><sub><b>Autoexec</b></sub></td>
    <td align="center" width="50%"><img src="images/SHOT0011.png" alt="BM-DOS Setup Utility — Save &amp; Exit"><br><sub><b>Save &amp; Exit</b></sub></td>
  </tr>
</table>

## Configuration: `boot.conf`

`/boot.conf` on the first partition of the card holds the settings that belong to
the **port** rather than to DOSBox. It is read by the kernel itself, before
anything else is set up, which is why it is a separate file: the display mode has
to be chosen before the framebuffer exists, and `dosbox.conf` is parsed much
later by DOSBox.

The format is one `key = value` per line, `#` starts a comment, unknown keys are
ignored **and reported in the log**, and a missing file is not an error - every
value has a default. A malformed file cannot make the board fail to boot; that is
deliberate.

### `display = WIDTHxHEIGHT`

**This is the one value the scripts take from this file**, and it depends on which
board the card is in. What it does is set `width=` / `height=` in `cmdline.txt`
when a card is made or updated - and `cmdline.txt` is what actually decides, see
the note below and [Configuration: `cmdline.txt`](#configuration-cmdlinetxt). The framebuffer is where DOSBox's output is converted and
copied, so the per-frame cost is proportional to this and not to the size of the
emulated screen: every extra pixel is paid for on every frame, and on the
smaller boards that is where the frame rate goes.

| Board | Start at | Why | May go up to |
|---|---|---|---|
| **Pi 3** | **`640x480`** | VGA 1:1 with minimal scaling cost: holds 70 fps in *Monkey Island* (20000 cycles) and smooth DOOM IPX (14000 cycles) | `800x600` for light games |
| **Pi 4 / Pi 400** | **`1280x720`** | default: sharp on a 1080p panel, holds 70 fps at 24000 cycles with the fast scaler and async DMA | `1920x1080` on lighter games |
| **Pi 5 and later** | **`1280x720` and up** | plenty of headroom for scaling and copy | `1920x1080` |

The other two values exist for a reason:

| Value | When |
|---|---|
| `1920x1080` | native on a 1080p panel; the most pixels to copy |
| `1024x768` | 4:3 monitors and VGA-era games |
| `800x600` | lighter 4:3 mode for slower boards or demanding games |

If the mode is refused, the next one down is tried automatically, so an
unsupported value cannot leave a black screen.

> **`cmdline.txt` has the last word.** Circle creates its own console framebuffer
> before this port creates its own, and its size comes from `width=` / `height=` in
> `cmdline.txt`, not from here. Two different geometries mean a mode change at run
> time, which is what used to leave the screen covered in garbage. So the console
> wins: the port follows whatever `cmdline.txt` gave it, and if this line says
> something else the boot carries on anyway and the log says which file was used -
> see [Configuration: `cmdline.txt`](#configuration-cmdlinetxt). The scripts write
> this line into `cmdline.txt` when the card is built, which is why it is still
> worth editing here and re-running `scripts/update-sd.sh`; for a card that already
> exists, `cmdline.txt` is authoritative.

> **Note on the status panel width.** Press **`PetSis`** to cycle through 4 panel
> views: **Basic** (~54 chars, fits `640x480`), **Perf+Audio** (~66–78 chars,
> fits `640x480`), **Full** (~134–150 chars, fits `1280x720`+) and **Off**. Both
> compact views keep the trailing `net <IP>` field whenever networking is active,
> so you can always see your IP even at `640x480`.

### `boot_log = auto | quiet | off`

Controls boot logging on screen and to `log_file` (the BM-DOS welcome box always
appears during boot):

* **`off`** (default in `sd/boot.conf`): clean boot — welcome box only, no
  progress lines on screen, and **no log file written to the SD card**. Boot
  failures still print so an error cannot look like a dead board.
* **`quiet`**: welcome box, this port's progress lines and SD `log_file`, hiding
  the ~40 config lines emitted by DOSBox-core.
* **`auto`**: everything (port progress, core log and SD `log_file`). Useful when
  diagnosing an issue.

### `log_file = off | PATH`

Mirrors Circle's full log (port, network, WLAN, audio and core messages) to a
file on the SD card, overwritten on each boot, buffered (4 KB / 2 s) so it does
not stall emulation and flushed on clean shutdown.

* Active when `boot_log` is `quiet` or `auto` (`sd/boot.conf` ships
  `log_file = SD:/dosbox.log`, which stays inactive while `boot_log = off`).
* Set `log_file = off` if you want on-screen `boot_log` without writing a file to
  the SD card.

### `net = dhcp | off`, `ip`, `netmask`, `gateway`

Configures Circle's TCP/IP stack and DOSBox IPX networking:

* `net = dhcp` (default): request an IPv4 address via DHCP.
* `net = off`: do not start the network stack at all.
* `ip = 192.168.1.50`: setting an `ip =` switches off DHCP automatically (`netmask`
  defaults to `255.255.255.0` if omitted; `gateway` is optional).

Ethernet vs Wi-Fi is chosen automatically from the SD card (see
[Networking and IPX](#networking-and-ipx)).

### `cpu_max_mhz = N`

The ceiling the clock governor may use, in MHz. The governor builds its levels
from the board firmware's own min/max (for example `600/1200` on Pi 3,
`600/1500` on Pi 4B, `600/1500/1800` on Pi 400, `600/1500/2400` on Pi 5) and
scales down only when the lower clock can hold the current workload comfortably.
`0` (the default) lets the firmware decide what the board can do. It is a ceiling,
not a fixed speed: the governor still drops to 600 MHz at an idle DOS prompt.

### Choosing the emulated CPU speed (cycles)

`display` decides the cost of *drawing*; `cycles` decides the cost of
*emulating*. They are the two numbers that make the difference between a game
that runs smoothly and one that stutters.

The default at boot is **24000 cycles** (486DX2-66 class, comfortable on Pi 4 /
Pi 400 and Pi 5), and `cycleup`/`cycledown` in `dosbox/dosbox.conf` are `2000` so
one key press is roughly one machine generation. On a **Pi 3**, `14000` to `20000`
is the practical range (e.g. `14000` for DOOM in IPX multiplayer, `20000` for
*Monkey Island*).

How to change cycles:

- **In BM-DOS Setup:** press **`F2`/`DEL`** at boot (or **`Ctrl+F1`** in DOS) and
  adjust **Hardware → CPU Cycles** (`6000`–`60000`), then press **F10**.
- **Live:** **Ctrl+F11 / Ctrl+F12** move the cycle count in steps of `cycleup` /
  `cycledown` (`2000` with the shipped file).
- **In `/dosbox/dosbox.conf`:** edit `[cpu] cycles=fixed N` directly (honoured at
  startup via `dosbox_core_option_handling = "disable"` in
  `src/platform/bare_coreopts.h`), or run `config -set cycles=fixed N` at `C:\>`.

Target cycle counts, by emulated CPU. These are the figures DOSBox's own
documentation uses for `cycles` in `fixed` mode:

| Emulated CPU | MHz | cycles |
|---|---|---|
| 386DX | 25 | 4595 |
| 386DX | 33 | 6075 |
| 486DX | 33 | 12019 |
| 486DX2 | 66 | 23880 |
| 486DX4 | 100 | 33445 |
| 486DX5 | 133 | 47810 |
| Pentium | 60 | 31545 |
| Pentium | 66 | 35620 |
| Pentium | 75 | 43500 |
| Pentium | 90 | 52000 |
| Pentium | 100 | 60000 |
| Pentium | 120 | 74000 |

How to use it: pick the machine the game expects, try the value live with
Ctrl+F11/F12 until it *feels* right, and save it in **BM-DOS Setup** or in
`[cpu] cycles=fixed N` of `/dosbox/dosbox.conf`. If the panel shows `pace` well
below what the mode refreshes at (`W`), the emulated machine is being asked for
more than the host can give, and the answer is fewer cycles or a smaller
`display` - in that order.

### `mode = auto | performance | powersave`

Parsed and validated, but not applied yet: it would mean overriding the governor,
which is not in this milestone. Setting anything other than `auto` produces a
warning in the log.

### What is deliberately *not* in `boot.conf`

* **The frame rate.** The core announces the refresh rate of its own video mode
  and the port obeys it. Forcing a number here would fight the emulation: a DOS
  text mode runs at 70 Hz, and pinning it to 60 makes the emulated machine run 17 %
  slower.
* **The aspect ratio and the scaling.** Decided by the core (4:3 for everything
  that matters) and respected by the scaler.
* **The CPU clock itself.** That is the governor's job, and pinning `arm_freq` in
  `config.txt` would take the decision away from it.

## Configuration: `cmdline.txt`

`cmdline.txt` is **not this port's file**: it is Circle's, and the firmware hands
it over as the kernel's command line. What it sets is everything that has to be
decided before or outside DOSBox, and the display mode is the one that matters
most here, because it is the size of the framebuffer everything is drawn into.

**It is one line, and only spaces separate options.** Circle does not read the
file from the card: it asks the firmware for it (`PROPTAG_GET_COMMAND_LINE`) and
splits the answer on `' '` - Circle's `doc/cmdline.txt`: *"Multiple options must
be placed on a single line delimited by a space character"*. Newlines and `#`
comments are **data**: a commented-out option is not an option, it is part of the
value of the one before it. Above 2048 bytes the whole string does not fit the
buffer the firmware tag declares, `CKernelOptions` gives up, and **every option in
the file** is ignored without a word. `scripts/make-sd.sh` and
`scripts/update-sd.sh` therefore collapse whatever they find into one line and
refuse to write a file that reaches 2048 bytes.

The card this project builds carries:

```
loglevel=4 logdev=tty1 keymap=es usbpowerdelay=500 width=1280 height=720 socmaxtemp=75
```

That is 87 bytes. `width=` and `height=` are rewritten from `boot.conf` every time
a card is made or updated.

### The options that matter for this port

| Option | Values | What it does here |
|---|---|---|
| `width=` / `height=` | up to `1920` / `1080` | **The display mode, and it wins over `boot.conf`.** These are the pixels the port converts every emulated frame into, so the per-frame cost is proportional to them. Unset, Circle asks the firmware for the display's own size, which arrives with the overscan border already subtracted. See the table of modes by board [above](#configuration-bootconf). |
| `loglevel=` | `0` panic ... `4` debug, `5` trace | **A ceiling on severity, not a filter on destination.** `4` (the default) shows everything up to debug; `0` shows only panics. It does *not* choose where the log goes - `boot_log = off` / `quiet` in `boot.conf` controls what is painted on screen, and `log_file = off` controls `SD:/dosbox.log`. |
| `logdev=` | `tty1` (screen), `ttyS1` (UART) | Where Circle's logger writes. `tty1` on a board with no serial cable attached. On a Pi 5 the UART is `ttyS11`. |
| `keymap=` | `DE` `DV` `ES` `FR` `IT` `UK` `US` | The **physical** layout Circle decodes, so that the USB report for the key marked `ñ` becomes the right one. It has nothing to do with the layout DOSBox sends to the emulated machine, which stays US unless `KEYB` / `keyboardlayout` says otherwise in `dosbox.conf`. This port feeds DOSBox with USB usage codes and never consults Circle's keymap, so the line is set for the console layer (Circle's logger, and the terminal) rather than for the emulated machine. |
| `usbpowerdelay=` | `200` ... `8000` ms | Delay between powering a port and talking to the device. `500` is the value here; raise it if a keyboard or a stick is missed at boot on a board with a hub. |
| `socmaxtemp=` | `40` ... `78` C | The temperature the port's governor treats as a thermal veto: at or above it, the clock steps down one level (at most one step every 2 s) and stays below top speed until it cools. **Keep it in `40`..`78`**: Circle's `CKernelOptions` rejects any value above `78` and silently falls back to **`60` C**, which triggers premature throttling. The card ships `75`. |

### The rest of Circle's options

Circle accepts many more, and they are documented where they are implemented -
`doc/cmdline.txt` in the Circle you built against
(<https://github.com/rsta2/circle/blob/master/doc/cmdline.txt>). They reach
hardware this port does not use on purpose: USB MIDI boost, touchscreen
calibration, the WM8960 codec, an I2S DAC, `gpiofanpin` for a case fan,
`usbspeed=full`, `usbignore`. None of them is needed to boot a card built by these
scripts, and none is set.

Two are worth knowing about even so, because they explain what this port does
**not** use:

* **`fast=true`** asks Circle's own `CCPUThrottle` for the maximum clock. There is
  no `CCPUThrottle` in this kernel: the clock is the governor's job (see
  [The status panel](#the-status-panel) and the Pi 3 note under
  [Troubleshooting](#troubleshooting)), so the key does nothing here.
* **`sounddev=`** picks Circle's sound device. This port opens its devices in order
  - HDMI, then PWM (the jack), then I2S - and takes the first that starts, because
  a device that constructs successfully is not a device that makes a noise. To
  force the jack, build with `make AUDIO_DEVICE=pwm`.

## Configuration: `config.txt` and `dosbox.conf`

`sd/config.txt` is the firmware's file: it selects the kernel image per Pi model,
fixes the HDMI mode, enables the audio subsystem, disables overscan and sets the
clock and voltage ceilings the firmware will allow. It intentionally sets no
`arm_freq`: the governor owns the clock, and pinning it would take the decision
away from it.

`sd/dosbox.conf` is the emulator's file, with DOSBox's own syntax:

* **`[cpu] cycles` is what decides whether a game is playable.** There is a full
  table of target values by emulated CPU in the `boot.conf` section above, and
  Ctrl+F11 / Ctrl+F12 change it while the machine runs.
* **`MOUNT C /dos` reports what is actually left on the card.** `DIR` asks the card
  through FatFs every time it prints "bytes free", so the number goes down as it fills
  and `-freesize` is not needed. DOS takes those numbers in 16-bit registers (INT 21h
  AH=36h), so a card with more than 65535 clusters is described in coarser ones -2 GiB
  with 4 KB clusters shows as 58254 clusters of 36 KB, and the figure is right to
  within one of them-; above about 8.5 GB it stops at DOS's own ceiling (65535
  clusters of 255 sectors). With no card, the old fixed figures stand. `-freesize`
  and `-size` are untouched and still win: a mount line that carries either of them
  is never answered by the card.
* **`core = dynamic|auto|normal`** selects the JIT. `dynamic` is the shipped
  default in `sd/dosbox.conf` and uses the AArch64 dynamic recompiler in both
  real and protected mode. `auto` uses the interpreter in real mode and switches
  to the JIT in protected mode; `normal` forces the interpreter (useful if a
  particular game misbehaves under the JIT).
* **`[ipx] ipx=true`** enables DOSBox's built-in IPX-over-UDP tunneling (enabled
  by default in `sd/dosbox.conf`; see [Networking and IPX](#networking-and-ipx)).
## MIDI with a SoundFont

A DOS game that asks for **General MIDI** on the MPU-401 gets real instruments
read from a `.sf2` file (SoundFont) on the card, instead of the Sound Blaster's
OPL music.  The synthesiser is **TinySoundFont** (`tsf.h`), compiled into the
kernel; the SoundFont is never copied to RAM whole - it is read from the SD in
64 KB blocks while it is parsed.

### Turning it on

1. Copy the `.sf2` to `/dosbox/system/soundfonts/` on the card (or anywhere
   else: see the path table).
2. In `dosbox.conf`:

```ini
[midi]
mpu401=intelligent
midiconfig=GeneralUser-GS.sf2
```

No SoundFont ships in the image: they range from 1 MB to several hundred MB and
each has its own licence.  Without `mpu401` or without `midiconfig` the port does
nothing and the music stays with the Sound Blaster, which is the default.

`midiconfig` does **not** configure an external MIDI module as it does on a PC
DOSBox: here it is the name (or the path) of the `.sf2`.  The `mididevice` key is
not read by this port.

### What `midiconfig` accepts

| You write | Where it looks, in this order |
|---|---|
| `SD:/music/my.sf2` | that path, and the same one without the `SD:` prefix |
| `/music/my.sf2` | `SD:/music/my.sf2`, then `/music/my.sf2` |
| `my.sf2` | `SD:/dosbox/system/soundfonts/my.sf2`, `/dosbox/system/soundfonts/my.sf2`, `SD:/my.sf2` |

Leading and trailing spaces are ignored.

### What you see on screen

The SoundFont is loaded once per boot, before the game starts, and leaves these
lines:

```text
Found midi soundfont, loading...
SF2 31559 KB: 8.4 MB/s, 3836 ms SD, 602 ms tsf
MIDI: loaded 'SD:/dosbox/system/soundfonts/GeneralUser-GS.sf2' (237 presets, 44100 Hz)
```

`MB/s`, `ms SD` and `ms tsf` separate the trip to the card from the parse: if
`ms tsf` is small and `ms SD` is huge, the file is big and the card is slow, and
nothing is wrong.  The line appears **once per boot**; the core's second
initialisation pass reuses the synthesiser already in RAM.

`MIXER /LISTMIDI` at the DOS prompt should list the channel:

```text
  TSF   SD:/dosbox/system/soundfonts/GeneralUser-GS.sf2 (237 presets)
```

### How much RAM it needs

TinySoundFont turns every 16-bit sample into a `float`, so the instrument costs
**twice the size of the file** plus a margin; the port's check asks for two and a
half times the file (for the 31 559 KB used in the measurements, about 77 MB).
On this board the heap **does not return NULL when it fills up**: Circle panics
with the 256 KB reserve of the low heap, so the port asks how much is free before
it starts and, if the file does not fit, it says so and carries on without MIDI:

```text
MIDI: 'SD:/dosbox/system/soundfonts/huge.sf2' too large for available RAM, not loading it
```

The game keeps its OPL music.  There is no "recommended" size: the limit is
whatever memory is free on that boot, and the port asks instead of assuming.
Measured on the board: a 31 559 KB `.sf2` (GeneralUser GS) fits and loads in 3.8 s.

### Card errors (and whether it is wear)

Now and then a read can fail in the middle of the file:

```text
MIDI: SD read retried at 15168 KB (errno 5)
SF2 31559 KB: 8.2 MB/s, 3901 ms SD, 604 ms tsf, 1 block retries
```

That is an **I/O** cut from the card (`errno 5`, `EIO`), not the port: the reader
asks for a block, the card does not deliver it, and the port asks again - in
smaller pieces - before giving up.  If the retry works the load continues
without re-reading the whole file; only the notice appears.

The three numbers that say whether the card is getting worse are the **retried
block count**, the **position** in the notice (`at N KB`) and the `MB/s`.  Same
file, same boot, same card: if the count grows from one boot to the next, or the
notice always appears at the same KB, it is the card or its contact; if one day
it disappears, it was a bad contact.  If retries are not enough, the port falls
back to the slow read path, says so, and finishes loading anyway:

```text
MIDI: SF2 read stopped at 15168 of 31559 KB (errno 5)
MIDI: block reader failed, retrying the plain way
SF2 31559 KB: 3.2 MB/s, 9863 ms SD, 501 ms tsf (plain)
```

### What it does not do

- **MT-32**: there is no MT-32 emulation and no ROM loading.  Games written for
  the MT-32 get General MIDI instruments, which is not the same thing.
- **Chorus and reverb**: the TinySoundFont copy inside has neither (those
  functions do not exist in `tsf.h`), so the SoundFont plays dry.
- **Extended GS / XG**: the reset messages (GM System On and GS Reset) and the 16
  channels with the SoundFont's banks are handled; there is no GS/XG remapping
  beyond that.
- **Output to an external MIDI module**: there is no serial or USB MIDI port.

## Networking and IPX

BM-DOS includes Circle's TCP/IP stack (Ethernet and onboard Wi-Fi) and DOSBox's
built-in **IPX-over-UDP** tunnel (`C_IPX=1`, backed by Circle's `CSocket` in
`src/platform/bare_sdlnet.cpp`). A BM-DOS board can play LAN multiplayer games
against other BM-DOS boards (Pi 3, Pi 4/400, Pi 5) or desktop DOSBox over the
same local network.

### Ethernet vs Wi-Fi

The interface is chosen automatically from the SD card (`src/platform/bare_net.cpp`):

* **No `/wpa_supplicant.conf` on the card** -> **Ethernet**.
* **`/wpa_supplicant.conf` present in the root of the card** -> **Wi-Fi (WLAN)**.

To use Wi-Fi, you need two things on the SD card:

1. **Broadcom WLAN firmware** in `/firmware/` (fetched from Circle's Makefile):
   ```bash
   make -C third_party/circle-stdlib/libs/circle/addon/wlan/firmware
   # copy the brcmfmac* files into /firmware/ on the SD card
   ```
   (Each Pi revision loads the blob matching its chip: e.g. `brcmfmac43430-sdio.*`
   on Pi 3, `brcmfmac43455-sdio.*` on Pi 4B / Pi 5, `brcmfmac43456-sdio.*` on Pi 400.)
2. **`/wpa_supplicant.conf`** in the root of the SD card, with a top-level
   `country=` line (required by Circle's supplicant):
   ```conf
   country=ES
   network={
       ssid="MyNetwork"
       psk="MyPassword"
   }
   ```

By default `boot.conf` uses `net = dhcp` and starts the link in the background so
a missing cable or slow router never blocks booting into DOS. Press **`PetSis`**
to watch the status panel transition from `net ...` -> `net DHCP...` ->
`net 192.168.x.x`. To use a static IPv4 address instead, uncomment `ip =` (and
optionally `netmask =` / `gateway =`) in `/boot.conf`; to disable networking
altogether, set `net = off`.

### Playing over IPX

`sd/dosbox.conf` ships with `[ipx] ipx=true`. Inside DOS:

```dos
rem On the host machine (opens UDP port 213):
IPXNET STARTSERVER

rem On each client machine (use the IP shown by PetSis on the host):
IPXNET CONNECT 192.168.1.50

rem Optional diagnostics:
IPXNET STATUS
IPXNET PING
```

Once connected, launch the game's IPX network setup (for example `IPXSETUP.EXE`
in DOOM). Verified on real hardware across Pi 3, Pi 4B and Pi 400.

## USB flash drives (`MOUNT`)

Connect a FAT12, FAT16 or FAT32 USB mass-storage stick before booting, then:

```dos
MOUNT -usb
MOUNT E USB1
E:
DIR
```

The stick's existing files are available for reading and writing. `USB1`,
`USB2` and `USB3` select the first three USB disks; optical drives have their
own `USBCD` numbering. `MOUNT E USB1 -t hdd` is equivalent. You can also mount
a directory, for example `MOUNT E "USB1:/DOS Games"`, or add `-label GAMES`.
`MOUNT` without arguments lists the mounted DOS drives.

Both a whole-device FAT filesystem and an MBR containing a FAT partition are
supported; the first usable FAT partition is selected. exFAT, NTFS and GPT
are not supported by this FAT configuration. The mount uses the existing
filesystem and reports its free space through DOS's usual size limits.

Close files, switch to another drive, and use `MOUNT -u E` before removing a
stick. Unmount refuses open DOS files and retains the mount if flushing fails.
If the same stick is mounted under several letters, unmount all of them.
Ctrl+F9 also flushes mounted USB volumes during shutdown.

## USB CD-ROM and disc images (`IMGMOUNT`)

Connect a USB optical drive that supports Mass Storage Bulk-Only Transport
before booting. Insert an ISO 9660 data disc, then mount it at the DOS prompt:

```dos
IMGMOUNT D USBCD1 -t cdrom
DIR D:\
```

`USBCD1` is the first detected optical drive. Additional drives are numbered
`USBCD2`, and so on. DOS directory queries detect disc changes and reload the
volume label, root directory and cached sectors, including when both discs
have the same capacity. An empty or loading drive returns a read error; retry
after the replacement disc is ready. Close files before changing discs.
You can also unmount with `IMGMOUNT -u D` and mount the next disc explicitly.
Physical drives support read-only ISO 9660 data access and digital CD audio.
Discs may contain up to 99 tracks; a mixed-mode disc's filesystem must be on
the first track. The data-disc size limit remains 2 GiB.

Audio is mixed into the Pi's configured sound output through the `CDAUDIO`
channel. Games can control playback through MSCDEX.

While audible PCM is being produced, the governor keeps CPU headroom even on a
static DOS screen, subject to the configured clock ceiling and thermal veto.
Audio output starts with an 80 ms prebuffer and retains partial device writes.
Unchanged video frames reuse the displayed picture, avoiding repeated scaling
and DMA uploads while audio needs CPU time.
Audio is submitted from the mixer in roughly 10 ms batches, independently of
video updates. Startup prebuffering runs once; an empty device queue never
holds back new audio, because DMA buffers may still be playing.
Use `MIXER /AUDIOSTATS` to inspect hardware occupancy, pending frames, dropped
samples, clipping, actual short DMA refills and missing frames, and the largest
gap between audio batches. Counters start at boot; the largest gap may include
pauses in emulation. The queue occupancy excludes samples already in DMA.
To test it directly:

```dos
CDPLAY LIST
CDPLAY PLAY 2
CDPLAY PAUSE
CDPLAY RESUME
CDPLAY STATUS
CDPLAY STOP
```

`CDPLAY` uses drive D: by default; `CDPLAY E: PLAY 2` selects another drive.
`LIST` distinguishes data and audio tracks, and playback rejects data tracks.
Pure audio CDs can be mounted with the same `IMGMOUNT` command. The drive must
support MMC `READ TOC` and `READ CD` digital audio extraction. For USBODE, load
a CUE/BIN or CHD containing audio tracks; a plain ISO contains only data.

For USBODE, wait until the emulator is ready and its disc image is mounted
before booting BM-DOS. If USBODE starts later, keep it powered and connected,
then reboot BM-DOS with Ctrl+Alt+Del before mounting the disc. USB devices
are enumerated during boot.

DOSBox also mounts disc images stored on the SD card.

Paths are **host paths from the root of the card**, not DOS paths:

```dos
IMGMOUNT D /ISO/GAME.ISO -t iso          rem a CD image (ISO9660, or a .cue)
IMGMOUNT A /IMG/DISK.IMG -t floppy       rem a raw floppy image
IMGMOUNT -u D                            rem unmount
```

* `-t iso` for an ISO9660 image or a `.cue`/`.bin` pair - **mount the `.cue`**,
  not the `.bin`.  `-t floppy` for a raw floppy image (the geometry comes from the
  file size).  `-t hdd -fs fat` for a hard disk image.
* The `SD:` prefix works too, but it is Circle's volume name rather than DOSBox
  syntax; `/ISO/GAME.ISO` is the plain form.
* A **relative** name is not relative to the card root: dosbox-core tries it
  first against the directory of the configuration file (`/dosbox/`), so spell the
  path out.
* The images must be raw - a `.zip` inside is not an image.
* A file inside `C:` (that is, under `/dos`) can also be given as `C:\ISO\GAME.ISO`.

Put the lines after `MOUNT C /dos` in `[autoexec]` to have the disc ready at boot.

### What the screen does while a command runs

`COPY`, `IMGMOUNT`, `DELTREE` and the rest of the shell's internal commands are
**host** code: DOSBox runs them inside the emulated `INT 2Eh`, so the emulated CPU
does not execute another instruction until they finish.  No emulated frame is
produced in that time, and after **ten seconds** of that silence this port's watchdog
takes the display back and prints

```
STALL: core silent 21280 ms, 0 hand-backs
STALL: 7297 calls, 7237 frames, 0 dup, 14595 yields
STALL: 0 boundaries/s of which 0 self-driven
STALL: max 21258 ms, driving yes, 0 self-driven, audio 8279125/1805258 q/d
```

That is not a failure, not a reboot and not a memory problem: it is the same
status screen as during boot, replayed from the log, saying that the emulator has
not reached a frame boundary.  The first frame after the command finishes hands the
display back to DOS, so the picture returns by itself.  The first line prints the
measured silence, so `core silent 4120 ms` is also how long the copy took.

The threshold is **ten seconds**, and it was two.  Two was chosen on the grounds
that one frame is 16 ms, so two seconds is far above any legitimate gap - and that
reasoning was wrong, because a shell command *is* such a gap: a copy that took four
seconds flashed these lines over the last two and took the screen away again before
they could be read.  Ten seconds is longer than any copy that finishes, and a real
stall never resumes, so it still gets reported.

Every core call that takes more than 250 ms also leaves a line in the log, which
`PetSis` shows: `HOST: one core call took 4120 ms`.  A shell command is exactly one
call, so that number is the duration of the whole command - and it is the only
clock a copy has, because DOS's own clock does not advance while the emulator is
stopped.  It is what to quote when a copy feels slow: the line, plus the size of
the file, is a speed.

Copying from a CD image is the slowest thing the machine does, and it is slow in a
predictable way: reading the image was one seek plus one 2048-byte read **per CD
sector**, so a 32 KB copy cost sixteen of each, and smaller reads cost
proportionally more.  Read size is the lever - measured on the board, the same
31 MB SoundFont reads at 8.4 MB/s in 64 KB blocks and 3.2 MB/s in 4 KB ones.  Three
patches to dosbox-core bring that lever to `COPY` and to the image reader itself
(see [Patches to third-party code](#patches-to-third-party-code)).  The copy is
done when the prompt comes back and DOS has printed the file name.

Note for the impatient: a **small** file copied from an image is dominated by
per-file work, not by the size of the data - creating the file, one FAT update and
one directory update on the card are three SD commands whatever the file weighs.
That is why an installer writing large files feels fast and a hundred 4 KB files do
not.

## Keys

| Key | What it does |
|---|---|
| `F2` / `DEL` *(at boot)* | open BM-DOS Setup Utility |
| `Ctrl+F1` *(in DOS)* | stop DOSBox and open BM-DOS Setup Utility |
| `PetSis` | cycle status panel (Basic / Perf+Audio / Full / Off) |
| `Ctrl+Alt+Del` | flush SD card and reboot BM-DOS safely |
| `Ctrl+Alt+PetSis` | immediate hardware reboot (emergency) |
| `Ctrl+F9` | shut down safely, then power may be cut |
| `Alt+Pause` | pause / resume the emulated machine |
| `Ctrl+F5` | screenshot to `/DOSBOX/SHOTnnnn.BMP` *(also works in Setup and at the boot prompt)* |
| `Ctrl+F11` / `Ctrl+F12` | emulated cycles, 2000 per press |

Pulling the power is **not** a safe way to stop the machine: FAT on the card and
the SD card's own write cache can leave `dosbox.conf`, a mount or a save file half
written, and there is no filesystem check on a bare metal Pi to repair it
afterwards. `Ctrl+F9` flushes the card, says so on the panel, and only then says
it is safe to cut the power. If the flush fails, it says that instead, with the
card's own error code.

## USB gamepads

BM-DOS supports both Circle's known USB controllers (Xbox 360/One, PlayStation,
Switch, 8BitDo) and generic USB HID gamepads (such as 2-axis SNES-style USB
pads). The behaviour follows `joysticktype` in `[joystick]` of
`/dosbox/dosbox.conf` (also selectable in **BM-DOS Setup -> Video/Audio ->
Joystick**):

| `joysticktype` | DOS game port | Controls |
|---|---|---|
| **`auto` / `2axis`** *(default)* | 2 axes, **2 buttons only** (buttons 0 & 1) | **Left stick & D-pad:** axes 1/2. **Buttons:** only 2 DOS buttons are exposed (Xbox `A`/`B`; on 4-button SNES USB pads, `X`/`Y` mirror `A`/`B` so both common USB wirings work). **Emulated mouse:** right stick moves the cursor, `R`/`RB` = left click, `L`/`LB` = right click, `LT`/`L2` = faster, `RT`/`R2` = slower. |
| **`4axis`** *(or `4axis_2`, `fcs`, `ch`)* | 4 axes, **4 buttons** (buttons 0–3) | **Left stick & D-pad:** axes 1/2. **Right stick:** axes 3/4. **Face buttons** (`A`/`B`/`X`/`Y` on Xbox/PS or the 4 face buttons on SNES USB pads): all 4 DOS buttons independently. **Mouse emulation is disabled.** |
| **`none`** | disabled | Game port stays off even if a USB gamepad is connected. |

> **Tip:** Even with a 2-axis SNES-style USB pad, switching **Joystick** to
> `4axis` in **BM-DOS Setup** unlocks all **4 face buttons** in DOS games that
> support 4-button gamepads (such as *Jazz Jackrabbit*) and disables mouse
> emulation on `L`/`R`.

The built-in libretro virtual keyboard is disabled (BM-DOS assumes a physical
USB keyboard and mouse), and there is no interactive keymapper.

## The status panel

`PetSis` shows one line in a strip at the bottom of the screen that the emulator
never draws over. It is a diagnostic, so it is off by default.

```
Pi 400  4 cores  600 MHz  43C  L0/3 idle over0  pace 70/70 w55% bd70 dup 0  fr 5800us  HDMI 1397/5292  drop 0  net 192.168.1.50
└─┬──┘  └──┬──┘  └──┬───┘  └┬┘  └──────┬──────┘  └───────────┬────────────┘  └──┬──┘  └────┬─────┘  └──┬─┘  └──────┬───────┘
  board  cores   clock    temp   governor            pace and advances       frame cost   audio    dropped     network
```

### `pace R/W` - what was drawn against what the mode refreshes at

`R` is the number of pictures that reached the video callback per second; `W` is
the refresh rate the core announced for the current video mode. **They are two
rates, not a target and a result**, so the fraction is not a percentage of
success: a game running perfectly in a 60 Hz mode prints 60/60, and the same game
running perfectly in 70 Hz prints 70/70.

| On screen | Meaning |
|---|---|
| `pace 70/70` | the mode asks for 70 and gets 70 |
| `pace 34/70` | the mode asks for 70 and only 34 are produced: the host cannot keep up, or the game is paced by something else |
| `pace 24/70 dup 46` | judder: only a third of the frames are new, the rest are repeats |
| `pace 70/70` with `fr 45ms` | paced correctly, but each frame is expensive |

**The rule: `R` should equal `W`, and `W` should be the mode's own rate.**

### `bd N` - how often the emulated machine advanced

`pace` counts **pictures**. `bd` counts **frame boundaries the emulated machine
crossed**, per second. On a machine that is metered correctly the two agree; the
difference between them is what answers "is it running too fast?".

| On screen | Meaning |
|---|---|
| `pace 70/70 bd70` | the frame loop is the metronome: each advance produced its picture |
| `pace 33/70 bd70` | the emulator advances at its own rate and draws too little: it is slow, not fast |
| `pace 33/70 bd140` | **too fast**: the emulated machine advances twice as often as its mode asks for |
| `pace 70/70 bd70 +` | plus, some of those advances happened without the loop asking: nothing in the frame loop can meter those |

### `wNN%` - how much of the second was spent waiting

The fraction of the last wall-clock second the frame loop spent waiting for its
own next frame. A paced machine waits for most of every second (40-90 %) and calls
the emulator with the rest. **0 % means the loop is not metering at all** - but it
also happens legitimately when a frame costs more than the mode's period, so it is
never read on its own.

### `fr NNus` - the cost of one `retro_run()`

Microseconds per call. This is what distinguishes "the core produces one frame per
call" from "the core produces six": on a fast machine it is the difference between
plenty of room and none.

### `lm/max overNNN` - the clock governor

Two levels of three (the board's), then one word:

| Word | Meaning |
|---|---|
| `idle` | nothing is changing on screen; no clock is justified |
| `comf` | the frames are comfortable: the clock may come down |
| `busy` | over budget with a level above: the governor is climbing |
| `max` | over budget at the top level: no clock will help |
| `-` | between comfort and overrun: no evidence either way |

`overNNN` is how many consecutive frames have been over budget. A `max` word over
the DOS prompt means the machine believes it is working while the picture is not
changing, which is a fault worth reporting.

### `dup N`, `drop N`, `HDMI n/m`, `net ...`

`dup` is frames the core asked to repeat (the same picture again) per second;
`drop` is audio samples discarded per second; `HDMI 1397/5292` is the audio
device's queue in hardware frames. Constants are normal. A `drop` that climbs
continuously while the sound stutters is not.

`net` shows the network state: `net off` (`net = off` in `boot.conf`), `net ...`
(bringing up link / Wi-Fi association), `net DHCP...` (link up, waiting for a
DHCP lease), or `net 192.168.x.x` (ready, with the board's IPv4 address).

## How it works

The port is a **libretro frontend** for exactly one core. DOSBox-core was written
as a libretro core, so it expects a host that registers callbacks (video, audio,
input, environment, log) and calls `retro_run()` once per frame. Everything below
that is this port's own:

* `src/kernel.cpp` - the Circle application: boot order, network init, the frame
  loop, the pacer, the status panel.
* `src/platform/bare_libretro.cpp` - the libretro frontend: callbacks, options,
  keys, shutdown.
* `src/platform/bare_video.cpp` - framebuffer, fast scaling, async double-buffered
  DMA present, aspect ratio, panel slots, screenshots.
* `src/platform/bare_audio.cpp` - HDMI and PWM output, resampling.
* `src/platform/bare_thread.cpp` - the single-threaded replacement for
  DOSBox-core's emulator thread, built on Circle's cooperative scheduler.
* `src/platform/bare_sysinfo.cpp` and `governor_policy.h` - the ARM clock
  governor, its level table and proportional comfort rules.
* `src/platform/bare_dynarec.cpp` - the code cache the JIT needs and that bare
  metal does not otherwise provide.
* `src/platform/bare_net.{h,cpp}` and `bare_sdlnet.{h,cpp}` - Ethernet / WLAN
  configuration and the `SDL_net` UDP layer over Circle's `CSocket` for IPX.
* `src/platform/bare_logtee.{h,cpp}` - buffered SD log mirror (`log_file =`).
* `src/platform/bare_freespace.cpp` and `bare_space.h` - real free space on `C:`
  from FatFs `f_getfree()`.
* `src/platform/bare_storage.h` - the card flush, which is what makes `Ctrl+F9` a
  safe way to stop the machine.

Three decisions shape the rest:

1. **The frame rate is the mode's, not 60.** With `RUN_SYNC` the core returns from
   `retro_run()` once per emulated frame, so a 70 Hz text mode returns 70 times a
   second. Pacing that at 60 would make the machine run 17 % slow, and no cycle
   count can fix it, because cycles decide how much work fits in a frame, not how
   many frames happen per second.
2. **The clock is set at run time.** The governor starts at 600 MHz, measures the
   cost of each frame against the budget the mode implies, climbs only when frames
   do not fit while the picture is changing, and steps down only when the lower
   clock can sustain the current load comfortably (`75 % × lower/current`).
3. **Everything that can be tested on a PC is tested on a PC.** The build has
   hundreds of host assertions across 18 `check-host` targets, against stand-ins
   for Circle and FatFs, because a check that needs the board is a check that runs
   twice a week.

## Tests

```bash
make check-host      # everything that runs on the host, no toolchain needed
make check           # include paths and headers only
make distclean       # remove build/ and third_party/ (keeps opt/)
```

`check-host` runs 18 targets:

| Target | What it checks |
|---|---|
| `check-platform` | the symbols `bare_env.h` promises against the ones the platform files define |
| `check-kernel` | `kernel.cpp` and platform files compile cleanly against Circle stand-ins |
| `check-bootconf` | the `/boot.conf` parser, on files people actually write |
| `check-setup` | BM-DOS Setup non-destructive config parser/writers, defaults, validators and keymaps (`bare_setup_cfg.h`) |
| `check-input` | USB HID boot-keyboard report differ, modifier ordering, lock-key LEDs and rollover (`bare_hid_diff.h`) |
| `check-logtee` | the buffered SD log mirror, re-entrancy and discard (`bare_logtee.cpp`) |
| `check-net` | Ethernet/WLAN device selection, IPv4 formatting and panel states (`bare_net.cpp`) |
| `check-sdlnet` | the IPX-over-UDP `SDL_net` shim against host sockets/stubs |
| `check-audio-clock` | the real mixer callback under libretro's drain-all contract, PCM continuity, fixed sample rates, clipping counters, audio activity/clock policy, prebuffering, partial writes, subframe submission and DMA underrun accounting |
| `check-usb-disk` | real FatFs and Circle disk I/O against FAT12/16/32 media, MBR discovery, DOS mounts, read/write persistence, volume-specific free space, aliases, removal and flush failures |
| `check-scaling` | aspect ratio and screen usage of the scaler, per mode |
| `check-dynarec` | the page-table walk that makes the JIT cache executable |
| `check-coreopts` | the CPU cycles the frontend asks the core for |
| `check-status` | status overlay formatting and wrapping |
| `check-sf2reader` | the `.sf2` reader that ships, against files the test writes itself |
| `check-resample` | the image filter, against patterns with a known answer |
| `check-storage` | the card flush sequence and 16-bit free-space scaling, against a fake FatFs |
| `check-governor` | the clock governor's level table, proportional comfort threshold and idle rules |
| `check-portorder` | when the game-port announcement may happen |
| `check-dynarec-hook` | the JIT hook, compiled against the real core sources |

Plus `make check-sources` (compares this Makefile's source list against
DOSBox-core's) and `make check-rev` (verifies `DOSBOX_REV` and all five
`patches/dosbox-core/*.patch`). `check-dynarec-hook` and `check-sources` need
`third_party/dosbox-core`; without it they report **OMITIDO with a non-zero
status**, on purpose. A check that cannot look is not a check that passes.

## Troubleshooting

**`make` says `Config.mk not found`.** Circle is not built. Run
`./scripts/setup.sh`.

**The build dies inside libc++ with errors about `__is_array` or
`__builtin_operator_new`.** The toolchain is too old. It must be GCC 15.2 or
newer; see [Build environment](#build-environment). `make version` prints which
compiler the build is using.

**A game is too slow.** Adjust the emulated CPU speed live with **Ctrl+F11 /
Ctrl+F12**, or set it permanently in **BM-DOS Setup** (`F2`/`DEL` at boot or
`Ctrl+F1` in DOS → **Hardware → CPU Cycles**) or in `[cpu] cycles=fixed N` of
`/dosbox/dosbox.conf` (for example `14000`–`20000` on a Pi 3). If the game is
still short of frames, lower **System → Display Resolution** (e.g. `640x480`).

**The picture does not fill the screen.** That is the aspect ratio being
respected. A 320x200 mode is 4:3 on real hardware, and stretching it to 16:9 is
wrong. Use `display = 640x480` if you want VGA exactly.

**No sound over HDMI but sound over the jack.** The display is the problem, not
the port: `hdmi_drive=2` is already in `config.txt`, and the port picks the jack
when HDMI has no sink. `make AUDIO_DEVICE=pwm` forces the jack.

**The status panel is clipped on the right.** The mode is narrower than 1280
pixels; see [the note on panel width](#display--widthxheight).

**It runs too fast and `cycles` does not help.** Look at `bd` on the panel: if it
is above `W`, the emulated machine is advancing faster than its own mode and the
evidence is in the panel, not in the cycle count. Include the whole panel line in
a bug report (or enable `log_file = SD:/dosbox.log` in `boot.conf`).

## Repository layout

```
Makefile                  build, checks and card goals
DOSBOX_REV                the pinned DOSBox-core revision
LICENSE                   the GPL-3.0 text, verbatim and unmodified
NOTICE                    copyright, why GPL-3.0, combined work, acknowledgements
README.md                 this file
README.es.md              the same, in Spanish
src/kernel.cpp            the Circle application and the frame loop
src/kernel.h
src/main.cpp              entry point
src/platform/             everything that talks to Circle, FatFs or the firmware
src/dosbox-stub/          the few POSIX and MIDI symbols DOSBox needs and the port
                          has to supply
scripts/                  setup, build, card writing, host checks
  setup.sh                toolchain + circle-stdlib, per board
  make-sd.sh              one board's card, from nothing (destructive)
  update-sd.sh            a card that already works (never deletes)
sd/                       the files that go on the card, as they ship
patches/                  fixes for upstream code: *.patch (Circle, applied by
                          scripts/setup.sh), dosbox-core/ (applied by make fetch)
```

`third_party/`, `build/`, `opt/` and `sdcard/` are generated and are in
`.gitignore`.

## Lessons learned

These are the traps that cost real time while bringing this port up. They are
here because anyone porting something to Circle, or to bare metal on a Raspberry
Pi, will step in the same ones - and every one of them is invisible from the sofa.

### `cmdline.txt` is not a file of options: it is one line

Circle does not read `cmdline.txt` from the card. It asks the firmware for it with
`PROPTAG_GET_COMMAND_LINE`, and what comes back is **one string that is split on
spaces only** (Circle's `doc/cmdline.txt`: *"Multiple options must be placed on a
single line delimited by a space character"*). Newlines are data, so every comment
line and every line break becomes part of the value of the option before it.

Worse: `TPropertyTagCommandLine::String[2048]` in `circle/bcmpropertytags.h`, and
`CKernelOptions` bails out entirely above it:

```cpp
if (m_TagCommandLine.Tag.nValueLength >= sizeof m_TagCommandLine.String) return;
```

**Every option is dropped, with no message.** This port shipped a nicely commented
2623-byte `cmdline.txt` for two rounds, with `width=800 height=600` on line 46, and
the board used the firmware's default because Circle never saw the key.

*Keep it to one line, no comments, under 2048 bytes.* `boot.conf` is the opposite:
it is read with `fopen` by the port itself, so comments there are fine.

### Two framebuffers exist before DOSBox draws anything

`CStdlibAppStdio::Initialize()` creates Circle's console framebuffer, sized from
`cmdline.txt`. This port then creates its own. Asking the firmware for a
different geometry at that point is a mode change at run time, which Circle's own
documentation says may be refused - and when it half-works, the display ends up
scanning memory that holds the console's text, in the console's palette. That was
the "garbage" on screen: not corruption, just a framebuffer nobody was going to
repaint.

**So `cmdline.txt` decides and the port follows it.** Every file that claims to
set the display mode is a claim, and only one of them is read before the first
framebuffer exists. The port used to refuse to boot when `boot.conf` and
`cmdline.txt` disagreed, which turned a cosmetic disagreement between two text
files into a dead board, and that is worse than the thing it reported: so now it
prints both numbers, says which one it is using, and carries on. The scripts keep
writing `width=`/`height=` from `boot.conf`, which is the reason editing
`boot.conf` still works when a card is rebuilt.

### `-Wunused-function` needs code generation

`gcc -fsyntax-only` will not report a static function nobody calls. A check built
on `-fsyntax-only` therefore announces "no warnings" while being unable to see that
class of failure; `-c` sees it. The same shape of mistake applies to tests: a test
that *prints* a value without comparing it passes every sabotage.

### A still picture is not an idle machine, and `fr` is not work

The clock governor's hardest measurement, and the one that took three attempts.

`fr 42254us` is how long `retro_run()` took, and on a DOS text screen most of that
is the emulated machine **sleeping** on its own timer - so a prompt looks like a
frame that took three budgets. Charging that to the frame is what kept a Pi 3 at
1200 MHz over a screen doing nothing, at 63 C.

The obvious counters are worse than they look: a game repeating its picture -
menus, status bars, the gap between two tics - looks just like a prompt through
any single-frame metric (`pace`, `bd` or `fr`). Two rules were tried and both
failed on the board: "identical frame is idle" (a prompt stepped down, and so did
DOOM, and the audio broke up) and "identical *and* cheap is idle" (DOOM fine,
prompt pinned at the top).

What separates them is **duration**: a DOS prompt leaves the screen literally
identical for minutes, and a game repaints something within seconds. So the rule
waits ten seconds (`700` frames at 70 Hz, hashed directly from the source pixels
with zero copy) before calling a still screen idle. And when active, stepping down
from a higher clock uses a **proportional comfort threshold** (`75 % × lower/current`)
so a Pi 3 running at 1200 MHz never drops to 600 MHz unless the workload fits
comfortably at 600 MHz too.

### Nothing here is on more than one core

Circle serves interrupts on core 0 only, and DOSBox-core is not reentrant: its
globals are touched without locking. So the emulator runs on core 0, in one thread,
and `4 cores` on the panel is what the SoC has, not what the port uses. `fr` on a
text screen is mostly sleep, so a high number there is not a call for more cores.

### The firmware subtracts an overscan border from your mode

In CEA modes (`hdmi_group=1`, what a TV uses) the firmware applies a 48-pixel
overscan border per edge by default, and the framebuffer it allocates is *"the
display's size minus overscan"* - the wording in the firmware's own `config.txt`
template. On 1080p that is 1824x984, not 1920x1080. If a size comes back short,
look for `disable_overscan=1` before suspecting the code.

## Licence

**GNU General Public License version 3.0**, in `LICENSE`.

A more permissive licence is not available for the image, and not by choice: the
kernel statically links Circle (GPL-3.0) and DOSBox-core (GPL-2.0-or-later), so
the combined binary must be GPL-3.0 and, if it is distributed, its source must be
available. This repository is that source. `NOTICE` has the copyright line, the
reasoning, and the licence of every component that ends up in the image;
`LICENSE` is the verbatim GPL-3.0 text, nothing else.

## Credits

* **DOSBox-core** - the DOSBox Team, and Nikos Chantziaras for the libretro
  port. <https://github.com/libretro/dosbox-core>
* **DOSBox** - the DOSBox Team. <https://www.dosbox.com>
* **Circle** - Rene Stange, the bare metal C++ environment for the Raspberry Pi.
  <https://github.com/rsta2/circle>
* **circle-stdlib** - Stephan Muehlstrasser. <https://github.com/smuehlst/circle-stdlib>
* Everything written for this port - **@mmoroca** with the help of AI, 2026.

### The clock on a Pi 3

On a Pi 3 the firmware exposes two ARM clock levels (`600 MHz` and `1200 MHz`, or
`1400 MHz` on a Pi 3B+). The governor starts at `600 MHz`, climbs to the top level
when frames exceed 90 % of budget, and only steps back down to `600 MHz` when the
screen has been idle for 10 seconds or frame cost stays below the proportional
comfort threshold (`37 %` of budget at 1200 MHz, i.e. under 75 % at 600 MHz).

For the thermal veto, `socmaxtemp=` in `cmdline.txt` must stay in Circle's
accepted range (`40`-`78`; `sd/cmdline.txt` ships `75`). Passing a value above
`78` causes Circle's `CKernelOptions` to fall back to `60` C, which throttles the
clock prematurely.

### Patches to third-party code

`patches/` holds fixes for upstream code, in **two sets**, because the two trees
are fetched by different steps and each set is applied by the step that owns it:

| Set | Tree | Applied by |
|---|---|---|
| `patches/*.patch` | Circle (inside circle-stdlib) | `scripts/setup.sh` |
| `patches/dosbox-core/*.patch` | dosbox-core | `make fetch` and every `make` (`core-patch`) |

**Both are applied automatically**, and applying a patch twice is not an error:
each step asks `git apply --reverse --check` first and skips what is already in
the tree, so re-running `setup.sh` or `make fetch` on an existing checkout is
safe.  `make check-rev` prints the pinned revision and says of each dosbox-core
patch whether it is in place, which is the quickest way to see that a tree is
complete.

That changed on purpose. Until .74 this section said "applied by hand", with the
commands below, and the consequence was that a `git clone` followed by a plain
`make` produced a kernel that stops on a Pi 3 - and nothing said why.  The
dosbox-core set is wired the same way for the same reason: at the pinned revision
without those patches the tree builds and boots normally, only with `COPY` far
slower than it has any right to be, and that is the kind of silent difference
this project does not want to have.

`patches/circle-rpi3-usbstring.patch` fixes a Circle abort on the Pi 3. On a Pi 3
`CUSBString::GetFromDescriptor()` asks for a 4-byte string descriptor, and a USB
device that answers with an empty one (valid, and accepted by the check just
above) then fails `assert (m_pUSBString->bLength > 2)` in
`lib/usb/usbstring.cpp`, which halts the whole system - a red
`assertion failed` on screen after the device enumeration. The code path only
exists for `RASPPI <= 3`, so a Pi 4 never runs it. The patch turns the assertion
into the "no name" answer the caller already handles.

You do not have to do anything: `./scripts/setup.sh` applies it. If you want to
check that it landed:

```bash
git -C third_party/circle-stdlib/libs/circle \
    apply --reverse --check patches/circle-rpi3-usbstring.patch && echo "applied"
make check-rev      # pinned revision and which dosbox-core patches are applied
```

The patch applies to Circle Step51.1.1, the revision circle-stdlib carries at the
time of writing. If Circle moves and a patch no longer fits, `setup.sh` stops
with the exact `git apply --check` command to run, instead of building a kernel
that is missing the fix.

The dosbox-core set is **five patches**: three about the cost of copying from
images, one about real free space on `C:`, and one to avoid duplicate OSD log
lines.

* `0001-imgmount-read-contiguous-sectors.patch` - `CDROM_Interface_Image::ReadSectors()`
  asked the image for one sector at a time: `seek` + `read` of `sectorSize` bytes,
  once per sector, so a 32 KB read meant sixteen of each.  The patch asks once for
  the whole run when the run lies inside a single track and the caller wants the
  same sector size the track stores, and falls back to the sector loop (which is
  the one that names the bad sector in its error message) if the single read
  fails.  It does not help a `.bin` mounted and read as *cooked* data, whose
  payload is interrupted by sync and ECC bytes.
* `0002-shell-copy-64k-buffer.patch` - `COPY`'s own buffer goes from `0x8000` to
  `0xF000` (61440 bytes).  It cannot go further: DOSBox passes the length of a
  read or write in a 16-bit field, so 64 KB is a hard ceiling and 60 KB leaves the
  remainder of an odd file size to a normal short read.
* `0003-drive-iso-read-runs.patch` - the one that matters for `IMGMOUNT -t iso`.
  That mount does **not** read through `ReadSectors()`: it builds an `isoDrive`
  (`src/dos/drive_iso.cpp`) and reads each file through `ReadSector()`, one
  2048-byte sector at a time - one `seekg()` plus one `read()` on the image file
  each, thirty of them for one 60 KB buffer.  `0001` covers the CD-device path
  (`-t cdrom`); this one gives `isoFile::Read()` a whole run of sectors in one
  read, with the partial sectors at either end still going through the
  single-sector cache.
* `0004-drive-local-real-free-space.patch` - a directory `MOUNT` without
  `-freesize` or `-size` asks the port (`bare_freespace.cpp` / FatFs `f_getfree()`)
  for the actual free space on the SD card instead of reporting hardcoded fake
  geometry. `-freesize` and `-size` still take precedence when specified.
* `0005-osd-does-not-log.patch` - adds `retro::showOsdQuiet()` for the
  `Ctrl+F11`/`Ctrl+F12` cycle change messages in `cpu.cpp` so they show on the
  OSD without duplicating the `LOG_MSG()` line already emitted right above.

None of them changes what DOS sees otherwise: same directory, same files, same
error messages.

## Acknowledgements

Inspired by the work of [@rtomasa](https://github.com/rtomasa) on Pi-DOS
(<https://github.com/rtomasa/Pi-DOS>), a DOSBox for the Raspberry Pi running
under Linux, and by the challenge proposed by [@shaeon](https://github.com/shaeon),
author of ZXMetalCircle (<https://github.com/shaeon/ZXMetalCircle>).

No code is copied from either project. What they gave this one is the idea that a
Raspberry Pi can run a whole computer's worth of software with no operating
system underneath, and the reason to try it with DOSBox.
