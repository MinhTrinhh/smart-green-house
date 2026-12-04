#pragma once

#include <stdint.h>

// Both boards use the same ESP-NOW binary protocol (well below 250 bytes).
// Keep this copy in sync with esp-devkit/include/greenhouse_protocol.h.
namespace greenhouse {
constexpr uint32_t MAGIC = 0x47524831; // "GRH1"
constexpr uint8_t VERSION = 1;

enum Type : uint8_t { STATE = 1, COMMAND = 2, ACK = 3 };
enum Operation : uint8_t { SET_FAN = 1, SET_VENT = 2 };

struct __attribute__((packed)) Packet {
  uint32_t magic = MAGIC;
  uint8_t version = VERSION;
  uint8_t type = STATE;
  uint32_t id = 0;       // Command ID echoed by ACK; 0 for periodic state.
  float temperature_c = 0;
  float humidity_pct = 0;
  uint8_t fan_on = 0;
  uint8_t vent_angle = 0;
  uint8_t sensor_ok = 0;
  uint8_t reading_available = 0;
  uint8_t operation = 0; // Used only by COMMAND.
  uint8_t value = 0;     // Boolean for fan, degrees for vent.
};

static_assert(sizeof(Packet) <= 250, "ESP-NOW v1 packet limit exceeded");
} // namespace greenhouse
