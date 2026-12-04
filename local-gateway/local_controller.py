"""Local browser page and FastAPI endpoints."""

from fastapi import FastAPI, HTTPException, Query
from fastapi.responses import FileResponse
from pydantic import BaseModel, Field

from config import ROOT, Settings
from s3_client import DeviceUnavailable


class Command(BaseModel):
    method: str
    params: dict = Field(default_factory=dict)


def create_app(settings: Settings, gateway, lifespan) -> FastAPI:
    app = FastAPI(title="Greenhouse Local Gateway", lifespan=lifespan)

    @app.get("/")
    def index():
        return FileResponse(ROOT / "static" / "index.html")

    @app.get("/api/state")
    def state():
        return {
            "device_name": settings.device_name,
            "online": gateway.device_online,
            "simulated": settings.s3_base_url == "mock",
            "state": gateway.latest_state(settings.device_name),
        }

    @app.get("/api/history")
    def history(limit: int = Query(100, ge=1, le=1000)):
        return gateway.history(limit)

    @app.get("/api/health")
    def health():
        return {
            "s3_online": gateway.device_online,
            "coreiot_configured": bool(settings.coreiot_token),
            "coreiot_online": bool(gateway.cloud and gateway.cloud.ready),
            "pending_uploads": gateway.pending_upload_count(),
        }

    @app.post("/api/commands")
    async def command(request: Command):
        try:
            result = await gateway.apply_command(request.method, request.params)
        except ValueError as exc:
            raise HTTPException(422, str(exc)) from exc
        except DeviceUnavailable as exc:
            raise HTTPException(503, str(exc)) from exc
        return {"applied": True, "state": result}

    return app
