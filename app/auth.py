"""Public client authentication. The launcher never accepts a password."""
from dataclasses import dataclass, field
import json
import re
import time
from urllib.error import HTTPError

from storage import api, cancel, check

CLIENT_ID = "26bfd614-f72d-4cab-aa8f-fca39d534614"
LOGIN = "https://login.microsoftonline.com/consumers/oauth2/v2.0/"
MC = "https://api.minecraftservices.com/"


@dataclass(frozen=True)
class Account:
    name: str
    uuid: str
    xuid: str
    expires: float
    token: str = field(repr=False)

    def valid(self):
        return self.expires > time.monotonic() + 60 and bool(self.token)


def device_code():
    return api(LOGIN+"devicecode", {"client_id": CLIENT_ID, "scope": "XboxLive.signin"}, form=True)


def poll(code):
    interval = int(code.get("interval", 5))
    until = time.monotonic()+code["expires_in"]
    while time.monotonic() < until:
        cancel.wait(interval)
        check()
        try:
            return api(LOGIN+"token", {
                "grant_type": "urn:ietf:params:oauth:grant-type:device_code",
                "client_id": CLIENT_ID, "device_code": code["device_code"]
            }, form=True)["access_token"]
        except HTTPError as exc:
            body = json.load(exc)
            if body.get("error") == "slow_down":
                interval += 5
            elif body.get("error") != "authorization_pending":
                raise ValueError("Microsoft не подтвердил вход. Получите новый код.") from None
    raise ValueError("Срок действия кода истёк")


def minecraft(ms_token):
    xbox = api("https://user.auth.xboxlive.com/user/authenticate", {
        "Properties": {"AuthMethod": "RPS", "SiteName": "user.auth.xboxlive.com",
                       "RpsTicket": "d="+ms_token},
        "RelyingParty": "http://auth.xboxlive.com", "TokenType": "JWT"})
    try:
        xsts = api("https://xsts.auth.xboxlive.com/xsts/authorize", {
            "Properties": {"SandboxId": "RETAIL", "UserTokens": [xbox["Token"]]},
            "RelyingParty": "rp://api.minecraftservices.com/", "TokenType": "JWT"})
    except HTTPError as exc:
        if exc.code == 401:
            raise ValueError("Xbox Live отклонил вход. Проверьте профиль Xbox и семейные разрешения.") from None
        raise
    claims = xsts["DisplayClaims"]["xui"][0]
    try:
        session = api(MC+"authentication/login_with_xbox", {
            "identityToken": "XBL3.0 x="+claims["uhs"]+";"+xsts["Token"]})
    except HTTPError as exc:
        if exc.code == 403:
            raise ValueError("Minecraft Services отказал в доступе (403). Проверьте допуск приложения Mojang.") from None
        raise
    token = session["access_token"]
    headers = {"Authorization": "Bearer "+token}
    ownership = api(MC+"entitlements/mcstore", headers=headers)
    if not any(item.get("name") in {"game_minecraft", "product_minecraft"}
               for item in ownership.get("items", [])):
        raise ValueError("Для этой учётной записи не подтверждена Minecraft Java Edition.")
    profile = api(MC+"minecraft/profile", headers=headers)
    if not re.fullmatch(r"[a-fA-F0-9]{32}", profile.get("id","")) or not profile.get("name"):
        raise ValueError("Игровой профиль не найден")
    return Account(profile["name"], profile["id"], str(claims.get("xid","")),
                   time.monotonic()+int(session["expires_in"]), token)
