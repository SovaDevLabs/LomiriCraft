import unittest
from unittest.mock import patch
import auth


class AuthTests(unittest.TestCase):
    def responses(self, items):
        return [{"Token": "xbox"}, {"Token": "xsts", "DisplayClaims": {"xui": [{"uhs": "user"}]}},
                {"access_token": "private-value", "expires_in": 600},
                {"items": items}, {"id": "a"*32, "name": "example"}]

    def test_entitlement_required(self):
        for items in ([], [{"name": "other"}]):
            with patch.object(auth, "api", side_effect=self.responses(items)) as api:
                with self.assertRaises(ValueError):
                    auth.minecraft("test")
                self.assertEqual(api.call_count, 4)

    def test_profile_and_token(self):
        with patch.object(auth, "api", side_effect=self.responses([{"name":"game_minecraft"}])):
            user = auth.minecraft("test")
            self.assertTrue(user.valid())
            self.assertNotIn("private-value", repr(user))
