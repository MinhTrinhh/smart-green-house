#include "VentServo.h"

#include <Arduino.h>

namespace {
constexpr uint32_t SERVO_APPLY_TIMEOUT_MS = 500;
constexpr uint8_t SERVO_MAX_ANGLE = 90;
constexpr int SERVO_PWM_HZ = 50;
constexpr int SERVO_MIN_US = 500;
constexpr int SERVO_MAX_US = 2400;
} // namespace

VentServo::VentServo(uint8_t pin, uint8_t initialAngle)
    : pin_(pin), initialAngle_(initialAngle) {}

bool VentServo::initialize() {
  queue_ = xQueueCreate(4, sizeof(Request));
  servo_.setPeriodHertz(SERVO_PWM_HZ);
  servo_.attach(pin_, SERVO_MIN_US, SERVO_MAX_US);

  if (!servo_.attached()) {
    Serial.println("Servo attach failed");
  } else {
    servo_.write(initialAngle_);
  }

  return queue_ != nullptr;
}

bool VentServo::apply(uint8_t angle) {
  if (angle > SERVO_MAX_ANGLE) {
    return false;
  }

  uint32_t previous = 0;
  xTaskNotifyWait(0, UINT32_MAX, &previous, 0);

  Request request{angle, xTaskGetCurrentTaskHandle()};
  if (xQueueSend(queue_, &request, pdMS_TO_TICKS(SERVO_APPLY_TIMEOUT_MS)) != pdTRUE) {
    Serial.printf("SERVO ERROR: request queue full (requested %u degrees)\n", angle);
    return false;
  }

  uint32_t result = 0;
  const bool applied = xTaskNotifyWait(0, UINT32_MAX, &result,
                                       pdMS_TO_TICKS(SERVO_APPLY_TIMEOUT_MS)) == pdTRUE &&
                       result == 1;
  if (!applied) {
    Serial.printf("SERVO ERROR: request %u degrees failed or timed out\n", angle);
  }
  return applied;
}

void VentServo::processNext() {
  Request request;
  if (xQueueReceive(queue_, &request, portMAX_DELAY) != pdTRUE) {
    return;
  }

  const bool attached = servo_.attached();
  if (attached) {
    servo_.write(request.angle);
    Serial.printf("SERVO command set: %u degrees (GPIO %u)\n", request.angle, pin_);
  } else {
    Serial.println("SERVO ERROR: not attached; cannot apply angle");
  }
  // Report a failed attach immediately, without claiming the angle was applied.
  xTaskNotify(request.caller, attached ? 1 : 2, eSetValueWithOverwrite);
}
