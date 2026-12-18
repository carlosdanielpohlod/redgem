"""Exercise the real stdio server, including native stdout isolation and saved scene edits."""

import base64
import json
import os
import shutil
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

PROGRAM, GAME = map(Path, sys.argv[1:3])
del sys.argv[1:3]


def request(number, method, params=None):
    return {"jsonrpc": "2.0", "id": number, "method": method, "params": params or {}}


def modern_call(number, name, args):
    params = {"name": name, "arguments": args, "_meta": {
        "io.modelcontextprotocol/protocolVersion": "2026-07-28",
        "io.modelcontextprotocol/clientCapabilities": {},
    }}
    return request(number, "tools/call", params)


PNG_SIGNATURE = b"\x89PNG"


def exchange(game, messages, *flags, env=None):
    result = subprocess.run([str(PROGRAM), "mcp", str(game), *flags],
                            input="".join(json.dumps(message) + "\n" for message in messages),
                            text=True, capture_output=True, timeout=90, env=env)
    if result.returncode:
        raise AssertionError(result.stderr)
    return [json.loads(line) for line in result.stdout.splitlines()], result.stderr


class McpStdioTest(unittest.TestCase):
    def test_legacy_handshake_and_native_logs_preserve_protocol_replies(self):
        messages = [request(1, "initialize", {
            "protocolVersion": "2025-11-25", "capabilities": {},
            "clientInfo": {"name": "protocol-test", "version": "1"},
        }), {"jsonrpc": "2.0", "method": "notifications/initialized"},
            request(2, "tools/call", {"name": "game_run", "arguments": {
                "frames": 1, "print": "begin Debug.log('protocol-noise'); 123 end",
            }}), request(3, "tools/call", {"name": "events", "arguments": {}})]
        replies, _ = exchange(GAME, messages, "--allow", "game_run,events")
        self.assertEqual([reply["id"] for reply in replies], [1, 2, 3])
        self.assertFalse(replies[1]["result"]["isError"], replies[1])
        self.assertIn("123", replies[1]["result"]["content"][0]["text"])
        events = replies[2]["result"]["content"][0]["text"]
        self.assertTrue(events.startswith("cursor="), events)
        self.assertIn("protocol-noise", events)

    def test_modern_calls_edit_and_compare_only_the_configured_game(self):
        with tempfile.TemporaryDirectory() as folder:
            game = Path(folder) / "game"
            shutil.copytree(GAME, game)
            shutil.copyfile(game / "scene.glb", game / "before.glb")
            messages = [modern_call(1, "scene_edit", {
                "action": "set", "object": "Coin1", "assignments": ["position=1,2,3"],
            }), modern_call(2, "scene_get", {"object": "Coin1"}),
                modern_call(3, "scene_diff", {"against": "before.glb"})]
            replies, _ = exchange(game, messages)
            self.assertTrue(all(not reply["result"]["isError"] for reply in replies), replies)
            self.assertIn("position", replies[1]["result"]["content"][0]["text"])
            self.assertIn("+0 -0 ~1 objects", replies[2]["result"]["content"][0]["text"])

    def test_build_makes_the_game_next_to_it_and_status_says_what_it_made(self):
        with tempfile.TemporaryDirectory() as folder:
            game = Path(folder) / "game"
            shutil.copytree(GAME, game)
            replies, _ = exchange(game, [modern_call(1, "build", {"action": "start", "folder": "shipped"}),
                                         modern_call(2, "build", {"action": "status", "wait": 25}),
                                         modern_call(3, "events", {})])
            self.assertFalse(replies[0]["result"]["isError"], replies[0])
            status = replies[1]["result"]["content"][0]["text"]
            self.assertFalse(replies[1]["result"]["isError"], status)
            self.assertIn("built for", status)
            self.assertTrue((Path(folder) / "shipped" / "game.rgpak").is_file(), status)
            self.assertIn("built for", replies[2]["result"]["content"][0]["text"])

    def test_shot_without_a_display_is_a_tool_error_and_the_server_keeps_answering(self):
        env = {key: value for key, value in os.environ.items() if key not in ("DISPLAY", "WAYLAND_DISPLAY")}
        replies, _ = exchange(GAME, [modern_call(1, "game_shot", {"width": 128}),
                                     modern_call(2, "api", {"class": "Transform"})], env=env)
        self.assertTrue(replies[0]["result"]["isError"], replies[0])
        self.assertIn("no display", replies[0]["result"]["content"][0]["text"])
        self.assertFalse(replies[1]["result"]["isError"])

    @unittest.skipUnless(os.environ.get("DISPLAY"), "needs a display")
    def test_shot_returns_a_small_png_image(self):
        replies, _ = exchange(GAME, [modern_call(1, "game_shot", {"width": 128, "at": 0.5})])
        content = replies[0]["result"]["content"]
        self.assertFalse(replies[0]["result"]["isError"], replies[0])
        self.assertEqual(content[0]["mimeType"], "image/png")
        self.assertTrue(base64.b64decode(content[0]["data"]).startswith(PNG_SIGNATURE))
        self.assertIn("128x72", content[1]["text"])

    def test_shot_from_a_point_needs_both_points(self):
        replies, _ = exchange(GAME, [modern_call(1, "game_shot", {"width": 128, "from": [0, 5, 10]})])
        self.assertTrue(replies[0]["result"]["isError"], replies[0])
        self.assertIn("--from and --look-at go together", replies[0]["result"]["content"][0]["text"])

    @unittest.skipUnless(os.environ.get("DISPLAY"), "needs a display")
    def test_shot_from_a_point_returns_a_png_image(self):
        replies, _ = exchange(GAME, [modern_call(1, "game_shot", {"width": 128, "at": 0.2,
                                                                   "from": [-6, 8, 12], "look_at": [0, 0, 0]})])
        content = replies[0]["result"]["content"]
        self.assertFalse(replies[0]["result"]["isError"], replies[0])
        self.assertTrue(base64.b64decode(content[0]["data"]).startswith(PNG_SIGNATURE))

    def test_shot_fov_outside_the_lens_range_is_a_tool_error(self):
        replies, _ = exchange(GAME, [modern_call(1, "game_shot", {"width": 128, "fov": 200})])
        self.assertTrue(replies[0]["result"]["isError"], replies[0])
        self.assertIn("150", replies[0]["result"]["content"][0]["text"])

    @unittest.skipUnless(os.environ.get("DISPLAY"), "needs a display")
    def test_shot_fov_changes_the_picture_from_a_point(self):
        pose = {"width": 128, "at": 0.2, "from": [-6, 8, 12], "look_at": [0, 0, 0]}
        replies, _ = exchange(GAME, [modern_call(1, "game_shot", {**pose, "fov": 20}),
                                     modern_call(2, "game_shot", {**pose, "fov": 90})])
        pictures = []
        for reply in replies:
            self.assertFalse(reply["result"]["isError"], reply)
            pictures.append(base64.b64decode(reply["result"]["content"][0]["data"]))
        self.assertTrue(all(picture.startswith(PNG_SIGNATURE) for picture in pictures))
        self.assertNotEqual(pictures[0], pictures[1])  # the wider lens frames more of the level

    def test_record_makes_a_video_next_to_the_game(self):
        if not shutil.which("ffmpeg") or not os.environ.get("DISPLAY"):
            self.skipTest("recording needs ffmpeg and a display")
        with tempfile.TemporaryDirectory() as folder:
            game = Path(folder) / "game"
            shutil.copytree(GAME, game)
            replies, _ = exchange(game, [modern_call(1, "game_record", {"seconds": 1, "size": "320x180"})])
            result = replies[0]["result"]
            self.assertFalse(result["isError"], result)
            self.assertTrue((Path(folder) / "game-recordings" / "recording.mp4").is_file())

    def test_record_refuses_a_scene_the_game_lacks(self):
        replies, _ = exchange(GAME, [modern_call(1, "game_record", {"scene": "level9"})])
        result = replies[0]["result"]
        self.assertTrue(result["isError"], result)
        self.assertIn("the game has no scene level9; its scenes are: main",
                      result["content"][0]["text"])

    def test_record_can_start_on_another_scene(self):
        if not shutil.which("ffmpeg") or not os.environ.get("DISPLAY"):
            self.skipTest("recording needs ffmpeg and a display")
        with tempfile.TemporaryDirectory() as folder:
            game = Path(folder) / "game"
            shutil.copytree(GAME, game)
            (game / "scenes").mkdir()
            shutil.copyfile(game / "scene.glb", game / "scenes" / "level2.glb")
            replies, _ = exchange(game, [modern_call(1, "game_record", {
                "scene": "level2", "seconds": 1, "size": "320x180", "name": "level2"})])
            result = replies[0]["result"]
            self.assertFalse(result["isError"], result)
            self.assertTrue((Path(folder) / "game-recordings" / "level2.mp4").is_file())

    def test_check_runs_the_games_own_tests_when_asked(self):
        if not any(PROGRAM.parent.glob("redgem-test*")):
            self.skipTest("redgem-test is not built beside redgem")
        checked = Path(__file__).resolve().parent.parent / "fixtures" / "games" / "checked"
        replies, _ = exchange(checked, [modern_call(1, "game_check", {"run_tests": True})])
        result = replies[0]["result"]
        text = result["content"][0]["text"]
        self.assertTrue(result["isError"], text)
        self.assertIn("FAIL tests/score_test.rb", text)
        self.assertIn("tests: 1 passed, 1 failed", text)

    def test_check_stops_a_test_that_never_ends_and_the_server_keeps_answering(self):
        if not any(PROGRAM.parent.glob("redgem-test*")):
            self.skipTest("redgem-test is not built beside redgem")
        checked = Path(__file__).resolve().parent.parent / "fixtures" / "games" / "checked"
        with tempfile.TemporaryDirectory() as folder:
            game = Path(folder) / "game"
            shutil.copytree(checked, game)
            (game / "tests" / "hang_test.rb").write_text(
                "class HangTest < RedGemTest::Case\n"
                "  def test_never_ends\n    loop {}\n  end\nend\n")
            replies, _ = exchange(game, [
                modern_call(1, "game_check", {"run_tests": True, "tests_timeout": 1}),
                modern_call(2, "game_check", {})])
            result = replies[0]["result"]
            text = result["content"][0]["text"]
            self.assertTrue(result["isError"], text)
            self.assertIn("did not end within 1 s and were stopped", text)
            self.assertFalse(replies[1]["result"]["isError"], replies[1])

    def test_a_profiled_run_says_where_the_time_went(self):
        replies, _ = exchange(GAME, [modern_call(1, "game_run", {"frames": 30, "profile": True})])
        result = replies[0]["result"]
        text = result["content"][0]["text"]
        self.assertFalse(result["isError"], text)
        self.assertIn("profile of the last 30 frames", text)
        self.assertIn("scripts: ", text)

    def test_record_stops_a_game_that_never_quits_and_says_it_hung(self):
        if not shutil.which("ffmpeg") or not os.environ.get("DISPLAY"):
            self.skipTest("recording needs ffmpeg and a display")
        with tempfile.TemporaryDirectory() as folder:
            game = Path(folder) / "game"
            shutil.copytree(GAME, game)
            settings = json.loads((game / "game.json").read_text())
            settings["script_budget_ms"] = 60000  # (a loop then holds each frame for a minute)
            (game / "game.json").write_text(json.dumps(settings))
            script = next(path for path in sorted((game / "scripts").glob("*.rb"))
                          if "def update" in path.read_text())
            script.write_text(script.read_text().replace("def update", "def update(*)\n    loop {}\n  end\n  def old_update", 1))
            replies, _ = exchange(game, [modern_call(1, "game_record", {"seconds": 0.5, "size": "320x180"})])
            result = replies[0]["result"]
            self.assertTrue(result["isError"], result)
            self.assertIn("the game hung", result["content"][0]["text"])

    def test_bad_arguments_are_tool_errors_the_model_can_read(self):
        replies, _ = exchange(GAME, [modern_call(1, "game_run", {"frames": 601})])
        self.assertTrue(replies[0]["result"]["isError"])
        self.assertEqual(replies[0]["result"]["content"][0]["text"], "frames: must be at most 600, not 601")

    def test_read_only_rejects_execution_even_when_it_is_on_the_allow_list(self):
        replies, _ = exchange(GAME, [modern_call(1, "game_run", {"frames": 1})],
                              "--read-only", "--allow", "game_run,api")
        self.assertEqual(replies[0]["error"]["code"], -32602)


if __name__ == "__main__":
    if not PROGRAM.is_file():
        print("skipped: editor executable is not built")
        sys.exit(77)
    unittest.main()
