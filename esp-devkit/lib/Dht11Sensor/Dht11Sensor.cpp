#include "Dht11Sensor.h"

#include <Arduino.h>
#include <math.h>

#include "DeviceEvents.h"

Dht11Sensor::Dht11Sensor(uint8_t pin) : dht_(pin, DHT11) {}

void Dht11Sensor::initialize(QueueHandle_t controlQueue) {
  controlQueue_ = controlQueue;
  dht_.begin();
}

void Dht11Sensor::readOnce() {
  DeviceEvent event{};
  event.kind = DeviceEvent::READING;

  const float humidity = dht_.readHumidity();
  const float temperature = dht_.readTemperature();
  event.valid = !isnan(temperature) && !isnan(humidity);

  if (event.valid) {
    event.temperature = temperature;
    event.humidity = humidity;
    Serial.printf("DHT11 OK: temperature=%.1f C humidity=%.1f%%\n",
                  temperature, humidity);
  } else {
    Serial.println("DHT11 ERROR: no valid reading (check power, data wire, and pull-up)");
  }

  if (xQueueSend(controlQueue_, &event, pdMS_TO_TICKS(500)) != pdTRUE) {
    Serial.println("DHT11 ERROR: could not send reading to control task (queue full)");
  }
}
