#pragma once

#include <stdint.h>
#include <DHT.h>
#include <freertos/FreeRTOS.h>
#include <freertos/queue.h>

class Dht11Sensor {
 public:
  explicit Dht11Sensor(uint8_t pin);
  void initialize(QueueHandle_t controlQueue);
  void readOnce();

 private:
  DHT dht_;
  QueueHandle_t controlQueue_ = nullptr;
};
