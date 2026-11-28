# Bluetooth Speaker Output for Original ESP32

This adds Bluetooth speaker playback alongside the existing Casio USB MIDI path:

```text
Stair sensors --ESP-NOW--> ESP32-S3 --USB MIDI--> Casio CT-S190
                              |
                              +--ESP-NOW--> original ESP32 --Bluetooth Classic A2DP--> speaker
```

The ESP32 generates eight overlapping, velocity-sensitive bell-like tones from
C4 to C5. Each press plays one 500 ms note. Holding a stair does not repeat it;
a release rearms the next press without cutting off its timed note. Notes and
duration come from the existing MIDI receiver's `main/stair_player.h`.

Bluetooth discovery, pairing, connection, streaming, and reconnection use
[ESP32-A2DP v1.8.12](https://github.com/pschatzmann/ESP32-A2DP/tree/v1.8.12).
The thin C++ adapter in [`main/speaker_bluetooth.cpp`](main/speaker_bluetooth.cpp)
connects its `BluetoothA2DPSource` raw PCM callback to the existing synthesizer
and reports connection/audio readiness to the ESP-NOW receiver. The library
owns the Bluetooth lifecycle that was previously managed by project code.
The ESP-NOW snapshots, tone synthesis, and recovery rules remain project code.

The library is integrated as a native ESP-IDF component without the Arduino
framework. See its [source API](https://pschatzmann.github.io/ESP32-A2DP/html/class_bluetooth_a2_d_p_source.html)
and [native component guide](https://github.com/pschatzmann/ESP32-A2DP/wiki/Espressif-IDF-as-a-Component).

## Hardware choice

Use an **original ESP32 with Bluetooth Classic**, such as an ESP32-WROOM-32
development board. An ESP32-S3 supports Bluetooth LE only and cannot directly
transmit audio to a conventional Bluetooth Classic A2DP speaker. This limitation
also applies to adding a second S3. See Espressif's
[Bluetooth chip support table](https://docs.espressif.com/projects/esp-idf/en/latest/esp32s3/api-guides/bt-architecture/overview.html)
and [ESP32 A2DP API](https://docs.espressif.com/projects/esp-idf/en/latest/esp32/api-reference/bluetooth/esp_a2dp.html).

Keeping the S3 as the ESP-NOW receiver preserves its sensor destination MAC and
USB host connection to the Casio. The original ESP32 receives state snapshots
from the S3 over ESP-NOW while it streams A2DP audio. Its Wi-Fi station interface
and Bluetooth share one radio using
[software radio coexistence](https://docs.espressif.com/projects/esp-idf/en/latest/esp32/api-guides/coexist.html).
The project enables software coexistence, places the Wi-Fi task on core 1, and
keeps the Bluetooth controller and host on core 0. Espressif lists ESP-NOW
reception with Classic Bluetooth as supported in station mode; actual loss,
dropouts, and latency still need to be measured on this hardware.

The Bluetooth speaker receives synthesized ESP32 audio, not the Casio's audio.
USB MIDI carries note commands rather than the keyboard's sound. Changing the
Casio's instrument with `STAIR_MIDI_BANK` and `STAIR_MIDI_PROGRAM` in the S3's
[`main/midi_config.h`](../midi_esp32s3/main/midi_config.h)
does not change the ESP32 tone.

## Power and wireless link

Power the S3 and original ESP32 through their own USB connections. The ESP-NOW
link needs **no signal wire or common ground connection between the boards**.
The Bluetooth speaker uses its own power and built-in amplifier. Keep the S3's
native USB/OTG connection to the Casio as before.

No Wi-Fi router is required. Both boards use Wi-Fi station mode on
`STAIR_WIFI_CHANNEL`, defined in the S3's `main/stair_message.h` and currently
set to `1`. The audio firmware includes that same header. Keep the sensors and
ESP-NOW test sender on this channel too. The sensors continue sending to the
S3's original station MAC; they do not target the audio ESP32.

## Build and pair

The unmodified upstream `src/` and `LICENSE` from ESP32-A2DP v1.8.12 are included
in [`components/esp32_a2dp`](components/esp32_a2dp), pinned to commit
`7da8b6ec508597dc8727756526e7e1beadce6825`. The local component CMake builds only
`BluetoothA2DPCommon.cpp` and `BluetoothA2DPSource.cpp`, with
`A2DP_I2S_AUDIOTOOLS=0` and `A2DP_LEGACY_I2S_SUPPORT=0`, using ESP-IDF's internal
SBC encoder and the raw PCM callback. Normal builds need no ESP32-A2DP download,
AudioTools, or Arduino framework. See [`UPSTREAM.md`](components/esp32_a2dp/UPSTREAM.md)
for the source pin and license record.

Use the project's ESP-IDF 6.1 environment. From an ESP-IDF PowerShell prompt:

```powershell
cd \path\to\musical-stairs\midi_interface\bluetooth_audio_esp32
idf.py set-target esp32
idf.py build
idf.py -p <AUDIO_COM_PORT> flash monitor
```

When upgrading an existing audio build, its `sdkconfig` retains prior choices;
new `sdkconfig.defaults` values may not override them. Run `idf.py menuconfig`
to check built-in SDK settings: confirm software coexistence is enabled, the
Wi-Fi task uses core 1, and the Bluetooth controller and Bluedroid host both
use core 0 before rebuilding.

Edit [`main/audio_config.h`](main/audio_config.h), then rebuild and flash:

| Setting | Default | Purpose |
| --- | --- | --- |
| `STAIR_SPEAKER_NAME` | `SRS-XB13` | Exact, case-sensitive Bluetooth speaker name to discover |
| `STAIR_SPEAKER_ADDRESS` | empty | Speaker address, `AA:BB:CC:DD:EE:FF`; overrides the name |
| `STAIR_SPEAKER_PIN` | `0000` | Legacy pairing PIN, 1–16 digits |
| `STAIR_AUDIO_SENDER_MAC` | empty | S3 receiver's Wi-Fi station MAC, `AA:BB:CC:DD:EE:FF` |

The project defaults to the exact speaker name `SRS-XB13`. Put it into pairing mode
before starting the audio board. A configured Bluetooth address takes priority
over the name.

The project settings are ordinary C `#define` values in this header. The custom
`Kconfig.projbuild` menu has been removed. For an existing build, run
`idf.py reconfigure` once before rebuilding to refresh the generated SDK
configuration; old `CONFIG_STAIR_*` values in `sdkconfig` no longer control these
settings. Built-in Bluetooth, Wi-Fi, and coexistence settings still use ESP-IDF's
`menuconfig` and retain their existing values.

With both speaker identifiers empty, the firmware scans and logs nearby devices
without choosing an arbitrary speaker. Put the speaker into pairing mode, use the
monitor to find its name/address, then set one identifier and rebuild/flash.
Prefer the address if several speakers advertise the same name. Disconnect a
phone or computer that is already using the speaker. The speaker must support
Bluetooth Classic A2DP; BLE-only audio devices are not compatible with this path.

Flash the updated S3 receiver too:

```powershell
cd \path\to\musical-stairs\midi_interface\midi_esp32s3
idf.py set-target esp32s3
idf.py build
idf.py -p <S3_COM_PORT> flash monitor
```

In the S3's [`main/midi_config.h`](../midi_esp32s3/main/midi_config.h), leave
`STAIR_AUDIO_BRIDGE_ENABLED` enabled and set `STAIR_AUDIO_RECEIVER_MAC` to the
**audio ESP32's Wi-Fi station MAC**. Its default is empty. Set the audio ESP32's
`STAIR_AUDIO_SENDER_MAC` in [`main/audio_config.h`](main/audio_config.h) to the
S3's printed `MIDI receiver MAC`.

If the addresses are not yet known, first flash and monitor both boards with
their peer fields empty. Each prints its own station MAC and Wi-Fi channel.
Copy each station MAC into the other board's peer field, then rebuild and flash
both boards. Use these Wi-Fi addresses for ESP-NOW, and the speaker's Bluetooth
address only for `STAIR_SPEAKER_ADDRESS`. An empty or invalid peer setting leaves
that side of the audio bridge disabled and logs configuration instructions.

Confirm both boards print the same `STAIR_WIFI_CHANNEL`. Sensors and the existing
ESP-NOW test sender still target the S3's original `MIDI receiver MAC`; their
destination address does not change when adding this wireless audio branch.

## Runtime behavior

The S3 updates a full stair-state snapshot independently of Casio availability.
The audio board pairs with the configured speaker and retries after a Bluetooth
disconnect. The source streams silence between notes to keep the audio path
running. Footsteps from before the audio path becomes available are skipped.

Every 54-byte snapshot carries a protocol version, boot session, sequence number,
held-stair mask, last velocities, per-stair rising-press counters, and CRC. It is
below the 250-byte ESP-NOW v1 payload limit. The S3 sends immediately when stair
state changes and repeats the latest state every 250 ms as a heartbeat, with
bounded retries after MAC delivery failures. ESP-NOW callbacks queue work for
processing by a worker rather than synthesizing audio in the Wi-Fi callback.
See [`../common/stair_audio_protocol.h`](../common/stair_audio_protocol.h).

Retries of a captured snapshot stop once its 250 ms budget expires. If a send
callback does not arrive within 1 second, the S3 logs
`ESP-NOW send callback timed out; audio bridge disabled until reboot` and disables
only its audio bridge until the S3 reboots. Sensor reception and Casio playback
continue.

The receiver accepts snapshots only from its configured S3 peer, validates the
packet, and ignores duplicate or out-of-order sequence numbers. A later snapshot
recovers a lost release from its held mask. Press counters also preserve a brief
press/release pair missed between snapshots. If several presses on one stair
are missed, the receiver plays the latest once rather than bursting old notes.

The first accepted snapshot, a changed boot session, recovery after link loss,
and speaker reconnection each establish a **silent baseline**. Existing held
stairs and old press counters do not produce notes; fresh footsteps are required.
After 1500 ms without an accepted fresh snapshot, the receiver clears active
voices and held states. Bluetooth disconnect or suspension also clears playback.

Bluetooth buffering adds delay that depends on the speaker. Casio and Bluetooth
playback are independent and are not synchronized; an audible echo is possible
when both are heard together. Measure step-to-sound delay on the actual speaker
before relying on it for responsive musical play.

## Hardware checks

Use [`../test_espnow_esp32s3`](../test_espnow_esp32s3/README.md) to send ascending
stairs, overlapping notes, and held/repeated presses. Verify:

1. The Casio and Bluetooth speaker both play the expected eight-note scale.
2. A held stair plays once; release and press again retriggers it.
3. Overlapping stairs produce overlapping tones.
4. Unplugging the Casio leaves Bluetooth playback working, and turning off the
   speaker leaves Casio playback working.
5. Reconnecting the speaker does not replay footsteps from the disconnection.
6. Powering off the S3 or moving it out of range clears Bluetooth voices and held
   states after 1500 ms without an accepted snapshot. Returning the link establishes
   a silent baseline, and fresh presses play normally.
7. Restarting either board does not replay old footsteps or a stair held through
   the restart. Short press/release pairs and lost releases recover when subsequent
   snapshots arrive; several missed presses on one stair produce at most one note.
8. Sustained overlapping notes and repeated footsteps work at the intended range
   while Bluetooth is streaming. Check packet-loss logs, audible dropouts, and
   step-to-sound latency with both radios active and nearby Wi-Fi traffic.

An ESP-NOW send success reports MAC-layer delivery; it does not confirm that the
receiving application accepted a snapshot or that audio reached the speaker.
See Espressif's [ESP-NOW delivery and callback guidance](https://docs.espressif.com/projects/esp-idf/en/latest/esp32/api-reference/network/esp_now.html#send-esp-now-data).
Likewise, an ACK at the sensor/test sender confirms only S3 reception. Inspect
the audio board's monitor for snapshot-link, pairing, and streaming status.
Firmware builds do not validate speaker compatibility, wireless
reliability, or acoustic latency; those require the assembled hardware.
