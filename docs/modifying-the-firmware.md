# Modifying the GL-C-011P firmware yourself: step by step

Written for firmware v14, 27 December 2026.

This guide takes you from an empty folder to your own modified firmware running on a Gledopto GL-C-011P (5-channel Zigbee LED controller). It assumes you can solder a few fine wires and read some C. It doesn't assume you know Telink chips or Zigbee firmware.

**The order matters:** back up the original firmware, build the unchanged source, prove you can install it, and only then change something. If a change then fails, you know the change caused it and not your tools or wiring.

## Contents

1. [How it fits together](#1-how-it-fits-together)
2. [What you need](#2-what-you-need)
3. [Set up the project folder and compiler](#3-set-up-the-project-folder-and-compiler)
4. [Build the unchanged firmware](#4-build-the-unchanged-firmware)
5. [Wire up the programmer](#5-wire-up-the-programmer)
6. [Back up the original firmware](#6-back-up-the-original-firmware)
7. [Install over the wires](#7-install-over-the-wires)
8. [Set up Zigbee2MQTT](#8-set-up-zigbee2mqtt)
9. [Make your first change](#9-make-your-first-change)
10. [Update over the air](#10-update-over-the-air)
11. [Where to change what](#11-where-to-change-what)
12. [Rules that prevent a dead controller](#12-rules-that-prevent-a-dead-controller)
13. [Go back to the original firmware](#13-go-back-to-the-original-firmware)
14. [Troubleshooting](#14-troubleshooting)
15. [Before you share your version](#15-before-you-share-your-version)
16. [What has been tested](#16-what-has-been-tested)

---

## 1. How it fits together

**The chip.** The controller is run by a Telink TLSR8258 (32-pin, 512 KB flash). It handles both Zigbee and the five LED outputs. Each output is a MOSFET driven straight from one PWM pin.

**The firmware.** The source is based on `sampleLight`, an example in Telink's Zigbee SDK. The SDK supplies the Zigbee stack, partly as closed libraries. Our source adds the board's pins, the light behaviour, the buttons and an update safety net.

**The modes.** The original firmware shows one light at a time. This one has six modes, and three of them show several independent lights, each on its own Zigbee endpoint:

| Mode | Endpoints and outputs |
|---|---|
| RGB+CCT (white LED) | 11 = colour on R, G, B; 12 = tunable white on C, W |
| 5 dimmers (red LED) | 11, 12, 13, 14, 15 = R, G, B, C, W |
| 2×CCT (pink LED) | 11 = lower strip, R warm and G cool; 12 = upper strip, C cool and W warm |

RGBW, RGB and CCT show one light on endpoint 11, like the original firmware.

**The RF remote is not supported.** The board has a second chip, a 2.4 GHz receiver for Gledopto's RF remotes. The original firmware reads it, but this one has no code for it, so RF remotes don't work in any mode. The firmware only holds the chip's select line (pin 1, PD4) high through a pull-up so that it stays idle. Its other lines, pins 2, 15, 16, 21 and 32, are left unused. Zigbee runs on the main chip and isn't affected.

**The flash.** You will meet these addresses when flashing:

| Address | Contents | Notes |
|---|---|---|
| `0x00000`–`0x34000` | Firmware slot A | 212,992 bytes, the maximum image size |
| `0x34000`–`0x40000` | Zigbee data | Network key and pairing |
| `0x40000`–`0x74000` | Firmware slot B | Same size as slot A |
| `0x74000`–`0x75000` | Update safety record | Used by `ota_guard.c` |
| `0x75000`–`0x76000` | Controller settings | Mode, PWM frequency, gamma, fades |
| `0x76000`–`0x7A000` | **MAC address and factory calibration** | **Unique to your unit. Never erase without a backup.** |
| `0x7A000`–`0x80000` | More Zigbee data | Includes the power-cycle counter |

There are two slots so that an update can download into the unused one while the lights keep working. After an update the running firmware may therefore be in either slot.

## 2. What you need

### Hardware

| Item | Why |
|---|---|
| GL-C-011P controller | Check that the [radio module](images/radio-module.jpg) carries a TLSR8258. Other hardware revisions may exist, and only one unit has been tested. |
| USB-serial adapter with **3.3 V logic** | Talks to the chip. A CH340 adapter was used here. 5 V logic can damage the chip. |
| 1 kΩ and about 470 Ω resistors | Used in the two TXD connections, see section 5 |
| Thin enamelled wire (0.1–0.2 mm), fine soldering iron, multimeter | Some connections go directly to chip pins |
| Isolated 12–24 V DC supply | Powers the controller on the bench. It can take 12–54 V, but there's no reason to work with more. |

You can install a ready-made firmware over the air without soldering. **For developing your own, have the wires.** The automatic rollback catches many mistakes, but not a firmware that dies in its first moments.

### Software

| Item | Why |
|---|---|
| Windows 10 or 11 with WSL and Ubuntu 24.04 | The compiler runs on Linux. The flashing commands below run in Windows PowerShell. Plain Linux works for building too. |
| Python 3 for Windows | Runs the flashing and packaging scripts |
| Git for Windows | Downloads the flashing tool |
| Zigbee2MQTT 2.x | Shows the two lights and sends updates |

### Project source

From the project you need the `firmware` folder, the `tools` scripts `make_ota.py`, `relabel_002p_ota.py` and `tlsr_read.py`, the converter `gl_c_011p_2cct.mjs`, and the two `.patch` files from `docs`. Cloning or downloading this repository gives you all of them.

## 3. Set up the project folder and compiler

### 3.1 Folder layout

This guide uses `C:\gl-c-011p`. Another place is fine, but keep the layout, because the Makefile looks for the SDK at `..\toolchain\sdk`.

```
C:\gl-c-011p\
  firmware\           Makefile, linker script, src\
  toolchain\sdk\      Telink Zigbee SDK (step 3.3)
  tools\              make_ota.py, relabel_002p_ota.py, tlsr_read.py, TlsrComProg825x\
  docs\               this guide, sdk-ota-size.patch, sdk-div-mod.patch
  z2m\                gl_c_011p_2cct.mjs and your .ota files
  backup\             your flash backup
```

### 3.2 Linux tools and compiler

The TLSR8258 uses Telink's own processor core, TC32, so a normal ARM compiler won't work. You need Telink's `tc32` GCC.

If you don't have WSL yet, run this in an administrator PowerShell and restart when asked:

```powershell
wsl --install -d Ubuntu-24.04
```

Then open Ubuntu and run:

```bash
sudo apt update
sudo apt install -y make python3 curl bzip2 patch
curl -LO https://shyboy.oss-cn-shenzhen.aliyuncs.com/readonly/tc32_gcc_v2.0.tar.bz2
echo "33b854be3e3db3dba4b4dacdda2cd4ea1c94dfd4d562864a095956de7991b430  tc32_gcc_v2.0.tar.bz2" | sha256sum -c -
```

Continue only if the last line says `OK`. The address and checksum come from the build files of another open-source Telink project, [romasku/tuya-zigbee-switch](https://github.com/romasku/tuya-zigbee-switch/blob/main/src/telink/tools.mk).

```bash
sudo tar -xjf tc32_gcc_v2.0.tar.bz2 -C /opt
/opt/tc32/bin/tc32-elf-gcc --version
```

It should report GCC 4.5.1. The Makefile expects the compiler in `/opt/tc32/bin/`. If yours is elsewhere, add `TC32=/your/path/bin/` to every `make` command, with the final slash.

### 3.3 Telink SDK, exactly version 3.7.2.0

Use this version, not the newest. The start-up workarounds and the patch below were made for it, and version 4 has not been tried.

In Ubuntu:

```bash
cd /mnt/c/gl-c-011p
mkdir -p toolchain/sdk
curl -L -o sdk.tar.gz https://github.com/telink-semi/telink_zigbee_sdk/archive/refs/tags/V3.7.2.0.tar.gz
tar -xzf sdk.tar.gz -C toolchain/sdk --strip-components=2 telink_zigbee_sdk-3.7.2.0/tl_zigbee_sdk
```

Then make three adjustments:

```bash
patch -p1 -d toolchain/sdk < docs/sdk-ota-size.patch
patch --binary -p1 -d toolchain/sdk < docs/sdk-div-mod.patch
chmod +x toolchain/sdk/tools/tl_check_fw2.out
```

- **The first patch** changes the SDK's update code (`zigbee/ota/ota.c`). The SDK counts the update file's header against the slot size, which wrongly rejects the original Gledopto firmware by 18 bytes. Without the patch the firmware still builds, but it **can't return to the original firmware over the air**. The patch also stops an update from writing outside its slot.
- **The second patch** adds a small unused function (16 bytes) that was in the SDK copy the published versions were built with. It changes nothing in how the firmware works. It is only there so that your build matches the published file exactly.
- **`chmod`** makes the checksum tool runnable. The Makefile uses it to add the checksum that updates need.

### 3.4 Flashing tools

In Windows PowerShell:

```powershell
cd C:\gl-c-011p\tools
git clone https://github.com/pvvx/TlsrComProg825x.git
python -m venv .venv
.\.venv\Scripts\python.exe -m pip install pyserial
```

## 4. Build the unchanged firmware

In Ubuntu:

```bash
cd /mnt/c/gl-c-011p/firmware
make clean
make -j8 APP_BUILD=0x0E
```

The result is `build/gl_c_011p_2cct.bin`. With both patches and `APP_BUILD=0x0E` it is 208,212 bytes and identical to the firmware inside `release/gl_c_011p_v14.ota`. Once you change something, it must stay **under 212,992 bytes**.

`APP_BUILD` is the version number. `0x0E` is 14. If you leave it out, the source falls back to build 1, which Zigbee2MQTT treats as older than v14.

**Always run `make clean` after changing a `.h` or `.inc` file or `APP_BUILD`.** The Makefile only notices changed `.c` files, so without it you can get a mix of old and new code.

Now package it for Zigbee2MQTT. This also checks the image:

```bash
cd ..
mkdir -p z2m
python3 tools/make_ota.py firmware/build/gl_c_011p_2cct.bin z2m/v14.ota
```

Expected output for v14:

```
manuf 0x124f, imageType 0x1419, fileVersion 0x400e3001
```

To confirm that your build equals the published one:

```bash
sha256sum z2m/v14.ota release/gl_c_011p_v14.ota
```

## 5. Wire up the programmer

**Turn everything off first and disconnect the LED strips.** Make sure the power supply is isolated from mains, because the adapter connects the controller's ground to your computer.

![Wiring diagram](swire-wiring-schematic.png)

Use **Route B** in the diagram. The chip's pins are shown in [the pinout](tlsr8258-et32-pinout.png), and this is where they are on the board:

![Close-up of the TLSR8258 with pins 1, 3, 5, 6 and 25 numbered, and the RX, TX, SWS, 3.3 and GND pads below it](images/chip-pins-and-pads.jpg)

*The numbers are chip pins, counted anticlockwise from the dot at pin 1. The names are printed next to the pads.*

| Adapter | Controller | Why |
|---|---|---|
| TXD through **1 kΩ** | SWS (pin 5 or the SWS pad) | Telink's debug line. Loads a small helper program into RAM. |
| TXD through **about 470 Ω** | Pin 3 | Sends commands to the helper |
| RXD | Pin 6 **only** | Receives the helper's answers |
| RTS | RESETB, pin 25 | Resets the chip. Optional, see below. |
| GND | GND | Common reference |
| 3.3 V | **Not connected** | See the warning |

Three things that cost this project hours:

- **Leave the adapter's 3.3 V disconnected** and power the controller from its own supply. Otherwise the adapter keeps the chip alive when you switch the supply off, and your "power cycle" doesn't reset anything.
- **Don't join RXD to SWS**, although the flashing tool's own diagram shows it. With them joined, full reads crashed at the same address every time.
- **Disconnect pins 3 and 6 to test the firmware.** They also drive the indicator LED, and the chip may not start with the adapter attached to them. A dark LED with the wires on proves nothing.

**No reset wire?** Leave RTS unconnected. Start the command with a long wait, such as `-t 8000` for 8 seconds, and switch the controller on during that time.

More detail is in [swire-flashing.md](swire-flashing.md).

## 6. Back up the original firmware

**Don't skip this.** The backup contains your unit's own MAC address and radio calibration as well as the original firmware. Nobody else's file can replace it, and Gledopto offers no download for this model.

Find your adapter's COM port in Device Manager. The examples use `COM7`.

**Step 1.** Start the helper with a small test read:

```powershell
mkdir C:\gl-c-011p\backup
cd C:\gl-c-011p\tools\TlsrComProg825x
..\.venv\Scripts\python.exe TlsrComProg.py -p COM7 -t 8000 rf 0 0x1000 ..\..\backup\test.bin
```

Look for `ChipID: 0x5562` and `Size: 512 kbytes`. The warning "Wrong RX-TX connection?" is normal with this wiring.

**Step 2.** Without resetting or switching off, read everything twice:

```powershell
..\.venv\Scripts\python.exe ..\tlsr_read.py COM7 0 0x80000 ..\..\backup\stock-1.bin --block 1024
..\.venv\Scripts\python.exe ..\tlsr_read.py COM7 0 0x80000 ..\..\backup\stock-2.bin --block 1024
Get-FileHash ..\..\backup\stock-1.bin, ..\..\backup\stock-2.bin
```

`tlsr_read.py` is used here because the flashing tool's own read command can save a damaged block without stopping.

**Step 3.** Check that both hashes match and that each file is exactly 524,288 bytes. Copy one to another computer or drive.

**Keep this file private.** If the controller was ever paired, it contains your Zigbee network key.

## 7. Install over the wires

> This erases the original firmware. Continue only with a verified backup.

Run these from `tools\TlsrComProg825x`. The `-u` option removes flash write protection, which firmware can switch on. On a protected chip, an erase can appear to work and do nothing.

**First installation, replacing the original firmware:**

```powershell
..\.venv\Scripts\python.exe TlsrComProg.py -p COM7 -t 8000 -u es 0 0x76000
..\.venv\Scripts\python.exe TlsrComProg.py -p COM7 -u es 0x7A000 0x6000
..\.venv\Scripts\python.exe TlsrComProg.py -p COM7 -u wf 0 ..\..\firmware\build\gl_c_011p_2cct.bin
```

The gap between the two erase commands is deliberate. It leaves the MAC address and calibration at `0x76000`–`0x7A000` alone.

**Later installations, keeping the pairing and settings:**

```powershell
..\.venv\Scripts\python.exe TlsrComProg.py -p COM7 -t 8000 -u es 0 0x34000
..\.venv\Scripts\python.exe TlsrComProg.py -p COM7 -u es 0x40000 0x35000
..\.venv\Scripts\python.exe TlsrComProg.py -p COM7 -u wf 0 ..\..\firmware\build\gl_c_011p_2cct.bin
```

The second command clears slot B and the update safety record, so that an older firmware left there can't interfere.

**Always verify.** The tool doesn't compare what it wrote:

```powershell
$fw = "..\..\firmware\build\gl_c_011p_2cct.bin"
$n = (Get-Item $fw).Length
..\.venv\Scripts\python.exe ..\tlsr_read.py COM7 0 $n ..\..\backup\readback.bin --block 1024
Get-FileHash $fw, ..\..\backup\readback.bin
```

If the hashes match:

1. Switch the controller off.
2. Disconnect the wires on pins 3 and 6.
3. Switch it on again. After a first installation the LED turns **white**.

## 8. Set up Zigbee2MQTT

**1. Install the converter.** A converter tells Zigbee2MQTT what a device can do. The RGBW, RGB and CCT modes use built-in support. The three modes with several lights need this file.

- Copy `gl_c_011p_2cct.mjs` into the `external_converters` folder next to Zigbee2MQTT's `configuration.yaml`.
- From version 2.11.0, new Zigbee2MQTT installations don't load external converters by default. If yours doesn't, turn on `advanced.enable_external_js` ([documentation](https://www.zigbee2mqtt.io/advanced/more/external_converters.html)).
- Restart Zigbee2MQTT.

**2. Remove the old device entry** if the controller was paired with its original firmware.

**3. Turn on "Permit join".** The controller searches for a network by itself.

**4. Choose the mode.** Press OPT until the LED has the colour of the mode you want, then wait 3 seconds. The controller leaves the network, restarts and joins again. Permit join must still be on. For example, the pink mode joins as `GL-C-011P-2CCT` with the lights `lower` and `upper`.

Zigbee2MQTT remembers a device's old model name. This firmware sends the new name after joining, so the right lights should appear within about half a minute. **Then press Reconfigure once**, so that the new lights report their state. If the old lights stay, remove the device in Zigbee2MQTT with **clear cache** ticked, and let it join again.

### Buttons

| Action | Result |
|---|---|
| OPT, short press | Next mode: white RGB+CCT, yellow RGBW, blue RGB, green CCT, red 5 dimmers, pink 2×CCT |
| OPT, hold 5 s | Switch between "on" and "off" after a power cut |
| Reset, 1 press | Next PWM frequency |
| Reset, 2 or 3 presses | Find-and-bind, or Touchlink |
| Reset, 4 presses | Leave the network, keep the mode |
| Reset, hold 5 s | Factory reset, back to RGB+CCT mode |
| Power on and off 3, 4 or 5 times | Touchlink, leave the network, or factory reset |

## 9. Make your first change

Start with something harmless that you can see. The firmware reports a text label, and Zigbee2MQTT shows it as the firmware build.

Open `firmware\src\ep_cfg.c` and find:

```c
.swBuildId    = {9, 'c', 'u', 's', 't', 'o', 'm', '-', '0', '1'},
```

Change it to your own label:

```c
.swBuildId    = {7, 'm', 'y', '-', 't', 'e', 's', 't'},
```

**The first number is the length of the text.** Zigbee strings work this way, so it must match the number of characters.

Build it with a higher version number and package it:

```bash
cd /mnt/c/gl-c-011p/firmware
make clean
make -j8 APP_BUILD=0x0F
cd ..
python3 tools/make_ota.py firmware/build/gl_c_011p_2cct.bin z2m/v15.ota
```

Install it over the wires (section 7, "Later installations") or over the air (next section). Then press **Re-interview** and check that the label changed.

You now have a working loop: edit, build, install, check. Change one thing at a time.

## 10. Update over the air

1. Build with a higher `APP_BUILD` than the installed version. Zigbee2MQTT doesn't offer an equal or lower one as an update.
2. In Zigbee2MQTT, open the device's OTA tab, choose your `.ota` file and start the update. It takes about 17 minutes, and the lights keep working.
3. The controller restarts. **Leave it powered and keep Zigbee2MQTT running for at least two minutes.**
4. Press **Check for update** to see the version that is really running. Press **Re-interview** if you changed what the device reports.

### The safety net

A new firmware is on probation. It must run for 60 seconds **and** be connected to the network, within three starts. Otherwise the controller goes back to the previous firmware by itself. A watchdog restarts it if it freezes.

What this means for you:

- **A rollback is silent.** The version from "Check for update" is the only reliable sign.
- **A good update can roll back too**, if the Zigbee network is down for about 15 minutes after it, or if you cut the power several times during the first minute.
- **It doesn't catch everything.** A firmware that crashes before `ota_guard_boot()` runs needs the wires. A firmware that joins the network but has broken controls counts as healthy.
- **It doesn't protect the first change from original to custom firmware** in the same way, because the original firmware has no such safety net.

**A new mode has its own trial.** If the controller restarts three times after a mode change, each time before it has run for 60 seconds, the next start goes back to the previous mode. This part hasn't been tested on hardware.

Test changes to start-up, clock, memory, pins or updates over the wires first.

To see the safety net work, build a firmware that freezes on purpose after 10 seconds, and install it over the air on top of a working one. Do it with the wires within reach:

```bash
make clean
make -j8 APP_BUILD=0x10 OTA_TEST_BROKEN=1
```

Within a few minutes the controller should report the previous version again. Run `make clean` afterwards.

## 11. Where to change what

All paths are in `firmware\src\`.

| You want to change | File | Look for |
|---|---|---|
| Which outputs each strip uses | `light.c` | The `case` of each mode in `light_render()` |
| Fade curve, brightness curve, colour maths | `light.c` | `ease_q12`, `light_gammaUpdate`, `ctMix` |
| PWM frequencies | `light.c` | `g_pwmFreqTab` |
| Button timing | `ui.c` | `MULTI_CLICK_US`, `LONG_PRESS_US`, `MODE_APPLY_MS` |
| Mode LED colours | `ui.c` | `g_modeLed` |
| Defaults after a reset | `ep_cfg.c` | `cfg_default`, `ep_attrsDefault` |
| Model names | `ep_cfg.c` | `g_modeModelId` |
| Colour temperature range | `app.h` | `CT_MIN_MIREDS`, `CT_MAX_MIREDS` |
| Pins | `board_gl_c_011p.h` | `OUT_…`, `BTN…`, `LED_…` |
| Zigbee properties of a light | `ep_tables.inc` | One table per cluster |
| How Zigbee commands behave | `zcl_light.c` | `app_onOffCb`, `app_levelCb`, `app_colorCb` |
| Joining and start-up | `app.c` | `user_init` |
| Rollback | `ota_guard.c` | Description at the top |
| Version and update identity | `version_cfg.h` | See section 12 before changing |

These pins are confirmed:

| Function | Chip pin | Name |
|---|---|---|
| R, G, B outputs | 24, 23, 22 | PC4, PC3, PC2 |
| C, W outputs | 31, 14 | PD2, PB4 |
| OPT, Reset buttons | 17, 20 | PB7, PC0 |
| Indicator LED red, green, blue | 6, 3, 4 | PB1, PA0, PA1 |

### If you change what Zigbee2MQTT sees

Some changes need a matching edit in `gl_c_011p_2cct.mjs`:

- **Model name:** change `zigbeeModel` and `model`.
- **Colour temperature range:** change `range`.
- **PWM frequencies:** change the `lookup` list. It uses the position in the table, not the frequency.
- **A new setting:** follow `ATTRID_GL_GAMMA` through `app.h`, `ep_cfg.c` and `zcl_light.c`, then copy the `gamma` block in the converter.

Restart Zigbee2MQTT and press **Re-interview** afterwards.

### Adding a mode or a light

**A new mode** needs an entry everywhere the modes are listed: `dev_mode_t` in `app.h`, `g_modeLed` in `ui.c`, and `g_modeModelId`, `mode_numEps()`, `mode_colorCaps()` and `mode_deviceId()` in `ep_cfg.c`. It also needs a case in `light_render()`. Add it just before `MODE_NUM`, so that saved settings keep their meaning.

**A mode can have up to five lights.** `mode_numEps()` sets how many. Lights with colour need more memory for their fades than dimmers do. The shared pool `ANIM_POOL_NUM` in `app.h` holds 8 fades: a dimmer uses 1, a tunable-white light 2 and a colour light 6. **A sixth light** is a bigger job, because the endpoint tables, saved data and settings record are written for five, and `ZCL_CLUSTER_NUM_MAX` (28) is nearly reached. Almost no memory is left, so check the build output early.

## 12. Rules that prevent a dead controller

Each of these comes from a real failure in this project or from a hard limit of the chip.

| Rule | Why |
|---|---|
| Keep **`-O2`** in the Makefile. Never use `-Os`. | With size optimisation this compiler produces broken `switch` statements. The firmware builds without warnings and then freezes. |
| Keep the stack end at **`0x848000`** in the linker script. | Only 32 KB of RAM is usable on this chip. The SDK default points beyond that, where writes land on the program's own code. |
| Don't raise buffer or table sizes in `stack_cfg.h` casually. | v14 has almost nothing left before the build stops with `STACK OVERFLOW`. The `stack_free` value in Zigbee2MQTT shows how much of the stack has never been used since the last start. On the test controller it read 1,260 bytes in RGB+CCT mode with v14, and 1,280 bytes in 2×CCT mode with v12. |
| Keep the image under **212,992 bytes**. | That is one slot. v14 leaves about 4,800 bytes. The build doesn't stop if you exceed it, so check the size yourself. |
| Keep `efuse_fix.c` and the two `--wrap` options in the Makefile. | They skip two start-up steps in this SDK that were found to stop this chip. |
| Don't change `MANUFACTURER_CODE_TELINK` (`0x124F`) or `IMAGE_TYPE` (`0x1419`). | The controller only accepts updates with the identity it already has. A changed identity cuts you off from your own update files and from the original firmware. |
| Keep `APP_RELEASE` at `0x40` or higher. | It must be above every original version, or Zigbee2MQTT sees your firmware as a downgrade. |
| Don't use pins 1, 2, 15, 16, 21 or 32. | They connect to the separate 2.4 GHz remote-control chip. **Above all, never use pin 21 (PC1) as a button.** It is that chip's data line. A test firmware that read it as the Reset button kept joining and leaving the network in an endless loop, and only the wires could repair it. |
| Don't block the main loop. Use timers. | The watchdog restarts the chip after 15 seconds, and Zigbee fails much sooner. |
| Don't save to flash on every change. | Flash wears out. The existing code waits until a change has settled for a second. |

## 13. Go back to the original firmware

### Over the wires

This restores everything, including the MAC address and calibration. **It erases the whole chip, so check first that your backup is exactly 524,288 bytes and comes from this controller.**

```powershell
..\.venv\Scripts\python.exe TlsrComProg.py -p COM7 -t 8000 -u ea
..\.venv\Scripts\python.exe TlsrComProg.py -p COM7 -u wf 0 ..\..\backup\stock-1.bin
```

If you see an error, don't switch off. Run both commands again.

### Over the air

This needs v11 or later, built with the SDK patch. It makes an update file from your own backup. In Ubuntu, from `/mnt/c/gl-c-011p`:

```bash
python3 - <<'PY'
d = open('backup/stock-1.bin', 'rb').read()
assert len(d) == 0x80000 and d[8:12] == b'KNLT', 'no original firmware at address 0'
n = int.from_bytes(d[0x18:0x1C], 'little')
open('backup/stock-app.bin', 'wb').write(d[:n])
print(n, 'bytes')
PY
python3 tools/make_ota.py backup/stock-app.bin backup/return-to-stock.ota --ver 41000000
```

`--ver 41000000` labels the file as newer than the custom firmware. Otherwise Zigbee2MQTT sees it as a downgrade.

If the first command reports no original firmware at address 0, the controller had been updated before you backed it up and the firmware is in slot B. Use the wired method.

Install the file like any other update. If the controller doesn't come back by itself, factory-reset it (hold Reset for 5 seconds), remove it from Zigbee2MQTT and pair it again. That was needed in one of two tests.

### Over the air, without a backup

If you never made a backup, you can install a GL-C-002P firmware shared by the Zigbee2MQTT community instead. It uses the same output and button pins, but another LED order, so expect wrong status LED colours. It isn't the firmware your controller came with.

The file comes from the [Zigbee2MQTT firmware collection](https://github.com/Koenkk/zigbee-OTA), where volunteers upload update files. This one was [added by a user](https://github.com/Koenkk/zigbee-OTA/commit/dd2e599) in 2024. This project hasn't found it published by Gledopto itself, so nothing here confirms that it's official.

**This has worked once, on one controller.** The step has no automatic rollback, so have the wires ready if you can.

1. Download `GL-C-002P_V20551203_20240125.ota` from the [Zigbee2MQTT firmware collection](https://github.com/Koenkk/zigbee-OTA/tree/master/not-in-manifest-images/Gledopto).
2. Run this in the project folder. The script accepts only that file, checked by its SHA-256, and changes only the version number in the outer header:

   ```bash
   python3 tools/relabel_002p_ota.py GL-C-002P_V20551203_20240125.ota return-to-gledopto.ota
   ```

3. Install it like any other update. The controller should then report `0x25013001`.

You can install the custom firmware on top of it again, starting with v11. It copies the GL-C-002P's LED order from the replaced firmware, so the status LED colours stay wrong. Nothing else was affected in the test. Installing your own original firmware and then v11 corrects them.

## 14. Troubleshooting

### Building

| Problem | Likely cause |
|---|---|
| `tc32-elf-gcc: not found` | The compiler isn't in `/opt/tc32/bin/`. It also needs a 64-bit Intel/AMD Linux. |
| Many missing header files | The SDK isn't directly in `toolchain/sdk`, which should contain `platform`, `proj` and `zigbee` |
| `Permission denied` for `tl_check_fw2.out` | The `chmod` step in 3.3 was skipped |
| `STACK OVERFLOW` | Too much RAM used. Reduce your arrays or buffers. |
| `CRC mismatch` or a size error from `make_ota.py` | The checksum step failed. Delete the `.bin` and build again. |
| The change has no effect | Run `make clean`, then check the installed version |

### Flashing

| Problem | Likely cause |
|---|---|
| `Error: Open COM…` | Wrong port, or another program is using it |
| `Error get version floader!` | Pin 3 or 6 isn't making contact, or the chip wasn't caught at start-up. Check both wires, then retry with `-t 8000` and a power cycle. |
| "Wrong RX-TX connection?" | Normal with this wiring if the chip ID appears afterwards |
| The readback doesn't match | Shorten the wires, check the ground and use `-u` |

### Running

| Problem | Likely cause |
|---|---|
| LED stays dark | Adapter still on pins 3 and 6, or not a full power cycle |
| LED lights up but buttons and Zigbee are dead | The firmware froze. Check `-O2` first, then undo your last change. |
| The controller doesn't come back after a mode change | Permit join was off |
| Shown as "generated" or unsupported in the white, red or pink mode | The converter wasn't loaded. Look for "external converter" in the Zigbee2MQTT log. |
| Still shown as the old model after a mode change | Remove it in Zigbee2MQTT with **clear cache** ticked and let it join again |
| A light is missing, or states don't update | Press **Re-interview**, then **Reconfigure**. An update from v11 to v14 always needs **Reconfigure**. |
| Zigbee2MQTT doesn't offer the update | `APP_BUILD` isn't higher than the installed version |
| The update runs, but the old version comes back | The safety net rolled it back |
| The update stops before it starts | The identity or size doesn't match what the running firmware accepts |

## 15. Before you share your version

- **Never publish a full flash backup.** It can contain your Zigbee network key and your unit's MAC address.
- **Don't publish Gledopto's firmware.** It isn't yours to distribute. Let people make the return file from their own backup.
- **Keep the licence notices.** The SDK is under the Apache 2.0 licence, and parts of this source come from it.
- **Say which hardware you tested.** Other controllers use the same update identity. One known example is the Candeo C-ZB-LC20v2, which has a different indicator LED connection.
- **Leave the hardware check in `ota_guard.c` in place.** On the first start after replacing an original firmware, it compares that firmware's pins with ours and goes back if they differ.
- **Include the SDK patches and the exact SDK version**, or others can't reproduce your build.

## 16. What has been tested

All controller tests were made on one GL-C-011P with original firmware version `0x29013001`.

| Tested | Result |
|---|---|
| Setting up and building from an empty folder, sections 3 and 4 (compiler, SDK, patch, build, update file) | Works on Linux and gives exactly the published file. Done for v11, and again for v14 with the same compiler and SDK. |
| Updating v11 to v12 to v13 to v14 over the air | Works, stayed on the network |
| RGB+CCT and 2×CCT modes with separate lights (v14), five dimmers (v12) | Work |
| Zigbee2MQTT noticing a mode change by itself (v14) | Works, seen once, from 2×CCT to RGB+CCT |
| **v11 straight to v14, v14 straight over the original firmware, and going back from v14** | **Not tested**. The code for the last two hasn't changed since v11. |
| **Returning to the previous mode when a new one keeps restarting** | **Not tested** |
| Installing and restoring over the wires | Works |
| Update from custom to custom firmware over the air | Works |
| Rollback after a deliberately broken update | Works |
| Custom to original over the air (v11) | Works, done twice. Needed a factory reset and pairing the first time only. |
| Original to custom over the air (v11) | Works, done twice, stayed on the network |
| Status LED colours in all six modes, after installing v11 over the original firmware | Correct |
| Refusing to run when the pins differ | Works with a test firmware made from the community-shared GL-C-002P V2035 file with its two button pins swapped. v11 returned to it by itself and stayed on the network. |
| Custom (v11) to that GL-C-002P test firmware over the air | Works, needed a factory reset and pairing |
| Community-shared GL-C-002P V2055, unmodified, over the test firmware | Works, stayed on the network |
| GL-C-002P V2055 to custom (v11) over the air | Works, done twice. The status LED colours stay wrong. |
| Custom (v11) to the community-shared GL-C-002P V2055, relabelled with `relabel_002p_ota.py` | Works, done once. Stayed on the network, no reset needed. |
| **Controllers that really have different hardware, such as the Candeo C-ZB-LC20v2** | **Not tested** |
| Other units, hardware revisions or original versions | Not tested |
| SDK version 4 | Not tested |

## Sources

- [Telink Zigbee SDK](https://github.com/telink-semi/telink_zigbee_sdk)
- [TlsrComProg825x flashing tool](https://github.com/pvvx/TlsrComProg825x) by pvvx
- [Telink SWire on the wire](https://www.hacst.net/posts/telink-swire-on-the-wire/), background on the debug line
- [Zigbee2MQTT: OTA updates](https://www.zigbee2mqtt.io/guide/usage/ota_updates.html)
- [Zigbee2MQTT: external converters](https://www.zigbee2mqtt.io/advanced/more/external_converters.html)
