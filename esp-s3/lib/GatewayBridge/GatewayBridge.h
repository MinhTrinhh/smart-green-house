#pragma once

#include <stdint.h>
#include <freertos/FreeRTOS.h>
#include <freertos/queue.h>

#include "BridgeEvent.h"

namespace gateway_bridge {

enum Result : uint8_t {
  APPLIED,
  SEND_FAILED,
  TIMED_OUT,
};

bool initialize(QueueHandle_t events);
void processNext();
bool snapshot(greenhouse::Packet &state);
Result command(uint8_t operation, uint8_t value, greenhouse::Packet &ack);

}
