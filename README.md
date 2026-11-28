# Musical Stairs

Stair sensors trigger notes on a Casio keyboard and a Bluetooth speaker

## System Block Diagram

![Musical Stairs system block diagram](docs/mermaid/block_diagram.png)

## System Components

See [stepSensor/README.md](stepSensor/README.md) for the IR step sensor firmware,
including wiring, per-stair configuration, diagnostic LEDs, and ESP-NOW messages
to the MIDI receiver.

See [midi_interface/midi_esp32s3/README.md](midi_interface/midi_esp32s3/README.md) for the ESP32-S3 receiver. It receives stair press/release messages over ESP-NOW, sends USB MIDI notes to the Casio Casiotone CT-S190, and independently forwards stair-state snapshots over ESP-NOW to the Bluetooth audio board.

See [midi_interface/bluetooth_audio_esp32/README.md](midi_interface/bluetooth_audio_esp32/README.md) for an ESP32 that pairs with a Bluetooth-enabled speaker. The ESP32 synthesizes its own tones and transmits audio to the speaker using Bluetooth Classic A2DP.

See [midi_interface/test_espnow_esp32s3/README.md](midi_interface/test_espnow_esp32s3/README.md) for the ESP-NOW test sender. A second ESP32-S3 automatically tests ascending stairs, overlapping notes, and repeated presses without buttons or sensors.

See [midi_interface/wokwi_simulation/README.md](midi_interface/wokwi_simulation/README.md) for the Wokwi button/serial simulation and browser import steps. It tests the note logic without ESP-NOW or audio output.

Each press plays one `NOTE_DURATION_MS` note: 500 ms by default on the MIDI receiver and 300 ms in Wokwi. ESP-NOW senders use a two-byte stair/velocity message: velocity `1-127` means press and `0` means release. Releases rearm the next press; holding a stair does not repeat its note.

## Minimal ESP Instructions

Open an ESP-IDF enabled powershell prompt

```powershell
cd <to/target/directory>

idf.py set-target esp32 # for ESP32
idf.py set-target esp32s3 # for ESP32-S3

idf.py build

idf.py flash monitor # auto detects active ESP module, flashes the board, and opens a serial monitor
idf.py -p COM7 flash monitor # manually overrides ESP COM location

Ctrl+] # exit the serial monitor

# If you need help finding the correct COM port
[System.IO.Ports.SerialPort]::GetPortNames()
python -m esptool -p <COM_PORT> chip-id
```

## Mermaid Instructions

Requires Node.js and Mermaid CLI 12. The diagram uses ELK layout for
connector routing, with rendering settings in `docs/mermaid/config.json`.

```powershell
npm install -g @mermaid-js/mermaid-cli@12

cd .\docs\mermaid
mmdc -i block_diagram.mmd -o block_diagram.png --scale 3 --size 1920 -c config.json

mmdc -i block_diagram.mmd -o block_diagram.png --scale 1 --size 1920 -c config.json
```

For interactive editing, use [Mermaid Live](https://mermaid.live/); include the
settings from `config.json` when previewing the layout.

## Sources and References

These are the dependencies, upstream examples, and technical references used for
the implementation. Local foundations include the existing [ESP-NOW test sender](midi_interface/test_espnow_esp32s3/main/esp_now_test_sender.c)
and [stair player](midi_interface/midi_esp32s3/main/stair_player.h).
The [sensor firmware](stepSensor/README.md) is credited there as a StepNote port;
no public StepNote source URL is recorded in this repository. The stair-state
snapshot protocol, recovery logic, tone synthesis, and instrument setup are
project-specific implementations.

- [Espressif ESP-NOW example, ESP-IDF v6.1](https://github.com/espressif/esp-idf/tree/v6.1/examples/wifi/espnow) — reference for Wi-Fi initialization, peer setup, send/receive callbacks, and passing radio work to tasks.
- [ESP-NOW API documentation](https://docs.espressif.com/projects/esp-idf/en/v6.1/esp32/api-reference/network/esp_now.html) — channel and payload requirements, callback behavior, and MAC-layer delivery semantics used by the sensors and audio bridge.
- [ESP32-A2DP library source, v1.8.12](https://github.com/pschatzmann/ESP32-A2DP/tree/7da8b6ec508597dc8727756526e7e1beadce6825/src) and [release notes](https://github.com/pschatzmann/ESP32-A2DP/releases/tag/v1.8.12) — upstream `src/` and `LICENSE` are included under `midi_interface/bluetooth_audio_esp32/components/esp32_a2dp`, pinned to commit `7da8b6ec508597dc8727756526e7e1beadce6825`. The thin C++ speaker adapter uses the library's Bluetooth source lifecycle; normal builds need no library download, Arduino framework, or AudioTools. See [the upstream record](midi_interface/bluetooth_audio_esp32/components/esp32_a2dp/UPSTREAM.md) for the pin and component build choice.
- [BluetoothA2DPSource API](https://pschatzmann.github.io/ESP32-A2DP/html/class_bluetooth_a2_d_p_source.html) and [native ESP-IDF component guide](https://github.com/pschatzmann/ESP32-A2DP/wiki/Espressif-IDF-as-a-Component) — library callbacks and native component integration; this project remains an ESP-IDF application without the Arduino framework.
- [Espressif A2DP source example, ESP-IDF v6.1](https://github.com/espressif/esp-idf/tree/v6.1/examples/bluetooth/bluedroid/classic_bt/a2dp_source) — reference for Bluetooth discovery, source connection, PCM callbacks, and starting audio streaming.
- [ESP32 A2DP API](https://docs.espressif.com/projects/esp-idf/en/latest/esp32/api-reference/bluetooth/esp_a2dp.html) and [Classic Bluetooth GAP API](https://docs.espressif.com/projects/esp-idf/en/v6.1/esp32/api-reference/bluetooth/esp_gap_bt.html) — Bluetooth streaming, speaker discovery, and pairing APIs.
- [ESP32 radio coexistence guide](https://docs.espressif.com/projects/esp-idf/en/v6.1/esp32/api-guides/coexist.html) — ESP-NOW reception alongside Bluetooth Classic, station mode, software coexistence, and task placement across CPU cores.
- [Espressif USB Host library source](https://github.com/espressif/esp-usb/tree/master/host/usb) and [USB Host documentation](https://docs.espressif.com/projects/esp-usb/en/latest/esp32s3/usb_host.html) — the `espressif/usb` dependency, pinned to version `1.6.0`, and APIs for USB events, descriptors, interfaces, and transfers.
- [USB Device Class Definition for MIDI Devices 1.0](https://www.usb.org/sites/default/files/midi10.pdf) — USB-MIDI event packets, Code Index Numbers, and Program Change padding.
- [Casio CT-S190 User's Guide](https://www.casio.com/content/dam/casio/global/support/manuals/electronic-musical-instruments/pdf/008-en/c/CTS190_usersguide_EN.pdf) — USB keyboard connection and the tone list's Bank Select MSB and Program Change values.
- [ESP-IDF RMT API](https://docs.espressif.com/projects/esp-idf/en/v6.1/esp32/api-reference/peripherals/rmt.html) and [GPIO API](https://docs.espressif.com/projects/esp-idf/en/v6.1/esp32/api-reference/peripherals/gpio.html) — IR burst generation, GPIO configuration, and receiver interrupts in the sensor firmware.
- [FreeRTOS in ESP-IDF](https://docs.espressif.com/projects/esp-idf/en/v6.1/esp32/api-reference/system/freertos_idf.html) — tasks, queues, critical sections, and timing throughout the firmware.
- [ESP-IDF NVS API](https://docs.espressif.com/projects/esp-idf/en/v6.1/esp32/api-reference/storage/nvs_flash.html) — nonvolatile-storage initialization and recovery before radio startup.
- [ESP-IDF build system and configuration](https://docs.espressif.com/projects/esp-idf/en/latest/esp32/api-guides/build-system.html) — CMake components, `sdkconfig`, defaults, and project configuration.
- [Mido documentation](https://mido.readthedocs.io/en/stable/) and [RtMidi backend documentation](https://mido.readthedocs.io/en/stable/backends/rtmidi.html) — MIDI messages, output-port selection, and the `python-rtmidi` backend used by the desktop Casio test script.
