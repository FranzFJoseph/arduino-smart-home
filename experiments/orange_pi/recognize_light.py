#!/usr/bin/env python3
"""Lightweight OpenCV face recognizer for the smart-home Orange Pi bridge.

The script intentionally keeps dependencies small: OpenCV plus its bundled Haar
cascade is enough for the fallback template matcher. If OpenCV contrib is
installed and exposes cv2.face.LBPHFaceRecognizer_create, verify automatically
uses LBPH.
"""

from __future__ import annotations

import argparse
import datetime as dt
import json
from pathlib import Path
import shutil
import sys
from typing import Any

import cv2
import numpy as np


IMAGE_SUFFIXES = {".jpg", ".jpeg", ".png", ".bmp"}
FACE_SIZE = (100, 100)
CASCADE_NAME = "haarcascade_frontalface_default.xml"


def iso_now() -> str:
    return dt.datetime.now().isoformat(timespec="seconds")


def print_json(value: dict[str, Any]) -> None:
    print(json.dumps(value, ensure_ascii=False), flush=True)


def cascade_candidates(path: str | None) -> list[Path]:
    if path:
        return [Path(path).expanduser()]

    candidates: list[Path] = []
    data_dir = getattr(cv2, "data", None)
    haar_dir = getattr(data_dir, "haarcascades", None)
    if haar_dir:
        candidates.append(Path(haar_dir) / CASCADE_NAME)

    candidates.extend(
        [
            Path("/usr/share/opencv4/haarcascades") / CASCADE_NAME,
            Path("/usr/share/opencv/haarcascades") / CASCADE_NAME,
            Path("/usr/local/share/opencv4/haarcascades") / CASCADE_NAME,
            Path("/usr/local/share/opencv/haarcascades") / CASCADE_NAME,
        ]
    )

    for parent in sys.path:
        if parent:
            candidates.append(Path(parent) / "cv2" / "data" / CASCADE_NAME)

    unique: list[Path] = []
    seen: set[str] = set()
    for candidate in candidates:
        key = str(candidate)
        if key not in seen:
            seen.add(key)
            unique.append(candidate)
    return unique


def load_cascade(path: str | None, allow_center_crop: bool) -> Any | None:
    if not hasattr(cv2, "CascadeClassifier"):
        if allow_center_crop:
            print("WARN OpenCV CascadeClassifier unavailable; using center crop fallback", file=sys.stderr, flush=True)
            return None
        raise RuntimeError("opencv_cascade_unavailable: install OpenCV with CascadeClassifier or pass --allow-center-crop")

    attempted: list[str] = []
    for cascade_path in cascade_candidates(path):
        attempted.append(str(cascade_path))
        cascade = cv2.CascadeClassifier(str(cascade_path))
        if not cascade.empty():
            return cascade

    attempted_text = ", ".join(attempted)
    if allow_center_crop:
        print(f"WARN Haar cascade unavailable at {attempted_text}; using center crop fallback", file=sys.stderr, flush=True)
        return None
    raise RuntimeError(f"failed to load Haar cascade; tried: {attempted_text}")


def image_paths(input_dir: Path) -> list[Path]:
    if input_dir.is_file() and input_dir.suffix.lower() in IMAGE_SUFFIXES:
        return [input_dir]
    if not input_dir.exists():
        raise RuntimeError(f"input path not found: {input_dir}")
    return sorted(path for path in input_dir.iterdir() if path.suffix.lower() in IMAGE_SUFFIXES)


def normalize_face(gray: np.ndarray, rect: tuple[int, int, int, int]) -> np.ndarray:
    x, y, w, h = rect
    face = gray[y : y + h, x : x + w]
    face = cv2.resize(face, FACE_SIZE, interpolation=cv2.INTER_AREA)
    face = cv2.equalizeHist(face)
    return face


def center_crop_face(image: np.ndarray) -> np.ndarray:
    gray = cv2.cvtColor(image, cv2.COLOR_BGR2GRAY)
    height, width = gray.shape[:2]
    side = int(min(width, height) * 0.72)
    x = max(0, (width - side) // 2)
    y = max(0, (height - side) // 2)
    return normalize_face(gray, (x, y, side, side))


def detect_largest_face(image: np.ndarray, cascade: Any | None) -> np.ndarray | None:
    if cascade is None:
        return center_crop_face(image)

    gray = cv2.cvtColor(image, cv2.COLOR_BGR2GRAY)
    faces = cascade.detectMultiScale(
        gray,
        scaleFactor=1.1,
        minNeighbors=4,
        minSize=(60, 60),
        flags=cv2.CASCADE_SCALE_IMAGE,
    )
    if len(faces) == 0:
        return None
    rect = max(faces, key=lambda item: int(item[2]) * int(item[3]))
    return normalize_face(gray, tuple(int(v) for v in rect))


def extract_faces(input_dir: Path, cascade: Any | None) -> list[tuple[Path, np.ndarray]]:
    faces: list[tuple[Path, np.ndarray]] = []
    for path in image_paths(input_dir):
        image = cv2.imread(str(path))
        if image is None:
            print(f"WARN unreadable image: {path}", file=sys.stderr, flush=True)
            continue
        face = detect_largest_face(image, cascade)
        if face is None:
            print(f"WARN no face detected: {path}", file=sys.stderr, flush=True)
            continue
        faces.append((path, face))
    return faces


def person_dir(db: Path, person: str) -> Path:
    safe = "".join(ch if ch.isalnum() or ch in ("-", "_") else "_" for ch in person).strip("_")
    if not safe:
        raise RuntimeError("person id is empty after sanitizing")
    return db / "people" / safe


def metadata_path(db: Path) -> Path:
    return db / "metadata.json"


def read_metadata(db: Path) -> dict[str, Any]:
    path = metadata_path(db)
    if not path.exists():
        return {"created_at": iso_now(), "people": {}}
    return json.loads(path.read_text(encoding="utf-8"))


def write_metadata(db: Path, metadata: dict[str, Any]) -> None:
    db.mkdir(parents=True, exist_ok=True)
    metadata["updated_at"] = iso_now()
    metadata_path(db).write_text(json.dumps(metadata, ensure_ascii=False, indent=2), encoding="utf-8")


def enroll(args: argparse.Namespace) -> int:
    db = Path(args.db).expanduser()
    input_dir = Path(args.input).expanduser()
    cascade = load_cascade(args.cascade, args.allow_center_crop)
    faces = extract_faces(input_dir, cascade)
    if not faces:
        print_json(
            {
                "ok": False,
                "authorized": False,
                "identity": args.person,
                "confidence": 0.0,
                "message": "no_face_detected",
            }
        )
        return 2

    target_dir = person_dir(db, args.person)
    target_dir.mkdir(parents=True, exist_ok=True)
    existing = sorted(target_dir.glob("sample_*.png"))
    start_index = len(existing) + 1

    saved: list[str] = []
    for offset, (source_path, face) in enumerate(faces):
        filename = f"sample_{start_index + offset:04d}.png"
        out_path = target_dir / filename
        if not cv2.imwrite(str(out_path), face):
            raise RuntimeError(f"failed to write {out_path}")
        saved.append(str(out_path.relative_to(db)))
        if args.keep_originals:
            shutil.copy2(source_path, target_dir / f"source_{start_index + offset:04d}{source_path.suffix.lower()}")

    metadata = read_metadata(db)
    people = metadata.setdefault("people", {})
    person_meta = people.setdefault(args.person, {"samples": []})
    person_meta["samples"] = sorted(set([*person_meta.get("samples", []), *saved]))
    person_meta["updated_at"] = iso_now()
    write_metadata(db, metadata)

    print_json(
        {
            "ok": True,
            "authorized": True,
            "identity": args.person,
            "confidence": 1.0,
            "message": "enrolled",
            "saved": saved,
            "count": len(saved),
        }
    )
    return 0


def load_db_faces(db: Path) -> tuple[list[str], list[np.ndarray]]:
    people_root = db / "people"
    if not people_root.exists():
        return [], []

    identities: list[str] = []
    faces: list[np.ndarray] = []
    for folder in sorted(path for path in people_root.iterdir() if path.is_dir()):
        for sample in sorted(folder.glob("sample_*.png")):
            image = cv2.imread(str(sample), cv2.IMREAD_GRAYSCALE)
            if image is None:
                print(f"WARN unreadable db sample: {sample}", file=sys.stderr, flush=True)
                continue
            identities.append(folder.name)
            faces.append(cv2.resize(image, FACE_SIZE, interpolation=cv2.INTER_AREA))
    return identities, faces


def cosine_similarity(a: np.ndarray, b: np.ndarray) -> float:
    av = a.astype(np.float32).reshape(-1) / 255.0
    bv = b.astype(np.float32).reshape(-1) / 255.0
    denom = float(np.linalg.norm(av) * np.linalg.norm(bv))
    if denom <= 0.0:
        return 0.0
    return max(0.0, min(1.0, float(np.dot(av, bv) / denom)))


def verify_template(
    query_faces: list[np.ndarray],
    identities: list[str],
    db_faces: list[np.ndarray],
) -> tuple[str, float]:
    best_identity = "unknown"
    best_score = 0.0
    for query in query_faces:
        for identity, db_face in zip(identities, db_faces):
            score = cosine_similarity(query, db_face)
            if score > best_score:
                best_score = score
                best_identity = identity
    return best_identity, best_score


def has_lbph() -> bool:
    return hasattr(cv2, "face") and hasattr(cv2.face, "LBPHFaceRecognizer_create")


def verify_lbph(
    query_faces: list[np.ndarray],
    identities: list[str],
    db_faces: list[np.ndarray],
    max_distance: float,
) -> tuple[str, float]:
    labels_by_identity = {identity: idx for idx, identity in enumerate(sorted(set(identities)))}
    identity_by_label = {idx: identity for identity, idx in labels_by_identity.items()}
    labels = np.array([labels_by_identity[identity] for identity in identities], dtype=np.int32)

    recognizer = cv2.face.LBPHFaceRecognizer_create()
    recognizer.train(db_faces, labels)

    best_identity = "unknown"
    best_confidence = 0.0
    for query in query_faces:
        label, distance = recognizer.predict(query)
        confidence = max(0.0, min(1.0, 1.0 - float(distance) / max_distance))
        if confidence > best_confidence:
            best_confidence = confidence
            best_identity = identity_by_label.get(int(label), "unknown")
    return best_identity, best_confidence


def verify(args: argparse.Namespace) -> int:
    db = Path(args.db).expanduser()
    cascade = load_cascade(args.cascade, args.allow_center_crop)
    query = [face for _, face in extract_faces(Path(args.input).expanduser(), cascade)]
    if not query:
        print_json({"authorized": False, "identity": "unknown", "confidence": 0.0, "message": "no_face_detected"})
        return 0

    identities, db_faces = load_db_faces(db)
    if not db_faces:
        print_json({"authorized": False, "identity": "unknown", "confidence": 0.0, "message": "empty_db"})
        return 0

    method = args.method
    if method == "auto":
        method = "lbph" if has_lbph() else "template"
    if method == "lbph" and not has_lbph():
        raise RuntimeError("LBPH requested but cv2.face.LBPHFaceRecognizer_create is unavailable")

    if method == "lbph":
        identity, confidence = verify_lbph(query, identities, db_faces, args.lbph_max_distance)
    else:
        identity, confidence = verify_template(query, identities, db_faces)

    authorized = confidence >= args.threshold
    print_json(
        {
            "authorized": bool(authorized),
            "identity": identity if authorized else "unknown",
            "candidate": identity,
            "confidence": round(float(confidence), 4),
            "threshold": args.threshold,
            "method": method,
            "message": "matched" if authorized else "not_matched",
        }
    )
    return 0


def parse_args() -> argparse.Namespace:
    parser = argparse.ArgumentParser(description="Lightweight OpenCV face recognizer")
    subparsers = parser.add_subparsers(dest="command", required=True)

    enroll_parser = subparsers.add_parser("enroll", help="add face samples to the local database")
    enroll_parser.add_argument("--person", required=True)
    enroll_parser.add_argument("--input", required=True)
    enroll_parser.add_argument("--db", default="faces_db")
    enroll_parser.add_argument("--cascade", default=None)
    enroll_parser.add_argument("--allow-center-crop", action="store_true")
    enroll_parser.add_argument("--keep-originals", action="store_true")

    verify_parser = subparsers.add_parser("verify", help="verify a capture folder against the local database")
    verify_parser.add_argument("--input", required=True)
    verify_parser.add_argument("--db", default="faces_db")
    verify_parser.add_argument("--threshold", type=float, default=0.72)
    verify_parser.add_argument("--method", choices=("auto", "lbph", "template"), default="auto")
    verify_parser.add_argument("--lbph-max-distance", type=float, default=100.0)
    verify_parser.add_argument("--cascade", default=None)
    verify_parser.add_argument("--allow-center-crop", action="store_true")

    return parser.parse_args()


def main() -> int:
    args = parse_args()
    try:
        if args.command == "enroll":
            return enroll(args)
        if args.command == "verify":
            return verify(args)
    except Exception as exc:
        print_json(
            {
                "authorized": False,
                "identity": "unknown",
                "confidence": 0.0,
                "message": f"error:{type(exc).__name__}:{exc}",
            }
        )
        return 1
    return 2


if __name__ == "__main__":
    raise SystemExit(main())
