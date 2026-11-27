# BM-DOS

**DOSBox on bare metal Raspberry Pi.**

by [@mmoroca](https://github.com/mmoroca) & [arena.ai](https://arena.ai), 2026

![BM-DOS booting into the DOSBox prompt](images/bm-dos.png)

BM-DOS turns a Raspberry Pi into a period-correct DOS machine. There is no Linux,
no desktop and no window manager: the Pi boots straight into the DOSBox command
prompt, and DOS programs run on it. The same source tree builds for the Pi 3, the
Pi 4 family (including the 400 and the CM4) and the Pi 5.

---

## Contents

- [What it is](#what-it-is)
- [Hardware](#hardware)
- [Quick start](#quick-start)
- [Build environment](#build-environment)
- [Building from scratch](#building-from-scratch)
- [Putting it on a card](#putting-it-on-a-card)
- [Configuration: `boot.conf`](#configuration-bootconf)
- [Configuration: `cmdline.txt`](#configuration-cmdlinetxt)
- [Configuration: `config.txt` and `dosbox.conf`](#configuration-configtxt-and-dosboxconf)
- [MIDI with a SoundFont](#midi-with-a-soundfont)
- [CD and floppy images (`IMGMOUNT`)](#cd-and-floppy-images-imgmount)
- [Keys](#keys)
- [The status panel](#the-status-panel)
- [Network (IPX)](#network-ipx)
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
this port. The kernel image is a single file of about 4 MB, named after the board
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
| MT-32 / MT-32 ROM | not implemented (no MT-32 emulation on bare metal) |
| CD and floppy images on the card (`IMGMOUNT`) | works |
| Physical CD-ROM drive, networking, IPX, modem | not implemented |
| Voodoo / 3dfx | not implemented |

The emulated machine is a 486DX2-66 (23880 cycles) unless `dosbox.conf` says
otherwise.

## Hardware

Any Raspberry Pi from the 3 onwards, and later models as Circle supports them.
The board is chosen at build time with `RASPPI`, and the same source tree covers
all of them:

| `RASPPI` | Boards | Kernel image |
|---|---|---|
| `3` | Pi 3, Pi 3+, Zero 2 W | `kernel8.img` |
| `4` | **default**: Pi 4, Pi 400, CM4, CM5 | `kernel8-rpi4.img` |
| `5` | Pi 5 | `kernel_2712.img` |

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

Tested on a **Raspberry Pi 400** with a 1080p HDMI panel.

## Quick start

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
/            boot.conf, config.txt, cmdline.txt, kernel8-rpi4.img, firmware
/dosbox/     dosbox.conf
/dos/        games and programs - empty; put them here yourself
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
sudo ./scripts/update-sd.sh /dev/sdX
sudo ./scripts/update-sd.sh --dry-run /dev/sdX
./scripts/update-sd.sh --stage ./sdcard     # assemble a directory instead
```

A card can also carry the kernel of **every** board: `config.txt` selects one per
model, so a single card boots a Pi 3, a Pi 4 and a Pi 5 if the three images are in
the root. The script copies the board it was built for by default, and copies a
list instead when `KERNELS` says so:

```bash
RASPPI=4 KERNELS="kernel8.img kernel8-rpi4.img kernel_2712.img" \
    ./scripts/make-sd.sh --stage ./sdcard
```

Each kernel has to exist in the tree, and each one has to come from a build of
its own board: Circle is board-specific at compile time (`-DRASPPI` and `-mcpu`
come from `Rules.mk`, and `circle-stdlib`'s `configure -r` decides the same in
`Config.mk`), so one build cannot produce another board's kernel. The script
checks that every `kernel=` line in `config.txt` names a file that is on the
card.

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
| **Pi 3** | **`800x600`** | the CPU is the limit, not the display: 800x600 is 0.48 M pixels to convert per frame against 1280x720's 0.92 M | 1024x768 if the games you run are light |
| **Pi 4** | **`800x600` to `1280x720`** | 1280x720 is an exact 1.5x on a 1080p panel (~55 MB/s at 60 Hz); start at 800x600 if the emulated machine is a fast 486 or a Pentium | 1920x1080 on a light machine |
| **Pi 5 and later** | **`1280x720` and up** | there is headroom for the copy; take the pixels | 1920x1080 |

The other two values exist for a reason:

| Value | When |
|---|---|
| `1920x1080` | native on a 1080p panel; the most pixels to copy |
| `1024x768` | 4:3 monitors and VGA-era games |
| `640x480` | VGA exactly, one output pixel per emulated pixel, no scaler |

If the mode is refused, the next one down is tried automatically, so an
unsupported value cannot leave a black screen.

> **`cmdline.txt` has the last word.** Circle creates its own console framebuffer
> before this port creates its own, and its size comes from `width=` / `height=` in
> `cmdline.txt`, not from here. Two different geometries mean a mode change at run
> time, which is what used to leave the screen covered in garbage. So the console
> wins: the port follows whatever `cmdline.txt` gave it, and if this line says
> something else the boot carries on anyway and the panel says which file was
> used - see [Configuration: `cmdline.txt`](#configuration-cmdlinetxt). The
> scripts write this line into `cmdline.txt` when the card is built, which is why
> it is still worth editing here and re-running `scripts/update-sd.sh`; the file
> itself is authoritative for a card that already exists.

> **Note on the status panel width.** The panel is 118 characters in its typical
> state and up to 133 with every field at its maximum, which is 1064 pixels at 8
> px per character. In a mode narrower than 1088 the right-hand fields are
> clipped, and the last field is `drop`. Use 1280x720 or wider to see the whole
> line.

### `cpu_max_mhz = N`

The ceiling the clock governor may use, in MHz. The governor has three levels of
its own - 600 at the DOS prompt, 1500 for DOSBox's default cycles, 2000 only when
frames do not fit - and this caps the top of that range. `0` (the default) lets
the firmware decide what the board can do. It is a ceiling, not a fixed speed: the
governor still goes down to 600 when there is nothing to run.

### Choosing the emulated CPU speed (cycles)

`display` decides the cost of *drawing*; `cycles` decides the cost of
*emulating*. They are the two numbers that make the difference between a game
that runs and one that stutters, and they are set in different files.

The speed of the emulated machine is `cycles` in `dosbox/dosbox.conf`:

```ini
cycles=fixed 24000     # 24000 = a 486DX2-66 (see the table below)
cycleup=2000           # Ctrl+F11 and Ctrl+F12 move it by this much
cycledown=2000
```

The shipped default is 24000, a 486DX2-66, and `cycleup`/`cycledown` are 2000 so
one key press is roughly one machine generation. The card holds a default; the
running value can be adjusted in fine steps without touching any file:

- **Ctrl+F11 / Ctrl+F12** change the cycle count while the machine runs, by
  `cycleup` / `cycledown` (2000 with the shipped file). Get the number right on
  the panel first, then write it into `dosbox.conf` so it survives a reboot.
- `config -set cycles=...` from the DOS prompt also works, and the core treats a
  change made after startup as authoritative.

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

How to use it: pick the machine the game expects, set `cycles` near that figure,
then use Ctrl+F11/F12 to land on the value that *feels* right - the table is a
starting point, not a law, because a game's own frame limiter and the host's
speed both move the answer. If the panel says `pace` well below what the mode
refreshes at, the emulated machine is being asked for more than the host can
give, and the answer is fewer cycles or a smaller `display` - in that order.

> The core's `cycles` option is a grid (multiples of 10000 plus a "fine" part in
> thousands), so an exact figure like 23880 is not expressible from the core's
> option table: 24000 is what the card ships, and it is 0.5 % above a real
> 486DX2-66. `cycles=fixed 23880` written in `dosbox.conf` *is* honoured, because
> the core parses the file; see `src/platform/bare_coreopts.h` for why those two
> paths differ.

### `mode = auto | performance | powersave`

Parsed and validated, but not applied yet: it would mean overriding the governor,
which is not in this milestone. Setting anything other than `auto` produces a
warning in the log.

### `net = dhcp | off`, `ip`, `netmask`, `gateway`  *(new in `.83`)*

The network address, for IPX games (DOOM, Heretic, Warcraft II, ...).

```
net = dhcp                  # the default: ask the router
```

or, for a fixed address:

```
ip      = 192.168.1.50
netmask = 255.255.255.0
gateway = 192.168.1.1
```

| Key | Values | What it does |
|---|---|---|
| `net` | `dhcp` (default), `off` | `dhcp` asks for an address; `off` does not bring the network up |
| `ip` | `a.b.c.d`, each field 0-255 | **an address written here IS the switch**: with `ip` there is no DHCP, and there is no second setting that can contradict it |
| `netmask` | `a.b.c.d` | optional, only meaningful with `ip` |
| `gateway` | `a.b.c.d` | optional, only meaningful with `ip` |

There is deliberately no `static = yes` or anything like it: with two switches
there is a state in which they disagree, and with one there is not.

`netmask` and `gateway` **without `ip`** are not used (there is no address to
attach them to), and the log says so: `netmask/gateway need an ip = ; using DHCP`.

A line that cannot be read as an address (an extra field, a 256, an empty field)
**is reported in the log and ignored**, and the card still boots, as with the rest
of this file. Addresses are four decimal numbers separated by dots; the parser
validates them in place instead of converting to a 32-bit integer, which is where
byte-order mistakes get in.

**In `.83` the network is actually started**, and what came of it is one line in
the boot log:

| Line | What it means |
|---|---|
| `net: DHCP 192.168.1.77 up` | the router handed out that address; it is the one IPX will use |
| `net: fixed 192.168.1.50 up` | the `boot.conf` address, in use |
| `net: off (net = off in boot.conf)` | you asked for no network |
| `net: DHCP not up after boot wait; IPX will report no network` | it did not arrive within 3 s; **the boot continues** |
| `net: cannot initialise the network; continuing without it` | no device at all (no cable, no chip, no firmware) |

The wait is bounded at **3 seconds** and never stops DOS from starting: if the
network does not arrive in time the port says so and carries on. A boot that hangs
waiting for a router that is not there is indistinguishable from a dead board,
which is why it does not happen.

**Ethernet or WLAN is chosen by the card, not by a key**: a `wpa_supplicant.conf`
in the root means WLAN, anything else means Ethernet (a cable, or a supported USB
adapter: LAN7800, SMSC951x, the Pi 3/4/5's own CDC-ECM). The consequence worth
knowing: **a forgotten `wpa_supplicant.conf` makes it try WLAN even with a cable
plugged in**. WLAN also needs the firmware files in `/firmware/` and a `country=`
line - see [Network (IPX)](#network-ipx) below.

There is **no fallback to the other device**: one device, one attempt, per boot
(this changed in `.84`). A second `mNet.Initialize()` after a failed one is not
safe - it re-enters the device layer and a Pi 4 halts on
`assert (!m_bInterruptConnected)` (`lib/bcm54213.cpp:670`), which is the red line
`.83` printed. So if the chosen device does not come up, the log says so and DOS
starts without a network; deleting `wpa_supplicant.conf` is how you ask for the
cable.

**The wait is not the same for the two devices, and `.85`'s log is why.** For
Ethernet the link is up in tens of milliseconds and the boot spends **3 s** at
most waiting for DHCP. For WLAN it spent **20 s**, because on that board the
association was still going on long after a 3 s wait had expired:

| `.85` board, wall clock | what the log says |
|---|---|
| 3.9 s | `net: device WLAN` and `Setting country code to 'ES'` |
| 6.9 s | `net: DHCP not up after boot wait` - the old 3 s wait, fired early |
| 7.9 s | first `Trying to associate` |
| 19.4 s | `Associated with cc:2d:21:47:e0:81` |
| 24.9 s | `DISCONNECTED reason=0`, and a second round begins |

So the port said "no network" **twelve seconds before it associated**, and the
report about it says where the wait stopped: `link is up, DHCP is still asking`
(the device has a link, the lease has not arrived) or `no link yet` (the
association has not happened). Both are measured, not guessed:
`CNetDeviceLayer::IsRunning()` is the device and its link, and
`CNetSubSystem::IsRunning()` is the DHCP lease on top of it.

The 20 s is a bound, not a schedule, and `.86` cut the case that mattered: the
wait now ends as soon as the DHCP lease arrives, or two seconds after the link
comes up (`BARE_NET_DHCP_GRACE_MS`), instead of running to its bound. `.86`'s board
still waited the full 20 s because the bound was the only exit it had - see the
`.86` table below. `boot_timing` prints it (`... ms to the network`).
Why not a longer single wait for both: a 20 s wait for a bare Ethernet board with
the cable out is 20 s of black screen for nothing, and the two cases are not the
same case - one is a router that has not answered a request it received, the
other is a radio that has not finished joining.

### `log_file = off | PATH`  *(new in `.85`)*

Where the boot log is kept, as well as shown.

```
log_file = SD:/dosbox.log      # the default
```

| Value | What it does |
|---|---|
| `SD:/dosbox.log` (default) | the whole log of the boot, in that file, started empty every boot |
| `SD:/anything.log` | any path on the card, max 63 characters |
| `off` | no file: the log stays on the screen (and on tty1) only, as in `.84` |

Why it exists: a line on the screen cannot be grepped, cannot be pasted into a
report, and is gone at the next reset, and until `.85` the only copy that survived
was on a USB-TTL cable on the serial pins. The first network test must not need a
cable, because then one unknown becomes two.

It is **not a second log**. Circle's logger gets a target of the port's, which
paints the line exactly as before and also hands it to the file - so the file has
the lines the port never sees otherwise: `genet: MAC address is ...`, the WLAN
driver's, the card's, and every `Variable ipx::... updated to true`.

`boot_log=` keeps its meaning and does not gain one: it decides what is
**painted**. A card with `boot_log = off` still gets a complete file.

Cost and the honest limit: the file is buffered (4 KB, flushed when the buffer is
three quarters full or every 2 s) because one SD write per log line costs frames
on a Pi emulating a 486. What is still in the buffer when the power is cut is
lost - so a log that ends in the middle of a sentence is a normal way for it to
end, and the last lines before a reset are usually there, not always.

### `governor = auto | fixed`  *(new in `.85`)*

Whether the clock may move while the machine runs.

| Value | What it does |
|---|---|
| `auto` (default) | the governor's policy: three levels (600 / 1500 / 1800 MHz), up after 2 s of frames over budget, down after 10-15 s of comfortable ones, with the temperature veto |
| `fixed` | the top level, set once at boot, and nothing moves it afterwards |

`fixed` is for **measuring**, not for playing. A frame time taken while the clock
is climbing is a frame time of an unknown clock, and `.85`'s log is exactly that
shape: the governor sat at 1800 MHz printing `busy over14286us` for a whole
session and never printed `comf`, so the budget was never met and the clock never
came down - which is either a frame that is genuinely too slow or a governor that
cannot see the frames it needs to. `fixed` removes the second possibility, and
only then is the first one measurable.

It does not raise the ceiling: that is
[`cpu_max_mhz`](#cpu_max_mhz--new-in-84).

### `boot_timing = on | off`  *(new in `.85`)*

One line at the end of the boot with what each phase cost.

```
boot: 6921 ms to the network, 8033 ms to the first frame, 1112 ms for the rest of the setup
```

Three numbers, because they answer the only question that line has ever been
asked. On the first board that printed it, the first frame took 8.0 s and 5.95 s
of it was the 7.4 MB SoundFont being read from the SD card at 1.2 MB/s - a figure
nobody had, in a boot everybody called slow. `off` suppresses the line; the
clocks cost two reads.

```diff
- governor = auto        # .84: n/a
+ governor = auto        # .85: auto | fixed
+ boot_timing = on       # .85: one line per boot, what each phase cost
```

### .90: la prueba de `boot_log=quiet` refutó la hipótesis y encontró el culpable

Con `boot_log=quiet` el arranque **no se aceleró: se hizo más lento**. Mismo
`.89b`, misma tarjeta, mismo fichero:

| | `auto` (log 4) | `quiet` (log 5) |
|---|---|---|
| SoundFont | 34.58 → 35.68 = **1.10 s** | 34.16 → 48.16 = **14.00 s** |
| SF2 leído | `8.1 MB/s, 929 ms SD` | `3.1 MB/s, 2436 ms SD (plain)` |
| `first frame` | 36.23 s | **48.23 s** |
| mensaje | `MIDI: loaded …` | `emmc: error sending CMD18` ×2, `Giving up` |

Así que **pintar líneas no era el problema** (esa teoría queda cerrada) y el
hueco grande de este arranque es **lectura de tarjeta fallando**:

```
39.97 emmc: error sending CMD18            (5.81 s desde "Found midi soundfont")
39.97 emmc: Retrying        error = 00010000
44.97 emmc: error sending CMD18            (5.00 s más)
44.97 emmc: Giving up
44.97 core: MIDI: SF2 read stopped at 6400 of 7405 KB (errno 5)
45.07 core: MIDI: block reader failed, retrying the plain way
48.16 core: SF2 7405 KB: 3.1 MB/s, 2436 ms SD, 120 ms tsf (plain)
```

Todo ese tiempo lo cobra Circle en `emmc` (dos esperas de 5 s) y el lector del
puerto es el que lo paga: bloque de 64 KB → EIO → **dos reintentos en trozos de
4 KB, que también fallaron** → sendero plano, que sí terminó. El lector no está
mal: reintenta en trozos 16 veces más pequeños, que era la lección de `.79c`.

**Y ahora lo que el log dice y el `dosbox.conf` del repo no:** se leyó un
SoundFont de 7 MB. En este árbol `midi_stub.cpp` sale por `return` **antes** de
tocar el fichero si `mpu401` es `none|off|false`, y el `.conf` del repo dice
`mpu401=none` → **la tarjeta tiene otro `[midi] mpu401`**, y es la razón de que
este arranque lea un fichero de 7 MB y falle dos veces en la tarjeta.

Que el `.conf` del repo no sea el de la placa **se demuestra con este mismo log**,
sin suponer: `[sd] fullscreen=false` y `output=surface` en el archivo del repo, y
las dos primeras líneas del log son `dosbox: display: 1280x720 from cmdline.txt`
y `video: Display 1280x720`. **Por medir cuál es el valor de `mpu401` en la
tarjeta** — el `.90` imprime ahora `MIDI: [midi] mpu401=… midiconfig=…` en cada
inicialización de la sección, porque hasta hoy ningún log lo decía.

**Los dos warnings eran reales y son de este puerto** (`.90`):

1. `envcases_test.cpp:133`: `||` liga más flojo que `&&`, así que
   `SET_CORE_OPTIONS_DISPLAY` se estaba juzgando como si llevara lista de
   definiciones — exactamente la corrupción que ese test existe para cazar. Lo
   cazó `-Wparentheses`, no el test.
2. `bare_time.cpp:480` (y su copia gemela 328, en `BareLog()`): el idioma
   `strncpy (dst, src, sizeof - 1)` es correcto pero todo compilador tiene que
   avisar de él. Sustituido por `memcpy` + terminador explícito.

### .89b: dónde está «compile time» y por qué hay consola antes del fichero

**Fuente del texto, cerrada.** No es del puerto. Es de la clase base de
circle-stdlib:

```
include/circle_stdlib_app.h:210   mLogger.Write (GetKernelName (), LogNotice,
                                       "Compile time: " __DATE__ " " __TIME__);
```

`GetKernelName()` es el nombre que el puerto pasa a su base: `"dosbox"` - por eso
sale `dosbox: Compile time: …` (no lo puede escribir ningún `test/` de Circle,
que usan su propio módulo). Y la línea está **después** de `CGlueStdioInit()`, que
es lo que inicializa newlib: **el puerto no puede escribir nada hasta esa línea**.
La primera línea del fichero de log no puede ser anterior; el «logger: Circle …
started» de la pantalla sí, porque lo escribe Circle.

**Por qué la pausa es después de esa línea y no en ella.** Todo lo que sigue
hasta `net: device WLAN` (3.88) tarda ~0.7 s y lo que hay entre medias está
medido: leer `boot.conf`, abrir el log (3.17), calibrar el reloj (3.19), arrancar
la WLAN (3.33 → 3.86: chip, firmware, MAC). Es en la impresión en pantalla. La
sospecha concreta, **por medir**: `Report()` escribe en la consola de Circle vía
`CLogger`, y la consola se está usando *a la vez* por otra ruta mientras el
núcleo vuelca su log. Medible sin instrumentar nada: `boot_log=quiet` en
`boot.conf` (ver abajo).

**Prueba que no necesita código nuevo**, y que hay que hacer antes de tocar nada:
`boot_log` ya existe y ya está en la tarjeta (`sd/boot.conf:54`, hoy
`boot_log = auto`). Ponerlo en `quiet` y arrancar:

```
boot_log = quiet        # sd/boot.conf
```

`quiet` deja en pantalla sólo las líneas del puerto y quita las del núcleo
(`bare_env.h:423` y `bare_time.cpp:360`: `boot_log=` decide **lo que se pinta**, no
lo que se guarda - el fichero sigue completo). Si con la impresión recortada
desaparece el hueco largo, el tiempo se va en pintar líneas y no en arrancar, y la
siguiente medida es cuánto tarda una línea en pintarse. Si el hueco sigue igual
- 25 s de 3.9 a 26 -, esta teoría cae entera y no hay que buscar más por ahí.

**Y el detalle que explica por qué los logs anteriores no podían responder esto:**
`.89b` es el primer log con el banner `log opened (BM-DOS 2026-11-13.89b)`. Los
`.86` no lo tienen, así que no se sabe qué build los escribió - y de ahí venía la
mitad de las dudas de estas rondas.

### .89b: la WLAN asocia y nunca completa (y por eso el gate sigue cerrado)

El `.89b` midió una cosa que ningún log anterior había dejado ver: **no hay ni una
línea `CTRL-EVENT-CONNECTED` ni de handshake en 84 segundos**, y sí cuatro
`Associated with` seguidos de `CTRL-EVENT-DISCONNECTED … reason=0` a los ~6 s:

```
23.74  Associated with cc:2d:21:47:e0:91
29.71  CTRL-EVENT-DISCONNECTED bssid=…:91 reason=0
33.55  Trying to associate with …:89        (y a las 38.27, asociada; 43.42, fuera)
```

Eso cierra la cadena entera: `IsConnected()` es `wpa_state == WPA_COMPLETED`
(`main_circle.cpp:28`), o sea el final del 4-way handshake; sin handshake no hay
gate, no hay cliente DHCP y la espera del arranque sólo puede terminar por reloj.
La espera del `.89b` fue de **30.00 s exactos** (3.88 → 33.88): el techo nuevo,
no un fallo de medida.

**Dos correcciones de `.89` que este log obligó a hacer, las dos por no haber
abierto la fuente:**

1. `mWLAN.RegisterConnectedProvider(&CWPASupplicant::IsConnected)` **no compila**:
   `IsConnected()` es `private` en hostap @`966cab4a` (`wpasupplicant.h:29`), y el
   registro ya lo hace `CWPASupplicant::Initialize()` por dentro
   (`wpasupplicant.cpp:47`). Retirado. `check-init-order` ahora falla si vuelve.
2. «El proveedor no se registraba nunca» era falso. Lo que faltaba no era el
   registro sino el handshake. `netgate_test.cpp` modela la cadena real
   (`IsConnected` → `wpa_supplicant_is_connected` → `wpa_state == WPA_COMPLETED`) y
   fija que **asociado no basta**.

**Lo que sigue abierto, y no se toca desde el puerto:** por qué no completa el
handshake. El `.89b` trae el detalle de por qué faltaba el log que hacía falta para
verlo: el núcleo tomaba el log y el puerto lo recuperó en `.89` (`log_method`), y
ahora se ven las líneas del supplicant en el fichero por primera vez. La siguiente
medida que hay que pedirle al supplicant es su nivel de log (`wpa_debug_level`,
`main_circle.cpp:44`, hoy `MSG_INFO`), porque el motivo del deauth lo imprime el
driver en `MSG_DEBUG` - y eso sí es un cambio en `hostap`, no en este puerto.

### Lo que encontró el turno de `.89`: la clave lleva prefijo

El `.88` dejó `ipx` como pregunta abierta. La respuesta estaba en una línea del
núcleo, no en el puerto:

```
libretro/src/libretro_core_options.cpp   CoreOptions core_options { "dosbox_core_", ... }
libretro/src/CoreOptions.h                options_map_[option.key()] = &option;      // "ipx"
                                          option.setKey(key_prefix_ + option.key()); // "dosbox_core_ipx"
libretro/src/CoreOptions.cpp              retro_variable var{option->key().c_str(), ...}  // la LARGA
```

**El núcleo pregunta por `dosbox_core_ipx`.** El puerto tenía `ipx` en su tabla,
`strcmp` no coincidía nunca, así que su respuesta no se usaba nunca y el núcleo
aplicaba su propio `false` - sin una sola línea de error, porque `GET_VARIABLE`
sí se contestaba (con otro valor) y `operator[]` sólo avisa cuando el valor no
está en la lista o cuando el comando devuelve false. Los mensajes de error del
núcleo imprimen la clave **corta** (el argumento de la llamada), y de ahí que
todos los logs de este proyecto digan `ipx` y nunca `dosbox_core_ipx`.

Medido, no deducido: `.88` tiene **cero** `dosbox_core_` y **cero** errores para
cualquiera de las siete opciones que contesta el puerto, y aun así `ipx` salió
`false`. Arreglado en el origen: `Lookup()` (y `IsAcceptable()`) quitan el
prefijo en un solo sitio, así que la tabla sigue escrita con los nombres del
núcleo. `check-coreopts` tiene ahora `TestKeyPrefix` con seis casos.

**Cómo se comprueba en la placa, sin interpretar el silencio del log:** en el
prompt de DOS, `IPXNET`. En `src/hardware/ipx.cpp` el comando se crea *dentro*
del constructor del módulo y **después** del `if (!section->Get_bool("ipx")) return;`,
así que con IPX apagado no existe `IPXNET.COM` y DOS contesta "bad command"; con
IPX encendido imprime su ayuda. Una línea tecleada.

### Lo que encontró el turno de `.89`: el gate de la red estaba cerrado

El `.88` esperó 20.00 s exactos y terminó con `no link yet: DHCP has not been
asked` **60 ms después** de `wpa: Associated with ...`. El puerto decía la verdad:
sus entradas nunca iban a cambiar. La cadena, en Circle @ `7a81e1b4`:

```
lib/net/netdevlayer.cpp        IsRunning()   = m_pDevice && m_pDevice->IsLinkUp()
addon/wlan/bcm4343.cpp         IsLinkUp()    = m_bOpenNet ? m_bLinkUp
                                               : m_pIsConnected ? (*m_pIsConnected)()
                                               : FALSE
lib/net/netsubsystem.cpp       Process()     crea CDHCPClient sólo `if (NetDevLayer.IsRunning())`
                               IsRunning()   = NetDevLayer.IsRunning() && ... && lease
```

`m_bOpenNet` sólo lo ponen `JoinOpenNet()`/`CreateOpenNet()` (rutas de punto de
acceso, que este puerto no usa) y `m_pIsConnected` sólo lo pone
`RegisterConnectedProvider()`, **que nada llamaba**. Con eso, en WLAN:
`IsLinkUp()` FALSE siempre → el cliente DHCP no se crea nunca → `IsRunning()`
FALSE siempre → el bucle sólo puede salir por reloj. `DHCP has not been asked`
era literal.

Arreglado en el origen: el puerto registra `&CWPASupplicant::IsConnected`
(estática que existe para esto, hostap@`966cab4a`) antes de arrancar el
supplicant. Y eso obliga a un segundo número: **`BARE_NET_JOIN_WAIT_MS` 20 s →
30 s**, porque en el `.88` la asociación que funciona terminó a los 23.82 s
(7.55 → 16.22 desconexión, lista de ignorados de 10 s → 20.10 → 23.82), así que
un techo de 20 s habría cortado **antes** de que existiera el enlace.

`make check-netgate` es nuevo y fija esto: las tres funciones de Circle
anteriores como modelo, con fichero y línea en el comentario. Reproduce el `.88`
(1000 vueltas sin que nada se ponga en marcha) y demuestra qué hace falta para
que el bucle salga por red. `check-init-order` comprueba además que el registro
está **antes** del bucle.

**Lo que este turno NO puede afirmar, y no afirma:** que el `.86` imprimiera
`link is up, DHCP is still asking`. Nunca pudo salir de estas entradas, y hay una
segunda razón independiente: esa línea es del puerto, y en el log `.86` no hay
ninguna línea del puerto después de 25.75 s porque el núcleo se había llevado el
log (ver `log_method`). **Por medir**: qué build escribió ese log (los `.86` no
llevan banner `log opened`; el banner empieza en `.88`).

### What `.88`'s log showed

The first log from a build with the option list working, and it answered the
previous round's open question before anything else.

| In the log | Measured | State |
|---|---|---|
| `Current value for core option "X" not found.` | **132 in `.86`, 0 here** | **closed**: answering `GET_CORE_OPTIONS_VERSION` with 2 was the cause, as suspected and now measured |
| `Variable ipx::ipx updated to false.` | still `.86`'s open question | **open, and now a short list** (below) |
| `RETRO_ENVIRONMENT_GET_VARIABLE failed` for `joystick_force_2axis` and `emulated_mouse_deadzone` - and only those two | the only keys the core puts inside that table's *first* category | **open**: see below |
| `boot: 23899 ms to the network` | this build still has the `.86` wait; `BARE_NET_DHCP_GRACE_MS` is in `.88` but the wait still ran to its bound because the link never came up (see the association lines: `wifi join: failed`, then a 3.6 s association at the end) | **fixed in `.89`**, needs a board run |
| the core's lines stop being mixed with the port's two lines after the SoundFont loads | `log_method` started resolving as `"frontend"` (the core's default), so the core stopped using this port's log callback | **fixed in `.89`**: the port answers `log_method = frontend` itself and says one line when it hands the interface over |

**Two lines about `.88` that are worth keeping.** First, `.88` did what it
promised: the 132 lines are gone. Second, fixing that *changed what the core does*,
which is why the next symptom was new: with every option resolving,
`log_method` resolved to its default `"frontend"` and the core took the log away
from the port. That is the general shape of this kind of work - a frontend and a
core negotiate, and every answer the frontend starts giving changes the core's
behaviour somewhere else. It is also why `log_method` is now answered explicitly
rather than left to a default.

**The two options that still fail** are the two inside the whole-`CoreOptions`
table's first category, so a reviewer will look at the category code. The port
does now walk the categories array as well as the definitions array (a v2 delivery
is two arrays and only one of them was being read), but **that is not confirmed to
be the cause of these two**: if it were, the other category options would fail too,
and the log does not show that. What the log shows is two failures and no
explanation for the asymmetry, and the next board log is what will say whether
walking the categories was enough.

**About the "Compile time" line on the screen.** It is **not in the port** - there
is no such string anywhere in `src/`, and it is not in the `.88` log file either,
while every line around it is. So it is printed by something outside the port,
after the log file starts (the file's first line is at 3.17 s, later than the line
on screen), and nothing more can be said about it without the text's exact source.
**Por medir.** What is certain from the file: the whole boot up to `first frame...`
takes 26.2 s and the file accounts for it line by line; there is no unnamed gap in
it. The screen shows a gap after that line because the *next* port line is
`net: DHCP not up ...` at 23.88 s, i.e. the 20 s wait - which is the same pause as
the previous round, in a build that still has the `.86` wait.

### What the second `.86` log showed

Same build as the table below (the banner says `2026-11-13.86`), different boot:
this one remembered the access point on 5 GHz, missed, and lost both attempts.

| In the log | Measured | What it means |
|---|---|---|
| the 20 s wait again (`3.95 s` -> `23.88 s`), `boot: 23899 ms to the network` | the build is `.86`: nothing of `.87` is in it | **needs the new build**: `.87` ends the wait on the lease or 2 s after the link |
| `00:00:23.71 wlan: wifi join: failed` + `Association request to the driver failed` | the association itself failed, 3.6 s after it started | **a condition of this boot**, not a regression: the wait was running to its bound anyway, exactly as in the previous log where the association *succeeded* at 23.7 s |
| no `frontend: core option ...` lines, 132 `Current value for core option "X" not found.` | same as the previous boot | **addressed in `.87`** - and this is the log that showed *why*: `RETRO_ENVIRONMENT_GET_CORE_OPTIONS_VERSION` was never answered, so the core delivered its options through the **legacy v0** interface |

**Why the option list's answer never matched, now with a cause instead of a
description.** `CoreOptions::updateFrontend()` asks
`RETRO_ENVIRONMENT_GET_CORE_OPTIONS_VERSION` before each delivery and picks the
interface from the answer. The port had no case for it, `default:` returned false,
the core's `version` stayed at 0 - and v0 is the `"label; value1|value2"` format:
its "value" begins with the option's **label**, its default is the first of the
list rather than the declared default, and the keys are the ones chosen for that
older interface. Every "not found" in this log is downstream of that one missing
answer. `.87` answers **2**.

**About the cut at the end, and about what the user did not see on screen.** The
log ends mid-word (`... for core option "`) in both boots, always in the same
place: the option list. That is not the emulator stopping - it is the log file's
4 KB buffer being lost when the power was cut, and the tail is the part that was
never flushed (documented since `.85`). `Ctrl+F9` does flush; the flush happens on
the way out, so a log that ends exactly at the last line printed before the
shutdown is a log that was flushed correctly, and one that ends in the middle of a
sentence is the opposite. Neither of these two ends at a shutdown line.

**One thing that is NOT in any log here, and would be:** `IPXNET CONNECT` prints
`Timeout connecting to server at <ip>` after 5 s if the tunnel server does not
answer, so a user who tried it would have a line saying so. There is no such line,
so this boot did not reach a connection attempt - which matches "DOS booted and a
game ran". (When it *is* tried, that timeout is measured with DOSBox's *fake*
clock: `fakeGetTicks()` is `steady_clock` **plus every fake sleep**, and
`CALLBACK_Idle()` in that loop makes the offset grow, so the "5 s" can arrive after
a few thousand iterations of real work. Measured on the pin's own code. That is
the next thing to look at when IPX is tried, not before.)

### What `.86`'s boot log showed

The second log with a file on the card, and the first from a build of `.86`. It
answered the question it was asked ("why the pause before DOS now") and found two
things nobody was looking for.

| In the log | Measured | State |
|---|---|---|
| a **20 s pause** between `net: device WLAN` (3.9 s) and the first BM-DOS line (23.9 s), where `.85` was 3 s | `boot: 23899 ms to the network` - the wait itself, not a timeout inside Circle | **fixed**: the wait now ends on the DHCP lease, or 2 s after the link comes up, instead of lingering to its bound |
| `no link yet` printed **150 ms after** `Associated with cc:2d:21:47:e0:91` | the old wait ended on an edge, and the link had just come up | **fixed**: the sentence is read at the moment it is written, and the wait has a grace for the lease (`BARE_NET_DHCP_GRACE_MS`) |
| `Variable ipx::ipx updated to false` with `ipx=true` answered | the core's value list starts at `true` but its **default** is `false`, and the answer did not match either | **fixed**: the option table answers the core's declared default, and every answer is checked against the core's own list before it is given |
| **132** `Current value for core option "X" not found.` lines, 63 distinct options | the frontend's table of the core's options is stale: the core hands over its list hundreds of times per boot, rebuilding the strings it points at, and the port kept the pointers | **addressed** (see below); the *stale strings* are documented and `check-optionlifetime` holds the rule |
| `SF2 7405 KB: 8.1 MB/s, 930 ms SD, 119 ms tsf` | the SoundFont breakdown that `.85` could not give | **closed**: 930 ms of card at 8.1 MB/s, not 5.9 s at 1.2 MB/s. Same file, different card read path |
| no blank lines after core lines, no duplicated Ctrl+F11 lines | `.85b`'s two fixes | **confirmed on the board** |

**What is still not explained**, stated as such: the 132 lines are gone from a
number the port can attribute. The core reads its option table over and over
(`updateFrontend()` is called from `sync_core_opts_to_conf()`, once per option
applied), and it clears and refills the `std::vector` the definitions live in - so
the `const char *` values handed to a frontend are only valid during the call.
The port now copies every string it keeps, which is the part that can be proved
(`check-optionlifetime` proves it with the core's own data model). Whether the 132
misses of `.86` were caused by that, by the ipx-style `first value != default`
mistake, or by an interface the core expects and this port does not implement is
**not established**, and the next board log is what will say: the port now prints
`frontend: core option X: this port answers "...", which the core's list does not
have` when its own answer is wrong, so the next log separates the two cases.

### What `.85`'s boot log said, and what is still open

The first log with a file on the card was 551 lines from a Pi 4 with the WLAN
dongle. Every item below was read out of that file, checked against Circle's or
the core's source, and then either fixed or written down as measured-but-not-
explained. Nothing here is a guess.

| In the log | Traced to | State |
|---|---|---|
| an empty line after **every** core line (212 of 551) | `libretro/src/log.h`: the callback is handed `"%s\n"`, and Circle's logger adds a newline too | **fixed**: the port strips the core's trailing newline |
| every Ctrl+F11 prints the same sentence twice, 5 ms apart, as `dosbox: CPU speed: fixed 16001 cycles.` and then `CPU speed: fixed 16001 cycles.` | `showOsdImpl()` (`libretro/src/libretro_message.cpp`) puts the message on the OSD **and** writes it to the log, and its callers had already written it with `LOG_MSG`, which arrives as `dosbox: <text>` | **fixed where it is produced**: `patches/dosbox-core/0005-osd-does-not-log.patch` adds `showOsdQuiet()` (OSD, no log write) and the five `__LIBRETRO__` call sites in `cpu.cpp` and `drives.cpp` use it. A time-window filter in the port was tried first and **removed** - it hid the duplication instead of removing it |
| `net: DHCP not up after boot wait` at 6.9 s, but the association happens at 19.4 s | one 3 s wait used for both devices | **fixed**: 20 s for WLAN, 3 s for Ethernet, and the report says where it stopped |
| `genet: MAC address is ...` printed on a boot that uses WLAN | `CNetDeviceLayer::Initialize()` calls `m_Bcm54213.Initialize()` on a Pi 4 **before** it looks at `m_DeviceType`, so the Ethernet driver initialises and announces itself either way | **understood, not fixed**: it is Circle's initialisation order, one line per boot (the acceptance criterion holds - *one* line), and silencing it means patching the pinned tree |
| nothing in the boot says where the 8 s went | - | **fixed**: `boot_timing = on` prints it; 5.95 s of it was the 7.4 MB SoundFont read at 1.2 MB/s |
| `pace: ... the pacer is not working` with 38 frames/s against a 14.3 ms budget | the sentence was the same for two different faults | **fixed**: the wording follows the measurement - over budget is "the machine is not keeping up" |
| `fixed 1000 cycles.` rising by exactly 2000 to `32001` over 17 s | each step is one event, and Ctrl+F11 is 2000 per press (the port's own help line says so) | **measured, not explained**: it is one key being held down, but the log does not say who pressed it. Por medir |
| the governor stayed at 1800 MHz printing `busy over14286us` and never `comf` | - | **open**: either the frames really are over budget or the governor cannot see them. `governor = fixed` exists to separate the two |
| WLAN associates at 19.4 s, drops at 24.9 s, associates again at 34.8 s, drops at 40.2 s | - | **open**: Circle's `DISCONNECTED reason=0`, and the reason is in the dongle's firmware, not in the log. Por medir |

### Patches to the core

`patches/dosbox-core/` is applied by every build (`make core-patch`), because a
patch that exists and a patch that is in the binary are two different things.
`make check-host` also **applies them first** and then checks (`check-core-patch`):
a fresh checkout is a normal state, not a failure, and the answer to "the tree
does not carry the patches" is to carry them.

| Patch | What it changes, and why |
|---|---|
| `0001-imgmount-read-contiguous-sectors` | one `read()` per contiguous run instead of one 2048-byte sector at a time |
| `0002-shell-copy-64k-buffer` | the COPY buffer is 64 KB |
| `0003-drive-iso-read-runs` | the ISO driver asks for a run, not a sector |
| `0004-drive-local-real-free-space` | free space comes from the real filesystem |
| `0005-osd-does-not-log` | **new in `.85`**: the OSD stops writing to the log, and the five call sites that need a log line ask for it. The duplicate Ctrl+F11 lines came from here |

The rule for adding one: it fixes a **cause**, and it leaves the log and the
behaviour of DOSBox as DOSBox means them. A filter in the port that hides a
duplicate is not on this list, and the one that used to be is recorded in
`scripts/hostcheck/corelines_test.cpp` so it does not come back.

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
loglevel=4 logdev=tty1 keymap=es usbpowerdelay=500 width=1280 height=720 socmaxtemp=80
```

That is 87 bytes. `width=` and `height=` are rewritten from `boot.conf` every time
a card is made or updated.

### The options that matter for this port

| Option | Values | What it does here |
|---|---|---|
| `width=` / `height=` | up to `1920` / `1080` | **The display mode, and it wins over `boot.conf`.** These are the pixels the port converts every emulated frame into, so the per-frame cost is proportional to them. Unset, Circle asks the firmware for the display's own size, which arrives with the overscan border already subtracted. See the table of modes by board [above](#configuration-bootconf). |
| `loglevel=` | `0` panic ... `4` debug, `5` trace | **A ceiling on severity, not a filter on destination.** `4` (the default) shows everything up to debug; `0` shows only panics. It does *not* choose where the log goes - `boot_log = quiet` in `boot.conf` is what keeps forty core messages off the screen. |
| `logdev=` | `tty1` (screen), `ttyS1` (UART) | Where Circle's logger writes. `tty1` on a board with no serial cable attached. On a Pi 5 the UART is `ttyS11`. |
| `keymap=` | `DE` `DV` `ES` `FR` `IT` `UK` `US` | The **physical** layout Circle decodes, so that the USB report for the key marked `ñ` becomes the right one. It has nothing to do with the layout DOSBox sends to the emulated machine, which stays US unless `keyboardlayout` says otherwise in `dosbox.conf`. This port feeds DOSBox with USB usage codes and never consults Circle's keymap, so the line is set for the console layer (Circle's logger, and the terminal) rather than for the emulated machine. |
| `usbpowerdelay=` | `200` ... `8000` ms | Delay between powering a port and talking to the device. `500` is the value here; raise it if a keyboard or a stick is missed at boot on a board with a hub. |
| `socmaxtemp=` | `40` ... `85` C | The temperature the port's governor treats as a veto: at or above it, the clock drops one level. **`80` here, and 80 is the internal default as well** - so this line changes nothing. Circle itself accepts `40`..`78`; above `78` the key is ignored by Circle and only the port's own default remains, which is the same `80`. |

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
* **`core = auto|dynamic|normal`** selects the JIT. `auto` runs the interpreter
  in real mode and switches to the dynamic recompiler in protected mode, which is
  the default and the fastest for most games. `normal` forces the interpreter and
  is useful when comparing behaviour.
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

## CD and floppy images (`IMGMOUNT`)

There is no physical CD-ROM drive.  An **image** on the card is mounted by DOSBox
itself and the game reads it as if it were a disc - ISO9660 for a CD, a raw image
for a floppy - with DOSBox's own `IMGMOUNT`.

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
produced in that time, and after two seconds of that silence this port's watchdog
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
| `PetSis` | show / hide the status panel |
| `Ctrl+Alt+PetSis` | reboot the board |
| `Ctrl+F9` | shut down safely, then power may be cut |
| `Alt+Pause` | pause / resume the emulated machine |
| `Ctrl+F5` | screenshot to `/DOSBOX/SHOTnnnn.BMP` |
| `Ctrl+F11` / `Ctrl+F12` | emulated cycles, 2000 per press |

Pulling the power is **not** a safe way to stop the machine: FAT on the card and
the SD card's own write cache can leave `dosbox.conf`, a mount or a save file half
written, and there is no filesystem check on a bare metal Pi to repair it
afterwards. `Ctrl+F9` flushes the card, says so on the panel, and only then says
it is safe to cut the power. If the flush fails, it says that instead, with the
card's own error code.

## The status panel

`PetSis` shows one line in a strip at the bottom of the screen that the emulator
never draws over. It is a diagnostic, so it is off by default.

```
Pi 400  4 cores  600 MHz  43C  L2/3 idle idle   pace 70/70 w62% bd70 dup 0   fr 8200us  HDMI 1397/5292  drop 0
└─┬──┘  └──┬──┘  └──┬───┘  └┬┘  └──────┬──────┘   └───────────┬────────────┘   └──┬──┘  └────┬─────┘  └──┬─┘
  board  cores   clock    temp   governor              pace and advances        frame cost   audio    dropped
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

### `dup N`, `drop N`, `HDMI n/m`

`dup` is frames the core asked to repeat (the same picture again) per second;
`drop` is audio samples discarded per second; `HDMI 1397/5292` is the audio
device's queue in hardware frames. Constants are normal. A `drop` that climbs
continuously while the sound stutters is not.

## Network (IPX)

IPX is what DOS games used to play over a network: DOOM, Heretic, Hexen, Warcraft
II, Duke Nukem 3D. This section says exactly how far it is, so that nothing read
here is mistaken for something that works.

**State in `.85`, in one table, and the third row is the honest one:**

| Piece | State |
|---|---|
| `boot.conf` network keys (`net`, `ip`, `netmask`, `gateway`) | **done**, 33 cases in `make check-bootconf` |
| the network starts, one device, one attempt, 3 s bound, one log line | **done**, `make check-net`, and seen on a board |
| the `SDL_net` layer the IPX tunnel calls (`src/platform/bare_sdlnet.*`) | **written and green on the host**: `make check-sdlnet` (21 cases) *and* the real `ipx.cpp` + `ipxserver.cpp` compiled against it |
| `C_IPX=1`, `ipx.cpp`/`ipxserver.cpp` in the image, the `ipx` core option answered `true` | **in the tree**, but **not yet seen on a board** |
| `IPXNET` + `IPXSETUP.EXE` between two machines | **not tested yet**; that is the next board session |

**What `.84` changed about the start of the network**, because it is the thing that
used to hang: the port no longer inherits the *network* half of circle-stdlib. It
calls `CStdlibAppStdio::Initialize()` - screen, USB, FatFs, newlib, and no network -
then reads `boot.conf`, then brings the network up itself with exactly one
`mNet.Initialize (FALSE)` and a **bounded** wait of 3 s. Both methods of
`CStdlibAppNetwork` start the network, which is what made `.83` start it twice and
print `genet: MAC address is ...` twice; and its wait is unbounded, which on a
card with no cable is a blank screen for ever.

**One device, one attempt**, chosen by whether `wpa_supplicant.conf` is on the
card. There is no fallback to the other device: a second `mNet.Initialize()` after
a failed one re-enters the device layer, and on a Pi 4 a device whose init got as
far as connecting its interrupt asserts -

```
assert (!m_bInterruptConnected);        (lib/bcm54213.cpp:670)
```

- which is the red line `.83` printed. If the chosen device does not come up, the
log says so and DOS starts without a network; deleting `wpa_supplicant.conf` is how
you ask for the cable.

**How to check what works, without a board in front of you**: the `net:` line at
boot. If it says `up` with an address, Circle's stack is working and the rest of
IPX has something to build on. If it says `not up`, the problem is a cable, a
router or a `wpa_supplicant.conf` - and it is said before DOS starts, not from
inside a game. Two lines, always:

```
net: device Ethernet
net: DHCP 192.168.1.77 up
```

**And `SD:/dosbox.log` has the whole boot in it** (new in `.85`, see
[`log_file`](#log_file--off--path--new-in-85)), which is what makes that test
possible without a USB-TTL cable on the serial pins.

**The `SDL_net` layer, and what it is.** DOSBox's IPX does not talk to hardware, it
talks to `SDL_net`, and Circle does not have it. `src/platform/bare_sdlnet.cpp`
implements the calls the tunnel actually makes on top of Circle's `CSocket`; the
`SDL_net.h` the core includes is `src/dosbox-stub/SDL_net.h`, which does nothing but
point at that layer. It is compiled twice on purpose - against Circle in the image,
and on the host against stand-ins - and `make check-sdlnet` checks two things: 21
cases of behaviour (byte order of `IPaddress.host`, `NULL`/`"localhost"` meaning
"me", `Send` vs. `SendTo`, `Recv` never blocking) and that the **real** `ipx.cpp`
and `ipxserver.cpp` of the pinned core compile with `C_IPX=1` against it, with all
**11** functions they call defined.

**Corrected from source (it was my assumption in `IPX-TANDA-B-DISENO.md`)**: the
design note said the tunnel needed `select()` and about 24 calls to 15 `SDL_net`
functions. Counted on the **live** code (comments stripped) at `7bcf083`: **41 calls
in `ipx.cpp` + 17 in `ipxserver.cpp` = 58**, and the functions that are actually
called are **11**: `Init`, `GetError`, `ResolveHost`, `Read16`, `Write16`,
`Write32`, `UDP_Open`, `UDP_Bind`, `UDP_Send`, `UDP_Recv`, `UDP_Close`.
**`select()` does not appear**: the only socket-set references are inside a
commented-out block (`ipxserver.cpp`, `closeSocket`) or are just a declaration, and
the `TCP_*` calls are commented out too (`ipx.cpp:766`). That makes the layer
smaller than the note claimed, not optional.

**Why the option has to be answered by the frontend and not by `dosbox.conf`**, for
the record, because the trap looks like a misconfiguration: DOSBox-core's IPX looks
at `[ipx] ipx`, which only exists when the core is built with `C_IPX`, and libretro
writes the option's value from the frontend *over* the .conf file. With `C_IPX=1`
and no answer from the frontend, the core would log
`Variable ipx::ipx updated to false` and there would be no INT 7Ah no matter what
the card says. So the port answers `"true"` (`src/platform/bare_coreopts.h`) and
`sd/dosbox.conf` carries the `[ipx] ipx=true` line that matches it.

**Using it, once it is on a board**: `IPXNET.COM` is registered by the core when IPX
starts (there is no file to copy). Inside DOS:

```
IPXNET STARTSERVER             this machine hosts, UDP port 213, and joins itself
IPXNET CONNECT 192.168.1.50    the others join the host (port 213 by default)
IPXNET STATUS                  what this session is connected to
IPXNET PING                    who else is there, and the round trip
```

then the game's own network setup (DOOM: `IPXSETUP.EXE`) and start a multiplayer
game. It is **DOSBox-to-DOSBox**: a real MS-DOS PC with Novell IPX speaks IPX over
Ethernet 802.3 on the wire, and this port has no bridge for that.

**WLAN: the exact file, and which networks it accepts.** The port invents no
format: the file is read by the `wpa_supplicant` from hostap that Circle packages,
with its usual parser. What follows comes from that code, not from habit.

### `wpa_supplicant.conf`, in the root of the card

```
country=ES

network={
        ssid="my-network"
        psk="my-password"
        proto=WPA2
        key_mgmt=WPA-PSK
}
```

* **`country=` stands alone, outside the block** (it is a global key). Two-letter ISO
  code. Without it the supplicant **never sets the country on the driver**: Circle
  only calls `set_country` when two letters were given (`wpa_supplicant.c`), and the
  driver rejects an invalid code with `Invalid country code` (`driver_circle.cpp`).
  Circle's own README: "the alpha2 ISO/IEC code of the country ... must be set too".
* **`network={ ... }`**: the opening brace on the same line, `network={` - that is
  the string the parser looks for (`config_file.c`). One key per line inside.
* `#` starts a comment **except inside quotes** (`utils/config.c`,
  `wpa_config_get_line`): a password with `#` in it is safe.
* `ssid` and `psk` in quotes. A `psk` of 8 to 63 characters is a passphrase; exactly
  64 hex digits are read as the already-derived key.
* **Hidden SSID**: add `scan_ssid=1` inside the block (it is in Circle's release
  notes).
* Several `network={ }` blocks are allowed; `priority=` and what is in range decide.

### The WLAN chip firmware: which one is yours, and where it comes from

The Pi's WLAN chip **does not hold its firmware**: it asks for it over SDIO at boot
and Circle uploads it into the chip's RAM. Circle does not compile it into the
kernel, so it has to sit on the card, in `/firmware/`. And **the file name depends
on the chip, not on the board being "a Raspberry Pi"**:

| Chip (id) | Files | Boards |
|---|---|---|
| BCM43430 rev 1 | `brcmfmac43430-sdio.bin/.txt/.clm_blob` | early Pi 3, Zero W |
| BCM43430 rev 2 (=43436) | `brcmfmac43436-sdio.bin/.txt/.clm_blob` | Pi 3 B+, some Zero 2 W |
| BCM43455 rev 6 | `brcmfmac43455-sdio.bin/.txt/.clm_blob` | Pi 3 B+, Pi 4 B, **Pi 400** |
| BCM43455 rev 9 (=43456) | **`brcmfmac43456-sdio.bin/.txt/.clm_blob`** | **recent Pi 400, CM4** |
| BCM43455 on the Pi 5 | `brcmfmac43455-sdio.raspberrypi,5-model-b.*` | Pi 5 |

That table is not from memory: it is the `firmware[]` array in Circle's own
`ether4330.c`, which pairs `chipid`+`chiprev` with the file name, and the log shows
the first three lines of the choice:

```
wlan: ether4330: chip 0x4345 rev 9 type 1        <- chip 43455, rev 9 -> 43456
wlan: File: SD:/firmware/brcmfmac43456-sdio.bin
wlan: File does not exist
```

That first line is data, not a label: `chip 0x4345 rev 9` **is** the key that picks
`43456`. A Pi 400 with `rev 6` would ask for `brcmfmac43455-sdio.bin`, which is why
copying "the Pi 4 ones" without reading the log does not work.

Where to get them, in order:

1. **From Circle itself**: run `make` in `addon/wlan/firmware`. Its `Makefile` fetches
   them from `RPi-Distro/firmware-nonfree` at a pinned commit (`FIRMWARE ?= c9d3ae6…`),
   the version Circle considers right. **This is the recommended route.**
2. **From this repo**: `entrega/firmware/` already holds the three 43456 files,
   downloaded from that same commit, because that is what the board asks for.
   `make-sd.sh` copies them into the card's `/firmware/`.
3. **By hand**, from the same place:
   `https://github.com/RPi-Distro/firmware-nonfree/tree/c9d3ae6584ab79d19a4f94ccf701e888f9f87a53/debian/config/brcm80211`
   - `brcm/brcmfmac43456-sdio.bin` and `brcm/brcmfmac43456-sdio.txt`,
   - and the regulatory blob **only** from `cypress/`; `brcm/brcmfmac43456-sdio.clm_blob`
     in that tree is **not** the file you want.

**Trap that costs an afternoon**: the 43455 `.bin` is not in `brcm/` — it is called
**`cyfmac43455-sdio-minimal.bin`** (in `cypress/`) and must be saved as
`brcmfmac43455-sdio.bin`. That is exactly what Circle's `Makefile` does, which is why
using it beats downloading by hand. The `.txt` (NVRAM) and `.clm_blob` (regulatory)
files *are* in `brcm/`.

**Why `/firmware/` and not the root.** The driver does not search for the file: it
builds the path by concatenating a prefix given at construction time with the name
it picked from the table (`namec()` in `p9chan.cpp`: `Path.Format("%s%s", s_pPath, name)`
then `f_open`). That prefix is `CSTDLIBAPP_WLAN_FIRMWARE_PATH`, which in circle-stdlib
is `SD:/firmware/`. Putting the files in the root is not "tidier": they are never
found, because nothing looks there. (Same reason the path is absolute: `SD:/…` resolves
against the mounted volume, not against FatFs' current directory.)

**If it is missing.** Nothing catastrophic, and the log says all of it: the WLAN
attempt fails, `mNet.Initialize()` returns FALSE **before** the network task is
created, the port tries the next device in the list and carries on over Ethernet.
The first line (`chip … rev …`) always appears; if it does not, the problem is below
a file (SDIO contact, no chip), not the name.

### Which network types it accepts

The library built for Circle (`wpa_supplicant/Makefile.circle` in the `hostap`
submodule) defines `CONFIG_DRIVER_CIRCLE`, `CONFIG_CRYPTO_INTERNAL`,
`CONFIG_BACKEND_FILE`, `CONFIG_NO_CONFIG_WRITE`, `CONFIG_NO_RANDOM_POOL`,
`CONFIG_NO_ROBUST_AV`, `CONFIG_NO_WMM_AC` and `IEEE8021X_EAPOL`. What the binary can
do follows from that:

| Network | Works? | Why |
|---|---|---|
| **WPA2-PSK (AES/CCMP)**, WPA-PSK | **yes** | the case in Circle's own example (`proto=WPA2`, `key_mgmt=WPA-PSK`), and the one its README reports tested on a board |
| WPA2-PSK with **TKIP**, and WPA (v1) | should | the RSN code is compiled in; **not verified on a board by me** |
| **Open**, no password | `key_mgmt=NONE`, no `psk` | the parser accepts it; **not verified on a board** |
| **WEP** | `key_mgmt=NONE` + `wep_key0=...` | the parser has the WEP keys; WEP is obsolete and not recommended |
| **WPA3 / WPA2-WPA3 mixed (SAE)** | **no** | that build has no SAE: no `sae.o`/`dragonfly` is compiled and `CONFIG_SAE` is not defined |
| **WPA-Enterprise (802.1X/EAP)**, `key_mgmt=WPA-EAP` | **no** | `tls_none.o` is compiled and no EAP method (`eap_tls`, `eap_peap`, `eap_ttls`...), so there is nothing to authenticate with |
| **WPS** | **no** | not compiled |

In practice: if the router offers **WPA2-PSK** (or a mixed mode that includes WPA2),
it works. If it offers **WPA3 only**, it does not. Most home routers can be set to
"WPA2/WPA3 mixed" or "WPA2-PSK (AES)", and then it does.

Without `wpa_supplicant.conf` the port uses Ethernet and touches none of it. **The
WLAN chip reads all of it from the same card**: if `/firmware/` is empty, Circle's
driver fails, the log says so, and the port carries on with Ethernet.

**A board without WLAN is still an Ethernet board**: the port always links
Circle's two WLAN libraries (`libwlan`, `libwpa_supplicant`), because the
circle-stdlib class it inherits from has those objects as members whether or not
they are used. That is not configuration and takes no room on the card: it is part
of the binary (and it is what made the `.img` grow in `.83`).

**What IPX is not, here.** It is not TCP/IP: there is no emulated NE2000 network
card in this core, so Windows 3.1 with its network driver will not find an
adapter. IPX in DOSBox is **a UDP tunnel on port 213**: one machine is the server
(`IPXNET STARTSERVER`) and the others connect to it
(`IPXNET CONNECT <ip> 213`). A real DOS PC with Novell's IPX speaks IPX over
802.3 Ethernet, which is a different thing on the wire, and that would need a
bridge this port does not have.

## How it works

The port is a **libretro frontend** for exactly one core. DOSBox-core was written
as a libretro core, so it expects a host that registers callbacks (video, audio,
input, environment, log) and calls `retro_run()` once per frame. Everything below
that is this port's own:

* `src/kernel.cpp` - the Circle application: boot order, the frame loop, the
  pacer, the status panel.
* `src/platform/bare_libretro.cpp` - the libretro frontend: callbacks, options,
  keys, shutdown.
* `src/platform/bare_video.cpp` - framebuffer, scaling, aspect ratio, the panel
  slots, screenshots.
* `src/platform/bare_audio.cpp` - HDMI and PWM output, resampling.
* `src/platform/bare_thread.cpp` - the single-threaded replacement for
  DOSBox-core's emulator thread, built on Circle's cooperative scheduler.
* `src/platform/bare_sysinfo.cpp` and `governor_policy.h` - the ARM clock
  governor, its level table and its decision rules.
* `src/platform/bare_net.h` and `bare_net.cpp` - which device (Ethernet or WLAN,
  depending on whether `wpa_supplicant.conf` is there), the addresses Circle's
  stack receives, and the `net:` line in the log. Starting the network itself is
  circle-stdlib's `CStdlibAppNetwork`, which `CKernel` now inherits from.
* `src/platform/bare_dynarec.cpp` - the code cache the JIT needs and that bare
  metal does not otherwise provide.
* `src/platform/bare_storage.h` - the card flush, which is what makes `Ctrl+F9` a
  safe way to stop the machine.

Three decisions shape the rest:

1. **The frame rate is the mode's, not 60.** With `RUN_SYNC` the core returns from
   `retro_run()` once per emulated frame, so a 70 Hz text mode returns 70 times a
   second. Pacing that at 60 would make the machine run 17 % fast, and no cycle
   count can fix it, because cycles decide how much work fits in a frame, not how
   many frames happen per second.
2. **The clock is set at run time.** The governor starts at 600 MHz, measures the
   cost of each frame against the budget the mode implies, and climbs only when
   the frames do not fit - and only while the picture is actually changing.
3. **Everything that can be tested on a PC is tested on a PC.** The build has
   more than 300 host assertions, against stand-ins for Circle and FatFs, because
   a check that needs the board is a check that runs twice a week.

## Tests

```bash
make check-host      # everything that runs on the host, no toolchain needed
make check           # include paths and headers only
make distclean       # remove build/ and third_party/ (keeps opt/)
```

`check-host` is a set of small programs and scripts:

| Target | What it checks |
|---|---|
| `check-platform` | the symbols `bare_env.h` promises against the ones the platform files define |
| `check-kernel` | `kernel.cpp` compiles against a stand-in for circle-stdlib |
| `check-bootconf` | the `/boot.conf` parser, on files people actually write |
| `check-includes` | that every function defined in a header under `src/` is `static`/`inline`/`constexpr`. It looks trivial: it is what turns a "multiple definition" on the board into a two-second failure here |
| `check-init-order` | that `kernel.cpp` starts with `CStdlibAppStdio::Initialize()` and calls `mNet.Initialize()` **once**. Starting the network twice halts the board (`bcm54213.cpp`: `assert (!m_bInterruptConnected)`), and that is what `.83` did |
| `check-kernel-size` | a ceiling on the size of `kernel.o` built on the host: so a blunt growth cannot hide inside "it stopped booting" |
| `check-net` | `bare_net.cpp`: which device (WLAN when `wpa_supplicant.conf` is present), the addresses Circle receives, and the network's log line. It does **not** test the network: that is the board |
| `check-scaling` | aspect ratio and screen usage of the scaler, per mode |
| `check-dynarec` | the page-table walk that makes the JIT cache executable |
| `check-coreopts` | the CPU cycles the frontend asks the core for |
| `check-resample` | the image filter, against patterns with a known answer |
| `check-storage` | the card flush sequence, against a fake FatFs |
| `check-governor` | the clock governor's level table and its decision rules |
| `check-portorder` | when the game-port announcement may happen |
| `check-dynarec-hook` | the JIT hook, compiled against the real core sources |
| `check-sources` | this Makefile's source list against DOSBox-core's |
| `check-sf2reader` | the `.sf2` reader that ships, against files the test writes itself |

`check-dynarec-hook` and `check-sources` need `third_party/dosbox-core`; without
it they report **OMITIDO with a non-zero status**, on purpose. A check that cannot
look is not a check that passes.

## Troubleshooting

**The board stops on the rainbow screen.** That rainbow is painted by the firmware
**before** the kernel is loaded, so what fails is the kernel or something it does in
its first microseconds; and with no framebuffer yet there is no log to read. It has
happened once, in `.83`: the port declared its own `CScheduler` on top of the one
circle-stdlib's base class already brings, and `CScheduler`'s constructor begins
with an `assert` that aborts if one exists already; on a machine with no operating
system an `assert` is `halt()`, which is this screen exactly. If it happens again,
the first thing to look at is **what is constructed twice** when inheriting from a
Circle or circle-stdlib class, and the second is whether `config.txt`'s `kernel=`
matches the board (`[pi4]` covers the Pi 400).

**`make` says `Config.mk not found`.** Circle is not built. Run
`./scripts/setup.sh`.

**The build dies inside libc++ with errors about `__is_array` or
`__builtin_operator_new`.** The toolchain is too old. It must be GCC 15.2 or
newer; see [Build environment](#build-environment). `make version` prints which
compiler the build is using.

**A game is too slow.** That is the emulated CPU, not the port. The cycle count is
answered by the port, not read from `dosbox.conf` - the core rewrites that
variable from its option table during start-up - so editing `cycles` there
changes nothing. If the panel shows the clock dropping to 600 MHz while the game
is still asking for frames, that is a separate fault: see
[the note on the Pi 3 clock](#the-clock-on-a-pi-3).

**The picture does not fill the screen.** That is the aspect ratio being
respected. A 320x200 mode is 4:3 on real hardware, and stretching it to 16:9 is
wrong. Use `display = 640x480` if you want VGA exactly.

**No sound over HDMI but sound over the jack.** The display is the problem, not
the port: `hdmi_drive=2` is already in `config.txt`, and the port picks the jack
when HDMI has no sink. `make AUDIO_DEVICE=pwm` forces the jack.

**The status panel is clipped on the right.** The mode is narrower than 1088
pixels; see [the note on panel width](#display--widthxheight).

**It runs too fast and `cycles` does not help.** Look at `bd` on the panel: if it
is above `W`, the emulated machine is advancing faster than its own mode and the
evidence is in the panel, not in the cycle count. Include the whole panel line in
a bug report.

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

The obvious counters are worse than they look. A healthy machine reads `pace 30/60`
or `35/70` with everything smooth, and a game repeating its picture - menus, status
bars, the gap between two tics - looks exactly like a prompt through any of
`pace`, `bd` or their ratio. Two rules were tried and both were wrong on the board:
"identical frame is idle" (a prompt stepped down, and so did DOOM, and the audio
broke up) and "identical *and* cheap is idle" (DOOM fine, prompt pinned at the top).

What separates them is **duration**: a DOS prompt leaves the screen literally
identical for minutes, and a game repaints something within seconds. So the rule
waits ten seconds before calling a still screen idle. It is not clever, it is
observable, and being wrong costs one level for three seconds.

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
* Everything written for this port - **@mmoroca** & [arena.ai](https://arena.ai),
  2026.

### The clock on a Pi 3

On a Pi 3 the firmware owns the ARM clock: 600 MHz, 1200 MHz and 1.4 GHz are its
own steps, and it moves between them by itself. The port asks for a rate and the
firmware may grant something else - the panel shows what the clock *is*, not what
was asked for. If it reads 600 MHz while the emulator is clearly busy, the game
runs at about the rate the clock allows and the sound stutters.

The governor's own thermal veto is not the cause when the panel shows 60 C or
less: it starts at 80 C, and `socmaxtemp=` in `cmdline.txt` can only *lower* that
(the accepted range is 40-78). Setting `cpu_max_mhz` in `boot.conf` removes the
gap between the governor's levels, which makes the fault easier to see but does
not fix it.

### Patches to third-party code

`patches/` holds fixes for upstream code, in **two sets**, because the two trees
are fetched by different steps and each set is applied by the step that owns it:

| Set | Tree | Applied by |
|---|---|---|
| `patches/*.patch` | Circle (inside circle-stdlib) | `scripts/setup.sh` |
| `patches/dosbox-core/*.patch` | dosbox-core | `make fetch` |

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
```

The patch applies to Circle Step51.1.1, the revision circle-stdlib carries at the
time of writing. If Circle moves and a patch no longer fits, `setup.sh` stops
with the exact `git apply --check` command to run, instead of building a kernel
that is missing the fix.

The dosbox-core set is four patches: three about the cost of one byte copied, and
one about a number DOS reads.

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

The three patches change how many times the image is asked for the bytes in between;
the fourth changes a number DOS reads. None of them changes what DOS sees
otherwise: same directory, same files, same error messages.

## Acknowledgements

Inspired by the work of [@rtomasa](https://github.com/rtomasa) on Pi-DOS
(<https://github.com/rtomasa/Pi-DOS>), a DOSBox for the Raspberry Pi running
under Linux, and by the challenge proposed by [@shaeon](https://github.com/shaeon),
author of ZXMetalCircle (<https://github.com/shaeon/ZXMetalCircle>).

No code is copied from either project. What they gave this one is the idea that a
Raspberry Pi can run a whole computer's worth of software with no operating
system underneath, and the reason to try it with DOSBox.
