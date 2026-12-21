"""Small JSON/CSV writer for offline research runs; never publishes results."""
import csv
import json
from pathlib import Path


def write_report(module, metadata, rows):
    if not rows or any(tuple(row) != tuple(rows[0]) for row in rows):
        raise ValueError("empty or inconsistent report")
    out = Path("out/research")
    out.mkdir(parents=True, exist_ok=True)
    (out / f"{module}.json").write_text(json.dumps({"module": module, **metadata, "results": rows}, indent=2) + "\n", encoding="utf-8")
    with (out / f"{module}.csv").open("w", newline="", encoding="utf-8") as file:
        writer = csv.DictWriter(file, fieldnames=tuple(rows[0]))
        writer.writeheader()
        writer.writerows(rows)
