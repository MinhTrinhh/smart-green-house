#pragma once

#include <freertos/FreeRTOS.h>
#include <freertos/queue.h>

#include "BridgeEvent.h"

namespace s3_radio {
void initialize(QueueHandle_t bridgeQueue, QueueHandle_t transmitQueue);
void processNext();
void checkRouter();
bool send(const greenhouse::Packet &packet);
bool peerConfigured();

}
