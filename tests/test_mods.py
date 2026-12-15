from unittest import TestCase
from unittest.mock import patch
import mods


def record(pid, deps=()):
    return {
        "project_id": pid,
        "id": "v" + pid,
        "name": pid,
        "version_type": "release",
        "loaders": ["fabric"],
        "game_versions": ["1.20.1"],
        "files": [
            {
                "primary": True,
                "filename": "x.jar",
                "hashes": {"sha512": "a" * 128},
                "size": 3,
                "url": "https://cdn.modrinth.com/x.jar",
            }
        ],
        "dependencies": [
            {"project_id": d, "dependency_type": "required"} for d in deps
        ],
    }


class ModTests(TestCase):
    def test_graph(self):
        with patch.object(
            mods,
            "api",
            side_effect=[
                [record("a", ["b", "c"])],
                [record("b", ["c"])],
                [record("c")],
            ],
        ):
            data = mods.resolve("1.20.1", "a")
            self.assertEqual(len(data), 3)
            mods.validate(data)
            data["c"]["enabled"] = False
            with self.assertRaises(ValueError):
                mods.validate(data)

    def test_bad_path(self):
        with self.assertRaises(ValueError):
            mods.modpath("1.20.1", {"file": "../x.jar"})
        with self.assertRaises(ValueError):
            mods.instance("../outside")

    def test_filter(self):
        for key, value in [("loaders", ["forge"]), ("game_versions", ["1.19.4"])]:
            with patch.object(mods, "api", return_value=[{**record("a"), key: value}]):
                with self.assertRaises(ValueError):
                    mods.resolve("1.20.1", "a")
