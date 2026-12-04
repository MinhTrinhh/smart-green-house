"""SQLite history and durable, timestamped telemetry outbox."""

import json
import sqlite3
import threading
import time
from pathlib import Path


class Storage:
    def __init__(self, path: Path):
        path.parent.mkdir(parents=True, exist_ok=True)
        self.path = path
        self.lock = threading.Lock()
        with self._connect() as db:
            db.execute("""CREATE TABLE IF NOT EXISTS readings (
                id INTEGER PRIMARY KEY AUTOINCREMENT,
                device_name TEXT NOT NULL,
                ts_ms INTEGER NOT NULL,
                payload TEXT NOT NULL,
                uploaded INTEGER NOT NULL DEFAULT 0
            )""")

    def _connect(self):
        return sqlite3.connect(self.path, timeout=5)

    def add(self, device_name: str, state: dict) -> dict:
        ts_ms = int(time.time() * 1000)
        with self.lock, self._connect() as db:
            db.execute(
                "INSERT INTO readings (device_name, ts_ms, payload) VALUES (?, ?, ?)",
                (device_name, ts_ms, json.dumps(state, separators=(",", ":"))),
            )
        return {"ts_ms": ts_ms, **state, "device_name": device_name}

    def history(self, limit: int = 100) -> list[dict]:
        with self.lock, self._connect() as db:
            rows = db.execute(
                "SELECT device_name, ts_ms, payload FROM readings ORDER BY id DESC LIMIT ?", (limit,)
            ).fetchall()
        return [
            {"ts_ms": ts, **json.loads(payload), "device_name": name}
            for name, ts, payload in reversed(rows)
        ]

    def pending(self) -> tuple[int, str, int, dict] | None:
        with self.lock, self._connect() as db:
            row = db.execute(
                "SELECT id, device_name, ts_ms, payload FROM readings WHERE uploaded=0 ORDER BY id LIMIT 1"
            ).fetchone()
        return (row[0], row[1], row[2], json.loads(row[3])) if row else None

    def mark_uploaded(self, row_id: int) -> None:
        with self.lock, self._connect() as db:
            db.execute("UPDATE readings SET uploaded=1 WHERE id=?", (row_id,))

    def queued(self) -> int:
        with self.lock, self._connect() as db:
            return db.execute("SELECT count(*) FROM readings WHERE uploaded=0").fetchone()[0]
