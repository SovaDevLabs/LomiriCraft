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

    def test_device_bundle_is_pinned(self):
        def version(url):
            for pid, (_, vid) in mods.BOOST.items():
                if url == mods.MODRINTH + "version/" + vid:
                    return {**record(pid), "id": vid}
            self.fail(url)

        with patch.object(mods, "api", side_effect=version) as api:
            plan = mods.resolve("1.20.1")
            self.assertEqual(api.call_count, 3)
            for pid, (name, vid) in mods.BOOST.items():
                self.assertIn(name, mods.title(plan[pid]))
                self.assertEqual(plan[pid]["version"], vid)
            with self.assertRaises(ValueError):
                mods.resolve("1.21.1")

    def test_reject_wrong_version_and_origin(self):
        with patch.object(mods, "api", return_value=record("AANobbMI")):
            with self.assertRaises(ValueError):
                mods.resolve("1.20.1")
        item = record("a")
        item["files"][0]["url"] = "https://cdn.modrinth.com.example.org/x.jar"
        with patch.object(mods, "api", return_value=[item]):
            with self.assertRaises(ValueError):
                mods.resolve("1.20.1", "a")
