#include "EspNowRadio.h"

#include <Arduino.h>
#include <WiFi.h>
#include <esp_now.h>

#include "config.h"

namespace s3_radio {
namespace {

QueueHandle_t incoming = nullptr;
QueueHandle_t outgoing = nullptr;
wl_status_t previousRouterStatus = WL_IDLE_STATUS;

// Runs in the Wi-Fi driver task context; validates packet framing and forwards
// it to GatewayBridge without blocking.
void onEspNowReceive(const uint8_t *mac, const uint8_t *data, int length) {
  if (!peerConfigured() ||
      memcmp(mac, DEVKIT_STA_MAC, 6) != 0 ||
      length != sizeof(greenhouse::Packet)) {
    return;
  }

  greenhouse::Packet packet;
  memcpy(&packet, data, sizeof(packet));

  if (packet.magic != greenhouse::MAGIC ||
      packet.version != greenhouse::VERSION ||
      (packet.type != greenhouse::STATE && packet.type != greenhouse::ACK)) {
    return;
  }

  if (packet.type == greenhouse::STATE) {
    Serial.printf("ESP-NOW RX: valid STATE temp=%.1f C humidity=%.1f%% fan=%u vent=%u\n",
                  packet.temperature_c,
                  packet.humidity_pct,
                  packet.fan_on,
                  packet.vent_angle);
  } else {
    Serial.printf("ESP-NOW RX: valid ACK id=%lu\n",
                  static_cast<unsigned long>(packet.id));
  }

  BridgeEvent event{};
  event.kind = BridgeEvent::RADIO_PACKET;
  event.packet = packet;
  xQueueSend(incoming, &event, 0);
}

void startWifi() {
  WiFi.mode(WIFI_AP_STA);

  if (!WiFi.softAP(S3_AP_SSID, S3_AP_PASSWORD, ESPNOW_CHANNEL)) {
    Serial.println("S3 access point failed to start");
  }
  Serial.printf("S3 AP IP: %s, AP MAC: %s, channel: %u\n",
                WiFi.softAPIP().toString().c_str(),
                WiFi.softAPmacAddress().c_str(),
                ESPNOW_CHANNEL);

  if (ROUTER_SSID[0] != '\0') {
    WiFi.setAutoReconnect(true);
    WiFi.begin(ROUTER_SSID, ROUTER_PASSWORD);
    Serial.printf("Connecting to router '%s' (automatic reconnect enabled)\n",
                  ROUTER_SSID);
  } else {
    Serial.println("Router SSID is empty; router connection disabled");
  }
}

void startEspNow() {
  if (esp_now_init() != ESP_OK) {
    Serial.println("ESP-NOW initialization failed");
    return;
  }
  Serial.println("ESP-NOW initialized");

  esp_now_register_recv_cb(onEspNowReceive);

  if (!peerConfigured()) {
    Serial.println("Set DEVKIT_STA_MAC in include/config.h to enable ESP-NOW");
    return;
  }

  esp_now_peer_info_t peer{};
  memcpy(peer.peer_addr, DEVKIT_STA_MAC, 6);
  peer.channel = 0; // Follow the active Wi-Fi radio channel.
  peer.ifidx = WIFI_IF_AP;

  if (esp_now_add_peer(&peer) != ESP_OK) {
    Serial.println("Could not pair DevKit STA MAC");
  } else {
    Serial.println("ESP-NOW peer added: DevKit STA MAC");
  }
}

} // namespace

bool peerConfigured() {
  for (uint8_t byte : DEVKIT_STA_MAC) {
    if (byte != 0) {
      return true;
    }
  }
  return false;
}

void initialize(QueueHandle_t bridgeQueue, QueueHandle_t transmitQueue) {
  incoming = bridgeQueue;
  outgoing = transmitQueue;
  startWifi();
  startEspNow();
}

void processNext() {
  greenhouse::Packet packet;
  if (xQueueReceive(outgoing, &packet, portMAX_DELAY) != pdTRUE) {
    return;
  }
  if (!peerConfigured()) {
    return;
  }
  const esp_err_t result = esp_now_send(
      DEVKIT_STA_MAC,
      reinterpret_cast<const uint8_t *>(&packet),
      sizeof(packet));
  if (result != ESP_OK) {
    Serial.printf("ESP-NOW send failed for packet type %u id %lu (error %d)\n",
                  packet.type, static_cast<unsigned long>(packet.id), result);
  } else if (packet.type == greenhouse::COMMAND) {
    Serial.printf("ESP-NOW driver accepted command %lu for transmission\n",
                  static_cast<unsigned long>(packet.id));
  }
}

void checkRouter() {
  const wl_status_t current = WiFi.status();
  if (current == previousRouterStatus) {
    return;
  }

  previousRouterStatus = current;
  if (current == WL_CONNECTED) {
    Serial.printf("Router IP: %s, Wi-Fi channel: %d\n",
                  WiFi.localIP().toString().c_str(),
                  WiFi.channel());
    if (WiFi.channel() != ESPNOW_CHANNEL) {
      Serial.println("WARNING: Router channel differs from DevKit ESPNOW_CHANNEL");
    }
  } else {
    Serial.printf("Router unavailable (Wi-Fi status %d); automatic reconnect is enabled, S3 AP remains available\n",
                  static_cast<int>(current));
  }
}

bool send(const greenhouse::Packet &packet) {
  return xQueueSend(outgoing, &packet, 0) == pdTRUE;
}

} // namespace s3_radio
