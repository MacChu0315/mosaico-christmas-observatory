#!/usr/bin/env python3
"""Export the eight most recent observations over read-only Mosaico RPCs."""

import argparse
import base64
import csv
import json
from pathlib import Path
import subprocess
import sys

PROJECT = Path(__file__).resolve().parents[1]
WORKSPACE = PROJECT.parents[1]


def read_trace(device_id, offset):
    command = [
        sys.executable,
        "mosaico.py",
        "iris",
        "rpc",
        "0x4f42",
        "6",
        "--device-id",
        device_id,
        "--project",
        str(PROJECT),
        "--payload-hex",
        f"{offset:02x}",
        "--json",
    ]
    reply = json.loads(subprocess.check_output(command, cwd=WORKSPACE, timeout=20))
    if not reply["ok"] or reply["device_id"] != device_id:
        raise RuntimeError("Unexpected device or failed RPC")
    return json.loads(base64.b64decode(reply["response"]["payload_base64"], validate=True))


def collect(device_id, fetch=read_trace):
    first = fetch(device_id, 0)
    rows = []
    for offset in range(min(first["newest"], 8)):
        reply = fetch(device_id, offset) if offset else first
        if (reply["boot"], reply["newest"]) != (first["boot"], first["newest"]):
            raise RuntimeError("Boot or observation changed during export. Read again while idle.")
        row = reply["row"]
        if not row or row["seq"] != first["newest"] - offset:
            raise RuntimeError("Missing observation in history")
        row = dict(row)
        row["device"] = device_id
        row["slot"] = {0: "left", 1: "right"}[row["slot"]]
        row["turns_unpowered"] = round(row["free_counts"] / reply["per_turn"], 4)
        row["turns_powered"] = round(row["powered_counts"] / reply["per_turn"], 4)
        row["turns_total"] = round((row["free_counts"] + row["powered_counts"]) / reply["per_turn"], 4)
        row["prior_boot"] = row["boot"] != first["boot"]
        if row["prior_boot"] and row["result"] == "pending":
            row["result"] = "incomplete"
        rows.append(row)
    if rows:
        latest = fetch(device_id, 0)
        if latest != first:
            raise RuntimeError("Observation changed during export. Read again while idle.")
    return first, list(reversed(rows))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--device-id", required=True)
    parser.add_argument("--output", type=Path, required=True)
    args = parser.parse_args()
    status, rows = collect(args.device_id)
    print(f"Boot {status['boot']}, reset {status['reset']}, storage errors {status['errors']}")
    if not rows:
        print("No observations recorded yet.")
        return
    with args.output.open("x", newline="", encoding="utf-8-sig") as file:
        writer = csv.DictWriter(file, fieldnames=list(rows[0]))
        writer.writeheader()
        writer.writerows(rows)
    print(f"Saved {len(rows)} records to {args.output}")


if __name__ == "__main__":
    main()
