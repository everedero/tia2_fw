# Tia2 firmware

Replacement MSP430 firmware for the tia2 and its remote control.

| Folder       | Board      | Status                                           |
|--------------|------------|--------------------------------------------------|
| `remote_fw/` | remote     | tested with a tia2                               |
| `tia2_fw/`   | tia2       | tested on a tia2 on bench supply, not on battery |
| `common/`    | both       | CC2500 driver and packet format                  |
| `test_remote/` | nRF52DK + CC2500 module | Zephyr app that tests `tia2_fw` over the radio |

The two firmwares only work with each other: their commands are not the original ones. **Replace
both the tia2 and the remote, or neither.** The wanted behaviour is in
[NEW_BEHAVIOUR.md](NEW_BEHAVIOUR.md).

Both boards have an 8 KB MSP430G2xx (device ID 0x2452) and are flashed over Spy-Bi-Wire, a
two-wire debug port.

**Back up the original firmware before writing anything.** It can't be recovered after an erase.

## Documentation

* [Radio protocol](docs/spi_cc2500_protocol.md): packets, modes, timing, CC2500 settings
* Schematics draft in [docs/hardware/](docs/hardware/))

## Installation

The package names are for Debian and Ubuntu.

### 1. MSP430 compiler

TI's GCC comes as two archives: the compiler, and the headers with the linker scripts.

Download and install the MSP430 from TI website:

```bash
sudo apt install build-essential curl unzip bzip2
mkdir -p ~/Documents/tools && cd ~/Documents/tools
B=https://dr-download.ti.com/software-development/ide-configuration-compiler-or-debugger/MD-LlCjWuAbzH/9.3.1.2
curl -fLO $B/msp430-gcc-9.3.1.11_linux64.tar.bz2
curl -fLO $B/msp430-gcc-support-files-1.212.zip
tar xf msp430-gcc-9.3.1.11_linux64.tar.bz2
unzip -q msp430-gcc-support-files-1.212.zip
./msp430-gcc-9.3.1.11_linux64/bin/msp430-elf-gcc --version
```

If the links are dead, get both files from
[TI's MSP430-GCC page](https://www.ti.com/tool/MSP430-GCC-OPENSOURCE).

To install somewhere other than `~/Documents/tools`, pass the folder to make: `make TOOLS=/opt/ti`.

### 2. Flasher

You need one of these. Only the first has been used with this firmware.

| Flasher | Hardware | Notes |
|---------|----------|-------|
| [msp430\_flash](https://github.com/everedero/msp430\_flash) | a Zephyr board with two free 3.3 V GPIOs, e.g. a Nucleo-H745ZI-Q | our own tool, used below |
| [mspdebug](https://github.com/dlbeer/mspdebug) | a TI LaunchPad (its debugger half), MSP-FET or Olimex probe | `sudo apt install mspdebug` |
| [MSPFETSim](https://github.com/toasterllc/MSPFETSim) | an FTDI FT232H, FT2232H or FT4232H | simulates a TI eZ-FET for mspdebug; its author lists the MSP430G2452 as tested |
| [Replicator430](https://github.com/ddcc/Replicator430) | your own microcontroller board | TI's reference code, to port yourself |

#### msp430\_dump

I have a MSP430 flasher tool port on Zephyr. It was built and tested on a Nucleo board,
but could be used on any Zephyr-compatible board, since it is a bitbanging thing.

For installation, follow the Zephyr getting started guide to get all the
[Zephyr dependencies](https://docs.zephyrproject.org/latest/develop/getting_started/index.html).

First Python 3.12 or later, then OpenOCD, which flashes the Nucleo:

```bash
sudo apt install openocd
sudo usermod -aG dialout $USER     # serial port access, log in again afterwards

python3 -m venv ~/probe_ws/.venv
source ~/probe_ws/.venv/bin/activate
pip install west
cd ~/probe_ws
west init -m https://github.com/everedero/msp430\_flash .
west update
west packages pip --install
west sdk install --gnu-toolchains arm-zephyr-eabi
```

## Build

```bash
cd remote_fw
make test     # checks the button and packet logic on the PC
make          # builds fw.elf, fw.hex and fw.bin
```

`fw.bin` covers the whole main flash (0xE000-0xFFFF), so it is always 8192 bytes.

`tia2_fw/` builds the same way, with options:

| Option             | Use                                                                  |
|--------------------|----------------------------------------------------------------------|
| `make`             | the tia2                                                             |
| `make BOARD=remote`| runs on the remote's board, to test without a tia2 (**+** is the button) |
| `make ECHO=1`      | test build: transmits its state, shown by `test_remote`              |

**`fw.bin` is for the board of the last build.** `make` prints which one. The two boards are wired
differently: never flash one's image on the other.

## Wire the target

| Target pad | Signal        | Nucleo-H745ZI-Q |
|------------|---------------|-----------------|
| TEST       | SBWTCK        | D3              |
| TDIO       | RST / SBWTDIO | D2              |
| VCC        | 3.3 V         | 3V3             |
| GND        | ground        | GND             |

**Never power the board from two sources.** Take out the remote's batteries. On the tia2,
disconnect the battery and unplug the charger. Wire with the probe unplugged from USB.

On the tia2, this is enough to flash, but **the LED and the motor run from VBAT**: they stay dead on
3V3 alone. To test them on the bench, also wire the Nucleo's 5V to VBAT, **with the battery
disconnected**, and remove D3 and D2 once flashed.

For other probe boards, see the msp430\_flash README.

## Flash with msp430\_flash

Run these from `~/probe_ws`, with the venv active. The probe acts once, 12 s after each reset, so
start the capture right after `west flash`. If you miss it, start the capture, then press the
probe's reset button.

### 1. Back up the original firmware

```bash
west build -p -b nucleo_h745zi_q/stm32h745xx/m7 msp430\_flash
west flash -r openocd
(stty 115200 raw -echo; timeout 60 cat) < /dev/ttyACM0 > capture.txt
grep '^:' capture.txt | tr -d '\r' > backup.hex
objcopy -I ihex -O binary --only-section=.sec2 backup.hex backup.bin
stat -c %s backup.bin              # must be 8192
```

Reset the probe, capture again, and check that both dumps are identical. Keep them safe.

### 2. Find the chip's identifier

The flasher only writes if the word at 0x10C0 matches the one you give it. It differs between
chips, so this prevents writing to the wrong board.

```bash
grep '^:1010C0' backup.hex         # :1010C0003C8E... means 0x8E3C (low byte first)
```

### 3. Write the firmware

Use the absolute path of `fw.bin` and your own identifier:

```bash
west build -p -b nucleo_h745zi_q/stm32h745xx/m7 msp430\_flash -- \
  -DCONFIG_SBW_FLASH_IMAGE=\"/abs/path/remote_fw/fw.bin\" -DCONFIG_SBW_EXPECT_TLV=0x8E3C
west flash -r openocd
(stty 115200 raw -echo; timeout 60 cat) < /dev/ttyACM0
```

The log must end with `PASS`. After a `FAIL`, check the wiring and reset the probe to try again: a
failed write does not lock the chip.

### 4. Make the probe read-only again

Otherwise the probe goes on trying to write each time it resets:

```bash
west build -p -b nucleo_h745zi_q/stm32h745xx/m7 msp430\_flash
west flash -r openocd
```

### Restore the original firmware

Repeat steps 3 and 4 with `backup.bin` instead of `fw.bin`.

## Flash with mspdebug

Not tested with this firmware. `rf2500` is the driver for the original LaunchPad (MSP-EXP430G2).
Use `tilib` for an MSP-FET or a newer LaunchPad (it needs TI's `libmsp430.so`), and see
`mspdebug --help` for the others.

```bash
# Back up first
mspdebug rf2500 "hexout 0x1000 0x100 info.hex" "hexout 0xe000 0x2000 main.hex"
# Write, then check
mspdebug rf2500 "prog remote_fw/fw.hex" "verify remote_fw/fw.hex"
# Restore the original firmware
mspdebug rf2500 "prog main.hex"
```

**Never use `erase all`.** It can also erase the info memory, which holds the factory clock
calibration.

## Using the tia2

| Button             | Action                                                          |
|--------------------|-----------------------------------------------------------------|
| off, hold 1 s      | turn on: the radio listens, the motor is stopped                |
| short press        | next pattern (6 in total), starts the motor                     |
| double press       | increase the strength, starts the motor                         |
| hold 0.6 s         | decrease the strength, down to the lowest level                 |
| triple press       | radio off until the next turn-on                                |
| hold 3 s           | turn off (the strength goes down one step on the way)           |

Patterns, in order: continuous, very slow up/down (7 s), slow up/down (3.5 s), fast up/down (1.7 s),
slow on/off, fast on/off. The times are for one cycle at full strength. At the lowest strength, up/down
feels continuous.

| LED                | Meaning                                                         |
|--------------------|-----------------------------------------------------------------|
| slow blink (2 s)   | on, radio listening                                             |
| 5 fast blinks      | radio turned off                                                |
| steady             | on with the radio off, or fully charged when off                |
| 1 s blink          | off, charging                                                   |
| continuous fast blink | battery below about 2.7 V                                    |

It turns off after 1 h with the motor stopped.

## Test tia2_fw over the radio

`test_remote` plays the remote, on an nRF52DK with a CC2500 module (`boards/` has the wiring).
Flash the board with an `ECHO=1` build, turn it on, then in the nRF52DK's shell:

```
tia send next|prev|plus|minus|radio_off
tia watch       toggles the display of the board's state, on by default
tia test        automatic test, ends with PASS or FAIL
```

It also shows each command sent by `remote_fw`, and how many packets of the burst it received.

## Using the remote

| Buttons                  | Action                                              |
|--------------------------|-----------------------------------------------------|
| **+**                    | increase the strength, starts the motor             |
| **-**                    | decrease the strength, down to the lowest level     |
| **MOD**                  | next pattern (6 in total), starts the motor         |
| **MOD** and **-**        | previous pattern                                    |
| hold **+** and **-** 1 s | the tia2 stops listening until its next turn-on     |
| hold **-** 1 s           | turn the remote off, the tia2 goes on               |
| off, **+**               | turn the remote on, sends nothing                   |

Short presses act when the buttons are released, long ones while holding. The remote can't turn the
tia2 on or off, or stop its motor: use the button of the tia2.

The LED blinks once when the remote transmits, which does not confirm that the tia2 received
anything. It blinks 3 times when the remote turns on or off. If it lights for 1 s, the radio does
not answer.
