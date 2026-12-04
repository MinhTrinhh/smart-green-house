#include "EspNowRadio.h"

#include <Arduino.h>
#include <WiFi.h>
#include <esp_now.h>
#include <esp_wifi.h>

#include "config.h"

namespace radio {
namespace {

QueueHandle_t incoming = nullptr;
QueueHandle_t outgoing = nullptr;

bool peerConfigured() {
  for (uint8_t byte : S3_AP_MAC) {
    if (byte != 0) {
      return true;
    }
  }
  return false;
}

// Runs in the Wi-Fi driver task context; validates packet framing and forwards
// commands to GreenhouseControl without blocking.
void onEspNowReceive(const uint8_t *mac, const uint8_t *data, int length) {
  if (!peerConfigured() ||
      memcmp(mac, S3_AP_MAC, 6) != 0 ||
      length != sizeof(greenhouse::Packet)) {
    return;
  }

  greenhouse::Packet packet;
  memcpy(&packet, data, sizeof(packet));

  if (packet.magic != greenhouse::MAGIC ||
      packet.version != greenhouse::VERSION ||
      packet.type != greenhouse::COMMAND) {
    return;
  }

  Serial.printf("ESP-NOW RX: valid COMMAND id=%lu from S3\n",
                static_cast<unsigned long>(packet.id));

  DeviceEvent event{};
  event.kind = DeviceEvent::COMMAND_RECEIVED;
  event.command = packet;
  xQueueSend(incoming, &event, 0);
}

void startWifi() {
  WiFi.mode(WIFI_STA);

  if (esp_wifi_set_channel(ESPNOW_CHANNEL, WIFI_SECOND_CHAN_NONE) != ESP_OK) {
    Serial.println("Could not set Wi-Fi channel; ESP-NOW commands unavailable");
  }
  Serial.printf("DevKit STA MAC: %s, channel: %u\n",
                WiFi.macAddress().c_str(),
                ESPNOW_CHANNEL);
}

void startEspNow() {
  if (esp_now_init() != ESP_OK) {
    Serial.println("ESP-NOW initialization failed; remote commands unavailable");
    return;
  }
  Serial.println("ESP-NOW initialized");

  esp_now_register_recv_cb(onEspNowReceive);

  if (!peerConfigured()) {
    Serial.println("Set S3_AP_MAC in include/config.h to enable ESP-NOW");
    return;
  }

  esp_now_peer_info_t peer{};
  memcpy(peer.peer_addr, S3_AP_MAC, 6);
  peer.channel = ESPNOW_CHANNEL;
  peer.ifidx = WIFI_IF_STA;

  if (esp_now_add_peer(&peer) != ESP_OK) {
    Serial.println("Could not pair S3 AP MAC");
  } else {
    Serial.println("ESP-NOW peer added: S3 AP MAC");
  }
}

} // namespace

void initialize(QueueHandle_t controlQueue, QueueHandle_t transmitQueue) {
  incoming = controlQueue;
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
  if (esp_now_send(S3_AP_MAC,
                   reinterpret_cast<const uint8_t *>(&packet),
                   sizeof(packet)) != ESP_OK) {
    Serial.println("ESP-NOW send failed");
  }
}

bool send(const greenhouse::Packet &packet) {
  // Prioritize command ACKs ahead of periodic STATE heartbeats.
  if (packet.type == greenhouse::ACK) {
    return xQueueSendToFront(outgoing, &packet, 0) == pdTRUE;
  }
  return xQueueSend(outgoing, &packet, 0) == pdTRUE;
}

} // namespace radio
