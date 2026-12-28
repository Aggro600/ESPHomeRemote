"""Funktionen fuer das ganze Zuhause (2026-11-01, Nutzer: "nichts massgeschneidert, alles im Konfigurator").

Vorher persoenliche Pakete (packages/esphomeremote_tv_eingang.yaml, _kamera_tv, _streamer, _smarttube, _dock_wache)
mit festen Entitaeten, IPs und Skripten. Jetzt hier, eingestellt im Konfigurator (Seite "Funktionen"), gespeichert in
kd.data["funktionen"]:

  tv_eingang   Sensor sensor.esphomeremote_tv_input: der Eingang, den der Fernseher gerade zeigt (Name wie in seiner
               Quellenliste, z. B. "HDMI 3 (eARC/ARC)"), oder "off" (bis 2026-11-03 sensor.esphomeremote_tv_eingang mit "aus"). Popups vergleichen damit direkt ("ist nicht
               HDMI 3 ..."). Optional ein CEC-Sensor des Streamers ("true" = aktive Quelle): dann gilt der Eingang des
               Streamers ("streamer"), auch wenn der Fernseher die Quelle nicht verlaesslich meldet. Attribut
               "streamer": zeigt gerade den Streamer. (Bis 2026-11-01: Werte streamer/anders/aus - Nutzer: "anders"
               versteht keiner, es soll der echte Eingang dastehen.)
  kamera_tv    Kamera als Bild-im-Bild auf dem Fernseher. Weg "app" (Standard seit 2026-11-01): Overlay unserer
               Streamer-App (tv_camera.py, per ADB gesteuert, WebRTC/HLS/Standbild, YouTube & Co. laufen weiter).
               Weg "hatv": App "HA TV Dashboard" (Benachrichtigung), Video ueber go2rtc (WebRTC) oder HLS. Dienst esphomeremote.camera_tv {camera: camera.x | last | off},
               Groesse esphomeremote.camera_size {size: small|medium|large|almost_full|next}, Ecke camera_position.
               Zustand: binary_sensor.esphomeremote_camera_tv (on/off, Attribut camera), sensor.esphomeremote_camera_size.
               Bis 2026-11-03 deutsch (kamera/letzte/aus, groesse/Klein/naechste, Entitaeten ..._kamera_tv/_kamera_groesse);
               die alten Feldnamen und Werte gehen weiter (aliases.py). Gespeichert und an die App geht weiter das deutsche
               Wort der Groesse (GROESSEN), die App kennt nur das.
  neustart     Geraete per ADB neu starten: Dienst esphomeremote.restart {device: Name}. Mit Android-TV-
               Entitaet ueber androidtv.adb_command, sonst direkt per IP mit dem ADB-Schluessel von HA.
  version_licht  Lampe, die dreimal blinkt, wenn eine Remote neue Firmware meldet (Ereignis esphome.remote_neue_version).
  dock_wache   Meldung in HA, wenn ein Dock nicht erreichbar ist oder sein Speicher knapp wird.
"""
from __future__ import annotations
from .aliases import schema_with_aliases
from .i18n import t as _t
from .zustaende import holen as zustaende

import asyncio
import logging
import re
import time
from datetime import timedelta

from .dock_entitaeten import dock_entitaet
from homeassistant.core import HomeAssistant, callback
from homeassistant.helpers.event import async_track_state_change_event, async_track_time_interval

_LOGGER = logging.getLogger(__name__)
DOMAIN = "esphomeremote"
GROESSEN = {"Klein": 320, "Mittel": 480, "Groß": 720, "Fast Vollbild": 1800}
GROESSE_ID = {"small": "Klein", "medium": "Mittel", "large": "Groß", "almost_full": "Fast Vollbild"}
POSITIONEN = ("top-right", "top-left", "bottom-right", "bottom-left", "center")
TITEL_LAGEN = ("top-right", "top-center", "top-left", "bottom-left", "bottom-center", "bottom-right")
STANDARD = {
    "tv_eingang": {"tv": "", "streamer": "", "cec": "", "erkennung": ""},   # erkennung: nur noch fuer die Umstellung
    "kamera_tv": {"weg": "app", "streamer": "", "sekunden": 0, "titel": True, "titel_lage": "top-right", "schliessen": True, "merken": True, "name": "", "quelle": "voll",
                  "notify": "", "go2rtc": "", "position": "top-right", "groesse": "Mittel", "kameras": {},
                  "lautstaerke": {}},   # Lautstaerke-Leiste (2026-12-27, tv_lautstaerke.py)
    # weitere Fernseher (2026-11-05, Nutzer: "mehrere Geraete anlegen, Google Streamer, Magenta Stick ... den Namen
    # frei vergeben ... beide installieren und deinstallieren ... und die Kameras auswaehlen"). Gleicher Aufbau wie
    # kamera_tv plus "id"; kamera_tv bleibt der erste Fernseher (Entitaeten ohne Endung, Dienste ohne "tv").
    "kamera_tvs": [],
    # Aktuelles Kamera-Ziel (2026-11-19, Nutzer: Remote soll zwischen TV und Tablet waehlen koennen): Kennung des
    # Fernsehers ("" = erster). Dienste mit tv: "target" nehmen dieses Ziel, camera_target schaltet es um.
    "kamera_ziel": "",
    "neustart": [],
    "version_licht": "",
    "dock_wache": True,
    "dock_block_kb": 6,
}
E_EINGANG = "sensor.esphomeremote_tv_input"
E_KAMERA = "binary_sensor.esphomeremote_camera_tv"
E_GROESSE = "sensor.esphomeremote_camera_size"
E_ZIEL = "sensor.esphomeremote_camera_target"
E_ZIEL_GROESSE = "sensor.esphomeremote_camera_target_size"
E_POSITION = "sensor.esphomeremote_camera_position"   # 2026-11-22: Position je TV (für Dashboard-Anzeige), Attribut position
POSITION_NAME = {"top-left": "Oben links", "top-right": "Oben rechts", "bottom-left": "Unten links", "bottom-right": "Unten rechts",
                 "center": "Mitte"}
ZIEL_WORTE = ("target", "ziel", "auswahl")
E_ALT = ("binary_sensor.esphomeremote_kamera_tv", "sensor.esphomeremote_kamera_groesse", "sensor.esphomeremote_tv_eingang")   # bis 2026-11-03


class Funktionen:
    def __init__(self, hass: HomeAssistant, kd) -> None:
        self.hass, self.kd = hass, kd
        self._abos: list = []
        self._st: dict[str, dict] = {}   # je Fernseher (id, "" = erster): letzte Kamera, sichtbar, Timer
        self._gesetzt: set[str] = set()  # Kamera-Entitaeten, die gerade gesetzt sind
        self._dock_off: dict[str, float] = {}
        self._knapp: set[str] = set()
        from .tv_lautstaerke import TvLautstaerke
        self.lt = TvLautstaerke(hass, self)

    @property
    def cfg(self) -> dict:
        c = self.kd.data.setdefault("funktionen", {})
        for k, v in STANDARD.items():
            if isinstance(v, dict):
                c.setdefault(k, {})
                for k2, v2 in v.items():
                    c[k].setdefault(k2, v2 if not isinstance(v2, (dict, list)) else type(v2)())
            else:
                c.setdefault(k, v if not isinstance(v, list) else [])
        return c

    # ------------------------------------------------------------------ Start / Einstellungen
    async def starten(self) -> None:
        h = self.hass
        for name, f in (("camera_tv", self._dienst_kamera), ("camera_size", self._dienst_groesse),
                        ("camera_position", self._dienst_position), ("camera_target", self._dienst_ziel),
                        ("restart", self._dienst_neustart), ("tv_notice", self._dienst_hinweis), ("tv_volume", self._dienst_lautstaerke)):
            h.services.async_register(DOMAIN, name, f, schema=schema_with_aliases(name))
        for e in E_ALT:
            h.states.async_remove(e)
        self._neustart_umstellen()
        h.bus.async_listen("esphome.remote_neue_version", self._neue_version)
        self._abos.append(async_track_time_interval(h, self._dock_pruefen, timedelta(seconds=15)))
        self.abonnieren()

    @callback
    def abonnieren(self) -> None:
        """Nach jeder Aenderung der Einstellungen: Quellen des TV-Eingangs neu beobachten, Zustaende neu setzen."""
        for a in self._abos[1:]:
            a()
        self._abos = self._abos[:1]
        t = self.cfg["tv_eingang"]
        ids = [x for x in (t["tv"], t["cec"]) if x]
        if ids:
            self._abos.append(async_track_state_change_event(self.hass, ids, self._quelle_geaendert))
        self._eingang_setzen()
        self._kamera_zustand()
        self.lt.abonnieren()

    async def setzen(self, neu: dict) -> dict:
        c = self.cfg
        if isinstance(neu.get("tv_eingang"), dict):
            for k in ("tv", "streamer", "cec"):
                if k in neu["tv_eingang"]:
                    c["tv_eingang"][k] = str(neu["tv_eingang"][k] or "")[:120]
        if isinstance(neu.get("kamera_tv"), dict):
            k2 = neu["kamera_tv"]
            ziel = self._tv_cfg(str(k2.get("tv") or ""))   # "tv": welcher Fernseher (leer = erster)
            if ziel is not None:
                self._kamera_setzen(ziel, k2)
        # Sicherung (2026-12-27): weitere Fernseher mit allen Einstellungen zurueckholen
        if isinstance(neu.get("kamera_tvs"), list):
            for t2 in neu["kamera_tvs"]:
                if not isinstance(t2, dict) or not t2.get("id"):
                    continue
                ziel = next((t for t in c["kamera_tvs"] if t["id"] == t2["id"]), None)
                if ziel is None:
                    ziel = {**{k: (v if not isinstance(v, (dict, list)) else type(v)()) for k, v in STANDARD["kamera_tv"].items()},
                            "id": str(t2["id"])[:24], "name": str(t2.get("name") or t2["id"])[:40]}
                    c["kamera_tvs"].append(ziel)
                self._kamera_setzen(ziel, t2)
        if neu.get("kamera_tv_neu"):   # weiterer Fernseher, Name frei
            name = str(neu["kamera_tv_neu"]).strip()[:40] or "Fernseher"
            from homeassistant.util import slugify
            basis = (slugify(name) or "tv")[:20]
            ids = {"", *(t["id"] for t in c["kamera_tvs"])}
            tid, n = basis, 2
            while tid in ids or tid == "tv":
                tid, n = f"{basis}_{n}", n + 1
            c["kamera_tvs"].append({**{k: (v if not isinstance(v, (dict, list)) else type(v)()) for k, v in STANDARD["kamera_tv"].items()},
                                    "id": tid, "name": name})
        if neu.get("kamera_tv_weg"):
            weg = str(neu["kamera_tv_weg"])
            c["kamera_tvs"] = [t for t in c["kamera_tvs"] if t["id"] != weg]
            self._st.pop(weg, None)
        if isinstance(neu.get("neustart"), list):
            c["neustart"] = [{"name": str(x.get("name") or "")[:30], "entity": str(x.get("entity") or "")[:120],
                              "ip": str(x.get("ip") or "").strip()[:60]} for x in neu["neustart"] if isinstance(x, dict) and x.get("name")][:8]
        if "version_licht" in neu:
            c["version_licht"] = str(neu["version_licht"] or "")
        if "dock_wache" in neu:
            c["dock_wache"] = bool(neu["dock_wache"])
        if "dock_block_kb" in neu:
            c["dock_block_kb"] = max(1, min(40, int(neu["dock_block_kb"])))
        await self.kd.store.async_save(self.kd.data)
        self.abonnieren()
        return self.stand()

    def stand(self) -> dict:
        from .tv_lautstaerke import normal as lt_normal
        st = self.hass.states
        liste = lambda dom: sorted(({"id": s.entity_id, "name": s.attributes.get("friendly_name") or s.entity_id}
                                    for s in st.async_all(dom)), key=lambda x: x["name"].lower())
        notify = sorted(s for s in self.hass.services.async_services().get("notify", {}) if s.startswith("mobile_app_"))
        return {"cfg": self.cfg, "media": liste("media_player"), "kameras": liste("camera"), "lichter": liste("light"),
                "sensoren": [x for x in liste("sensor") + liste("binary_sensor")], "notify": [f"notify.{s}" for s in notify],
                "eingang": (st.get(E_EINGANG).state if st.get(E_EINGANG) else None),
                "tv_quelle": self._tv_text(),
                "streamer": [{"id": s["id"], "name": s["name"], "typ": s.get("typ") or "google"}
                             for s in (self.kd.data.get("streamer") or []) if s.get("adb")],
                "tv_entitaeten": {tid: {"kamera": self._e(E_KAMERA, tid), "groesse": self._e(E_GROESSE, tid)} for tid, _ in self._tvs()},
                # Lautstaerke-Leiste (2026-12-27): vollstaendige Einstellungen je TV + moegliche Quellen
                "lautstaerke": {tid: lt_normal(k.get("lautstaerke")) for tid, k in self._tvs()},
                "lt_quellen": sorted(({"id": s.entity_id, "name": s.attributes.get("friendly_name") or s.entity_id}
                                      for s in st.async_all(("number", "input_number", "media_player"))
                                      if not s.entity_id.startswith("media_player.") or "volume_level" in s.attributes
                                      or s.state in ("off", "unavailable")), key=lambda x: x["name"].lower())}

    # ------------------------------------------------------------------ TV-Eingang
    def _tv_text(self) -> str:
        e = self.cfg["tv_eingang"]["tv"]
        s = self.hass.states.get(e) if e else None
        if s is None:
            return ""
        a = s.attributes
        return " · ".join(str(x) for x in (a.get("source"), a.get("media_content_id"), a.get("app_name")) if x)

    @callback
    def _quelle_geaendert(self, _ev) -> None:
        self._eingang_setzen()

    @callback
    def _eingang_setzen(self) -> None:
        t = self.cfg["tv_eingang"]
        if not t["tv"]:
            zustaende(self.hass).aus(E_EINGANG)
            return
        s = self.hass.states.get(t["tv"])
        liste = [str(x) for x in (s.attributes.get("source_list") or [])] if s is not None else []
        if s is not None and not t["streamer"] and t.get("erkennung"):
            # Umstellung der alten Erkennung ("port=3"): passt die aktuelle Quelle dazu, ist sie der Streamer-Eingang
            text = (str(s.attributes.get("source") or "") + " " + str(s.attributes.get("media_content_id") or "")).lower()
            erk = [x.strip().lower() for x in re.split(r"[,;]", t["erkennung"]) if x.strip()]
            if s.attributes.get("source") and any(x in text for x in erk):
                t["streamer"] = str(s.attributes.get("source"))
                t["erkennung"] = ""
                self.kd.data["funktionen"] = self.cfg
                self.hass.async_create_task(self.kd.store.async_save(self.kd.data))
        if s is None or s.state in ("off", "standby", "unavailable", "unknown"):
            wert = "off"
        else:
            cec = self.hass.states.get(t["cec"]) if t["cec"] else None
            if t["streamer"] and cec is not None and str(cec.state).lower() in ("true", "on", "1"):
                wert = t["streamer"]
            else:
                wert = str(s.attributes.get("source") or "") or "unbekannt"
        zustaende(self.hass).setzen(E_EINGANG, wert[:250], {"friendly_name": _t(self.hass, "ESPHomeRemote TV Eingang"), "icon": "mdi:video-input-hdmi",
                                                           "options": liste + ["off"], "streamer": bool(t["streamer"]) and wert == t["streamer"]})

    # ------------------------------------------------------------------ Kamera auf dem Fernseher (mehrere, 2026-11-05)
    def _tvs(self) -> list[tuple[str, dict]]:
        c = self.cfg
        return [("", c["kamera_tv"])] + [(t["id"], t) for t in c["kamera_tvs"] if t.get("id")]

    def _tv(self, wahl: str = "") -> tuple[str, dict] | None:
        """Fernseher nach Kennung oder Name (gross/klein egal); leer = der erste."""
        w = str(wahl or "").strip().lower()
        if w in ZIEL_WORTE:   # das gerade gewaehlte Kamera-Ziel (camera_target)
            return self._ziel()
        if not w:
            return self._tvs()[0]
        for tid, k in self._tvs():
            if w in (tid, str(k.get("name") or "").strip().lower()):
                return tid, k
        # 2026-12-07 (Nutzer: tv: "Streamer Wohnzimmer" ging nicht): auch Name/Kennung des Streamers annehmen
        alle = getattr(self.hass.data.get(DOMAIN + "_streamer"), "alle", {}) or {}
        for sid, st in alle.items():
            if w in (str(sid).lower(), str(st.cfg.get("name") or "").strip().lower()):
                return next(((tid, k) for tid, k in self._tvs() if k.get("weg") == "app" and k.get("streamer") == sid), None)
        return None

    def _ziel(self) -> tuple[str, dict]:
        """Aktuelles Kamera-Ziel; eingerichtet muss es sein, sonst der erste eingerichtete (sonst der erste)."""
        alle = self._tvs()
        w = str(self.cfg.get("kamera_ziel") or "")
        t = next((x for x in alle if x[0] == w), None)
        if t is not None and self._kamera_bereit(t[1]):
            return t
        return next((x for x in alle if self._kamera_bereit(x[1])), alle[0])

    async def _dienst_ziel(self, call) -> None:
        """Kamera-Ziel waehlen: Name/Kennung eines Fernsehers oder "next"/"previous" (nur eingerichtete)."""
        w = str(call.data.get("tv") or "next").strip()
        bereit = [x for x in self._tvs() if self._kamera_bereit(x[1])]
        if not bereit:
            return
        if "," in w:   # Liste "Wohnzimmer, Tablet": nur zwischen diesen weiterschalten (Hisense oben bleibt aussen vor)
            auswahl = [t for n in w.split(",") if (t := self._tv(n.strip())) is not None and self._kamera_bereit(t[1])]
            if not auswahl:
                return
            ids = [x[0] for x in auswahl]
            jetzt = self._ziel()[0]
            tid = ids[(ids.index(jetzt) + 1) % len(ids)] if jetzt in ids else ids[0]
        elif w.lower() in ("next", "previous", "naechste", "nächste", "vorherige"):
            jetzt = self._ziel()[0]
            ids = [x[0] for x in bereit]
            i = ids.index(jetzt) if jetzt in ids else 0
            tid = ids[(i + (-1 if w.lower() in ("previous", "vorherige") else 1)) % len(ids)]
        else:
            t = self._tv(w)
            if t is None:
                _LOGGER.warning("Kamera-Ziel: kein Fernseher '%s' (Konfigurator > Funktionen)", w)
                return
            tid = t[0]
        self.cfg["kamera_ziel"] = tid
        await self.kd.store.async_save(self.kd.data)
        self._kamera_zustand()

    def tv_fuer_streamer(self, sid: str) -> str | None:
        """Kennung des Fernsehers, dessen Kamera ueber diesen Streamer laeuft (Konfigurator > Funktionen)."""
        for tid, k in self._tvs():
            if str(k.get("streamer") or "") == sid:
                return tid
        # Standard "erster mit ADB" (2026-11-09): wie die Anzeige im Konfigurator (_kamera_zustand) aufloesen - vorher
        # fand "Menue-Taste halten = Kamera" so keinen Fernseher, obwohl der Konfigurator alles als eingerichtet zeigte
        for tid, k in self._tvs():
            if k.get("weg") == "app" and getattr(self._app_streamer(k), "cfg", {}).get("id", "") == sid:
                return tid
        return None

    @callback
    def kamera_vom_streamer_zu(self, sid: str) -> None:
        """Overlay am Geraet selbst geschlossen (X am Tablet, App 1.20): Zustand nachziehen, ohne etwas zu senden."""
        tid = self.tv_fuer_streamer(str(sid or ""))
        if tid is None:
            return
        z = self._zst(tid)
        if z["timer"]:
            z["timer"]()
            z["timer"] = None
        z["sichtbar"] = False
        self._kamera_zustand()

    async def kamera_lage_vom_streamer(self, sid: str, d: dict) -> None:
        """Fenster am Tablet verschoben/skaliert/doppelt getippt (App 1.31): Lage fuer das naechste Popup merken.
        Nichts zuruecksenden - das Fenster ist schon dort."""
        tid = self.tv_fuer_streamer(str(sid or ""))
        if tid is None:
            return
        t = self._tv(tid)
        if t is None:
            return
        k = t[1]
        if not k.get("merken", True):
            return
        pos, gr = str(d.get("position") or ""), str(d.get("groesse") or "")
        if pos not in POSITIONEN or gr not in GROESSEN:
            return
        k["position"], k["groesse"] = pos, gr
        try:
            b = float(d.get("breite") or 0)
        except (TypeError, ValueError):
            b = 0
        if gr != "Fast Vollbild" and 0.1 <= b <= 1:
            k["breite"] = round(b, 3)
        else:
            k.pop("breite", None)
        await self.kd.store.async_save(self.kd.data)
        self._kamera_zustand()

    def _tv_cfg(self, wahl: str) -> dict | None:
        t = self._tv(wahl)
        return t[1] if t else None

    @staticmethod
    def _e(basis: str, tid: str) -> str:
        return f"{basis}_{tid}" if tid else basis

    def _zst(self, tid: str) -> dict:
        return self._st.setdefault(tid, {"letzte": "", "sichtbar": False, "timer": None})

    @staticmethod
    def _kamera_setzen(k: dict, k2: dict) -> None:
        for f in ("notify", "go2rtc", "streamer"):
            if f in k2:
                k[f] = str(k2[f] or "").strip()[:200]
        if "name" in k2:
            k["name"] = str(k2["name"] or "").strip()[:40]
        if k2.get("quelle") in ("voll", "sub"):
            k["quelle"] = k2["quelle"]
        if k2.get("weg") in ("app", "hatv"):
            k["weg"] = k2["weg"]
        if "sekunden" in k2:
            k["sekunden"] = max(0, min(3600, int(k2["sekunden"] or 0)))
        if "titel" in k2:
            k["titel"] = bool(k2["titel"])
        if isinstance(k2.get("lautstaerke"), dict):   # Lautstaerke-Leiste (2026-12-27)
            from .tv_lautstaerke import setzen as lt_setzen
            k["lautstaerke"] = lt_setzen(k.get("lautstaerke"), k2["lautstaerke"])
        if k2.get("titel_lage") in TITEL_LAGEN:   # Lage des Namens im Bild (2026-12-07, App 1.24)
            k["titel_lage"] = k2["titel_lage"]
        if "schliessen" in k2:   # X am Overlay auf Touch-Geraeten (App 1.20)
            k["schliessen"] = bool(k2["schliessen"])
        if "merken" in k2:   # am Tablet verschobene/skalierte Lage fuer das naechste Popup merken (App 1.31)
            k["merken"] = bool(k2["merken"])
        if k2.get("position") in POSITIONEN:
            k["position"] = k2["position"]
        if k2.get("groesse") in GROESSEN:
            k["groesse"] = k2["groesse"]
            k.pop("breite", None)   # feste Groesse gewaehlt: frei gezogene Breite vergessen
        if isinstance(k2.get("kameras"), dict):   # camera.x -> {name, src}; None = entfernen
            for e, v in k2["kameras"].items():
                if not str(e).startswith("camera."):
                    continue
                if v is None:
                    k["kameras"].pop(e, None)
                elif isinstance(v, dict):
                    k["kameras"][e] = {"name": str(v.get("name") or "")[:40], "src": str(v.get("src") or "")[:80]}
                    # Fortschritts-Leiste im Kamerabild (2026-12-08, Nutzer: 3D-Drucker "wie lange noch"): Timer oder
                    # Endzeit-/Restzeit-Sensor, Lage oben/unten - die Seite im Overlay holt sie selbst (tv_camera /leiste)
                    le = str(v.get("leiste") or "").strip()
                    if re.fullmatch(r"(timer|sensor)\.[a-z0-9_]{1,100}", le):
                        k["kameras"][e]["leiste"] = le
                        k["kameras"][e]["leiste_lage"] = "top" if v.get("leiste_lage") == "top" else "bottom"
                        # Zusatzwert neben der Leiste (2026-12-08, Nutzer: Druckbetttemperatur, wenn der Druck fertig ist):
                        # beliebiger Sensor, nur nach dem Ende ("fertig", Standard) oder immer
                        zw = str(v.get("leiste_wert") or "").strip()
                        if re.fullmatch(r"sensor\.[a-z0-9_]{1,100}", zw):
                            k["kameras"][e]["leiste_wert"] = zw
                            k["kameras"][e]["leiste_wert_wann"] = "immer" if v.get("leiste_wert_wann") == "immer" else "fertig"

    @callback
    def _kamera_zustand(self) -> None:
        jetzt: set[str] = set()
        for tid, k in self._tvs():
            ek, eg = self._e(E_KAMERA, tid), self._e(E_GROESSE, tid)
            if not self._kamera_bereit(k):
                continue
            z = self._zst(tid)
            tvname = k.get("name") or ""
            name = self._kamera_name(k, z["letzte"]) if z["letzte"] else ""
            titel = "ESPHomeRemote Kamera auf dem TV" + (f" ({tvname})" if tvname else "")
            zustaende(self.hass).setzen(ek, "on" if z["sichtbar"] else "off",
                                       {"friendly_name": _t(self.hass, titel), "icon": "mdi:cctv", "camera": z["letzte"], "name": name,
                                        "tv": tid or (tvname or ""), "cameras": [e for e in k["kameras"] if e.startswith("camera.")],
                                        # Namen aus dem Konfigurator (2026-11-05, z. B. fuer das Popup-Menue am TV)
                                        "camera_names": [str((k["kameras"].get(e) or {}).get("name") or e)
                                                         for e in k["kameras"] if e.startswith("camera.")],
                                        "streamer": getattr(self._app_streamer(k), "cfg", {}).get("id", "")})
            # Zustand = Groesse in der HA-Sprache (die Remote zeigt ihn so an), Attribut size = Wert fuer camera_size
            sid = next((i for i, g in GROESSE_ID.items() if g == k["groesse"]), "medium")
            zustaende(self.hass).setzen(eg, _t(self.hass, k["groesse"]), {"friendly_name": _t(self.hass, "ESPHomeRemote Kamera-Größe") + (f" ({tvname})" if tvname else ""),
                                                                       "icon": "mdi:resize", "size": sid, "options": list(GROESSE_ID)})
            ep = self._e(E_POSITION, tid)
            pos = k.get("position") if k.get("position") in POSITIONEN else "top-right"
            zustaende(self.hass).setzen(ep, _t(self.hass, POSITION_NAME[pos]), {"friendly_name": _t(self.hass, "ESPHomeRemote Kamera-Position") + (f" ({tvname})" if tvname else ""),
                                                                              "icon": "mdi:arrow-all", "position": pos, "options": list(POSITIONEN)})
            jetzt |= {ek, eg, ep}
        bereit = [(tid, k) for tid, k in self._tvs() if self._kamera_bereit(k)]
        if len(bereit) > 1:   # Ziel-Auswahl erst ab zwei Fernsehern
            tid, k = self._ziel()
            namen = [str(x.get("name") or "TV") for _, x in bereit]
            zustaende(self.hass).setzen(E_ZIEL, str(k.get("name") or "TV"),
                                       {"friendly_name": _t(self.hass, "ESPHomeRemote Kamera-Ziel"), "icon": "mdi:cast",
                                        "tv": tid, "options": namen, "camera_tv": self._e(E_KAMERA, tid)})
            zustaende(self.hass).setzen(E_ZIEL_GROESSE, _t(self.hass, k["groesse"]),
                                       {"friendly_name": _t(self.hass, "ESPHomeRemote Kamera-Größe (Ziel)"), "icon": "mdi:resize",
                                        "size": next((i for i, g in GROESSE_ID.items() if g == k["groesse"]), "medium"),
                                        "tv": tid, "options": list(GROESSE_ID)})
            jetzt |= {E_ZIEL, E_ZIEL_GROESSE}
        for e in self._gesetzt - jetzt | ({E_KAMERA, E_GROESSE, E_POSITION, E_ZIEL, E_ZIEL_GROESSE} - jetzt):
            zustaende(self.hass).aus(e)
        self._gesetzt = jetzt

    def _app_streamer(self, k: dict):
        """Streamer mit ADB fuer das Overlay der eigenen App (eingestellt oder der erste mit ADB)."""
        alle = getattr(self.hass.data.get(DOMAIN + "_streamer"), "alle", {}) or {}
        sid = k["streamer"]
        st = alle.get(sid) if sid else None
        return st or next((s for s in alle.values() if s.cfg.get("adb")), None)

    def _kamera_bereit(self, k: dict) -> bool:
        return bool(self._app_streamer(k)) if k["weg"] == "app" else bool(k["notify"])

    async def _app_senden(self, tid: str, k: dict, kam: str | None) -> None:
        """Overlay der Streamer-App per ADB-Broadcast: zeigen (kam) oder schliessen (None)."""
        from .tv_camera import basis_url

        st = self._app_streamer(k)
        if st is None:
            _LOGGER.warning("Kamera auf dem TV: kein Streamer mit ADB eingerichtet (Konfigurator > Wiedergabe)")
            return
        b = "am broadcast -a de.esphomeremote.streamer.CAMERA -p de.esphomeremote.streamer"
        if kam is None:
            await st.adb(f"{b} --es aktion aus")
            return
        name = re.sub(r"[^\w äöüÄÖÜß.\-]", "", self._kamera_name(k, kam))[:40] if k["titel"] else ""
        basis = basis_url(self.hass, self.kd.basis())
        if k.get("quelle") == "sub" and k.get("go2rtc"):   # Bild direkt von go2rtc (Substream), z. B. MagentaTV Stick
            basis += f"/t/{tid or '_'}"
        await st.adb(f"{b} --es aktion zeigen --es kamera {kam} --es name '{name}' --es basis {basis}"
                     f" --es groesse '{k['groesse']}' --es position {k['position']} --ei sekunden {int(k['sekunden'])}"
                     + (f" --ef breite {float(k['breite']):.3f}" if k.get("breite") and k["groesse"] != "Fast Vollbild" else "")
                     + f" --ez schliessen {'true' if k.get('schliessen', True) else 'false'}"
                     f" --es titel_lage {k.get('titel_lage') if k.get('titel_lage') in TITEL_LAGEN else 'top-right'}"
                     f" --ez klingel {'true' if k.get('klingel') else 'false'}")

    async def _dienst_hinweis(self, call) -> None:
        """Hinweis-Banner auf dem Fernseher (2026-12-06, Streamer-App 1.23+): gleitet oben herein, Symbol + Farbe.
        tv: Name/Kennung, leer = der erste, "target" = Kamera-Ziel, "all" = alle Fernseher mit Streamer-App."""
        import base64
        import json

        from .tv_camera import basis_url

        wahl = str(call.data.get("tv") or "").strip()
        if wahl.lower() in ("all", "alle"):
            ziele = [(tid, k) for tid, k in self._tvs() if k["weg"] == "app" and self._kamera_bereit(k)]
        else:
            t = self._tv(wahl)
            ziele = [t] if t is not None else []
        if not ziele:
            # sichtbar statt nur im Protokoll (2026-12-07)
            from homeassistant.exceptions import ServiceValidationError
            namen = ", ".join(str(k.get("name") or tid) for tid, k in self._tvs())
            raise ServiceValidationError(_t(self.hass, "Kein Fernseher") + f" '{wahl}' – " + _t(self.hass, "bekannt") + f": {namen}")
        basis = basis_url(self.hass, self.kd.basis())
        ursprung = basis[: basis.index("/api/") + 1] if "/api/" in basis else basis
        farbe = call.data.get("color") or "#3B82F6"
        if isinstance(farbe, (list, tuple)) and len(farbe) == 3:
            farbe = "#%02X%02X%02X" % tuple(max(0, min(255, int(v))) for v in farbe)
        bild = str(call.data.get("image") or "").strip()
        if bild.startswith("camera."):
            bild = f"{basis}/bild?kamera={bild}"
        try:
            sek = max(2, min(120, int(float(call.data.get("seconds") or 6))))
        except (TypeError, ValueError):
            sek = 6
        lage = {"top-left": "links", "top": "mitte", "top-right": "rechts"}.get(str(call.data.get("position") or ""), "rechts")
        d = {"titel": str(call.data.get("title") or "")[:120], "text": str(call.data.get("message") or "")[:400],
             "icon": str(call.data.get("icon") or ""),   # kein Symbol = keins (2026-12-07, vorher Glocke)
             "farbe": str(farbe), "sekunden": sek, "bild": bild,   # 2026-12-21: standen versehentlich im Kommentar
             "lage": lage, "basis": ursprung}
        b64 = base64.b64encode(json.dumps(d, ensure_ascii=False).encode()).decode()
        for _tid, k in ziele:
            st = self._app_streamer(k) if k["weg"] == "app" else None
            if st is None:
                _LOGGER.warning("Hinweis auf dem TV: '%s' hat keinen Streamer mit der App", k.get("name"))
                continue
            await st.adb(f"am broadcast -a de.esphomeremote.streamer.HINWEIS -p de.esphomeremote.streamer --es daten {b64}")

    async def _dienst_lautstaerke(self, call) -> None:
        """Lautstaerke-Leiste zeigen (Probe im Konfigurator oder aus eigenen Automationen): value/from in Prozent."""
        from homeassistant.exceptions import ServiceValidationError
        t = self._tv(str(call.data.get("tv") or ""))
        if t is None:
            raise ServiceValidationError(_t(self.hass, "Kein Fernseher") + f" '{call.data.get('tv')}'")
        try:
            wert = float(call.data.get("value", 50))
            von = call.data.get("from")
            von = float(von) if von not in (None, "") else None
        except (TypeError, ValueError) as err:
            raise ServiceValidationError(str(err)) from err
        fehler = await self.lt.test(t[0], t[1], wert, von, bool(call.data.get("muted")))
        if fehler:
            raise ServiceValidationError("Lautstärke-Leiste: " + fehler)

    def _kamera_name(self, k: dict, e: str) -> str:
        v = k["kameras"].get(e) or {}
        s = self.hass.states.get(e)
        return v.get("name") or (s.attributes.get("friendly_name") if s else "") or e

    async def _dienst_kamera(self, call) -> None:
        kam = str(call.data.get("camera") or "last")
        t = self._tv(call.data.get("tv") or "")
        if t is None:
            _LOGGER.warning("Kamera auf dem TV: kein Fernseher '%s' (Konfigurator > Funktionen)", call.data.get("tv"))
            return
        tid, k = t
        # Nur fuer diesen Aufruf (2026-11-05): size / position / seconds - die Einstellungen im Konfigurator bleiben
        ov: dict = {}
        if (g := call.data.get("size")) not in (None, ""):
            g = GROESSE_ID.get(str(g), str(g))
            if g in GROESSEN:
                ov["groesse"] = g
        if call.data.get("position") in POSITIONEN:
            ov["position"] = call.data["position"]
        if call.data.get("seconds") not in (None, ""):
            try:
                ov["sekunden"] = max(0, min(3600, int(float(call.data["seconds"]))))
            except (TypeError, ValueError):
                pass
        if call.data.get("doorbell"):   # Klingel-Hinweis (2026-12-06): blauer pulsierender Rahmen + Glocke (App 1.23+)
            ov["klingel"] = True
        if ov:
            k = {**k, **ov}
        z = self._zst(tid)
        # toggle (2026-11-06): laeuft schon eine Kamera, blendet derselbe Aufruf sie aus (z. B. eine Taste fuer an/aus)
        # 2026-11-22 (Nutzer): andere Kamera gedrueckt -> direkt wechseln; nur dieselbe Kamera (oder "last") schliesst
        if call.data.get("toggle") and kam != "off" and z.get("sichtbar") and kam in ("last", z.get("letzte")):
            kam = "off"
        if not self._kamera_bereit(k):
            _LOGGER.warning("Kamera auf dem TV: kein Fernseher eingestellt (Konfigurator > Funktionen)")
            return
        if kam == "off" and k["weg"] == "app":
            await self._app_senden(tid, k, None)
            z["sichtbar"] = False
            self._kamera_zustand()
            return
        if kam == "off":
            await self._senden(k, {"title": "Kamera aus", "message": " ", "data": {"notif_type": "stream", "config": {"duration": 0, "width": 120}}})
            z["sichtbar"] = False
            self._kamera_zustand()
            return
        liste = [e for e in k["kameras"] if e.startswith("camera.")]
        if kam == "last":
            kam = z["letzte"] or next(iter(liste), "")
        elif kam in ("next", "previous"):
            # Weiterschalten wie bei der Groesse (Nutzer 2026-11-05: "nicht nur die letzte Kamera, sondern
            # weiterschalten - next, next, next"): Reihenfolge der Kameraliste dieses Fernsehers, ringsum
            if not liste:
                return
            i = liste.index(z["letzte"]) if z["letzte"] in liste else (-1 if kam == "next" else 0)
            kam = liste[(i + (1 if kam == "next" else -1)) % len(liste)]
        if not kam.startswith("camera."):
            return
        schon = z["sichtbar"]
        if k["weg"] == "app":
            await self._app_senden(tid, k, kam)
            if schon:
                await self._popups_erneut(self._e(E_KAMERA, tid))
            z["letzte"], z["sichtbar"] = kam, True
            self._kamera_zustand()
            if k["sekunden"]:
                self._aus_timer(tid, k["sekunden"])
            return
        v = k["kameras"].get(kam) or {}
        objekt = kam.split(".", 1)[1]
        if k["go2rtc"]:
            basis = k["go2rtc"].rstrip("/")
            video, fmt = f"{basis}/webrtc.html?src={v.get('src') or objekt}&media=video", "webrtc"
        else:
            video, fmt = "hls", "hls"
        name = self._kamera_name(k, kam)
        if schon:
            await self._popups_erneut(self._e(E_KAMERA, tid))
        await self._senden(k, {"title": name, "message": " ", "data": {
            "notif_type": "stream", "entity_id": kam, "camera_name": name, "video": video,
            "config": {"position": k["position"], "duration": 1296000, "fontsize": "small", "width": GROESSEN.get(k["groesse"], 480),
                       "transparency": 0, "show_frame": False}}})
        _LOGGER.debug("Kamera %s auf dem TV %s (%s)", kam, tid or "1", fmt)
        z["letzte"], z["sichtbar"] = kam, True
        self._kamera_zustand()

    async def _popups_erneut(self, entity: str) -> None:
        """Kamera lief schon: der Zustand bleibt "on", ein Popup mit Ausloeser "Kamera auf dem TV -> an" ginge nicht
        noch einmal auf. Nutzer 2026-11-01: "wenn die Kamera schon auf ist und ich die Taste nochmal druecke, kommt mein
        Popup nicht - der sollte aber kommen". Darum diese Popups direkt oeffnen (sonst ueber das Dock)."""
        ds = self.hass.data.get(DOMAIN + "_dockstand")
        for dev in list(self.kd.devices):
            try:
                seiten = (self.kd.entry(dev)["config"].get("menu") or {}).get("pages") or []
            except (KeyError, AttributeError, TypeError):
                continue
            for pg in seiten:
                auf = (pg.get("popup") or {}).get("open") or []
                if not any(a.get("entity") == entity and not a.get("attr") and str(a.get("to") or "").lower() in ("on", "an") for a in auf):
                    continue
                svc = f"{dev.replace('-', '_')}_menue_popup"
                try:
                    if not self.hass.services.has_service("esphome", svc):
                        raise LookupError
                    await asyncio.wait_for(self.hass.services.async_call("esphome", svc, {"seite": pg["id"]}, blocking=True), 3)
                except Exception:  # noqa: BLE001 - keine eigene Verbindung: das Dock bringt es
                    if ds is not None:
                        ds.test_zeigen(dev, pg["id"])
                break

    def _aus_timer(self, tid: str, s: int) -> None:
        """Zustand nach Ablauf zuruecksetzen (die App schliesst das Overlay selbst)."""
        z = self._zst(tid)
        if z["timer"]:
            z["timer"]()
        from homeassistant.helpers.event import async_call_later

        @callback   # im Event-Loop (2026-11-09): ohne lief es im Executor, async_write_ha_state warf, Sensor blieb "on"
        def weg(_now) -> None:
            z["timer"] = None
            z["sichtbar"] = False
            self._kamera_zustand()
        z["timer"] = async_call_later(self.hass, s, weg)

    async def _senden(self, k: dict, daten: dict) -> None:
        dom, svc = k["notify"].split(".", 1)
        await self.hass.services.async_call(dom, svc, daten, blocking=False)

    async def _nochmal(self, tid: str) -> None:
        z = self._zst(tid)
        if z["sichtbar"] and z["letzte"]:   # laufende Kamera gleich neu (Groesse/Ecke)
            await self._dienst_kamera(type("C", (), {"data": {"camera": z["letzte"], "tv": tid}})())

    async def _dienst_position(self, call) -> None:
        """Ecke der Kamera (oder "naechste": im Uhrzeigersinn weiter); eine laufende Kamera rueckt sofort."""
        t = self._tv(call.data.get("tv") or "")
        if t is None:
            return
        tid, k = t
        p = str(call.data.get("position") or "next")
        if p == "next":
            n = ["top-left", "top-right", "bottom-right", "bottom-left"]
            p = n[(n.index(k["position"]) + 1) % 4] if k["position"] in n else "top-right"
        if p not in POSITIONEN:
            return
        k["position"] = p
        await self.kd.store.async_save(self.kd.data)
        self._kamera_zustand()   # Positions-Sensor sofort aktualisieren (Dashboard)
        await self._nochmal(tid)

    async def _dienst_groesse(self, call) -> None:
        t = self._tv(call.data.get("tv") or "")
        if t is None:
            return
        tid, k = t
        g = str(call.data.get("size") or "next")
        g = GROESSE_ID.get(g, g)   # intern das deutsche Wort (Konfigurator, App)
        if g == "next":
            n = list(GROESSEN)
            g = n[(n.index(k["groesse"]) + 1) % len(n)] if k["groesse"] in n else "Mittel"
        if g not in GROESSEN:
            return
        k["groesse"] = g
        k.pop("breite", None)   # feste Groesse: frei am Tablet gezogene Breite vergessen
        await self.kd.store.async_save(self.kd.data)
        self._kamera_zustand()
        await self._nochmal(tid)

    # ------------------------------------------------------------------ Neustart per ADB
    def _neustart_umstellen(self) -> None:
        """Eintraege mit IP statt Entitaet (bis 2026-11-03) auf die Android-TV-Entitaet mit dieser Adresse umstellen."""
        from homeassistant.helpers import entity_registry as er
        reg = er.async_get(self.hass)
        geaendert = False
        for g in self.cfg["neustart"]:
            if g.get("entity") or not g.get("ip"):
                continue
            for ce in self.hass.config_entries.async_entries("androidtv"):
                if str(ce.data.get("host") or "") != g["ip"]:
                    continue
                e = next((x.entity_id for x in er.async_entries_for_config_entry(reg, ce.entry_id)
                          if x.entity_id.startswith("media_player.")), None)
                if e:
                    _LOGGER.info("Neustart '%s': %s statt IP %s", g["name"], e, g["ip"])
                    g["entity"], g["ip"], geaendert = e, "", True
        if geaendert:
            self.hass.async_create_task(self.kd.store.async_save(self.kd.data))

    async def _dienst_neustart(self, call) -> None:
        name = str(call.data.get("device") or "")
        g = next((x for x in self.cfg["neustart"] if x["name"] == name), None)
        if g is None:
            _LOGGER.warning("Neustart: kein Gerät '%s' (Konfigurator > Funktionen)", name)
            return
        # Nur ueber die Android-TV-Entitaet (2026-11-04, HACS-Pruefung: der direkte Weg per IP las den privaten
        # ADB-Schluessel der Integration Android Debug Bridge aus .storage)
        if g["entity"]:
            await self.hass.services.async_call("androidtv", "adb_command", {"entity_id": g["entity"], "command": "reboot"}, blocking=False)
        else:
            _LOGGER.warning("Neustart '%s': keine Android-TV-Entität eingetragen (Konfigurator > Funktionen)", name)

    # ------------------------------------------------------------------ Neue Firmware: Lampe blinkt
    async def _neue_version(self, _ev) -> None:
        e = self.cfg["version_licht"]
        if not e or self.hass.states.get(e) is None:
            return
        h = self.hass
        await h.services.async_call("scene", "create", {"scene_id": "esphomeremote_vor_blinken", "snapshot_entities": [e]}, blocking=True)
        for _ in range(3):
            await h.services.async_call("light", "turn_off", {"entity_id": e, "transition": 0}, blocking=True)
            await asyncio.sleep(0.5)
            await h.services.async_call("light", "turn_on", {"entity_id": e, "brightness_pct": 100, "transition": 0}, blocking=True)
            await asyncio.sleep(0.5)
        await h.services.async_call("scene", "turn_on", {"entity_id": "scene.esphomeremote_vor_blinken", "transition": 0}, blocking=False)

    # ------------------------------------------------------------------ Dock-Wache
    async def _dock_pruefen(self, _now=None) -> None:
        c = self.cfg
        if not c["dock_wache"]:
            return
        jetzt = time.monotonic()
        for d in self.kd.dock_macs():
            st = self.hass.states.get(dock_entitaet(self.hass, d, "Status", "binary_sensor"))
            name = (st.attributes.get("friendly_name") or d).replace(" Status", "") if st else d
            frei = self.hass.states.get(dock_entitaet(self.hass, d, "Freier Speicher"))
            block = self.hass.states.get(dock_entitaet(self.hass, d, "Groesster freier Block"))
            if st is not None and st.state == "off":
                seit = self._dock_off.setdefault(d, jetzt)
                if jetzt - seit > 30 and seit != -1:
                    self._dock_off[d] = -1   # einmal je Ausfall
                    await self._melden(f"esphomeremote_dock_{d}", "Dock nicht erreichbar",
                                       f"{name} ist seit {time.strftime('%H:%M')} nicht mehr im WLAN"
                                       f"{f' (zuletzt {frei.state} kB frei, größter Block {block.state} kB)' if frei and block else ''}.")
            elif st is not None:
                self._dock_off.pop(d, None)
            try:
                b = float(block.state) if block else None
            except ValueError:
                b = None
            if b is not None and b >= c["dock_block_kb"] + 4:
                self._knapp.discard(d)
            if b is not None and b < c["dock_block_kb"] and d not in self._knapp:
                self._knapp.add(d)
                await self._melden(f"esphomeremote_dock_speicher_{d}", "Dock-Speicher knapp",
                                   f"{name} um {time.strftime('%H:%M')}: größter freier Block nur {b:g} kB.")

    async def _melden(self, nid: str, titel: str, text: str) -> None:
        await self.hass.services.async_call("persistent_notification", "create", {"notification_id": nid, "title": _t(self.hass, titel), "message": _t(self.hass, text)}, blocking=False)
