#include <Arduino.h>
#include <freertos/FreeRTOS.h>
#include <freertos/queue.h>
#include <freertos/task.h>

#include "DeviceEvents.h"
#include "Dht11Sensor.h"
#include "EspNowRadio.h"
#include "FanDriver.h"
#include "GreenhouseControl.h"
#include "VentServo.h"
#include "config.h"

namespace {

constexpr UBaseType_t CONTROL_QUEUE_LENGTH = 12;
constexpr UBaseType_t TRANSMIT_QUEUE_LENGTH = 12;

constexpr uint32_t SENSOR_POLL_INTERVAL_MS = 2500;

Dht11Sensor sensor(DHT_PIN);
FanDriver fan(FAN_DRIVER_PIN, FAN_ACTIVE_HIGH);
VentServo vent(VENT_SERVO_PIN, VENT_CLOSED_ANGLE);

void sensorTask(void *) {
  while (true) {
    sensor.readOnce();
    vTaskDelay(pdMS_TO_TICKS(SENSOR_POLL_INTERVAL_MS));
  }
}

void fanTask(void *) {
  while (true) {
    fan.processNext(); // Blocks on the fan request queue.
  }
}

void servoTask(void *) {
  while (true) {
    vent.processNext(); // Blocks on the servo request queue.
  }
}

void controlTask(void *) {
  while (true) {
    greenhouse_control::runOnce(); // Waits up to 100 ms for an incoming event.
  }
}

void radioTask(void *) {
  while (true) {
    radio::processNext(); // Blocks on the outgoing ESP-NOW transmit queue.
  }
}

} // namespace

void setup() {
  Serial.begin(115200);
  Serial.println("Greenhouse DevKit starting; serial monitor speed: 115200");

  // Create inter-task queues:
  // - controlQueue:  carries DHT11 readings & ESP-NOW commands to GreenhouseControl.
  // - transmitQueue: carries outgoing STATE/ACK packets from GreenhouseControl to EspNowRadio.
  QueueHandle_t controlQueue = xQueueCreate(CONTROL_QUEUE_LENGTH, sizeof(DeviceEvent));
  QueueHandle_t transmitQueue = xQueueCreate(TRANSMIT_QUEUE_LENGTH, sizeof(greenhouse::Packet));
  if (!controlQueue || !transmitQueue) {
    Serial.println("STARTUP ERROR: event queue initialization failed");
    abort();
  }
  if (!fan.initialize()) {
    Serial.println("STARTUP ERROR: fan driver initialization failed");
    abort();
  }
  if (!vent.initialize()) {
    Serial.println("STARTUP ERROR: servo initialization failed");
    abort();
  }
  Serial.println("Fan driver and servo initialized");

  sensor.initialize(controlQueue);
  greenhouse_control::initialize(controlQueue, fan, vent);
  radio::initialize(controlQueue, transmitQueue);

  // Spawn dedicated worker tasks for actuators, control logic, sensor polling, and radio TX.
  if (xTaskCreate(fanTask, "fan", 2048, nullptr, 2, nullptr) != pdPASS ||
      xTaskCreate(servoTask, "servo", 3072, nullptr, 2, nullptr) != pdPASS ||
      xTaskCreate(controlTask, "control", 4096, nullptr, 2, nullptr) != pdPASS ||
      xTaskCreate(sensorTask, "dht11", 3072, nullptr, 1, nullptr) != pdPASS ||
      xTaskCreate(radioTask, "radio", 3072, nullptr, 1, nullptr) != pdPASS) {
    Serial.println("STARTUP ERROR: task creation failed");
    abort();
  }
  Serial.println("Startup complete; waiting for DHT11 readings and ESP-NOW commands");
}

void loop() {
  // All work runs in FreeRTOS tasks started from setup().
  vTaskDelete(NULL);
}
