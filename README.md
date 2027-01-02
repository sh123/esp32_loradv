# ESP32 Codec2/OPUS DV Handheld Transceiver

## Introduction
⚠ **Please note that this device is experimental and lacks any form of certification. The author holds no responsibility for any fines incurred due to spectrum misuse, legal violations, or damages caused during its use. As with any experimental project, it is essential that you fully understand what you are doing and use it at your own risk.**

This project is a hobby/amateur/toy/educational radio ESP32 based LoRa/FSK Codec2/OPUS DV 3d printed handheld trasceiver a.k.a. walkie-talkie, which is using 1W/2W `E22-400M30S/E22-400M33S` (SX1268) radio module (UHF, 70cm band) or optionally 100mW `RA-01/RA-02` (SX1278) module. 

In theory, it could also be used with other modules from `E22-xxxMxxS` series with compatible pinouts, but targetting other bands, such as `E22-868M30S/E22-900M30S` (SX1262) modules (UHF, 868/915 MHz) or `E22-170M33S`/`E22-220M30S`, but not tested.

It functions like a standard FM walkie-talkie and, for simplicity and traffic optimization, does not utilize any communication protocol. Instead, it transmits audio codec frames (DV) using pre-configured digital radio modulation, such as LoRA or FSK. There are ideas to add voice over AX.25 and perhaps M17 protocol support in the future.

Overall components cost for this project is about 15-20$.

Schematics for the new board design, which includes integrated components, can be found in the `extras/schematics` directory. The pinouts remain compatible with the first prototype version. While there is a designated space for a GPS module, it should not be soldered as it is not currently supported; it is included solely for potential future experiments.

First prototype is based on https://github.com/sh123/esp32_loraprs modem, but uses additional peripherals:
- I2S speaker module MAX98357A + 4-8ohm 3w speaker (40mm diameter)
- I2S microphone INMP441
- PTT button (new board uses right angeled push button)
- Rotary encoder with push button (new board uses EC11 right angeled encoder)
- Small OLED display SSD1306 128x32
- Battery voltage monitoring (just voltage divider fed into ADC pin, see schematics)
- Powered from a single commonly avaialble 18650 cell (for example from old laptop battery)
- Uses combined charge + 5v boost controller based on Hotchip HT4928S (it is usually used in low capacity single cell USB power banks), but **better to use controllers such as IP5305_SK or similar without auto shutdown on low current!**.

Supports next features:
- Supports LoRa, FSK, and FSK+FEC (FSK with Reed-Solomon FEC from RadioLib, corrects up to 16 erroneous bytes per packet and adds 32 bytes to the packet, so better to use larger packets) modulation with configurable modulation parameters from settings
- Supports Codec2 (low bit rate, 700-3200 bps) and OPUS (medium/high bit rate, 2400-512000 bps) audio codecs, codec could be selected from settings
- Goes into ESP32 light sleep when no activity, so all power consumption is around 30-40mA when in sleep RX (even lower with built-in esp32 leds scrapped), wakes up on new data from radio module or when user starts transmitting, consumes about 90-100mA in active receive and about 700-800mA in full power 1W transmit, so single 18650 cell should last for about 48 hours when in idle RX
- Settings menu on long encoder button click, allows to change frequency and other parameters
- Output power tunable from settings from ~1mW (for ISM toy usage) up to 2W (for amateur radio experiments)
- Experimental no warranty privacy option for ISM low power usage (⚠ **check your country regulations if it is allowed by the ISM band plan before experimenting as it might be illegal in some countries**), it is based on [ChaCha20-Poly1305](https://en.wikipedia.org/wiki/ChaCha20-Poly1305) stream cypher provided by [rwheater/Crypto](https://github.com/rweather/arduinolibs) library, it is comparable to AES256, uses 256 bits key, provides message authentication, but should have lower CPU requirements and power usage. The 256-bit radio privacy key is randomly generated on first boot, stored in preferences and can be synchronized between devices over ESP-NOW from `13.Privacy`.
- KISS BLE modem mode (selectable in settings) to use the radio as a raw LoRa/FSK KISS modem with an external application
- ESP-NOW modes (selectable in settings): `HT24` voice over ESP-NOW (2.4 GHz) and `R>E`/`E>R` frequency split repeater, see below

## KISS BLE modem mode
Select `1.Mode` -> `KISS BLE` in the settings menu (long press of the encoder button) and choose `Save Settings` to apply. In this mode the device advertises over BLE as `ht` (or `ht_XXXX` with the last 2 bytes of the chip MAC in hex when `CFG_BT_NAME_MAC_SUFFIX` is enabled in `default_config.h`, to distinguish multiple devices) with passkey `123456` and exposes the same KISS service/characteristic UUIDs as `esp32_loraprs`. Packets received from the radio are sent as KISS Data frames over BLE, and packets to transmit come from KISS Data frames sent by the external application. The internal microphone/speaker audio path and HT privacy encryption are disabled, so KISS frames are carried raw; the PTT button only wakes/refreshes the screen and does not start a transmission. In this mode power consumption is around 50mA when idle.

## ESP-NOW modes and privacy key sync
Select `1.Mode` -> `HT ESPNOW`, `HT>ESPNOW` or `ESPNOW>HT` in the settings menu and choose `Save Settings` to apply.
- `HT ESPNOW`: voice over ESP-NOW (2.4 GHz) using the same Codec2/OPUS audio path, without LoRa/FSK radio. Light sleep is disabled (screen turns off after `Sleep` timeout while the main loop keeps running); CPU stays at 240 MHz for speech coding.
- `HT>ESPNOW`/`ESPNOW>HT`: frequency split repeater without a duplexer. `R>E` receives on `RX Freq` and forwards packets over ESP-NOW broadcast, while `E>R` receives them over ESP-NOW and retransmits on `TX Freq`, so receiver and transmitter can be placed further apart with separate antennas. Both run at 80 MHz CPU with light sleep disabled (screen turns off after `Sleep` timeout while the main loop keeps running).

ESP-NOW cross device repeater and key sync frames are always encrypted with the static `CFG_ESPNOW_KEY` using ChaCha20-Poly1305, with a 1-byte message type prefix (`0` audio, `1` key). Maximum audio payload is 221 bytes (ESP-NOW's 250-byte limit minus 1 type byte and 28 bytes IV/tag); larger packets are dropped. In KISS mode ESP-NOW is disabled to avoid WiFi/BLE coexistence issues.

ESP-NOW parameters in the settings menu (after FSK settings): `ESP Ch` (`CFG_ESPNOW_CHANNEL`, 1-13) and `ESP Pwr` (`CFG_ESPNOW_POWER_DB`, 2-20 dBm). `CFG_ESPNOW_KEY` is static in `include/settings/default_config.h`. Channel and key must match on paired devices. When `13.Privacy` is `ON`, radio/voice packets are additionally encrypted/decrypted with the radio privacy key in `HT`, `HT24`, `R>E` and `E>R` modes (KISS stays raw), so all participating devices including both repeater halves need the same radio privacy key.

`13.Privacy` rotates over `ON`, `OFF`, `GEN`, `SHOW`, `SEND`, `RECV` (short click confirms the highlighted action):
- `GEN`: generate a new random 256-bit radio key, user needs to save settings later
- `SHOW`: display the current key as hex on the OLED
- `SEND`: broadcast the current key over ESP-NOW (works in `HT`, `HT24`, `R>E`, `E>R`; in `HT` ESP-NOW is started temporarily)
- `RECV`: listen for a key broadcast for 30 seconds; on receipt the key is loaded into memory only

To share a key: arm `RECV` on the receiving device(s), then press `SEND` on the source device within that window, then select `Save Settings` on the receiving device to persist the key and reboot.

## Planned features/ideas
- Voice over AX.25, so meta data such as callsign could be included and visible on the other end plus other APRS features, such as digirepeating, rx/tx gate, etc
- Bluetooth headset pairing to use with hands free, so can use headset instead of i2s speaker/mic when needed
- M17 protocol support

## Build instructions
- Modify `include/config.h` if needed
- Install platformio
- Build with platformio
- Upload with platformio

## BOM
Bill of materials (BOM) for the new board constuction (credits to n0p and his club members for collecting it)
```
ESP-WROOM32 30pin - https://es.aliexpress.com/item/1005005953505528.html
Modem LoRa E22-400M30S (SX1268) - https://es.aliexpress.com/item/1005003122961059.html
I2S speaker module MAX98357A - https://es.aliexpress.com/item/1005005383121121.html
4ohm 3w speaker (40mm diameter) - https://es.aliexpress.com/item/1005006684947554.html
I2S microphone INMP441 - https://es.aliexpress.com/item/1005007889064664.html
Rotary encoder with push button - https://es.aliexpress.com/item/1005008091948369.html 
Small OLED display SSD1306 128×32 - https://es.aliexpress.com/item/1005008096924594.html
Uses combined charge + 5v boost controller - https://es.aliexpress.com/item/1005008657948784.html

18650 Cell
Botón switch tactile SKHH angled - https://es.aliexpress.com/item/1005005369415986.html
SMA-J-P-X-ST-EM1 Edgemount - https://es.aliexpress.com/item/10000000835065.html
R1 - 100k 0603 - https://es.aliexpress.com/item/1005005677654015.html
R2-R7 - 10k 0603 - https://es.aliexpress.com/item/1005005677654015.html
C1, C3-C8, C10, C11 - 100nF 0603 - https://es.aliexpress.com/item/32371454429.html
C2 - Elec 100uF SMD 3×5,3 - https://es.aliexpress.com/item/1005006724593986.html
C9 - 47uF Radial D4 mm P2 mm - https://es.aliexpress.com/item/1005005022177024.html

GPS - OPTIONAL - UNSUPPORTED ON WALKIE FW - CONFLICTS WITH ON BOARD SERIAL PORT PROGRAMMER - https://es.aliexpress.com/item/1005008733474270.html
```

## Pictures

Two fully 3d printed prototypes were built based on `esp32_loraprs` modem board.

![Device](extras/images/device.png)

List of peripherals used.

![Device](extras/images/peripherals.png)

New board design with all components integrated into the board (except battery and charging circuit).

![Device](extras/schematics/images/board.png)

Case for the new board version with battery compartment.

![CAD](extras/cad/images/base.png)

Assembled board with new design.

![Device](extras/schematics/images/board_assembled.png)
