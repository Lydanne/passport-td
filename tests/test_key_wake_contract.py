#!/usr/bin/env python3
"""Static contracts for demo and movement assistant wake paths."""

from pathlib import Path
import re
import unittest


ROOT = Path(__file__).resolve().parents[1]


def read(relative_path: str) -> str:
    return (ROOT / relative_path).read_text(encoding="utf-8")


def function_body(source: str, name: str) -> str:
    match = re.search(rf"\b{re.escape(name)}\s*\([^;]*?\)\s*\{{", source)
    if not match:
        raise AssertionError(f"function not found: {name}")
    start = match.end() - 1
    depth = 0
    for index in range(start, len(source)):
        if source[index] == "{":
            depth += 1
        elif source[index] == "}":
            depth -= 1
            if depth == 0:
                return source[start + 1:index]
    raise AssertionError(f"function is unterminated: {name}")


class KeyWakeGuardWiringTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls) -> None:
        cls.main = read("main/main.c")

    def test_on_key_consumes_the_guard_before_the_readiness_check(self) -> None:
        # A release can arrive after the post-init voltage sample but before input
        # dispatch is ready. on_key must run the guard first so that release still
        # disarms it, instead of being discarded by the readiness early-return.
        body = function_body(self.main, "on_key")
        self.assertIn("key_guard_consume(", body)
        self.assertLess(body.index("key_guard_consume("), body.index("!s_input_ready"))


class MovementWakeWiringTest(unittest.TestCase):
    def test_full_frame_wake_refresh_runs_in_lvgl_task(self) -> None:
        source = read("main/movement_app.c")
        self.assertIsNone(re.search(r"\blv_refr_now\s*\(", source),
                          "Synchronous rendering uses the movement app task's stack")
        self.assertIn("lv_obj_invalidate(", function_body(source, "refresh_view"))
        self.assertIn("LV_EVENT_REFR_READY", function_body(source, "app_main"))


if __name__ == "__main__":
    unittest.main()
