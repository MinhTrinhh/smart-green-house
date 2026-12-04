#pragma once

#include <freertos/FreeRTOS.h>
#include <freertos/queue.h>

class FanDriver;
class VentServo;

namespace greenhouse_control {
void initialize(QueueHandle_t events, FanDriver &fan, VentServo &vent);
void runOnce();
} // namespace greenhouse_control
