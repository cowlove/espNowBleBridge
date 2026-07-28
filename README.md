# espNowBleBridge

Receive-only ESP32 bridge from autotrim's `G5` ESP-NOW broadcasts to a BLE
notification stream for `climbDataAndroid`.

Safety boundary: this firmware never calls `esp_now_send()`, creates no ESP-NOW
peer, and accepts no BLE writes. Failure or phone disconnection cannot feed data
or commands into autotrim/winglevlr.

The BLE service UUID is `7c3c0001-5f68-4d7a-9f4d-9a13d73c0001`; notify
characteristic is `7c3c0002-5f68-4d7a-9f4d-9a13d73c0001`. Record format is
documented inline in `espNowBleBridge.ino`. Android requests MTU 247 so the
largest supported 200-byte ESP-NOW packet plus its 16-byte header remains one
BLE notification.

Synthetic sources use the normal `G5` transport and include `TEST=1` in the
logical payload. The bridge forwards those packets unchanged so the complete
radio/BLE/app path is tested; winglevlr rejects them at its parser.

Build with `make -j2`. Verify `ESPNOW_CHANNEL` matches the airplane before use.
