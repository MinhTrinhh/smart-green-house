#include "GatewayBridge.h"

#include <Arduino.h>
#include <freertos/FreeRTOS.h>
#include <freertos/queue.h>
#include <freertos/semphr.h>

#include "EspNowRadio.h"

namespace gateway_bridge {
namespace {

constexpr uint32_t STATE_STALE_MS = 7000;
constexpr uint32_t ACK_TIMEOUT_MS = 600;
constexpr uint8_t MAX_SEND_ATTEMPTS = 3;
constexpr uint32_t EVENT_WAIT_MS = 20;
constexpr uint32_t COMMAND_ENQUEUE_WAIT_MS = 100;
constexpr uint32_t COMMAND_REPLY_TIMEOUT_MS = 2100;

struct Reply {
  uint32_t id;
  Result result;
  greenhouse::Packet ack;
};

// Cross-task queues and synchronization.
QueueHandle_t events = nullptr;
QueueHandle_t replies = nullptr; // One web task sends requests serially.
SemaphoreHandle_t stateLock = nullptr;

// Latest telemetry snapshot shared with the web task via `stateLock`.
greenhouse::Packet latest{};
bool haveState = false;
uint32_t updatedAt = 0;

// Active command state (owned exclusively by the bridge task).
uint32_t commandCounter = 0;
greenhouse::Packet pending{};
bool awaiting = false;
uint8_t attempts = 0;
uint32_t lastSentAt = 0;

const char *operationName(uint8_t operation) {
  switch (operation) {
    case greenhouse::SET_FAN: return "fan";
    case greenhouse::SET_VENT: return "vent";
    default: return "unknown";
  }
}

void cacheIncomingState(const greenhouse::Packet &packet) {
  if (xSemaphoreTake(stateLock, portMAX_DELAY) != pdTRUE) {
    return;
  }
  latest = packet;
  updatedAt = millis();
  haveState = true;
  xSemaphoreGive(stateLock);
}

void finishPendingCommand(Result result, const greenhouse::Packet &ack = {}) {
  if (result == APPLIED) {
    Serial.printf("Command %lu applied after %u attempt(s): fan=%s vent=%u deg\n",
                  static_cast<unsigned long>(pending.id), attempts,
                  ack.fan_on ? "on" : "off", ack.vent_angle);
  } else if (result == TIMED_OUT) {
    Serial.printf("Command %lu timed out after %u attempt(s); no DevKit ACK\n",
                  static_cast<unsigned long>(pending.id), attempts);
  } else {
    Serial.printf("Command %lu could not be queued for ESP-NOW transmission\n",
                  static_cast<unsigned long>(pending.id));
  }
  Reply reply{pending.id, result, ack};
  xQueueSend(replies, &reply, 0);
  awaiting = false;
}

void sendPendingPacket() {
  lastSentAt = millis();
  if (!s3_radio::send(pending)) {
    finishPendingCommand(SEND_FAILED);
  }
}

void handleRadioPacket(const greenhouse::Packet &packet) {
  cacheIncomingState(packet);

  if (awaiting && packet.type == greenhouse::ACK && packet.id == pending.id) {
    finishPendingCommand(APPLIED, packet);
  }
}

void handleCommandRequest(const greenhouse::Packet &packet) {
  if (awaiting) {
    Serial.printf("Command %lu rejected: another command is awaiting ACK\n",
                  static_cast<unsigned long>(packet.id));
    return;
  }
  pending = packet;
  awaiting = true;
  attempts = 1;
  Serial.printf("Sending command %lu: %s=%u\n",
                static_cast<unsigned long>(pending.id),
                operationName(pending.operation), pending.value);
  sendPendingPacket();
}

void checkAckTimeout() {
  if (!awaiting || (millis() - lastSentAt) < ACK_TIMEOUT_MS) {
    return;
  }

  if (attempts >= MAX_SEND_ATTEMPTS) {
    finishPendingCommand(TIMED_OUT);
    return;
  }

  ++attempts;
  Serial.printf("Retrying command %lu (attempt %u/%u)\n",
                static_cast<unsigned long>(pending.id), attempts,
                MAX_SEND_ATTEMPTS);
  sendPendingPacket();
}

} // namespace

bool initialize(QueueHandle_t incoming) {
  events = incoming;
  replies = xQueueCreate(2, sizeof(Reply));
  stateLock = xSemaphoreCreateMutex();
  if (!events || !replies || !stateLock) {
    return false;
  }
  commandCounter = esp_random();
  return true;
}

void processNext() {
  BridgeEvent event;
  if (xQueueReceive(events, &event, pdMS_TO_TICKS(EVENT_WAIT_MS)) == pdTRUE) {
    if (event.kind == BridgeEvent::RADIO_PACKET) {
      handleRadioPacket(event.packet);
    } else {
      handleCommandRequest(event.packet);
    }
  }

  checkAckTimeout();
}

bool snapshot(greenhouse::Packet &state) {
  bool fresh = false;
  if (xSemaphoreTake(stateLock, portMAX_DELAY) == pdTRUE) {
    fresh = haveState && (millis() - updatedAt) <= STATE_STALE_MS;
    if (fresh) {
      state = latest;
    }
    xSemaphoreGive(stateLock);
  }
  return fresh;
}

Result command(uint8_t operation, uint8_t value, greenhouse::Packet &ack) {
  greenhouse::Packet packet{};
  packet.type = greenhouse::COMMAND;
  packet.id = ++commandCounter;
  if (packet.id == 0) {
    packet.id = ++commandCounter; // ID 0 is reserved for periodic STATE packets.
  }
  packet.operation = operation;
  packet.value = value;

  BridgeEvent event{};
  event.kind = BridgeEvent::COMMAND_REQUEST;
  event.packet = packet;

  if (xQueueSend(events, &event, pdMS_TO_TICKS(COMMAND_ENQUEUE_WAIT_MS)) != pdTRUE) {
    return SEND_FAILED;
  }

  Reply reply;
  const TickType_t deadline = xTaskGetTickCount() + pdMS_TO_TICKS(COMMAND_REPLY_TIMEOUT_MS);
  while (xQueueReceive(replies, &reply, pdMS_TO_TICKS(COMMAND_REPLY_TIMEOUT_MS)) == pdTRUE) {
    if (reply.id == packet.id) {
      ack = reply.ack;
      return reply.result;
    }
    if (xTaskGetTickCount() >= deadline) {
      break;
    }
  }

  return TIMED_OUT;
}

}
