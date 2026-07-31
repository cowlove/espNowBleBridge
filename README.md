# espNowBleBridge

Receive-only ESP32 monitor that forwards every ESP-NOW payload delivered to its
receive callback as a BLE notification stream for `climbDataAndroid`. It does
not filter on the two-byte ESPNowMux route, so broadcasts on `G5`, `CP`, and
other routes are preserved unchanged.

Safety boundary: this firmware never calls `esp_now_send()`, creates no ESP-NOW
peer, and accepts no BLE writes. Failure or phone disconnection cannot feed data
or commands into autotrim/winglevlr.

The BLE service UUID is `7c3c0001-5f68-4d7a-9f4d-9a13d73c0001`; notify
characteristic is `7c3c0002-5f68-4d7a-9f4d-9a13d73c0001`. Record format is
documented inline in `espNowBleBridge.ino`. Android requests MTU 247 so the
largest supported 200-byte ESP-NOW packet plus its 16-byte header remains one
BLE notification.

The Android app logs every forwarded physical packet before applying its
G5-specific climb-data parser. Synthetic sources use the normal `G5` transport
and include `TEST=1` in the logical payload; winglevlr rejects those packets at
its parser.

This is a broadcast observer, not a raw 802.11 sniffer. The ESP-NOW receive
callback sees compatible broadcasts on the configured physical channel and
unicast packets addressed to this device; it cannot observe unrelated unicast
traffic addressed to some other MAC.

Build with `make -j2`. Verify `ESPNOW_CHANNEL` matches the airplane before use.
