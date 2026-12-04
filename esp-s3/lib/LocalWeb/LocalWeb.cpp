#include "LocalWeb.h"

#include <Arduino.h>
#include <ArduinoJson.h>
#include <WebServer.h>

#include "EspNowRadio.h"
#include "GatewayBridge.h"
#include "page.h"

namespace local_web {
namespace {

using namespace greenhouse;

constexpr size_t MAX_COMMAND_BODY_BYTES = 512;
constexpr int MAX_VENT_ANGLE_DEG = 90;

WebServer server(80);

void writeStateFields(JsonObject target, const Packet &state) {
  target["temperature_c"] = state.temperature_c;
  target["humidity_pct"] = state.humidity_pct;
  target["fan_on"] = state.fan_on != 0;
  target["vent_angle"] = state.vent_angle;
  target["sensor_ok"] = state.sensor_ok != 0;
}

void sendJson(int status, const JsonDocument &doc) {
  String output;
  serializeJson(doc, output);
  server.sendHeader("Cache-Control", "no-store");
  server.send(status, "application/json", output);
}

void sendError(int status, const char *message) {
  JsonDocument doc;
  doc["detail"] = message;
  sendJson(status, doc);
}

bool parseCommand(const JsonDocument &input, uint8_t &operation, uint8_t &value) {
  const String method = input["method"].as<String>();
  JsonVariantConst params = input["params"].as<JsonVariantConst>();

  if (method == "setFan" && params["on"].is<bool>()) {
    operation = SET_FAN;
    value = params["on"].as<bool>() ? 1 : 0;
    return true;
  }

  if (method == "setVent" && params["angle"].is<int>()) {
    const int angle = params["angle"].as<int>();
    if (angle >= 0 && angle <= MAX_VENT_ANGLE_DEG) {
      operation = SET_VENT;
      value = static_cast<uint8_t>(angle);
      return true;
    }
    return false;
  }

  return false;
}

void handleState() {
  Packet state;
  if (!gateway_bridge::snapshot(state)) {
    sendError(503, "No recent state from DevKit");
    return;
  }
  if (!state.reading_available) {
    sendError(503, "Waiting for the first valid DHT11 reading");
    return;
  }

  JsonDocument doc;
  writeStateFields(doc.to<JsonObject>(), state);
  sendJson(200, doc);
}

void handleCommand() {
  const String &body = server.arg("plain");
  if (body.length() > MAX_COMMAND_BODY_BYTES) {
    sendError(413, "Command too large");
    return;
  }

  JsonDocument input;
  if (deserializeJson(input, body)) {
    sendError(400, "Invalid JSON");
    return;
  }

  uint8_t operation = 0;
  uint8_t value = 0;
  if (!parseCommand(input, operation, value)) {
    sendError(422, "Use setFan {on: bool} or setVent {angle: 0..90}");
    return;
  }

  if (!s3_radio::peerConfigured()) {
    sendError(503, "Configure DEVKIT_STA_MAC first");
    return;
  }

  Packet ack{};
  const auto result = gateway_bridge::command(operation, value, ack);
  if (result == gateway_bridge::SEND_FAILED) {
    sendError(503, "ESP-NOW send failed; check channel and peer MAC");
    return;
  }
  if (result != gateway_bridge::APPLIED) {
    sendError(504, "DevKit did not acknowledge the command");
    return;
  }

  JsonDocument output;
  output["applied"] = true;
  writeStateFields(output["state"].to<JsonObject>(), ack);
  sendJson(200, output);
}

} // namespace

void begin() {
  server.on("/", HTTP_GET, [] { server.send_P(200, "text/html", PAGE); });
  server.on("/api/state", HTTP_GET, handleState);
  server.on("/api/commands", HTTP_POST, handleCommand);
  server.begin();
  Serial.println("S3 web server started");
}

void handleNext() {
  server.handleClient();
}

}
