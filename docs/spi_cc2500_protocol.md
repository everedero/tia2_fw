# tia2 remote control protocol (CC2500)

The Tia 2 remote drives the device over a one-way 2.4 GHz link. Both ends use an MSP430 and a
TI CC2500; the remote adds a CC2591 range extender. According to the datasheet, the remote also
works with the Oden 2 and Lyla 2.

Where each fact comes from:

* **[M]** measured: SPI trace, radio sniffer or bench test
* **[F]** read in the disassembly of the original firmware, not checked on the bench
* **[U]** untested guess

All bytes are hexadecimal. Times marked "est." assume a 4 MHz SMCLK, which was not measured.

## Packet

```
 01  | cmd | A5 | level level | ID0 ID1 | M  | S
addr |     |    |             |         | (long packets only)
```

| Byte | Field | Meaning |
|------|-------|---------|
| 0    | addr  | `01`, the CC2500 hardware address filter [M] |
| 1    | cmd   | `00` run, `5A` stop [M], `AA` write ID [F] |
| 2    | `A5`  | constant [M]; the device does not check it [F] |
| 3, 4 | level | motor level, sent twice [M] |
| 5, 6 | ID    | always `00 00` in captures [M]; must match the ID of the device [F] |
| 7    | M     | mode, 0 to 7 [M] |
| 8    | S     | strength, 05 to 10 (5 to 16) [M] |

The remote alternates a short packet (7 bytes, no M and S) and a long one (9 bytes), one every
58 ms [M]. **The device only reads packets of exactly 9 bytes** [F], so the short ones appear to
be useless to it, and the device gets a usable packet every 116 ms.

On the SPI bus, a packet starts with `7F`. That is the TX FIFO burst-write header, it is not sent
over the air.

Captured examples [M]:

```
7F 01 00 A5 28 28 00 00 00 05   start-up: mode 0, flat
7F 01 00 A5 10 10 00 00 01 05   mode 1, small movement
7F 01 00 A5 40 40 00 00 02 08   mode 2, strength 8
7F 01 00 A5 80 80 00 00 03 10   mode 3, maximum strength
7F 01 5A A5 00 00 00 00 03 05   stop
```

### Level

The device copies the level straight into its PWM compare register, with a period of 80 [F]:

* `00`: motor off
* `28`: lowest level of the button modes (8 x 5), about 31 %
* `80` and above: fully on

By hand, it feels saturated from about `78` (94 %) [M].

### Commands

* **`00` run**: apply the level, remember M and S.
* **`5A` stop**: motor off, forget the link and search for a remote again [F].
* **`AA` write ID**: erases the stored ID in info flash and writes 2 bytes. The firmware clears the
  ID in RAM just before, so it always writes `00 00` [F]. The remote was never seen sending it. **Do
  not send it**: it wears the flash and brings nothing.

The device sets its ID to `00 00` at boot [F], so every remote controls every device in range:
there is no real pairing.

## Modes

The middle button cycles M from 0 to 7. + and - change S between 5 and 16. The remote computes the
level itself and sends it, short packets included [M].

| M | Manual        | Level sent [M] |
|---|---------------|----------------|
| 0 | SenseMotion 1 | tilt: `28` flat, `64` at 90 degrees |
| 1 | SenseMotion 2 | movement: `08` still, up to `80` shaken |
| 2 | Pattern 1     | constant 8·S |
| 3 | Pattern 2     | `00` ×7, 8·S ×7 |
| 4 | Pattern 3     | 8·S ×3, `00` ×4 |
| 5 | Pattern 4     | sawtooth: `28`, `30` … up to 8·S, 2 packets each, then 8·S ×9 |
| 6 | Pattern 5     | triangle 8·S ↔ `28` in steps of 8, one every 8/3 packets, ends ×5 |
| 7 | Pattern 6     | pseudo-random, ignores S: table below, 7 packets per level |

"×7" means 7 packets of 58 ms. On mode entry the remote may first ramp up from `00`.

* Mode 0 goes beyond `64` when the remote is tilted further: up to `7D`, in steps of 5 [F].
* Mode 1 sends 8 × a strength from 1 to 16, which goes up by 1 when the remote moves enough and down
  by 1 otherwise [F].
* Entering mode 2 sets S to 10 [F].

Mode 7 levels [M]. They come from a shift register in the remote [F] and repeat after 127 levels:

```
60 50 30 70 60 50 30 60 50 30 70 70 60 50 48 40
28 38 48 50 30 60 40 38 48 50 30 70 70 70 60 40
28 38 48 40 28 28 28 28 38 30 60 40 38 30 60 50
30 60 40 28 38 30 70 60 40 38 30 70 60 50 48 50
30 70 60 40 28 28 38 48 40 38 30 60 40 28 28 28
38 48 50 48 50 48 50 30 60 50 48 40 38 48 40 38
48 50 48 40 38 30 70 70 60 40 38 48 40 28 38 30
60 50 48 50 48 40 28 28 38 30 70 70 70 70 70
```

## Link

The device never transmits (three sniffer captures) [M]. The remote behaves the same with or
without a device.

### Channel

* Base 2420.000 MHz, 200 kHz per channel.
* At power-up the remote listens for about 1 s, then picks a channel from 0 to 9: 50 RSSI reads on
  each, lowest peak wins, the last channel used is skipped [F]. Channels 0, 1, 3, 4, 7 and 8 were
  seen [M].
* The device scans channels 0 to 10 in a loop until a long packet with the right ID arrives [F].
  After about 1 min (est.) without a link it scans one time out of three [F].
* So a transmitter can stay on one fixed channel. Channel 4 works [M].
* Our remote set to channel 4 is received on channel 3 of the nRF52 kit's CC2500 module [M],
  probably a crystal offset [U]. Try the neighbouring channels when sniffing.
* The CC2500 has spurs at multiples of 13 MHz (2418 and 2431 MHz are close to or in the band).

### Timing

| Gap between packets | Result on the device [M] |
|---------------------|--------------------------|
| 58 ms               | original remote |
| about 112 ms        | safe, on battery |
| 150 to 200 ms       | sometimes dropped, on battery |
| 500 ms              | dropped |
| 2000 ms             | blinks yellow, ignores packets |

Every packet received makes the motor dip slightly when on battery, with the original remote
too [M]. A low battery also looks like bad reception: **test with the device on mains power**.

### Link loss

From the firmware [F]:

1. after 51 polls without a valid packet (about 0.5 s est.), the device generates the pattern of
   the last M by itself, at the last S. Modes 0 and 1 hold the last level;
2. after 500 polls (about 5 s est.), it searches for a remote again. Nothing in this path stops the
   motor.

**This does not match the bench**, where the link was lost in under 2 s with a yellow blink [M].
A low battery during that test may explain it, but that is a guess [U].

Test to settle it: device on mains power, send mode 3 at S = 8 for 5 s, cut the transmitter without
sending a stop, and time what the motor does for 30 s. Repeat with S = 16 to see whether the strength
follows S.

Until then, **assume the motor keeps running if the link drops**, and always send a stop burst.

### Stop

The remote sends several `5A` packets, then resets itself through its watchdog [F]:

| Cause | Stop packets |
|-------|--------------|
| - pressed at S = 5, + and - together, or auto-off (about 1 h est.) | 6 |
| + and - held | 5 |
| low battery, or wake-up without a button pressed | 4 |

Only the long ones count for the device, so about half.

The device has its own auto-off after about 1 h (est.) with the motor stopped [F].

## Radio settings

250 kBaud MSK, 4-byte preamble, 30/32 sync bits, 542 kHz RX bandwidth, CRC with autoflush, address
check on. Both firmwares hold sync bytes `5A A5` in their settings table but never write them to the
chip: **the sync word is the default D391** [F].

Both boards use the same register values [F], except the GDO pins:

| Register | Remote | Device |
|----------|--------|--------|
| IOCFG2 (00) | `5C` | `29` |
| IOCFG0 (02) | `5B` | `06` |

On the remote, these two pins drive the CC2591: GDO2 is the inverted LNA_PD and goes to EN, GDO0 is the
inverted PA_PD and goes to PAEN. HGM (high gain) comes from the MCU and stays high. Before sleep, both
GDO pins are forced low (`2F`), otherwise the CC2591 stays powered.

### Initialisation trace

SPI trace of the remote [M]. The bytes in brackets are MISO, when useful.

```
30 // SRES Reset chip
0B 0A
0C 00
0D 5D
0E 13
0F B1
10 2D
11 3B
12 73
13 22
14 F8
0A 00
15 00
21 B6
22 10
18 18 // FS_AUTOCAL=1, automatically recalibrate from IDLE to TX/RX
19 1D
1A 1C
1B C7
1C 00
1D B0
23 EA
24 0A
25 00
26 11
29 59
2C 88
2D 31
2E 0B
00 5C
02 5B
07 0A
08 04
09 01
06 09 // Set pkt len for burst write
7E FF FF FF FF FF FF FF FF // Burst write PATABLE
8F FF [00 B1] // Read back FREQ0: the whole init is retried until it is B1
3A
3B
36 // IDLE
00 5C [0F 0F]
02 5B [0F 0F]
36 // IDLE
36 // IDLE
80 00 [00 5C] // IOCFG
0A 01 [0F 0F] // CHANNR
3A // SFRX Flush RX FIFO
3B // SFTX Flush TX FIFO
36 // IDLE
34 // SRX: switch to RX, calibration first
// 20 ms
A5 FF [10 1C] // Read FSCAL1
F4 00 [10 CB] // Read RSSI
F4 00 [10 CD]
[...]
```

Status byte, returned on MISO with every header:

* bit 7 = 0: chip ready
* bits 6-4: state. 0 IDLE, 1 RX, 2 TX, 4 calibration
* bits 3-0: bytes free in the TX FIFO (writes) or available in the RX FIFO (reads), F = 15 or more

Status reads can be corrupted when the value changes during the read (CC2500 errata): read twice and
compare.

### Sending a packet

```
36 [0F]                     // IDLE
80 00 [00 5C]
7F 01 00 A5 28 28 00 00     // fill the FIFO
06 07                       // PKTLEN: 7 or 9
35                          // STX
80 00 [40 5C]               // calibrating
                            // 1 ms
80 00 [20 5C]               // still sending
3B                          // SFTX
36                          // IDLE
34 [0F]                     // SRX
36 [4F]                     // IDLE
                            // 54 ms
```

**Wait for IDLE after STX before flushing.** Calibration takes about 0.8 ms and sending about 0.6 ms.
Cutting at 800 µs gave packets the device did not react to [M].

### SPI bus

The bus is bit-banged on both boards [F], which explains the irregular clock, 140 kHz at most [M].
There are no test points on it: solder wires to the MCU pads (see the schematics).

A bare CC2500 module at PATABLE `C6` is enough at bench distance [M]; the remote uses `FF`.

## Our remote firmware

[`remote_fw/`](../remote_fw/) sends the same packets, with these differences:

* fixed channel 4;
* modes 2 to 7 only, S from 5 to 16, level = 8·S;
* it transmits only after a button press: one long packet every 8 ms for 1.5 s, then silence;
* a stop burst lasts 3 s.

**Between bursts it relies on the device running the pattern by itself**, see [Link loss](#link-loss).

Checked with a sniffer on 2026-12-13: modes, strength limits, stop burst, no bad CRC inside the
bursts [M]. Not done yet: a test with the device, and the sleep current.

## Commands of our tia2 firmware

`tia2_fw` plays the patterns itself, so the remote only sends button presses. Same radio settings
and packet length as above, but not compatible with the original devices:

`01 cmd A5 00 00 00 00 00 seq`

| `cmd` | Action                        |
|-------|-------------------------------|
| `10`  | next pattern                  |
| `11`  | previous pattern              |
| `12`  | strength + (starts the motor) |
| `13`  | strength -                    |
| `14`  | stop listening to the radio   |

Other values are ignored, including those of the original protocol.

* One press is a burst of identical packets, one every 8 ms for about 300 ms. `seq` changes at each
  press, and the tia2 acts once per `seq`. It forgets `seq` after 0.5 s without packets, so a
  remote may restart its counter.
* The tia2 scans channels 3, 4 and 5, about 25 ms each: the crystals of the boards are too far
  apart to rely on one channel. Send on channel 4.
* Nothing is sent back. Only the test builds (`ECHO=1`) transmit, about every 65 ms:
  `01 E0 A5 level pattern strength flags seq count`, with `level` from 0 to 128, `flags` bit 0 =
  listening, bit 1 = low battery, and `count` the number of actions done.

## Corrections to earlier notes

| Earlier note | What the firmware shows |
|--------------|-------------------------|
| Bytes 5 and 6 are always zero | they are an ID, and must match |
| Bytes 3 and 4 are accelerometer data | they are the motor level, computed by the remote |
| The device ignores M and S | it uses them when packets stop arriving |
| The level saturates at `78` | it is fully on at `80` |
| The device follows short packets too | it only reads 9-byte packets |
| The remote's channel is not the quietest | it takes the lowest RSSI peak, without the last one used |
| `8F FF [00 B1]` reads CHANNR | it reads back FREQ0 |

## CC2500 pinouts

### Chip

<!--
            SI    GND   DGUARD  RBIAS  GND
       +--------------------------------------+
       |  o  |     |      |      |      |     |
       |                                      |
       |     20    19     18     17     16    |
       |                                      |
       |                                      |
SCLK   |- 1                                15-| AVDD
       |                                      |
       |                                      |
SO     |- 2                                14-| AVDD
       |                                      |
       |                                      |
GDO2   |- 3                                13-| RF_N
       |                                      |
       |                                      |
DVDD   |- 4                                12-| RF_P
       |                                      |
       |                                      |
DCOUPL |- 5                                11-| AVDD
       |                                      |
       |                                      |
       |    |     |      |      |      |      |
       |                                      |
       |     6    7      8      9      10     |
       +--------------------------------------+
           GDO0  CSn   XOSC1   AVDD   XOSC2
-->

![Kroki generated PlantUML](https://kroki.io/ditaa/svg/eNq9lMEOgjAMhu8-Re9kCRugcpxrJETCCAvGm2-gL8DDu60Q0ZgMjdDD3275ab6FdQDPMKXTokarWHSytUV7KKXxm5vBFbFZEY3-HuDuFUb9mPqJf068-UXslOd-wfeUdpS2f-g_w29UdXIFAx4y84z1IM-Iy0NpKhiIIFS6FlSBWhBUEoRKLFR7vNaLQ6E9OUGlQShBUM3yUEp3TeWgsiAUX-v3Tf3Buf6-P7x-4KeXJhloriEfThyPtl_fJv_eobZ9lLnZ-qKNcsMr6S64pdg8AOfCyos=)

### Small module

Shenzen Puffin Electronics CC2500 R1 module, from AliExpress, sold without a pinout.

Pin 1 is top left when the marking reads the right way up.

```
1- VDD (3.3V OK)
2- GND
3- MOSI
4- SCLK
5- SO (GDO1)
6- GDO2 (non mandatory)
7- GDO0 (Atest)
8- CSn
```
