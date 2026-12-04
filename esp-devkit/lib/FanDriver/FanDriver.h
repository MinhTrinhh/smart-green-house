#pragma once

#include <stdint.h>
#include <freertos/FreeRTOS.h>
#include <freertos/queue.h>

class FanDriver {
 public:
  FanDriver(uint8_t pin, bool activeHigh);
  bool initialize();
  void processNext();
  bool apply(bool on);

 private:
  struct Request {
    bool on;
    TaskHandle_t caller;
  };

  uint8_t pin_;
  bool activeHigh_;
  QueueHandle_t queue_ = nullptr;
};
