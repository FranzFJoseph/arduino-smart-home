"""Exercise the prototype without opening a serial port, database or camera."""

from contextlib import redirect_stdout
import io
from pathlib import Path
import shlex
import subprocess
import sys
import unittest
from unittest.mock import Mock, patch

import doorbell_capture as capture
import face_bridge_runner as bridge
import recognize_light


class BridgeTests(unittest.TestCase):
    def test_identify_board(self):
        self.assertTrue(bridge.is_uno_a(["UNO_DOOR_ACCESS_STATUS"]))
        self.assertFalse(bridge.is_uno_a(["ENV_LIGHT_GARAGE_STATUS", "garage=CLOSED"]))

    def test_invalid_response_cannot_grant(self):
        for result in (
            {"returncode": 1, "json": {"authorized": True}},
            {"returncode": 0, "json": None},
            {"returncode": 0, "json": {"authorized": "true"}},
            {"returncode": 0, "json": {}},
        ):
            with self.subTest(result=result):
                self.assertIs(capture.decision_from_recognizer(result)[0], False)

    def test_no_recognizer_is_no_decision(self):
        self.assertIsNone(capture.decision_from_recognizer(None)[0])

    def test_serial_reply(self):
        with patch.object(sys, "argv", ["doorbell_capture.py"]):
            args = capture.parse_args()
        for decision, expected in ((True, b"ACCESS.GRANT\n"), (False, b"ACCESS.DENY\n")):
            port = Mock()
            result = {"returncode": 0, "json": {"authorized": decision}}
            with patch.object(capture, "capture_best_frames", return_value=Path("demo")), \
                 patch.object(capture, "write_decision"), \
                 patch.object(capture, "run_recognizer", return_value=result), \
                 redirect_stdout(io.StringIO()):
                capture.process_trigger(args, "FACE_TRIGGER=BUTTON", ser=port)
            port.write.assert_called_once_with(expected)

    def test_camera_failure_denies(self):
        with patch.object(sys, "argv", ["doorbell_capture.py"]):
            args = capture.parse_args()
        port = Mock()
        with patch.object(capture, "capture_best_frames", side_effect=RuntimeError("offline")), \
             redirect_stdout(io.StringIO()):
            capture.process_trigger(args, "FACE_TRIGGER=BUTTON", ser=port)
        port.write.assert_called_once_with(b"ACCESS.DENY\n")

    def test_recognizer_arguments(self):
        with patch.object(sys, "argv", ["face_bridge_runner.py", "--db", "demo db"]):
            args = bridge.parse_args()
        with patch.object(bridge.subprocess, "run", return_value=subprocess.CompletedProcess([], 0)) as run, \
             redirect_stdout(io.StringIO()):
            bridge.run_bridge(args, "dummy")
        argv = run.call_args.args[0]
        template = argv[argv.index("--recognizer-cmd") + 1]
        self.assertIn("demo db", shlex.split(template))
        result = subprocess.CompletedProcess([], 0, '{"authorized": false}', "")
        with patch.object(capture.subprocess, "run", return_value=result) as run:
            parsed = capture.run_recognizer(template, Path("demo folder"))
        self.assertIn("demo folder", run.call_args.args[0])
        self.assertFalse(run.call_args.kwargs.get("shell", False))
        self.assertIs(parsed["json"]["authorized"], False)

    def test_missing_face(self):
        with patch.object(sys, "argv", ["recognize_light.py", "verify", "--input", "demo"]):
            args = recognize_light.parse_args()
        output = io.StringIO()
        with patch.object(recognize_light, "load_cascade"), \
             patch.object(recognize_light, "extract_faces", return_value=[]), \
             redirect_stdout(output):
            recognize_light.verify(args)
        result = capture.parse_json_object(output.getvalue())
        self.assertIs(result["authorized"], False)
        self.assertEqual(result["message"], "no_face_detected")


if __name__ == "__main__":
    unittest.main()
