#include "FanDriver.h"

#include <Arduino.h>

namespace {
constexpr uint32_t FAN_APPLY_TIMEOUT_MS = 500;
} // namespace

FanDriver::FanDriver(uint8_t pin, bool activeHigh)
    : pin_(pin), activeHigh_(activeHigh) {}

bool FanDriver::initialize() {
  queue_ = xQueueCreate(4, sizeof(Request));
  // Pre-load the inactive level before enabling the output driver to avoid a startup glitch.
  digitalWrite(pin_, activeHigh_ ? LOW : HIGH);
  pinMode(pin_, OUTPUT);
  return queue_ != nullptr;
}

bool FanDriver::apply(bool on) {
  uint32_t previous = 0;
  xTaskNotifyWait(0, UINT32_MAX, &previous, 0);

  Request request{on, xTaskGetCurrentTaskHandle()};
  if (xQueueSend(queue_, &request, pdMS_TO_TICKS(FAN_APPLY_TIMEOUT_MS)) != pdTRUE) {
    Serial.printf("FAN ERROR: request queue full (requested %s)\n", on ? "ON" : "OFF");
    return false;
  }

  uint32_t result = 0;
  const bool applied = xTaskNotifyWait(0, UINT32_MAX, &result,
                                       pdMS_TO_TICKS(FAN_APPLY_TIMEOUT_MS)) == pdTRUE &&
                       result == 1;
  if (!applied) {
    Serial.printf("FAN ERROR: request %s timed out\n", on ? "ON" : "OFF");
  }
  return applied;
}

void FanDriver::processNext() {
  Request request;
  if (xQueueReceive(queue_, &request, portMAX_DELAY) != pdTRUE) {
    return;
  }

  digitalWrite(pin_, (request.on == activeHigh_) ? HIGH : LOW);
  Serial.printf("FAN output set: %s (GPIO %u)\n", request.on ? "ON" : "OFF", pin_);
  xTaskNotify(request.caller, 1, eSetValueWithOverwrite);
}
