#pragma once

#include "greenhouse_protocol.h"

// Event queued for gateway_bridge: either an incoming ESP-NOW packet from
// s3_radio or an outgoing command request submitted by local_web.
struct BridgeEvent {
  enum Kind : uint8_t {
    RADIO_PACKET,
    COMMAND_REQUEST,
  } kind;

  greenhouse::Packet packet{};
};
