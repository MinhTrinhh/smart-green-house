#pragma once

#include <freertos/FreeRTOS.h>
#include <freertos/queue.h>

#include "DeviceEvents.h"

namespace radio {
void initialize(QueueHandle_t controlQueue, QueueHandle_t transmitQueue);
void processNext();
bool send(const greenhouse::Packet &packet);
} // namespace radio
