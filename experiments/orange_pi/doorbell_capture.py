#!/usr/bin/env python3
"""Face-trigger camera capture helper for the smart-home bridge.

Current use:
  - Use --mode once to test the USB camera without UNO hardware.
  - Use --mode manual to press Enter as a simulated face-trigger button.
  - Use --mode serial later to listen for UNO-A lines such as FACE_TRIGGER=BUTTON.

The script captures multiple frames, scores sharpness with Laplacian variance,
keeps the best N frames, and writes a manifest.json for the face-recognition
team.
"""

from __future__ import annotations

import argparse
import datetime as dt
import json
from pathlib import Path
import shlex
import subprocess
import sys
import time
from typing import Any

import cv2


TRIGGER_TOKENS = ("FACE_TRIGGER=BUTTON", "FACE_TRIGGER_BUTTON", "DOORBELL_TOUCH", "FACE_TRIGGER=PIR")
MOCK_RESULTS = ("grant", "deny", "none")


def now_label() -> str:
    return dt.datetime.now().strftime("%Y%m%d_%H%M%S")


def iso_now() -> str:
    return dt.datetime.now().isoformat(timespec="seconds")


def frame_sharpness(frame: Any) -> float:
    gray = cv2.cvtColor(frame, cv2.COLOR_BGR2GRAY)
    return float(cv2.Laplacian(gray, cv2.CV_64F).var())


def open_camera(index: int, width: int, height: int) -> cv2.VideoCapture:
    cap = cv2.VideoCapture(index, cv2.CAP_V4L2)
    if width > 0:
        cap.set(cv2.CAP_PROP_FRAME_WIDTH, width)
    if height > 0:
        cap.set(cv2.CAP_PROP_FRAME_HEIGHT, height)
    if not cap.isOpened():
        raise RuntimeError(f"camera {index} open failed")
    return cap


def capture_best_frames(args: argparse.Namespace, reason: str) -> Path:
    output_root = Path(args.output).expanduser()
    session_dir = output_root / now_label()
    session_dir.mkdir(parents=True, exist_ok=True)

    cap = open_camera(args.camera, args.width, args.height)
    captured: list[tuple[float, int, Any]] = []

    try:
        warmup_until = time.time() + args.warmup
        while time.time() < warmup_until:
            cap.read()
            time.sleep(0.03)

        for idx in range(args.frames):
            ok, frame = cap.read()
            if not ok or frame is None:
                print(f"WARN frame {idx} read failed", flush=True)
                time.sleep(args.interval)
                continue

            score = frame_sharpness(frame)
            captured.append((score, idx, frame.copy()))
            print(f"CAPTURED index={idx} sharpness={score:.2f}", flush=True)
            time.sleep(args.interval)
    finally:
        cap.release()

    if not captured:
        raise RuntimeError("no camera frame captured")

    selected = sorted(captured, key=lambda item: item[0], reverse=True)[: args.select]
    selected = sorted(selected, key=lambda item: item[1])

    files: list[dict[str, Any]] = []
    for out_idx, (score, source_idx, frame) in enumerate(selected, start=1):
        filename = f"frame_{out_idx}.jpg"
        path = session_dir / filename
        if not cv2.imwrite(str(path), frame):
            raise RuntimeError(f"failed to write {path}")
        files.append(
            {
                "file": filename,
                "source_index": source_idx,
                "sharpness": round(score, 3),
                "width": int(frame.shape[1]),
                "height": int(frame.shape[0]),
            }
        )

    manifest = {
        "created_at": iso_now(),
        "reason": reason,
        "camera_index": args.camera,
        "requested_frames": args.frames,
        "captured_frames": len(captured),
        "selected_frames": len(files),
        "sharpness_method": "variance_of_laplacian",
        "files": files,
    }
    (session_dir / "manifest.json").write_text(
        json.dumps(manifest, ensure_ascii=False, indent=2),
        encoding="utf-8",
    )

    print(f"READY_FOR_RECOGNITION {session_dir}", flush=True)
    return session_dir


def parse_json_object(text: str) -> dict[str, Any] | None:
    stripped = text.strip()
    if not stripped:
        return None

    try:
        parsed = json.loads(stripped)
        return parsed if isinstance(parsed, dict) else None
    except Exception:
        pass

    start = stripped.find("{")
    end = stripped.rfind("}")
    if start < 0 or end <= start:
        return None

    try:
        parsed = json.loads(stripped[start : end + 1])
        return parsed if isinstance(parsed, dict) else None
    except Exception:
        return None


def run_recognizer(command_template: str | None, session_dir: Path) -> dict[str, Any] | None:
    if not command_template:
        return None

    # Split the trusted command first so a capture directory stays one argument.
    command = [arg.replace("{folder}", str(session_dir)) for arg in shlex.split(command_template)]
    proc = subprocess.run(
        command,
        text=True,
        stdout=subprocess.PIPE,
        stderr=subprocess.PIPE,
        check=False,
    )

    result = {
        "command": shlex.join(command),
        "returncode": proc.returncode,
        "stdout": proc.stdout.strip(),
        "stderr": proc.stderr.strip(),
    }

    parsed = parse_json_object(proc.stdout)
    if parsed is not None:
        result["json"] = parsed

    return result


def write_json(path: Path, value: dict[str, Any]) -> None:
    path.write_text(json.dumps(value, ensure_ascii=False, indent=2), encoding="utf-8")


def write_serial_line(ser: Any, command: str) -> None:
    ser.write((command.strip() + "\n").encode("ascii", errors="ignore"))
    ser.flush()


def send_serial_command(port: str, baud: int, command: str) -> None:
    import serial

    with serial.Serial(port, baud, timeout=2) as ser:
        time.sleep(2.0)
        write_serial_line(ser, command)
        print(f"SERIAL_SENT port={port} command={command}", flush=True)


def send_result_command(args: argparse.Namespace, command: str, ser: Any | None) -> None:
    if ser is not None and (not args.serial_port or args.serial_port == args.listen_port):
        write_serial_line(ser, command)
        print(f"SERIAL_SENT port={args.listen_port} command={command}", flush=True)
        return

    if args.serial_port:
        send_serial_command(args.serial_port, args.baud, command)
        return

    print(f"SERIAL_NOT_SENT command={command} reason=no_serial_port", flush=True)


def decision_from_mock(args: argparse.Namespace) -> bool | None:
    if args.mock_result == "grant":
        return True
    if args.mock_result == "deny":
        return False
    return None


def decision_from_recognizer(recognizer_result: dict[str, Any] | None) -> tuple[bool | None, str]:
    if recognizer_result is None:
        return None, "no_recognizer"

    if recognizer_result.get("returncode") != 0:
        return False, "recognizer_failed"

    payload = recognizer_result.get("json")
    if not isinstance(payload, dict):
        return False, "recognizer_json_invalid"

    authorized = payload.get("authorized")
    if authorized is True:
        return True, "recognizer_authorized"
    if authorized is False:
        return False, "recognizer_denied"

    return False, "recognizer_missing_authorized"


def write_decision(
    session_dir: Path,
    authorized: bool | None,
    message: str,
    recognizer_result: dict[str, Any] | None,
    mock_result: str,
) -> None:
    value = {
        "created_at": iso_now(),
        "authorized": authorized,
        "message": message,
        "mock_result": mock_result,
        "recognizer_result": recognizer_result,
    }
    write_json(session_dir / "recognition_result.json", value)


def process_trigger(args: argparse.Namespace, reason: str, ser: Any | None = None) -> None:
    session_dir: Path | None = None
    authorized: bool | None = None
    message = "not_started"
    recognizer_result: dict[str, Any] | None = None

    try:
        session_dir = capture_best_frames(args, reason)
        authorized = decision_from_mock(args)
        if authorized is not None:
            message = f"mock_{args.mock_result}"
        else:
            recognizer_result = run_recognizer(args.recognizer_cmd, session_dir)
            authorized, message = decision_from_recognizer(recognizer_result)

        write_decision(session_dir, authorized, message, recognizer_result, args.mock_result)
    except Exception as exc:
        authorized = False
        message = f"pipeline_error:{type(exc).__name__}:{exc}"
        print(f"PIPELINE_ERROR {message}", flush=True)
        if session_dir is not None:
            write_decision(session_dir, authorized, message, recognizer_result, args.mock_result)

    if authorized is True:
        send_result_command(args, args.grant_command, ser)
    elif authorized is False:
        send_result_command(args, args.deny_command, ser)
    else:
        print(f"NO_ACCESS_DECISION reason={message}", flush=True)


def manual_loop(args: argparse.Namespace) -> None:
    print("MANUAL_MODE Press Enter to simulate the face trigger button. Ctrl+C to exit.", flush=True)
    while True:
        input()
        process_trigger(args, "manual_enter")


def serial_loop(args: argparse.Namespace) -> None:
    import serial

    if not args.listen_port:
        raise RuntimeError("--listen-port is required for --mode serial")

    print(f"SERIAL_MODE listening {args.listen_port} baud={args.baud}", flush=True)
    with serial.Serial(args.listen_port, args.baud, timeout=1) as ser:
        time.sleep(2.0)
        last_trigger_at = 0.0
        while True:
            raw = ser.readline()
            if not raw:
                continue
            line = raw.decode("utf-8", errors="ignore").strip()
            if line:
                print(f"UNO_LINE {line}", flush=True)
            if any(token in line for token in TRIGGER_TOKENS):
                now = time.monotonic()
                if now - last_trigger_at < args.cooldown:
                    print(f"TRIGGER_IGNORED reason=cooldown line={line}", flush=True)
                    continue

                last_trigger_at = now
                process_trigger(args, line, ser=ser)
                if hasattr(ser, "reset_input_buffer"):
                    ser.reset_input_buffer()


def parse_args() -> argparse.Namespace:
    parser = argparse.ArgumentParser(description="Face-trigger camera capture")
    parser.add_argument("--mode", choices=("once", "manual", "serial"), default="manual")
    parser.add_argument("--camera", type=int, default=0)
    parser.add_argument("--frames", type=int, default=15)
    parser.add_argument("--select", type=int, default=3)
    parser.add_argument("--width", type=int, default=640)
    parser.add_argument("--height", type=int, default=480)
    parser.add_argument("--warmup", type=float, default=0.6)
    parser.add_argument("--interval", type=float, default=0.06)
    parser.add_argument("--output", default="captures")
    parser.add_argument("--recognizer-cmd", default=None)
    parser.add_argument("--listen-port", default=None, help="UNO-A serial port for trigger lines")
    parser.add_argument("--serial-port", default=None, help="UNO-A serial port for result commands")
    parser.add_argument("--baud", type=int, default=9600)
    parser.add_argument("--cooldown", type=float, default=5.0, help="seconds to ignore repeated triggers")
    parser.add_argument("--mock-result", choices=MOCK_RESULTS, default="none")
    parser.add_argument("--grant-command", default="ACCESS.GRANT")
    parser.add_argument("--deny-command", default="ACCESS.DENY")
    return parser.parse_args()


def main() -> int:
    args = parse_args()
    if args.select < 1 or args.frames < args.select:
        raise SystemExit("--frames must be >= --select >= 1")

    if args.mode == "once":
        process_trigger(args, "once")
    elif args.mode == "manual":
        manual_loop(args)
    else:
        serial_loop(args)
    return 0


if __name__ == "__main__":
    try:
        raise SystemExit(main())
    except KeyboardInterrupt:
        print("\nSTOPPED", flush=True)
        raise SystemExit(130)
