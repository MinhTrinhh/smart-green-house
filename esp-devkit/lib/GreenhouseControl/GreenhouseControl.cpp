#include "GreenhouseControl.h"

#include <Arduino.h>
#include <freertos/FreeRTOS.h>
#include <freertos/queue.h>

#include "DeviceEvents.h"
#include "EspNowRadio.h"
#include "FanDriver.h"
#include "VentServo.h"
#include "config.h"

namespace greenhouse_control {
namespace {

using namespace greenhouse;

constexpr uint32_t STATE_PERIOD_MS = 2000;
constexpr uint32_t EVENT_WAIT_MS = 100;

QueueHandle_t events = nullptr;
FanDriver *fan = nullptr;
VentServo *vent = nullptr;
Packet state{}; // Only this task writes or reads the reported state.
uint32_t lastCommandId = 0;
bool haveCommandId = false;
TickType_t lastHeartbeat = 0;

bool outputs(bool requestedFan, uint8_t requestedAngle) {
  bool okay = true;
  if (state.fan_on != requestedFan) {
    if (fan->apply(requestedFan)) {
      state.fan_on = requestedFan;
    } else {
      okay = false;
      Serial.printf("CONTROL ERROR: fan command %s was not applied\n",
                    requestedFan ? "ON" : "OFF");
    }
  }
  if (state.vent_angle != requestedAngle) {
    if (vent->apply(requestedAngle)) {
      state.vent_angle = requestedAngle;
    } else {
      okay = false;
      Serial.printf("CONTROL ERROR: servo command %u degrees was not applied\n",
                    requestedAngle);
    }
  }
  return okay;
}

void publish(Type type = STATE, uint32_t id = 0) {
  Packet packet = state;
  packet.type = type;
  packet.id = id;
  if (!radio::send(packet)) {
    Serial.println("ESP-NOW transmit queue full");
  }
}

void handleReading(const DeviceEvent &event) {
  if (event.valid) {
    state.temperature_c = event.temperature;
    state.humidity_pct = event.humidity;
    state.reading_available = 1;
    state.sensor_ok = 1;
  } else {
    state.sensor_ok = 0;
  }
  publish();
}

void handleCommand(const Packet &command) {
  if (haveCommandId && command.id == lastCommandId) {
    publish(ACK, command.id); // Retried packet; do not repeat the operation.
    return;
  }
  if (command.operation == SET_FAN && command.value > 1) {
    return;
  }
  if (command.operation == SET_VENT && command.value > 90) {
    return;
  }
  if (command.operation != SET_FAN && command.operation != SET_VENT) {
    return;
  }

  bool okay = true;
  if (command.operation == SET_FAN) {
    okay = outputs(command.value == 1, state.vent_angle);
  } else {
    okay = outputs(state.fan_on, command.value);
  }

  if (okay) {
    lastCommandId = command.id;
    haveCommandId = true;
    Serial.printf("Command %lu applied: fan=%u vent=%u\n",
                  static_cast<unsigned long>(command.id),
                  state.fan_on,
                  state.vent_angle);
    publish(ACK, command.id);
  }
}

void handle(const DeviceEvent &event) {
  if (event.kind == DeviceEvent::READING) {
    handleReading(event);
    return;
  }
  handleCommand(event.command);
}

void processNext() {
  DeviceEvent event;
  if (xQueueReceive(events, &event, pdMS_TO_TICKS(EVENT_WAIT_MS)) == pdTRUE) {
    handle(event);
  }
  if (xTaskGetTickCount() - lastHeartbeat >= pdMS_TO_TICKS(STATE_PERIOD_MS)) {
    lastHeartbeat = xTaskGetTickCount();
    publish();
  }
}

} // namespace

void initialize(QueueHandle_t input, FanDriver &fanDriver, VentServo &ventServo) {
  events = input;
  fan = &fanDriver;
  vent = &ventServo;
  state.vent_angle = VENT_CLOSED_ANGLE;
  lastHeartbeat = xTaskGetTickCount();
}

void runOnce() {
  processNext();
}

} // namespace greenhouse_control
