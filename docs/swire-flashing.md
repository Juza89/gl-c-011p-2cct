# Connecting to the TLSR8258 over SWire: how-to

This covers wiring a programmer to the Gledopto's TLSR8258, checking the link, and taking a full 512 KB flash backup. **Nothing in this guide writes to the chip's flash.** Writing is covered in [modifying-the-firmware.md](modifying-the-firmware.md), and only after a verified backup exists.

Wiring diagram: [swire-wiring-schematic.png](swire-wiring-schematic.png) (vector source: [swire-wiring-schematic.svg](swire-wiring-schematic.svg)). Chip pinout: [tlsr8258-et32-pinout.png](tlsr8258-et32-pinout.png).

## 1. Two ways in

| | Route A: TLSRPGM | Route B: TlsrComProg825x |
| --- | --- | --- |
| Hardware | TB-03F-Kit or TB-04-Kit (about 5 €) running pvvx's `uart2swire.bin`. The kit's own CH340 is the USB link. | Your USB-TTL adapter (CH340 or PL2303, 3.3 V logic) plus a 1–1.8 kΩ resistor |
| PC tool | `tools\TLSRPGM\TlsrPgm.py` | `tools\TlsrComProg825x\TlsrComProg.py` |
| Wires to the Gledopto | SWS, RESETB, GND | SWS, RESETB, GND **and** the chip's UART pins PA0 (RX) and PB1 (TX) |
| SWire | Real SWire master in hardware, about 1 Mbit/s, reliable | Emulated with UART bytes. hacst.net calls this route slow and unreliable. |
| Side effect on this board | None beyond SWS/RESETB | PA0/PB1 also drive the indicator LED (see 3.2) |

**TLSRPGM itself cannot run on a plain USB-TTL adapter.** It is firmware for a Telink module that acts as the SWire master; `TlsrPgm.py` talks to that module. Your USB-TTL adapter is used either once, to put TLSRPGM onto a bare TB-03F/TB-04 module (step 4.1), or directly for Route B.

**Route B is the one that was used and tested in this project.** Route A should be more reliable on paper, because it touches only SWS and RESETB, but it has not been tried on this controller.

## 2. What to install

Work in the root folder of this repository, in Windows PowerShell:

```powershell
cd tools
git clone https://github.com/pvvx/TlsrComProg825x.git
git clone https://github.com/pvvx/TLSRPGM.git
python -m venv .venv
.\.venv\Scripts\python.exe -m pip install pyserial
cd ..
```

TLSRPGM is only needed for Route A. If the adapter shows as an unknown device in Device Manager, install the WCH CH340 driver or the Prolific driver. Cheap PL2303HX clones often need an old Prolific driver. Avoid FTDI adapters and adapters with an LED on RX for Route B (pvvx).

## 3. Before soldering: checks

### 3.1 Pads and power

![Close-up of the TLSR8258 with pins 1, 3, 5, 6 and 25 numbered, and the RX, TX, SWS, 3.3 and GND pads below it](images/chip-pins-and-pads.jpg)

*The numbers are chip pins, counted anticlockwise from the dot at pin 1. The names are printed next to the pads. In this photo, pin 25 is at the top of the left side.*

1. Find the SWS pad and confirm continuity to QFN pin 5 (PA7).
2. RESETB is QFN pin 25 (in the pinout: top edge, last pin before the corner, between VANT pin 26 and PC4 pin 24). No pad has been found, so solder a fine enamelled wire (0.1–0.2 mm) to the pin or to the first via or part on its trace. Pin 25 has an internal pull-up and is active low.
3. Find GND and 3.3 on the 5-pad row.
4. **Power: one 3.3 V source only.** Either keep the 12–54 V LED supply connected and leave the programmer's 3.3 V unconnected, or disconnect the LED supply and feed the 3.3 pad from the programmer. Never both. Disconnect the LED strips for the first sessions.
5. On the adapter, set the logic jumper to 3.3 V and measure TXD idle level: it must be about 3.3 V, not 5 V.

### 3.2 Route B only: PA0 and PB1

Route B needs the chip's hardware UART: PA0 (QFN pin 3) as RX and PB1 (QFN pin 6) as TX. That's where pvvx's loader answers after it has been pushed into RAM over SWS (`Uartfloader\Source\main.c` sets PA0 = UART RX and PB1 = UART TX).

- The module has pads marked RX and TX. Check with a meter whether they go to pins 3 and 6 before using them.
- Checked on this board: pin 3 (PA0) and pin 6 (PB1) drive the indicator LED (green and red, active low), not a MOSFET gate. The LED may flicker during transfers; that is harmless.

## 4. Route A: TLSRPGM

### 4.1 One-time: put TLSRPGM firmware on the TB-03F-Kit

This writes to the **programmer kit's** flash only, not to the Gledopto. The Gledopto is not connected during this step.

1. Plug the TB-03F-Kit in by USB. Note its COM port in Device Manager (example: COM6).
2. Jumper the kit's **SWS** pin to **pin 2 of its CH340** (TXD side), as in pvvx's photo `tools\TLSRPGM\sources\UART2SWire\tb-0x-pgm\TB-03F-Kit-pgm.jpg`.
3. Run:

   ```powershell
   cd ".\tools\TlsrComProg825x"; & "..\.venv\Scripts\python.exe" TlsrComProg.py -p COM6 -t500 we 0 ..\TLSRPGM\sources\UART2SWire\bin\uart2swire.bin
   ```

   If it can't connect, raise `-t` to 5000 and press the kit's RST button during the activation. A "Wrong RX-TX connection?" warning is normal here (pvvx's own log shows it).
4. Remove the SWS to CH340 jumper.
5. Self-test: connect kit **D4** to kit **SWS** and run `TlsrPgm.py -pCOM6 i`. It should print the kit's own chip ID. Remove the jumper afterwards.

If you have a bare TB-03F or TB-04 module instead of the kit, do the same with your USB-TTL adapter wired as in Route B of the diagram (module pins: SWS, RX, TX, RST).

### 4.2 Wiring to the Gledopto

| TB-03F-Kit | Gledopto |
| --- | --- |
| D4 (SWM) | SWS pad (PA7, pin 5) |
| D3 (reset out) | RESETB (pin 25) |
| GND | GND pad |
| 3V3 | 3.3 pad, only if the LED supply is disconnected |

The kit's B4 "Power" output (max 16 mA) is too weak for this module. Don't use it.

### 4.3 Test the link

```powershell
& ".\tools\.venv\Scripts\python.exe" .\tools\TLSRPGM\TlsrPgm.py -pCOM6 -t100 -a200 -s i
```

A good result shows `Chip ID: 0x5562`, a Flash JEDEC ID with `Size: 512 kbytes`, and hex dumps of flash, analog registers and registers. That command only reads. `-s` stops the CPU so the stock firmware can't toggle the outputs while you read.

**Don't add `-c`** (CPU stall) when reading flash. hacst.net traced corrupt, non-repeatable reads to it: a stalled CPU half-wakes and fetches code from the same flash being read. Use `-s` only.

## 5. Route B: TlsrComProg825x with the USB-TTL adapter

### 5.1 Wiring (pvvx schematic)

| Adapter | Gledopto |
| --- | --- |
| TXD | PA0 (pin 3, chip RX) through about 470 Ω, **and** through R1 1 kΩ to the SWS pad |
| RXD | PB1 (pin 6, chip TX) **only**. Not to SWS. |
| RTS | RESETB (pin 25) |
| GND | GND pad |
| 3.3 V | 3.3 pad, only if the LED supply is disconnected |

**Tested on this board (2026-12-20):** pvvx's schematic also ties RXD and PB1 to SWS. With that wiring, full reads crashed the loader at 0x1E800 every time. The likely cause is that the loader's UART replies reach the chip's own SWS pin and look like SWire commands. Keeping SWS on the TXD resistor only fixed it: three full reads, zero retries, identical hashes. The "Wrong RX-TX connection?" warning still appears and is harmless.

Also, pvvx's `rf` saves a block even when it fails CRC. For full reads, use `tlsr_read.py` as in section 6. It retries, checks CRC and only reads.

`TlsrComProg.py` drives RTS low to hold the chip in reset, then releases it and floods the line with "CPU stop" SWire frames for the activation time (`-t`, default 600 ms) so the chip is caught before the stock firmware runs. It then pushes `floader.bin` into RAM at 0x40000 and talks to it over the UART. Nothing goes into flash for a read.

### 5.2 Test the link

`TlsrComProg.py` has no info-only command, so the smallest safe test is a 4 KB read:

```powershell
mkdir backup
cd tools\TlsrComProg825x
..\.venv\Scripts\python.exe TlsrComProg.py -p COM7 rf 0 0x1000 ..\..\backup\test-4k.bin
```

A good result shows `ChipID: 0x5562`, `Flash JEDEC ID: …, Size: 512 kbytes` and `Done!`.

## 6. Full flash backup (do this before any write)

The 512 KB holds the bootloader, the Gledopto app, the Zigbee NV data (network key, pairing), and near the top the factory MAC address and RF calibration. It's the only complete way back to the original firmware. **Keep it private:** it contains your Zigbee network key if the controller was ever paired.

Read twice and compare the hashes. Save the files in a `backup` folder in the repository root (create it if you haven't yet). `.gitignore` keeps it out of git.

**Route A**, from the repository root:

```powershell
.\tools\.venv\Scripts\python.exe .\tools\TLSRPGM\TlsrPgm.py -pCOM6 -b1500000 -t100 -a200 -s -w rf 0 0x80000 backup\stock-1.bin
.\tools\.venv\Scripts\python.exe .\tools\TLSRPGM\TlsrPgm.py -pCOM6 -b1500000 -t100 -a200 -s -w rf 0 0x80000 backup\stock-2.bin
```

If 1.5 Mbit/s fails on your kit, leave out `-b1500000`.

**Route B**, from `tools\TlsrComProg825x`. The first command starts the loader, the other two do the reading, so don't reset the controller in between:

```powershell
..\.venv\Scripts\python.exe TlsrComProg.py -p COM7 rf 0 0x1000 ..\..\backup\test.bin
..\.venv\Scripts\python.exe ..\tlsr_read.py COM7 0 0x80000 ..\..\backup\stock-1.bin --block 1024
..\.venv\Scripts\python.exe ..\tlsr_read.py COM7 0 0x80000 ..\..\backup\stock-2.bin --block 1024
```

Then:

1. Check the size is exactly 524 288 bytes and the file isn't all `FF` or all `00`.
2. Copy the `.bin` off the PC (NAS, cloud, USB stick).
3. Optional sanity look: `TlsrPgm.py -pCOM6 -s df 0 0x40` shows the first bytes; a Telink image has `KNLT` at offset 8.

## 7. No reset wire

If you can't reach pin 25, leave RESETB unconnected and catch the chip at power-up instead:

- Route A: use `-a5000` instead of `-a200`, then power the module up within those 5 seconds. Without the RST wire, `-t100` does nothing harmful.
- Route B: add `-t 5000` to the `TlsrComProg.py` command, then power up the module during "Activate (5000 ms)…".

## 8. Troubleshooting

| Symptom | Likely cause |
| --- | --- |
| `Error: Open COMx` | Wrong port, port open in another program, or no driver |
| Chip ID not 0x5562, or timeouts | SWS on the wrong pad, no common GND, target not powered, or the CPU was not stopped (raise `-a` / `-t`, check RESETB) |
| Route B: "Pin RX no connection to the module?" / "Wrong RX-TX connection?" | Expected with the tested wiring (RXD on PB1 only, not on SWS). Harmless if the chip ID is read. |
| Route B: loader starts but no ChipID | PA0/PB1 not connected, or on the wrong pins |
| Two reads differ | Marginal wiring or power, `-c` used (Route A), or long or unshielded leads. Keep leads under about 15 cm. |

## Sources

- hacst.net, "Telink Swire on the wire" (Jan 2026): SWire protocol, the 0x602 CPU control register, and the CPU-stall read corruption.
- github.com/pvvx/TLSRPGM: README, `sources/UART2SWire/tb-0x-pgm` guide, pin assignment for TB-03F/TB-04.
- github.com/pvvx/TlsrComProg825x: `Doc/img/schematic.gif`, `TlsrComProg.py`, `Uartfloader/Source/main.c` (PA0/PB1 UART).
