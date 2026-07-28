#include <Arduino.h>
#include <BLE2902.h>
#include <BLEDevice.h>
#include <BLEServer.h>
#include <WiFi.h>
#include <esp_now.h>
#include <esp_timer.h>
#include <esp_wifi.h>

// Must match autotrim's ESPNowMux channel and conservative physical limit.
static constexpr uint8_t ESPNOW_CHANNEL = 1;
static constexpr size_t ESPNOW_PACKET_MAX = 200;
static constexpr size_t QUEUE_DEPTH = 32;
static constexpr char DEVICE_NAME[] = "G5 Bridge";
static BLEUUID serviceUuid("7c3c0001-5f68-4d7a-9f4d-9a13d73c0001");
static BLEUUID dataUuid("7c3c0002-5f68-4d7a-9f4d-9a13d73c0001");

struct RxPacket {
  uint32_t bridgeSequence;
  uint64_t receivedUs;
  uint16_t length;
  uint8_t payload[ESPNOW_PACKET_MAX];
};

static QueueHandle_t rxQueue;
static BLECharacteristic *dataCharacteristic;
static volatile bool phoneConnected = false;
static uint32_t nextSequence = 0;
static uint32_t queueDrops = 0;
static uint32_t bleNotifications = 0;
static volatile uint32_t lastEspNowRxMs = 0;
static uint32_t espNowRecoveries = 0;
RTC_NOINIT_ATTR static uint32_t retainedRecoveryMagic;
RTC_NOINIT_ATTR static uint32_t retainedRecoveryCount;
static constexpr uint32_t RECOVERY_MAGIC = 0x47355258;  // "G5RX"
static volatile bool rebootAfterDisconnectRequested = false;
static volatile uint32_t disconnectedAtMs = 0;

class ServerCallbacks : public BLEServerCallbacks {
  void onConnect(BLEServer *) override {
    phoneConnected = true;
  }
  void onDisconnect(BLEServer *) override {
    phoneConnected = false;
    disconnectedAtMs = millis();
    rebootAfterDisconnectRequested = true;
  }
};

#if ESP_ARDUINO_VERSION_MAJOR >= 3
static void onEspNowReceive(const esp_now_recv_info_t *, const uint8_t *data, int length) {
#else
static void onEspNowReceive(const uint8_t *, const uint8_t *data, int length) {
#endif
  if (length <= 0 || length > (int)ESPNOW_PACKET_MAX) return;
  // The bridge is deliberately interested only in autotrim's G5 broadcasts.
  if (length < 2 || data[0] != 'G' || data[1] != '5') return;
  RxPacket packet{};
  packet.bridgeSequence = nextSequence++;
  packet.receivedUs = esp_timer_get_time();
  lastEspNowRxMs = millis();
  packet.length = length;
  memcpy(packet.payload, data, length);
  if (xQueueSend(rxQueue, &packet, 0) != pdTRUE) queueDrops++;
}

static bool startEspNowReceiver() {
  WiFi.mode(WIFI_STA);
  esp_wifi_set_ps(WIFI_PS_NONE);
  if (esp_wifi_set_channel(ESPNOW_CHANNEL, WIFI_SECOND_CHAN_NONE) != ESP_OK)
    return false;
  if (esp_now_init() != ESP_OK) return false;
  if (esp_now_register_recv_cb(onEspNowReceive) != ESP_OK) return false;
  esp_wifi_set_promiscuous(true);
  // No peer and no send callback: this firmware never transmits ESP-NOW.
  return true;
}

static void startBle() {
  BLEDevice::init(DEVICE_NAME);
  BLEDevice::setMTU(247);
  BLEServer *server = BLEDevice::createServer();
  server->setCallbacks(new ServerCallbacks());
  BLEService *service = server->createService(serviceUuid);
  dataCharacteristic = service->createCharacteristic(dataUuid, BLECharacteristic::PROPERTY_NOTIFY);
  dataCharacteristic->addDescriptor(new BLE2902());
  service->start();
  BLEAdvertising *advertising = BLEDevice::getAdvertising();
  advertising->addServiceUUID(serviceUuid);
  advertising->setScanResponse(true);
  advertising->start();
}

void setup() {
  Serial.begin(115200);
  if (retainedRecoveryMagic != RECOVERY_MAGIC) {
    retainedRecoveryMagic = RECOVERY_MAGIC;
    retainedRecoveryCount = 0;
  }
  espNowRecoveries = retainedRecoveryCount;
  rxQueue = xQueueCreate(QUEUE_DEPTH, sizeof(RxPacket));
  startBle();
  // BLE startup configures the shared radio/coexistence layer. Establish the
  // fixed-channel ESP-NOW receiver afterward so BLE initialization cannot
  // invalidate its receive state.
  if (!startEspNowReceiver()) Serial.println("ERROR: ESP-NOW receiver setup failed");
  lastEspNowRxMs = millis();
  Serial.println("Receive-only ESP-NOW to BLE bridge ready");
}

void loop() {
  static uint32_t lastStatsMs = 0;
  static uint32_t lastHeartbeatMs = 0;
  uint32_t nowMs = millis();
  if (rebootAfterDisconnectRequested && nowMs - disconnectedAtMs >= 500) {
    Serial.println("BLE client disconnected; rebooting bridge to reset shared radio");
    Serial.flush();
    retainedRecoveryCount++;
    ESP.restart();
  }
  uint32_t rxAgeMs = nextSequence == 0 ? UINT32_MAX : nowMs - lastEspNowRxMs;
  if (phoneConnected && nowMs - lastHeartbeatMs >= 1000) {
    lastHeartbeatMs = nowMs;
    // Record v1/type 2: rx count, last-rx age ms, queue drops, recoveries.
    uint8_t heartbeat[18] = {1, 2};
    memcpy(heartbeat + 2, &nextSequence, 4);
    memcpy(heartbeat + 6, &rxAgeMs, 4);
    memcpy(heartbeat + 10, &queueDrops, 4);
    memcpy(heartbeat + 14, &espNowRecoveries, 4);
    dataCharacteristic->setValue(heartbeat, sizeof(heartbeat));
    dataCharacteristic->notify();
    bleNotifications++;
  }
  if (nowMs - lastStatsMs >= 1000) {
    lastStatsMs = nowMs;
    Serial.printf("stats rx=%lu age=%lu queueDrops=%lu ble=%lu recoveries=%lu connected=%d queued=%u\n",
                  (unsigned long)nextSequence, (unsigned long)rxAgeMs,
                  (unsigned long)queueDrops, (unsigned long)bleNotifications,
                  (unsigned long)espNowRecoveries, phoneConnected,
                  (unsigned)uxQueueMessagesWaiting(rxQueue));
  }
  RxPacket packet;
  if (xQueueReceive(rxQueue, &packet, pdMS_TO_TICKS(20)) != pdTRUE) return;
  if (!phoneConnected) return;
  // Record v1: version(1), type(1), bridge seq LE(4), receive us LE(8),
  // ESP-NOW length LE(2), then the complete physical ESP-NOW packet.
  uint8_t record[16 + ESPNOW_PACKET_MAX];
  record[0] = 1;
  record[1] = 1;
  memcpy(record + 2, &packet.bridgeSequence, 4);
  memcpy(record + 6, &packet.receivedUs, 8);
  memcpy(record + 14, &packet.length, 2);
  memcpy(record + 16, packet.payload, packet.length);
  dataCharacteristic->setValue(record, 16 + packet.length);
  dataCharacteristic->notify();
  bleNotifications++;
}
