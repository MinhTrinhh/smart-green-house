"""Gateway entry point: run with python gateway.py."""

import asyncio
import logging
from contextlib import asynccontextmanager, suppress

from config import Settings
from coreiot import CoreIOT
from local_controller import create_app
from s3_client import DeviceUnavailable, MockS3, S3Client
from storage import Storage
import uvicorn

LOG = logging.getLogger(__name__)


def check_command(method: str, params: dict):
    if method == "setFan" and type(params.get("on")) is bool:
        return
    if method == "setVent" and type(params.get("angle")) is int and 0 <= params["angle"] <= 90:
        return
    raise ValueError("Use setFan {on: bool} or setVent {angle: 0..90}")


class Gateway:
    def __init__(self, settings: Settings):
        self.settings = settings
        self._storage = Storage(settings.db_path)

        self.device = MockS3() if settings.s3_base_url == "mock" else S3Client(settings.s3_base_url)
        self.latest_by_device: dict[str, dict] = {}
        self.device_online = False
        self.command_lock = asyncio.Lock()
        self.cloud: CoreIOT | None = None
        self.poll_task: asyncio.Task | None = None

    def record(self, state: dict):
        device_name = self.settings.device_name
        self.latest_by_device[device_name] = self._storage.add(device_name, state)
        self.device_online = True

    def latest_state(self, device_name: str) -> dict | None:
        return self.latest_by_device.get(device_name)

    def history(self, limit: int = 100) -> list[dict]:
        return self._storage.history(limit)

    def pending_upload(self) -> tuple[int, str, int, dict] | None:
        return self._storage.pending()

    def mark_uploaded(self, row_id: int) -> None:
        self._storage.mark_uploaded(row_id)

    def pending_upload_count(self) -> int:
        return self._storage.queued()

    async def apply_command(self, method: str, params: dict) -> dict:
        check_command(method, params)
        async with self.command_lock:
            try:
                state = await self.device.command(method, params)
            except DeviceUnavailable:
                self.device_online = False
                raise
            self.record(state)
            return state

    async def poll_device(self):
        while True:
            try:
                self.record(await self.device.read())
            except DeviceUnavailable as exc:
                self.device_online = False
                LOG.warning("S3 unavailable: %s", exc)
            await asyncio.sleep(max(1, self.settings.poll_interval))

    def start(self):
        self.poll_task = asyncio.create_task(self.poll_device())
        if self.settings.coreiot_token:
            self.cloud = CoreIOT(self.settings, self, asyncio.get_running_loop())
            self.cloud.start()
        else:
            LOG.info("CoreIoT disabled; set COREIOT_GATEWAY_TOKEN in .env to enable")

    async def stop(self):
        if self.cloud:
            await asyncio.to_thread(self.cloud.stop)
            self.cloud = None
        if self.poll_task:
            self.poll_task.cancel()
            with suppress(asyncio.CancelledError):
                await self.poll_task
            self.poll_task = None


settings = Settings()
gateway = Gateway(settings)


@asynccontextmanager
async def gateway_lifespan(_app):
    gateway.start()
    try:
        yield
    finally:
        await gateway.stop()


app = create_app(settings, gateway, gateway_lifespan)


def main():
    uvicorn.run(app, host="127.0.0.1", port=8000)


if __name__ == "__main__":
    main()
