#include <Arduino.h>
#include <freertos/FreeRTOS.h>
#include <freertos/queue.h>
#include <freertos/task.h>

#include "BridgeEvent.h"
#include "EspNowRadio.h"
#include "GatewayBridge.h"
#include "LocalWeb.h"

namespace {

constexpr UBaseType_t BRIDGE_QUEUE_LENGTH = 24;
constexpr UBaseType_t TRANSMIT_QUEUE_LENGTH = 8;

constexpr uint32_t WEB_POLL_INTERVAL_MS = 5;
constexpr uint32_t ROUTER_CHECK_INTERVAL_MS = 1000;

void radioTask(void *) {
  while (true) {
    s3_radio::processNext(); // Blocks on the outgoing ESP-NOW transmit queue.
  }
}

void bridgeTask(void *) {
  while (true) {
    gateway_bridge::processNext(); // Handles incoming packets, commands, and ACK retries.
  }
}

void webTask(void *) {
  local_web::begin();
  while (true) {
    local_web::handleNext();
    vTaskDelay(pdMS_TO_TICKS(WEB_POLL_INTERVAL_MS));
  }
}

void routerTask(void *) {
  while (true) {
    s3_radio::checkRouter();
    vTaskDelay(pdMS_TO_TICKS(ROUTER_CHECK_INTERVAL_MS));
  }
}

} // namespace

void setup() {
  Serial.begin(115200);

  // Create inter-task queues:
  // - bridgeQueue:   carries incoming radio packets & web commands to GatewayBridge.
  // - transmitQueue: carries outgoing ESP-NOW packets from GatewayBridge to EspNowRadio.
  QueueHandle_t bridgeQueue = xQueueCreate(BRIDGE_QUEUE_LENGTH, sizeof(BridgeEvent));
  QueueHandle_t transmitQueue = xQueueCreate(TRANSMIT_QUEUE_LENGTH, sizeof(greenhouse::Packet));
  if (!bridgeQueue || !transmitQueue || !gateway_bridge::initialize(bridgeQueue)) {
    Serial.println("S3 queue initialization failed");
    abort();
  }

  s3_radio::initialize(bridgeQueue, transmitQueue);

  // Spawn dedicated worker tasks for radio TX, bridge coordination, HTTP server, and router monitoring.
  if (xTaskCreate(radioTask, "radio", 3072, nullptr, 2, nullptr) != pdPASS ||
      xTaskCreate(bridgeTask, "gateway-bridge", 4096, nullptr, 2, nullptr) != pdPASS ||
      xTaskCreate(webTask, "web", 8192, nullptr, 1, nullptr) != pdPASS ||
      xTaskCreate(routerTask, "router", 3072, nullptr, 1, nullptr) != pdPASS) {
    Serial.println("S3 task creation failed");
    abort();
  }
}

void loop() {
  // All work runs in FreeRTOS tasks started from setup().
  vTaskDelete(NULL);
}
