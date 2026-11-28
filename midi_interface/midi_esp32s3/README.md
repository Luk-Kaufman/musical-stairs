# MIDI Interface for ESP32-S3 Device

Dillon Tryhorn 2026

ESP-NOW Stair Press/Release -> ESP32-S3 -> USB MIDI Casio + ESP-NOW Bluetooth Audio ESP32

This implements ascending notes, overlapping timed notes, repeated footsteps,
configurable Casio instrument selection, and USB MIDI output. It also forwards
stair-state snapshots over ESP-NOW to an original ESP32 running the
[Bluetooth audio firmware](../bluetooth_audio_esp32/README.md).
The wireless audio bridge runs independently of USB keyboard readiness.
It uses ESP-IDF 6.1 and Espressif's USB host library.

## Keyboard and Wiring

The CASIO Casiotone CT-S190 has a USB Micro-B device port. The S3 acts as its USB host,
replacing the computer in [Casio's CT-S190 connection instructions, EN-30](https://www.casio.com/content/dam/casio/global/support/manuals/electronic-musical-instruments/pdf/008-en/c/CTS190_usersguide_EN.pdf).

1. Flash and monitor through the board's **USB-UART** port.
2. Connect the keyboard to the ESP32-S3's **native USB/OTG** port with a data cable and host adapter
3. Power on the keyboard. Do not run any built-in song before testing MIDI.

See [Espressif's USB host documentation](https://docs.espressif.com/projects/esp-usb/en/latest/esp32s3/usb_host.html) for more info on the USB Host Library.

## Build

From an ESP-IDF PowerShell prompt:

```powershell
cd \path\to\musical-stairs\midi_interface\midi_esp32s3
idf.py set-target esp32s3
idf.py build
idf.py -p <COM_PORT> flash monitor

# If you need help finding the correct COM port
[System.IO.Ports.SerialPort]::GetPortNames()
python -m esptool -p <COM_PORT> chip-id
```

For a build created with the old custom configuration menus, run
`idf.py reconfigure` once before building. Project settings now come from
[`main/midi_config.h`](main/midi_config.h); built-in ESP-IDF settings remain in
`sdkconfig` and `sdkconfig.defaults`.

The log prints the receiver's station MAC and Wi-Fi channel. On USB connection,
`Keyboard ready` confirms discovery of a MIDI device. The S3 sends `All Sound Off`,
Bank Select MSB, and Program Change on the stair playback channel before playing
stair notes. It repeats this setup after every USB reconnection.

Edit [`main/midi_config.h`](main/midi_config.h) before building.
`STAIR_AUDIO_BRIDGE_ENABLED` defaults to `1`; set it to `0` for a Casio-only
installation. Set `STAIR_AUDIO_RECEIVER_MAC` to the audio ESP32's printed
**Wi-Fi station MAC**, such as `AA:BB:CC:DD:EE:FF`; its default is empty.
An empty or invalid peer address leaves
the wireless audio bridge disabled and logs configuration instructions.

In the audio ESP32's [`main/audio_config.h`](../bluetooth_audio_esp32/main/audio_config.h),
set `STAIR_AUDIO_SENDER_MAC` to this S3's printed
`MIDI receiver MAC`. Rebuild and flash both boards after configuring their peers.
Both print their station MAC and Wi-Fi channel. Sensors and the test sender keep
targeting the S3's existing MAC. All devices must use `STAIR_WIFI_CHANNEL` from
`main/stair_message.h`, currently channel `1`; the audio firmware includes this
same header.

## Casio instrument selection

Edit the instrument settings in [`main/midi_config.h`](main/midi_config.h):

| Setting | Default | Meaning |
| --- | --- | --- |
| `STAIR_MIDI_BANK` | `0` | Bank Select MSB (MIDI controller 0), `0..127` |
| `STAIR_MIDI_PROGRAM` | `0` | Program Change number, `0..127` |

Use the **Bank Select MSB** and **Program Change** columns in the
[CT-S190 Tone List, EN-39 through EN-41](https://www.casio.com/content/dam/casio/global/support/manuals/electronic-musical-instruments/pdf/008-en/c/CTS190_usersguide_EN.pdf#page=40).
The program is a zero-based MIDI value, not the keyboard's displayed tone number.
For example:

| CT-S190 tone | Displayed tone number | Bank MSB | Program |
| --- | --- | --- | --- |
| GM PIANO 1 | 267 | 0 | 0 |
| STEREO GRAND PIANO | 1 | 2 | 0 |

Save the header, then run `idf.py build` and
`idf.py -p <COM_PORT> flash monitor`. The selection applies to `MIDI_CHANNEL` in
`main/stair_player.h` (`0` means MIDI channel 1), on the same channel as stair notes.
USB setup retries while a previous MIDI transfer is busy, preserving message
order before playback. The Bluetooth ESP32 continues using its own synthesized
tone; changing the Casio setting does not change Bluetooth audio.

To check on hardware, configure a tone, rebuild/flash, and trigger stairs with
the sensors or ESP-NOW test sender. Listen for the selected tone, then unplug
and reconnect the keyboard's USB data cable and verify the same tone returns.
Change to a different bank/program from the tone list, rebuild/flash again, and
verify that subsequent stair notes use the new selection. With the Bluetooth
branch connected, confirm its tone stays the same through these changes.

## ESP-NOW interface

For a second-board test, use
[`../test_espnow_esp32s3`](../test_espnow_esp32s3/README.md). It sends press/release pairs for ascending notes, a chord, and repeated footsteps automatically.

The 2-byte message is defined in `main/stair_message.h` and is shared between the sender and receiver

| Byte | Meaning |
| --- | --- |
| 0 | Stair index: `0..7` by default |
| 1 | `1..127` = press velocity (use `100`); `0` = release |


## Troubleshooting and Debug

The receiver logs `ESP-NOW RX from ... stair=... velocity=... RSSI=...` for each
valid stair message, even without a keyboard. `RSSI` is the received signal
strength in dBm. A length or value mismatch logs a rejection instead.
