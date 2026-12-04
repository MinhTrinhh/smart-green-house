#pragma once

#include <stdint.h>
#include <ESP32Servo.h>
#include <freertos/FreeRTOS.h>
#include <freertos/queue.h>

class VentServo {
 public:
  VentServo(uint8_t pin, uint8_t initialAngle);
  bool initialize();
  void processNext();
  bool apply(uint8_t angle);

 private:
  struct Request {
    uint8_t angle;
    TaskHandle_t caller;
  };

  Servo servo_;
  uint8_t pin_;
  uint8_t initialAngle_;
  QueueHandle_t queue_ = nullptr;
};
