# ESP32-A2DP

Vendored from [pschatzmann/ESP32-A2DP v1.8.12](https://github.com/pschatzmann/ESP32-A2DP/tree/v1.8.12),
commit `7da8b6ec508597dc8727756526e7e1beadce6825`.

The `src` directory and `LICENSE` are unmodified upstream files. Keep their
copyright and license notices when updating the dependency. Project-authored
Bluetooth adaptation is in `../../main/speaker_bluetooth.cpp`.

This component's `CMakeLists.txt` replaces upstream build integration. It compiles
only `BluetoothA2DPCommon.cpp` and `BluetoothA2DPSource.cpp`, with legacy I2S,
AudioTools output, and SPP disabled. The application supplies raw 44.1 kHz,
16-bit stereo PCM; ESP-IDF supplies its built-in SBC encoder. No Arduino core,
AudioTools package, or external codec dependency is needed.

The feature definitions are public because conditional fields in upstream C++
headers must match between the library and its consumers. Upstream source and
sink files are retained together to keep the release intact; unused sink and
external-codec implementations are not compiled.

To update, select an upstream release, replace `src` and `LICENSE` together,
record its exact commit here, review its API/build changes, and rebuild the audio
firmware. Pairing, reconnects, and ESP-NOW coexistence need hardware verification.
