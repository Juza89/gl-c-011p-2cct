# GL-C-011P with independently controlled outputs

Custom firmware for the **Gledopto GL-C-011P**, a DIN-rail 5-channel Zigbee LED controller. It turns one controller into several separate lights in Zigbee2MQTT and Home Assistant: **two tunable-white (CCT) strips**, **an RGB and a CCT strip that can be on together**, or **five single-colour strips**, each controlled on its own.

> **Made by AI.** Claude, Anthropic's AI, wrote this project's code, scripts and guides, building on [Telink's Zigbee SDK](NOTICE). The controller's owner soldered the wires, took the measurements and tried the result on the real controller. No independent developer has reviewed the code.

> **Unofficial and experimental.** This project isn't made, approved or supported by Gledopto or Telink. It has been tested on **one controller**. A failed installation can leave yours unusable until someone solders wires to it. Read [the risks](#read-this-before-you-install) first. You use it at your own risk.

> **RF remotes stop working.** The GL-C-011P has a separate 2.4 GHz radio chip for Gledopto's RF remotes, next to the Zigbee chip. This firmware doesn't use it, in any mode. If you control your lights with an RF remote, don't install this. Zigbee isn't affected.

## What you get

Six modes. The OPT button switches between them, and the status LED shows which one is on.

| LED | Mode | Lights |
|---|---|---|
| White | **RGB+CCT** | Two: `rgb` on R, G, B and `cct` on C, W. Both can be on at the same time. |
| Yellow | RGBW | One, as in the original firmware |
| Blue | RGB | One, as in the original firmware |
| Green | CCT | One, as in the original firmware |
| Red | **5 dimmers** | Five: `r`, `g`, `b`, `c` and `w`, one per output |
| Pink | **2×CCT** | Two: `lower` on R (warm white) and G (cool white), `upper` on C (cool white) and W (warm white) |

- **The white and red modes work differently from the original firmware.** There, RGB+CCT is one light that shows either colour or white, and dimmer mode sets all five outputs to the same level.
- Settings in Zigbee2MQTT for the three modes with several lights: fade time per light, PWM frequency (600–8000 Hz) and brightness curve.
- No flicker when you drag a colour temperature slider: an "on" command to a light that is already on doesn't restart its fade.
- For updates between custom versions, an automatic return to the previous version if the new one fails.
- If a newly chosen mode keeps restarting the controller in its first minute, it is designed to go back to the previous mode.

## What you lose: the 2.4 GHz RF remote

- **RF remotes don't work in any of the six modes**, and you can't pair one. The firmware contains no code for the RF chip.
- No setting turns it back on. RF support would have to be written, or you can go back to the original firmware.
- The chip stays on the board and still has power. The firmware only keeps its select line inactive and never communicates with it.
- **Zigbee and the two buttons still work.** Zigbee also uses 2.4 GHz, but it runs on the main chip.

![The radio module, with the Zigbee antenna, the TLSR8258 Zigbee chip, the unused RF remote chip and the programming pads labelled](docs/images/radio-module.jpg)

*The radio module inside the controller. The RF remote chip has no markings and uses the wire antenna at the top right.*

## Read this before you install

1. **The first installation has no safety net.** The original firmware has no automatic rollback. If this firmware doesn't start on your controller, it can only be recovered by opening it and [soldering wires to the chip](docs/swire-flashing.md).
2. **Without wires, you can't get your exact original firmware back.** That takes a backup of your own controller, and making one takes wires. Without a backup, you can [install a community-shared firmware for the similar GL-C-002P](#going-back-without-a-backup) instead. That has worked over the air on the one test controller.
3. **Only one original version is tested: `0x29013001`** (687943681 in decimal). Other versions and hardware revisions may behave differently.
4. **The hardware check has only been tested with a simulated mismatch.** On its first start after replacing an original firmware, this one compares that firmware's pin set-up with its own and goes back if they differ. In the test it refused a Gledopto firmware modified to have its two button pins swapped, and returned to it by itself. It hasn't been tried on a controller that really is different.
5. **Install it on a GL-C-011P only.** Other controllers accept the same file, because they use the same update identity. One known example is the Candeo C-ZB-LC20v2.
6. **You lose the RF remote.** See [above](#what-you-lose-the-24-ghz-rf-remote).
7. **It isn't certified.** The radio firmware has been replaced, and your warranty may no longer apply.

If you can't accept losing the controller, don't install it. If you can solder, [make a backup first](docs/modifying-the-firmware.md#6-back-up-the-original-firmware).

## What has been tested

All on one GL-C-011P, with Zigbee2MQTT, while the firmware was being developed. Not every test was repeated on the latest version. This is the board in it, marked `GLED-AIR-FIVE-Controller-V1.0`, `20230303`. You don't need to open yours to install over the air, but if you do and it looks different, treat it as untested.

![The opened GL-C-011P: green main board with five MOSFETs on the right and the radio module on the left](docs/images/gl-c-011p-board.jpg)

| Test | Result |
|---|---|
| Original firmware `0x29013001` to this firmware over the air | Works, done twice. Stayed on the network. |
| Back to the original firmware over the air | Works, done twice, using a file from that controller's own backup. Needed a factory reset and pairing the first time, but not the second. |
| Automatic rollback after a deliberately broken update, custom to custom | Works |
| Installing and restoring over wires | Works |
| Status LED colours in all six modes, after installing over the original firmware | Correct |
| RGB+CCT and 2×CCT modes with two lights, five-dimmer mode with five | Work |
| Zigbee2MQTT noticing a mode change by itself | Works |
| Refusing to run when the pins differ | Works with a test firmware that had its button pins swapped. It returned to that firmware by itself and stayed on the network. |
| To the community-shared GL-C-002P firmware V2055, without a backup | Works, done once with the file made by `tools/relabel_002p_ota.py`. Stayed on the network, no reset needed. |
| GL-C-002P firmware V2055 to this firmware | Works, done twice. The status LED colours stay wrong. |
| A Candeo controller | **Not tested** |
| Any other controller, hardware revision or original version | **Not tested** |
| ZHA, deCONZ or other Zigbee software | **Not tested** |

## Install over the air

You need Zigbee2MQTT 2.x, a paired GL-C-011P and about half an hour. Don't start if the power might be cut.

**1. Check the version.** On the controller's OTA tab in Zigbee2MQTT, press **Check for update** and look at the installed version. If it isn't `0x29013001` (687943681), nobody has tried it yet.

**2. Download** [`release/gl_c_011p_v14.ota`](release/gl_c_011p_v14.ota) and [`z2m/gl_c_011p_2cct.mjs`](z2m/gl_c_011p_2cct.mjs). The SHA-256 of the `.ota` file is in [`release/SHA256SUMS.txt`](release/SHA256SUMS.txt).

**3. Install the converter.** It tells Zigbee2MQTT about the separate lights.

- Copy `gl_c_011p_2cct.mjs` into the `external_converters` folder next to Zigbee2MQTT's `configuration.yaml`.
- From version 2.11.0, new Zigbee2MQTT installations don't load external converters by default. If yours doesn't, turn on [`advanced.enable_external_js`](https://www.zigbee2mqtt.io/advanced/more/external_converters.html).
- Restart Zigbee2MQTT.

**4. Update.** On the OTA tab of **this one controller**, choose the `.ota` file and start. It takes about 17 minutes. Don't add the file to an OTA index, because Zigbee2MQTT could then offer it to other controllers with the same update identity.

**5. Wait.** The controller restarts by itself. Leave it powered for at least two minutes, then press **Check for update** again. The version should be `0x400E3001` (1074671617). If you updated from an earlier version of this firmware, replace the converter too and press **Reconfigure** once.

**6. Choose a mode.** Turn on **Permit join**, then press OPT until the LED has the colour of the mode you want. After 3 seconds the controller leaves the network and joins again with that mode's lights:

| LED | Shown in Zigbee2MQTT as |
|---|---|
| White | `GL-C-011P-RGB+CCT` |
| Red | `GL-C-011P-5DIM` |
| Pink | `GL-C-011P-2CCT` |

Zigbee2MQTT remembers a device's old model name. This firmware sends the new name after joining, so the right lights should appear within about half a minute. **Then press Reconfigure once**, so that the new lights report their state. If the old lights stay, remove the device in Zigbee2MQTT with **clear cache** ticked, and let it join again.

Disconnect the power before you change any LED wiring.

## Buttons

| Action | Result |
|---|---|
| OPT, short press | Next mode: white RGB+CCT, yellow RGBW, blue RGB, green CCT, red 5 dimmers, pink 2×CCT. Permit join must be on. |
| OPT, hold 5 s | Switch between "on" and "off" after a power cut |
| Reset, 1 press | Next PWM frequency |
| Reset, 2 or 3 presses | Find-and-bind, or Touchlink |
| Reset, 4 presses | Leave the network, keep the mode |
| Reset, hold 5 s | Factory reset, back to RGB+CCT mode |

## If something goes wrong

| Problem | What to do |
|---|---|
| Not in Zigbee2MQTT after a mode change | Turn on Permit join, then press Reset 4 times |
| Still shown with the old lights after a mode change | Remove the device in Zigbee2MQTT with **clear cache** ticked, and let it join again with Permit join on |
| A light is missing, or states don't update | Press **Re-interview**, then **Reconfigure** |
| Shown as unsupported in the white, red or pink mode | The converter isn't loaded. Check step 3. |
| The update finished, but the old version is still there | The controller may have rejected the update or returned to its old firmware. Don't keep retrying. Open an issue with your original version number. |
| The RF remote does nothing | That is expected. This firmware doesn't support it. |
| LED dark and no reaction after a full power cycle | It has to be recovered [over wires](docs/modifying-the-firmware.md#7-install-over-the-wires) |

## Going back

**With a backup** of your own controller, follow [section 13 of the guide](docs/modifying-the-firmware.md#13-go-back-to-the-original-firmware). This is the only way to get exactly the firmware you had.

### Going back without a backup

This installs a firmware for the GL-C-002P, which uses the same output and button pins. **It has worked once, on one controller, and the step has no automatic rollback.** If it fails, the controller needs wires.

The file comes from the [Zigbee2MQTT firmware collection](https://github.com/Koenkk/zigbee-OTA), where volunteers upload update files. This one was [added by a user](https://github.com/Koenkk/zigbee-OTA/commit/dd2e599) in 2024. This project hasn't found it published by Gledopto itself, so nothing here confirms that it's official.

1. Download `GL-C-002P_V20551203_20240125.ota` from the [Zigbee2MQTT firmware collection](https://github.com/Koenkk/zigbee-OTA/tree/master/not-in-manifest-images/Gledopto).
2. Prepare it. You need Python 3 and this repository. The script checks that it is the right file, then raises its version number so that Zigbee2MQTT doesn't treat it as a downgrade. The firmware inside isn't changed.

   ```
   python tools/relabel_002p_ota.py GL-C-002P_V20551203_20240125.ota return-to-gledopto.ota
   ```

3. Install `return-to-gledopto.ota` from the controller's OTA tab, like the first update.
4. The controller should then report version `0x25013001` (620834817). If it doesn't come back, turn on Permit join and hold Reset for 5 seconds.

Expect the status LED colours to be wrong, because the GL-C-002P wires its LED differently. The modes with separate lights are gone. Whether the RF remote works with this firmware hasn't been checked. If you install this firmware again later, it copies the GL-C-002P's LED order, so the status LED colours stay wrong. Nothing else was affected in the test. Installing the original GL-C-011P firmware from your own backup and then this firmware corrects them.

**Never post a flash backup** in an issue or anywhere else. It can contain your Zigbee network key.

## Build it yourself

[Modifying the firmware](docs/modifying-the-firmware.md) goes from an empty folder to your own version. Following it with the unchanged source gives exactly the published `.ota` file, so you can check that the file matches the source.

| Folder | Contents |
|---|---|
| `firmware/` | Source, Makefile and linker script |
| `docs/` | Guides, wiring diagram, chip pinout and two SDK patches |
| `tools/` | Scripts for making update files, preparing the way back and reading the flash |
| `z2m/` | Zigbee2MQTT converter |
| `release/` | The finished update file |

The Telink SDK, the compiler and the flashing tools are separate downloads. The guide has the links.

## About the names in the firmware

The firmware still reports the manufacturer `GLEDOPTO`, and in the yellow, blue and green modes the original model names, so that Zigbee2MQTT's built-in support keeps working. It also uses Gledopto's update identity, because the controller accepts nothing else. None of this means that Gledopto had any part in it. Please don't ask Gledopto for help with this firmware.

`firmware/src/ota_guard.c` contains a few short byte patterns, the longest 14 bytes, that it uses to recognise the original firmware. No other part of Gledopto's firmware is included.

## Licence

[Apache License 2.0](LICENSE), the same as the Telink Zigbee SDK this is based on. [NOTICE](NOTICE) lists which files come from the SDK. The software comes without any warranty.

## Credits

- [Telink Zigbee SDK](https://github.com/telink-semi/telink_zigbee_sdk), the base of this firmware
- [pvvx](https://github.com/pvvx), for TlsrComProg825x and TLSRPGM
- [romasku/tuya-zigbee-switch](https://github.com/romasku/tuya-zigbee-switch), for the compiler download
- [Zigbee2MQTT](https://www.zigbee2mqtt.io/)
