#pragma once

#include "greenhouse_protocol.h"

// Event queued for greenhouse_control: either a periodic DHT11 reading from
// Dht11Sensor or an incoming ESP-NOW command received by radio.
struct DeviceEvent {
  enum Kind : uint8_t {
    READING,
    COMMAND_RECEIVED,
  } kind;

  bool valid = false;
  float temperature = 0;
  float humidity = 0;
  greenhouse::Packet command{};
};
