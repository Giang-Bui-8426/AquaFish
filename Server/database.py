
import sqlite3
from datetime import datetime

DB = "fishfeed.db"


def init_db():
    with sqlite3.connect(DB) as conn:
        conn.execute("""
            CREATE TABLE IF NOT EXISTS meals (
                recorded_at TEXT NOT NULL,
                used REAL NOT NULL
            )
        """)


def save_meal(used):
    recorded_at = datetime.now().astimezone().isoformat(timespec="seconds")

    with sqlite3.connect(DB) as conn:
        conn.execute(
            "INSERT INTO meals VALUES (?, ?)",
            (recorded_at, used)
        )


def get_meals():
    with sqlite3.connect(DB) as conn:
        rows = conn.execute("""
            SELECT recorded_at, used
            FROM meals
            ORDER BY rowid
        """).fetchall()

    return [
        {"recordedAt": row[0], "used": row[1]}
        for row in rows
    ]
