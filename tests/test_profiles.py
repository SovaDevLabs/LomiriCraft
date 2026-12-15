import os
import time
from pathlib import Path
from tempfile import TemporaryDirectory
from unittest import TestCase
from unittest.mock import patch

import auth
import mods
import profiles as p
from install import allowed

META = {
    "assetIndex": {"id": "5"},
    "arguments": {
        "game": [
            "--username",
            "${auth_player_name}",
            "--accessToken",
            "${auth_access_token}",
            {
                "rules": [{"action": "allow", "features": {"is_demo_user": True}}],
                "value": "--demo",
            },
            {
                "rules": [
                    {"action": "allow", "features": {"has_custom_resolution": True}}
                ],
                "value": ["--height", "${resolution_height}"],
            },
        ]
    },
}


class ProfileTests(TestCase):
    def setUp(self):
        self.home = Path(self.enterContext(TemporaryDirectory()))
        self.enterContext(patch.object(mods, "ROOT", self.home))
        self.enterContext(patch.object(p, "CHOICE", self.home / "selected.json"))
        self.user = auth.Account(
            "example", "a" * 32, "", time.monotonic() + 600, "private-value"
        )
        self.settings = p.preset("1.20.1", "max")

    def test_isolation(self):
        p.select("1.20.1", "fabric", {"height": 720, "pad": 1})
        self.assertEqual(p.select("1.20.1", "vanilla")["pad"], 0)
        self.assertEqual(p.select("1.21.1", "fabric")["height"], 480)
        self.assertEqual(p.select("1.20.1", "fabric")["height"], 720)
        self.assertEqual(p.read(p.CHOICE), ["1.20.1", "fabric"])

    def test_limits_and_defaults(self):
        values = p.sanitize(
            "1.21.1", {"heap": 65535, "height": -1, "distance": None, "command": "no"}
        )
        self.assertEqual(
            (values["heap"], values["height"], values["distance"]), (4096, 360, 4)
        )
        self.assertNotIn("command", values)
        self.assertFalse(p.preset("1.20.1", "eco")["fast"])

    def test_options_preserve_language_and_keys(self):
        opts = self.home / "options.txt"
        opts.write_text("lang:de_de\nkey_key.jump:key.keyboard.space\nmaxFps:30\n")
        p.options(self.home, self.settings)
        p.options(self.home, self.settings)
        lines = opts.read_text().splitlines()
        self.assertIn("lang:de_de", lines)
        self.assertIn("key_key.jump:key.keyboard.space", lines)
        self.assertEqual([s for s in lines if s.startswith("maxFps:")], ["maxFps:260"])

    def test_auth_required_before_download(self):
        with patch.object(p, "prepare") as prepare, self.assertRaises(ValueError):
            p.launch(None, "1.20.1", "fabric", self.settings, print)
        prepare.assert_not_called()

    def test_rules(self):
        args = p.game_args(self.user, "1.20.1", self.home, META)
        self.assertNotIn("--demo", args)
        self.assertIn("--height", args)
        self.assertIn("example", args)
        self.assertFalse(allowed([{"action": "allow", "os": {"name": "windows"}}]))
        self.assertFalse(
            allowed(
                [{"action": "allow"}, {"action": "disallow", "os": {"name": "linux"}}]
            )
        )
        self.assertTrue(allowed([{"action": "allow", "os": {"arch": "aarch64"}}]))

    def test_java_quoting(self):
        self.assertEqual(p.quote('a "b"'), '"a \\"b\\""')
        for s in ("bad\nline", "bad\rline", "a\0b"):
            with self.assertRaises(ValueError):
                p.quote(s)

    def test_launch_uses_anonymous_file(self):
        def process(cmd, folder, settings, fds):
            self.assertNotIn("private-value", str(cmd))
            self.assertEqual(cmd, ["java", f"@/proc/self/fd/{fds[0]}"])
            data = os.read(fds[0], 10240).decode()
            self.assertIn("private-value", data)
            self.assertIn(str(folder / "natives"), data)
            self.assertIn("MaxGCPauseMillis=32", data)

        def anonymous_file(name):
            return os.dup(
                self.enterContext((self.home / "memory").open("w+b")).fileno()
            )

        self.enterContext(
            patch.object(p, "memory", return_value={"MemAvailable": 3000})
        )
        self.enterContext(
            patch.object(p, "prepare", return_value=("java", META, "Main", ["a.jar"]))
        )
        self.enterContext(patch.object(p, "process", side_effect=process))
        if not hasattr(os, "memfd_create"):
            self.enterContext(
                patch.object(os, "memfd_create", anonymous_file, create=True)
            )
        p.launch(self.user, "1.20.1", "vanilla", self.settings, lambda *args: None)
        p.process.assert_called_once()
