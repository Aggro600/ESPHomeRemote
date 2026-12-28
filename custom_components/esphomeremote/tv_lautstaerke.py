"""Lautstaerke-Leiste auf dem Fernseher (2026-12-27, Streamer-App ab 1.32).

Nutzer: "auf meinem Fernseher anzeigen, welche Lautstaerke ich gerade einstelle ... mit so einer Leiste, angelehnt an
das 3D-Drucker-Popup" und dann "alles im Konfigurator einstellbar von a bis z, auch die Position".

Je Fernseher (Konfigurator › Funktionen › Fernseher-Karte, cfg["lautstaerke"]): eine Lautstaerke-Quelle (number,
input_number oder media_player), optional ein Stumm-Geraet und eine Bedingung ("nur wenn ... an"), dazu Aussehen und
Lage. Aendert sich die Quelle, schickt die Integration den neuen und den vorherigen Wert an die Streamer-App.

Weg: HTTP direkt an die App (Port 8766, Lautstaerke.java) - ~5 ms. Ein ADB-Broadcast ueber die Android-TV-Integration
braucht je Befehl ~1,6 s, damit ruckelte die Leiste beim Gedrueckthalten. Den Schluessel fuer den HTTP-Weg erzeugt die
Integration je Streamer und traegt ihn einmal per ADB ein (settings put global esphomeremote_osd_schluessel); bei 403
(z. B. nach einer Neuinstallation der App) noch einmal.
"""

from __future__ import annotations

import asyncio
import logging
import re
import secrets
from urllib.parse import urlencode

import aiohttp

from homeassistant.core import HomeAssistant, callback
from homeassistant.helpers.aiohttp_client import async_get_clientsession
from homeassistant.helpers.event import async_track_state_change_event

_LOGGER = logging.getLogger(__name__)
PORT = 8766
LAGEN = ("top-left", "top-center", "top-right", "center-left", "center", "center-right", "bottom-left", "bottom-center", "bottom-right")
AUS_ZUSTAENDE = ("off", "standby", "unavailable", "unknown", "false", "0", "")
STANDARD = {
    "an": False,
    "quelle": "",        # number.* / input_number.* / media_player.*
    "stumm": "",         # media_player.* mit is_volume_muted (leer: die Quelle, wenn sie ein media_player ist)
    "nur_wenn": "",      # Entitaet, die an sein muss (z. B. der Fernseher) - leer = immer
    "name": "Lautsprecher",
    "anzeige": "prozent",   # prozent | wert (Rohwert der Quelle, z. B. 0-43)
    "sekunden": 3.0,
    "lage": "top-center",
    "ausrichtung": "horizontal",   # horizontal | vertikal (2026-12-28, App 1.34: senkrecht, fuellt von unten nach oben)
    "rx": 0.0, "ry": 4.5,    # Abstand zum Rand in % des Bildschirms
    "breite": 36.0,          # % der Bildschirmbreite
    "skala": 100.0,          # % Groesse von Schrift/Leiste/Feld
    "deck": 84.0,            # % Deckkraft des Glas-Felds
    "rund": 15.0,            # Eckenradius (dp)
    "rahmen": True,
    "farbe": "#60A5FA", "farbe_leiser": "#F87171", "farbe_lauter": "#4ADE80", "farbe_text": "#FFFFFF",
    "effekt": True, "stehen": 600, "nachlauf": 480,
    "titel": True, "symbol": True, "vonnach": True, "differenz": True, "zaehlen": True, "faerben": True, "marke": True, "striche": True,
}
ZAHLEN = {"sekunden": (0.5, 30), "rx": (0, 45), "ry": (0, 45), "breite": (12, 95), "skala": (40, 250), "deck": (0, 100),
          "rund": (0, 40), "stehen": (0, 5000), "nachlauf": (50, 5000)}
SCHALTER = ("an", "rahmen", "effekt", "titel", "symbol", "vonnach", "differenz", "zaehlen", "faerben", "marke", "striche")
FARBEN = ("farbe", "farbe_leiser", "farbe_lauter", "farbe_text")


def normal(lt: dict | None) -> dict:
    """Vollstaendige, gepruefte Einstellungen (fehlende = Standard)."""
    lt = lt if isinstance(lt, dict) else {}
    return {**STANDARD, **{k: v for k, v in lt.items() if k in STANDARD}}


def setzen(alt: dict | None, neu: dict) -> dict:
    """Teil-Aenderung aus dem Konfigurator/der Sicherung uebernehmen."""
    lt = normal(alt)
    for k, v in (neu or {}).items():
        if k in SCHALTER:
            lt[k] = bool(v)
        elif k in ZAHLEN:
            try:
                lo, hi = ZAHLEN[k]
                lt[k] = max(lo, min(hi, float(v)))
                if k in ("stehen", "nachlauf"):
                    lt[k] = int(lt[k])
            except (TypeError, ValueError):
                pass
        elif k in FARBEN:
            if re.fullmatch(r"#[0-9A-Fa-f]{6}", str(v or "")):
                lt[k] = str(v).upper()
        elif k == "lage" and v in LAGEN:
            lt[k] = v
        elif k == "ausrichtung" and v in ("horizontal", "vertikal"):
            lt[k] = v
        elif k == "anzeige" and v in ("prozent", "wert"):
            lt[k] = v
        elif k in ("quelle", "stumm", "nur_wenn"):
            v = str(v or "").strip()
            if not v or re.fullmatch(r"[a-z_]+\.[a-z0-9_]{1,120}", v):
                lt[k] = v
        elif k == "name":
            lt[k] = str(v or "").strip()[:30]
    return lt


class TvLautstaerke:
    def __init__(self, hass: HomeAssistant, fkt) -> None:
        self.hass, self.fkt = hass, fkt
        self._abos: list = []
        self._sperre: dict[str, asyncio.Lock] = {}
        self._gewarnt: set[str] = set()

    # ------------------------------------------------------------------ Beobachten
    @callback
    def abonnieren(self) -> None:
        for a in self._abos:
            a()
        self._abos = []
        for tid, k in self.fkt._tvs():
            lt = normal(k.get("lautstaerke"))
            if not lt["an"] or not lt["quelle"]:
                continue
            ids = [lt["quelle"]] + ([lt["stumm"]] if lt["stumm"] and lt["stumm"] != lt["quelle"] else [])
            self._abos.append(async_track_state_change_event(self.hass, ids, callback(lambda ev, tid=tid: self._geaendert(tid, ev))))

    @callback
    def stoppen(self) -> None:
        for a in self._abos:
            a()
        self._abos = []

    def _wert(self, lt: dict, st) -> tuple[float, float, float] | None:
        """(wert, min, max) einer Quelle, None wenn nicht lesbar."""
        if st is None or st.state in ("unavailable", "unknown"):
            return None
        if st.entity_id.startswith("media_player."):
            v = st.attributes.get("volume_level")
            if v is None:
                return None
            return float(v) * 100, 0.0, 100.0
        try:
            v = float(st.state)
        except (TypeError, ValueError):
            return None
        lo, hi = float(st.attributes.get("min", 0) or 0), float(st.attributes.get("max", 100) or 100)
        return v, lo, (hi if hi > lo else lo + 1)

    def _stumm(self, lt: dict, quelle_st, stumm_st=None) -> bool:
        e = lt["stumm"] or (lt["quelle"] if lt["quelle"].startswith("media_player.") else "")
        st = stumm_st if stumm_st is not None and stumm_st.entity_id == e else self.hass.states.get(e) if e else None
        return bool(st and st.attributes.get("is_volume_muted"))

    @callback
    def _geaendert(self, tid: str, ev) -> None:
        t = self.fkt._tv(tid) if tid else self.fkt._tvs()[0]
        if not t:
            return
        lt = normal(t[1].get("lautstaerke"))
        alt, neu = ev.data.get("old_state"), ev.data.get("new_state")
        if neu is None or alt is None:
            return
        if lt["nur_wenn"]:
            b = self.hass.states.get(lt["nur_wenn"])
            if b is None or str(b.state).lower() in AUS_ZUSTAENDE:
                return
        q = self.hass.states.get(lt["quelle"])
        jetzt = self._wert(lt, q)
        if jetzt is None:
            return
        von = None
        if neu.entity_id == lt["quelle"]:
            vorher = self._wert(lt, alt)
            if vorher is None:
                return   # kam gerade erst wieder (z. B. Neustart des Geraets) - nichts anzeigen
            if abs(vorher[0] - jetzt[0]) > 1e-6:
                von = vorher[0]
            elif bool(alt.attributes.get("is_volume_muted")) == bool(neu.attributes.get("is_volume_muted")):
                return   # nur ein anderes Attribut
        elif bool(alt.attributes.get("is_volume_muted")) == bool(neu.attributes.get("is_volume_muted")):
            return
        self.hass.async_create_task(self.zeigen(tid, t[1], jetzt, von, self._stumm(lt, q, neu)))

    # ------------------------------------------------------------------ Senden
    def _werte(self, lt: dict, wert: tuple[float, float, float], von: float | None, stumm: bool) -> dict:
        v, lo, hi = wert
        if lt["anzeige"] == "prozent":
            p = lambda x: round((x - lo) / (hi - lo) * 100)   # Prozent ganzzahlig
            d = {"wert": p(v), "min": 0, "max": 100, "einheit": "%"}
            if von is not None:
                d["von"] = p(von)
        else:
            d = {"wert": round(v, 1), "min": lo, "max": hi, "einheit": ""}
            if von is not None:
                d["von"] = round(von, 1)
        d.update({"stumm": int(stumm), "name": lt["name"] if lt["titel"] else "", "ms": int(lt["sekunden"] * 1000),
                  "lage": lt["lage"], "ausrichtung": lt["ausrichtung"], "rx": lt["rx"], "ry": lt["ry"], "breite": lt["breite"], "skala": lt["skala"],
                  "deck": lt["deck"], "rund": lt["rund"], "stehen": lt["stehen"], "nachlauf": lt["nachlauf"]})
        for k in FARBEN:
            d[k] = lt[k]
        for k in SCHALTER[1:]:
            d[k] = int(bool(lt[k]))
        return d

    def _host(self, st) -> str:
        """IP des Streamers aus dem Eintrag seiner Android-TV-Entitaet (Android Debug Bridge)."""
        from homeassistant.helpers import entity_registry as er
        e = er.async_get(self.hass).async_get(st.cfg.get("adb") or "")
        ce = self.hass.config_entries.async_get_entry(e.config_entry_id) if e and e.config_entry_id else None
        return str((ce.data.get("host") if ce else "") or "")

    def _schluessel(self, sid: str, neu: bool = False) -> tuple[str, bool]:
        alle = self.fkt.kd.data.setdefault("osd_schluessel", {})
        if neu or not alle.get(sid):
            alle[sid] = secrets.token_hex(12)
            self.hass.async_create_task(self.fkt.kd.store.async_save(self.fkt.kd.data))
            return alle[sid], True
        return alle[sid], False

    async def _eintragen(self, st, sch: str) -> None:
        await st.adb(f"settings put global esphomeremote_osd_schluessel {sch}")

    async def zeigen(self, tid: str, k: dict, wert: tuple[float, float, float], von: float | None, stumm: bool,
                     extra: dict | None = None) -> str:
        """Leiste auf dem Fernseher zeigen. Rueckgabe: "" = gut, sonst Fehlertext."""
        lt = normal(k.get("lautstaerke"))
        st = self.fkt._app_streamer(k)
        if st is None:
            return "kein Streamer mit der App"
        sid = str(st.cfg.get("id") or tid or "erster")
        host = self._host(st)
        if not host:
            return "IP des Streamers unbekannt (Android-TV-Eintrag)"
        sperre = self._sperre.setdefault(sid, asyncio.Lock())
        async with sperre:
            sch, frisch = self._schluessel(sid)
            if frisch:
                try:
                    await self._eintragen(st, sch)
                except Exception as err:  # noqa: BLE001
                    return f"Schlüssel nicht eingetragen: {err}"
            d = self._werte(lt, wert, von, stumm)
            d.update(extra or {})
            sess = async_get_clientsession(self.hass)
            for versuch in (1, 2):
                url = f"http://{host}:{PORT}/lautstaerke?" + urlencode({"s": sch, **d})
                try:
                    async with sess.get(url, timeout=aiohttp.ClientTimeout(total=2.5)) as r:
                        if r.status == 204:
                            self._gewarnt.discard(sid)
                            return ""
                        if r.status == 403 and versuch == 1:
                            await self._eintragen(st, sch)   # App neu installiert oder Einstellung geloescht
                            continue
                        return f"Antwort {r.status}"
                except (aiohttp.ClientError, asyncio.TimeoutError, OSError) as err:
                    if sid not in self._gewarnt:
                        self._gewarnt.add(sid)
                        _LOGGER.warning("Lautstärke-Leiste: Streamer %s (%s) nicht erreichbar – Streamer-App ab 1.32 nötig (%s)",
                                        st.cfg.get("name") or sid, host, err)
                    return "Streamer nicht erreichbar (App ab 1.32 nötig?)"
        return "unbekannt"

    async def test(self, tid: str, k: dict, wert: float, von: float | None, stumm: bool = False) -> str:
        """Probe aus dem Konfigurator / Aktion tv_volume: Werte in Prozent."""
        lt = normal(k.get("lautstaerke"))
        q = self.hass.states.get(lt["quelle"]) if lt["quelle"] else None
        w = self._wert(lt, q) if q is not None else None
        lo, hi = (w[1], w[2]) if w else (0.0, 100.0)
        um = lambda p: lo + (hi - lo) * max(0.0, min(100.0, float(p))) / 100
        return await self.zeigen(tid, k, (um(wert), lo, hi), um(von) if von is not None else None, stumm)
