"""ThingsBoard-compatible MQTT Gateway API adapter for CoreIoT."""

import asyncio
import json
import logging
import threading

import paho.mqtt.client as mqtt

from config import Settings


LOG = logging.getLogger(__name__)


class CoreIOT:
    def __init__(self, settings: Settings, gateway, loop):
        self.settings = settings
        self.gateway = gateway

        # Schedule cloud commands on the gateway's asyncio loop.
        self.loop = loop

        self.connected = False
        self.ready = False

        self.stopping = threading.Event()

        self.client = mqtt.Client(mqtt.CallbackAPIVersion.VERSION2)
        self.client.username_pw_set(settings.coreiot_token)
        if settings.coreiot_tls:
            self.client.tls_set()  # Verify the server certificate using system CAs.
        self.client.on_connect = self._on_connect
        self.client.on_disconnect = self._on_disconnect
        self.client.on_message = self._on_message
        
        self.worker = threading.Thread(target=self._upload_loop, daemon=True)

    def start(self):
        self.client.connect_async(self.settings.coreiot_host, self.settings.coreiot_port)
        self.client.loop_start()
        self.worker.start()

    def stop(self):
        self.stopping.set()
        self.client.disconnect()
        self.client.loop_stop()
        self.worker.join(timeout=6)

    def _on_connect(self, client, userdata, flags, reason_code, properties):
        self.connected = not reason_code.is_failure
        self.ready = False
        if self.connected:
            client.subscribe("v1/gateway/rpc", qos=1)
            LOG.info("Connected to CoreIoT; subscribing for device RPC")
        else:
            LOG.warning("CoreIoT refused MQTT connection: %s", reason_code)

    def _on_disconnect(self, client, userdata, disconnect_flags, reason_code, properties):
        self.connected = False
        self.ready = False
        if not self.stopping.is_set():
            LOG.warning("CoreIoT disconnected: %s", reason_code)

    def _on_message(self, client, userdata, message):
        try:
            request = json.loads(message.payload)
            if request["device"] != self.settings.device_name:
                return
            rpc = request["data"]
            request_id = rpc["id"]
            method, params = rpc["method"], rpc.get("params", {})
            if not isinstance(params, dict):
                raise ValueError("RPC params must be an object")
        except (KeyError, TypeError, ValueError) as exc:
            LOG.warning("Invalid gateway RPC: %s", exc)
            return

        # Never block Paho's network callback while waiting for the ESP32.
        future = asyncio.run_coroutine_threadsafe(
            self.gateway.apply_command(method, params), self.loop
        )

        def reply(done):
            try:
                state = done.result()
                data = {"success": True, "state": state}
            except Exception as exc:
                data = {"success": False, "error": str(exc)}
            self.client.publish(
                "v1/gateway/rpc",
                json.dumps({"device": self.settings.device_name, "id": request_id, "data": data}),
                qos=1,
            )

        future.add_done_callback(reply)

    def _publish_and_wait(self, topic: str, payload: dict) -> bool:
        if not self.connected:
            return False
        try:
            info = self.client.publish(topic, json.dumps(payload), qos=1)
            if info.rc != mqtt.MQTT_ERR_SUCCESS:
                return False
            info.wait_for_publish(timeout=5)
            return info.is_published() and self.connected
        except (ValueError, RuntimeError, OSError) as exc:
            LOG.warning("MQTT publish failed: %s", exc)
            return False

    def _upload_loop(self):
        while not self.stopping.wait(1):
            if not self.connected:
                continue
            if not self.ready:
                self.ready = self._publish_and_wait(
                    "v1/gateway/connect", {"device": self.settings.device_name}
                )
                continue
            item = self.gateway.pending_upload()
            if item is None:
                continue
            row_id, device_name, ts_ms, state = item
            payload = {device_name: [{"ts": ts_ms, "values": state}]}
            if self._publish_and_wait("v1/gateway/telemetry", payload):
                self.gateway.mark_uploaded(row_id)
