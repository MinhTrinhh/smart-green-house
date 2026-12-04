"""S3 HTTP contract and a development-only stand-in for the ESP32 devices."""

import asyncio
import json
import math
import time
import urllib.request


class DeviceUnavailable(Exception):
    pass


def validate_state(data: dict) -> dict:
    """Accept only confirmed readings and state, never a requested setting."""
    try:
        state = {
            "temperature_c": float(data["temperature_c"]),
            "humidity_pct": float(data["humidity_pct"]),
            "fan_on": data["fan_on"],
            "vent_angle": data["vent_angle"],
        }
    except (KeyError, TypeError, ValueError) as exc:
        raise DeviceUnavailable("S3 returned an incomplete state") from exc
    if not math.isfinite(state["temperature_c"]) or not math.isfinite(state["humidity_pct"]):
        raise DeviceUnavailable("S3 returned an invalid reading")
    if not isinstance(state["fan_on"], bool) or type(state["vent_angle"]) is not int:
        raise DeviceUnavailable("S3 returned an invalid actuator state")
    if not 0 <= state["humidity_pct"] <= 100 or not 0 <= state["vent_angle"] <= 90:
        raise DeviceUnavailable("S3 returned a value outside the supported range")
    if "sensor_ok" in data:
        if not isinstance(data["sensor_ok"], bool):
            raise DeviceUnavailable("S3 returned an invalid sensor status")
        state["sensor_ok"] = data["sensor_ok"]
    return state


class S3Client:
    def __init__(self, base_url: str):
        if not base_url.startswith("http://"):
            raise ValueError("S3_BASE_URL must be mock or an http:// URL")
        self.base_url = base_url

    def _request(self, path: str, payload: dict | None = None) -> dict:
        body = json.dumps(payload).encode() if payload is not None else None
        request = urllib.request.Request(
            self.base_url + path,
            data=body,
            headers={"Content-Type": "application/json"} if body else {},
            method="POST" if body else "GET",
        )
        try:
            with urllib.request.urlopen(request, timeout=4) as response:
                return json.load(response)
        except (OSError, ValueError, json.JSONDecodeError) as exc:
            raise DeviceUnavailable(f"S3 request failed: {exc}") from exc

    async def read(self) -> dict:
        return validate_state(await asyncio.to_thread(self._request, "/api/state"))

    async def command(self, method: str, params: dict) -> dict:
        result = await asyncio.to_thread(
            self._request, "/api/commands", {"method": method, "params": params}
        )
        if not isinstance(result, dict) or result.get("applied") is not True or not isinstance(result.get("state"), dict):
            raise DeviceUnavailable("DevKit did not confirm the command")
        return validate_state(result["state"])


class MockS3:
    """Simulates confirmed DevKit state; never used to claim hardware testing."""

    def __init__(self):
        self.state = {
            "temperature_c": 42.0,
            "humidity_pct": 62.0,
            "fan_on": False,
            "vent_angle": 0,
            "sensor_ok": True,
        }

    async def read(self) -> dict:
        self.state["temperature_c"] = round(30 + math.sin(time.time() / 40), 1)
        self.state["humidity_pct"] = round(62 + 2 * math.sin(time.time() / 50), 1)
        return dict(self.state)

    async def command(self, method: str, params: dict) -> dict:
        if method == "setFan":
            self.state.update(fan_on=params["on"])
        elif method == "setVent":
            self.state.update(vent_angle=params["angle"])
        return dict(self.state)
