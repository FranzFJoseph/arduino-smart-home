#!/usr/bin/env python3
"""Autostart runner for the Orange Pi face-access bridge.

This process is intended to be launched by systemd at boot. It finds the UNO-A
door-access board by probing serial ports with STATUS, then delegates the
long-running trigger/capture/recognition loop to doorbell_capture.py.
"""

from __future__ import annotations

import argparse
from pathlib import Path
import shlex
import subprocess
import sys
import time
from typing import Iterable

import serial
from serial.tools import list_ports


UNO_A_MARKERS = (
    "UNO_DOOR_ACCESS_STATUS",
    "UNO door access",
    "bio=USB Serial placeholder",
    "implemented=PIN keypad",
    "face_button=",
    "display_backend=TM1637",
)


def timestamp() -> str:
    return time.strftime("%Y-%m-%d %H:%M:%S")


def log(message: str) -> None:
    print(f"{timestamp()} {message}", flush=True)


def serial_candidates() -> list[str]:
    devices: list[str] = []
    for port in list_ports.comports():
        device = port.device
        if device and device not in devices:
            devices.append(device)

    by_id = Path("/dev/serial/by-id")
    if by_id.exists():
        for path in sorted(by_id.iterdir()):
            resolved = str(path.resolve())
            if resolved not in devices:
                devices.insert(0, str(path))

    return devices


def read_lines(ser: serial.Serial, seconds: float) -> list[str]:
    deadline = time.monotonic() + seconds
    lines: list[str] = []
    while time.monotonic() < deadline:
        raw = ser.readline()
        if not raw:
            continue
        line = raw.decode("utf-8", errors="ignore").strip()
        if line:
            lines.append(line)
    return lines


def is_uno_a(lines: Iterable[str]) -> bool:
    text = "\n".join(lines)
    return any(marker in text for marker in UNO_A_MARKERS)


def probe_uno_a(port: str, baud: int) -> bool:
    try:
        with serial.Serial(port, baud, timeout=0.5, write_timeout=1) as ser:
            # Opening an Arduino USB serial port resets the sketch; let boot text pass.
            time.sleep(2.2)
            if hasattr(ser, "reset_input_buffer"):
                ser.reset_input_buffer()
            ser.write(b"STATUS\n")
            ser.flush()
            lines = read_lines(ser, 4.0)
            for line in lines:
                log(f"PROBE {port} {line}")
            return is_uno_a(lines)
    except Exception as exc:
        log(f"PROBE_FAILED port={port} error={type(exc).__name__}:{exc}")
        return False


def find_uno_a(args: argparse.Namespace) -> str:
    if args.port:
        return args.port

    while True:
        candidates = serial_candidates()
        if not candidates:
            log("NO_SERIAL_PORTS waiting")
        for port in candidates:
            log(f"PROBE_BEGIN port={port}")
            if probe_uno_a(port, args.baud):
                log(f"UNO_A_FOUND port={port}")
                return port
        time.sleep(args.scan_interval)


def run_bridge(args: argparse.Namespace, port: str) -> int:
    root = Path(__file__).resolve().parent
    recognizer_args = [
        sys.executable, str(root / "recognize_light.py"), "verify",
        "--input", "{folder}", "--db", str(Path(args.db).expanduser()),
        "--threshold", str(args.threshold), "--method", args.recognizer_method,
    ]
    if args.allow_center_crop:
        recognizer_args.append("--allow-center-crop")

    command = [
        sys.executable,
        str(root / "doorbell_capture.py"),
        "--mode",
        "serial",
        "--camera",
        str(args.camera),
        "--listen-port",
        port,
        "--serial-port",
        port,
        "--baud",
        str(args.baud),
        "--frames",
        str(args.frames),
        "--select",
        str(args.select),
        "--output",
        str(Path(args.output).expanduser()),
        "--cooldown",
        str(args.cooldown),
        "--recognizer-cmd",
        shlex.join(recognizer_args),
    ]
    if args.mock_result != "none":
        command.extend(["--mock-result", args.mock_result])

    log("BRIDGE_START " + " ".join(command))
    proc = subprocess.run(command, check=False)
    log(f"BRIDGE_EXIT code={proc.returncode}")
    return int(proc.returncode)


def parse_args() -> argparse.Namespace:
    parser = argparse.ArgumentParser(description="Autostart Orange Pi face-access bridge")
    parser.add_argument("--port", default=None, help="fixed UNO-A serial port; omit to auto-detect")
    parser.add_argument("--baud", type=int, default=9600)
    parser.add_argument("--camera", type=int, default=0)
    parser.add_argument("--frames", type=int, default=15)
    parser.add_argument("--select", type=int, default=3)
    parser.add_argument("--output", default="captures")
    parser.add_argument("--db", default="faces_db")
    parser.add_argument("--threshold", type=float, default=0.72)
    parser.add_argument("--recognizer-method", choices=("auto", "lbph", "template"), default="auto")
    parser.add_argument("--cooldown", type=float, default=5.0)
    parser.add_argument("--scan-interval", type=float, default=5.0)
    parser.add_argument("--mock-result", choices=("grant", "deny", "none"), default="none")
    parser.add_argument("--allow-center-crop", action="store_true")
    return parser.parse_args()


def main() -> int:
    args = parse_args()
    while True:
        port = find_uno_a(args)
        code = run_bridge(args, port)
        if args.port:
            return code
        time.sleep(args.scan_interval)


if __name__ == "__main__":
    raise SystemExit(main())
