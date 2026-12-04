"""Local settings. Environment variables override local-gateway/.env."""

import os
from dataclasses import dataclass
from pathlib import Path

from dotenv import load_dotenv


ROOT = Path(__file__).resolve().parent
load_dotenv(ROOT / ".env")


@dataclass(frozen=True)
class Settings:
    s3_base_url: str = os.getenv("S3_BASE_URL", "mock").rstrip("/")
    poll_interval: float = float(os.getenv("POLL_INTERVAL_SECONDS", "5"))
    coreiot_host: str = os.getenv("COREIOT_HOST", "app.coreiot.io")
    coreiot_port: int = int(os.getenv("COREIOT_PORT", "1883"))
    coreiot_tls: bool = os.getenv("COREIOT_TLS", "false").lower() == "true"
    coreiot_token: str = os.getenv("COREIOT_GATEWAY_TOKEN", "")
    device_name: str = os.getenv("COREIOT_DEVICE_NAME", "GreenHouse_1")
    db_path: Path = ROOT / "data" / "gateway.sqlite3"
