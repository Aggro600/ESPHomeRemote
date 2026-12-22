"""Werte der Remote ueber das Dock (2026-10-23, Umbau "Dock als Zentrale").

Hat die Remote keine eigene Verbindung zu HA (WLAN aus, kein Bluetooth-Link), funkt sie ihre wichtigsten Werte per
ESP-NOW ans Dock; das Dock ruft damit diese Aktion auf (dock_direkt typ 3 -> call_homeassistant_service):

    esphomeremote.remote_status  {geraet: "remote-wz-wohnzimmer", a: Akku %, v: Spannung, l: Ladekabel 0/1,
                                         b: Bluetooth 0/1, k: Aktivitaet, h: Tasten-Konfiguration, t: Tiefschlaf-Status,
                                         n: letzter Neustart, d: Dock (Name)}

Die Werte landen in eigenen Entitaeten der Integration (zustaende.py, mit unique_id):
<domain>.esphomeremote_<remote>_<wert>, z. B. sensor.esphomeremote_remote_wz_wohnzimmer_akkustand (Attribut quelle: dock,
dock: Name). Bis 2026-11-04 schrieb die Integration sie in die ESPHome-Entitaeten der Remote, solange diese nicht
verfuegbar waren - die gehoeren aber ESPHome (HACS-Pruefung). Konfigurator und Integration nehmen den Dock-Wert,
solange die ESPHome-Entitaet nicht verfuegbar ist (zustaende.remote_wert). Der letzte Stand je Remote liegt ausserdem
in DockStatus.stand (Konfigurator: ws dockstatus_get).
"""

from __future__ import annotations

import logging
import re
import time
from collections import deque

import voluptuous as vol

from homeassistant.const import EVENT_STATE_CHANGED
from homeassistant.core import HomeAssistant, ServiceCall, callback
from homeassistant.components import websocket_api

from .i18n import t as _t

_LOGGER = logging.getLogger(__name__)
# Protokoll der Remotes ueber das Dock (2026-10-24): eigener Logger, damit es sich in configuration.yaml (logger:)
# getrennt ein- und ausschalten laesst
_LOG_REMOTE = logging.getLogger(__package__ + ".remote")
LOG_ZEILEN = 500
DOMAIN = "esphomeremote"

# Schluessel -> (Domaene, Entitaets-Endung, Umwandlung)
def _zahl(x: str):
    return round(float(x), 2)


def _an(x: str) -> str:
    return "on" if str(x).strip() in ("1", "true", "on") else "off"


WERTE = {
    "a": ("sensor", "akkustand", _zahl),
    "v": ("sensor", "akkuspannung", _zahl),
    "l": ("binary_sensor", "ladekabel", _an),
    "b": ("binary_sensor", "bluetooth_verbunden", _an),
    "k": ("sensor", "aktivitat", _zahl),
    "h": ("sensor", "tasten_konfiguration", str),
    "t": ("sensor", "tiefschlaf_status", str),
    "n": ("sensor", "letzter_neustart", str),
    "w": ("sensor", "wlan_zustand", str),   # 2026-10-29: aus | immer | Grund|Restsekunden
    "f": ("sensor", "flash_schreibzugriffe", _zahl),   # 2026-11-13: Flash-Schreibzugriffe seit Strom an
    "z": ("sensor", "wlan_einschaltungen", str),   # 2026-12-08: WLAN an je Grund (nur Entwicklermodus)
    "m": ("sensor", "funk_messung", str),   # 2026-12-08: ESP-NOW/Bluetooth-Zeiten je Aufwachen (nur Entwicklermodus)
    "bz": ("sensor", "boot_zeitplan", str),   # 2026-12-09: Startzeiten je on_boot-Stufe (nur mit Funk-Messung)
}
# Ereignisse, die eine Remote ohne eigene HA-Verbindung ueber das Dock schicken darf (Dienst remote_event, 2026-11-17)
EREIGNISSE_UEBER_DOCK = frozenset({
    "esphome.remote_cam_snapshot", "esphome.remote_live_start", "esphome.remote_gesten_aendern", "esphome.remote_update",
    "esphome.remote_popup_gezeigt",   # verpasste Popups (2026-11-20, state.py DockStand)
})
# Name, Symbol, Einheit, device_class der eigenen Entitaet je Wert
ART = {
    "a": ("Akkustand", "mdi:battery", "%", "battery"),
    "v": ("Akkuspannung", "mdi:flash-triangle-outline", "V", "voltage"),
    "l": ("Ladekabel", "mdi:power-plug", None, "plug"),
    "b": ("Bluetooth verbunden", "mdi:bluetooth", None, "connectivity"),
    "k": ("Aktivität", "mdi:play-circle-outline", None, None),
    "h": ("Tasten-Konfiguration", "mdi:remote", None, None),
    "t": ("Tiefschlaf-Status", "mdi:sleep", None, None),
    "n": ("Letzter Neustart", "mdi:restart", None, None),
    "w": ("WLAN-Zustand", "mdi:wifi", None, None),
    "f": ("Flash-Schreibzugriffe", "mdi:memory", None, None),
    "z": ("WLAN-Einschaltungen", "mdi:wifi-plus", None, None),
    "m": ("Funk-Messung", "mdi:timer-outline", None, None),
    "bz": ("Boot-Zeitplan", "mdi:timer-cog-outline", None, None),
}
FREI = ("unavailable", "unknown")
# Akkustand/-spannung (2026-12-19, Nutzer: "nur einen einzigen Akkustand, egal wo der herkommt"): die eigenen
# Entitaeten sensor.esphomeremote_<remote>_akkustand/_akkuspannung folgen auch der ESPHome-Entitaet der Remote,
# solange diese direkt (WLAN/Bluetooth) verbunden ist - so zeigen sie immer den zuletzt gemeldeten Wert, egal ueber
# welchen Weg. Vorher blieben sie bei direkter Verbindung auf dem letzten Dock-Wert stehen (z. B. 18 % statt 77 %).
BEIDE_WEGE = ("a", "v")


def _remote_name(geraet: str) -> bool:
    """Name einer Remote? Vorher nur "remote-..." (2026-11-09): der Standardname der GitHub-Fassung "esphomeremote"
    fiel durch, Akku/Status/Protokoll ueber das Dock gingen verloren. Docks melden sich nie als Remote."""
    return bool(re.fullmatch(r"[a-z0-9][a-z0-9-]{0,63}", geraet)) and not geraet.startswith("dock")


class DockStatus:
    def __init__(self, hass: HomeAssistant) -> None:
        self.hass = hass
        self.stand: dict[str, dict] = {}   # geraet -> {werte, zeit, dock}
        self.log: dict[str, deque] = {}    # geraet -> [(zeit, stufe, text)]

    @callback
    def log_melden(self, daten: dict) -> int:
        """Protokoll-Zeilen der Remote ueber das Dock (esphomeremote.remote_log {geraet, z, d}): je Zeile
        "<Alter in 0,1 s> <E|W|I> <tag>: <text>" (esphomeremote-log-buffer.h fuer_dock). Landet im HA-Protokoll unter
        custom_components.esphomeremote.remote und in DockStatus.log (ws remote_log_get)."""
        geraet = str(daten.get("geraet") or "").strip().lower()
        if not _remote_name(geraet):
            return 0
        jetzt = time.time()
        buch = self.log.setdefault(geraet, deque(maxlen=LOG_ZEILEN))
        n = 0
        for zeile in str(daten.get("z") or "").splitlines():
            alter, _, text = zeile.partition(" ")
            if not text:
                continue
            try:
                zeit = jetzt - int(alter) / 10
            except ValueError:
                zeit = jetzt
            stufe = text[:1] if text[:1] in "EWI" else "I"
            buch.append((round(zeit, 1), stufe, text[2:] if text[1:2] == " " else text))
            lv = logging.ERROR if stufe == "E" else logging.WARNING if stufe == "W" else logging.INFO
            _LOG_REMOTE.log(lv, "%s (vor %.0f s, ueber %s): %s", geraet, jetzt - zeit, daten.get("d") or "Dock", buch[-1][2])
            n += 1
        return n

    @callback
    def melden(self, daten: dict) -> int:
        geraet = str(daten.get("geraet") or "").strip().lower()
        if not _remote_name(geraet):
            return 0
        slug = geraet.replace("-", "_")
        werte = {k: str(v) for k, v in daten.items() if k in WERTE}
        self.stand[geraet] = {"werte": werte, "zeit": time.time(), "dock": str(daten.get("d") or "")}
        n = 0
        from .zustaende import holen as zustaende
        z = zustaende(self.hass)
        for k, roh in werte.items():
            dom, endung, umw = WERTE[k]
            try:
                wert = umw(roh)
            except (TypeError, ValueError):
                continue
            attr = self._attr(geraet, k, "dock")
            if daten.get("d"):
                attr["dock"] = str(daten["d"])
            z.setzen(f"{dom}.esphomeremote_{slug}_{endung}", wert, attr)   # eigene Entitaet, nie die von ESPHome
            n += 1
        _LOGGER.debug("Status %s ueber Dock %s: %d Werte gesetzt", geraet, daten.get("d"), n)
        return n

    def _attr(self, geraet: str, k: str, quelle: str) -> dict:
        name, icon, einheit, klasse = ART[k]
        titel = f"{geraet} {_t(self.hass, name)}"
        if k not in BEIDE_WEGE:   # Akku: ein Wert fuer beide Wege, also ohne "(ueber Dock)"
            titel += f" ({_t(self.hass, 'über Dock')})"
        return {"friendly_name": titel, "icon": icon, "quelle": quelle, "_einheit": einheit, "_klasse": klasse}

    @callback
    def direkt(self, event) -> None:
        """ESPHome-Entitaet Akkustand/-spannung einer Remote hat einen neuen Wert (direkte Verbindung): in die eigene
        Entitaet uebernehmen (BEIDE_WEGE)."""
        neu = event.data.get("new_state")
        if neu is None or neu.state in FREI:
            return
        from .dock_entitaeten import ueblich   # noqa: PLC0415
        dom, obj = ueblich(self.hass, neu.entity_id).split(".", 1)
        for k in BEIDE_WEGE:
            _, endung, umw = WERTE[k]
            if not obj.endswith("_" + endung):
                continue
            slug = obj[: -len(endung) - 1]
            geraet = slug.replace("_", "-")
            kd = self.hass.data.get(DOMAIN)
            if slug.startswith("esphomeremote_") or not _remote_name(geraet) or (
                    kd is not None and geraet not in kd.devices):
                return
            try:
                wert = umw(neu.state)
            except (TypeError, ValueError):
                return
            from .zustaende import holen as zustaende   # noqa: PLC0415
            zustaende(self.hass).setzen(f"{dom}.esphomeremote_{slug}_{endung}", wert, self._attr(geraet, k, "direkt"))
            return


@websocket_api.websocket_command({vol.Required("type"): "esphomeremote/remote_log_get",
                                  vol.Optional("device"): str})
@websocket_api.require_admin
@callback
def ws_remote_log_get(hass: HomeAssistant, connection: websocket_api.ActiveConnection, msg: dict) -> None:
    ds: DockStatus = hass.data[DOMAIN + "_dockstatus"]
    log = {d: list(z) for d, z in ds.log.items() if not msg.get("device") or d == msg["device"]}
    connection.send_result(msg["id"], {"log": log})


@websocket_api.websocket_command({vol.Required("type"): "esphomeremote/dockstatus_get"})
@websocket_api.require_admin
@callback
def ws_dockstatus_get(hass: HomeAssistant, connection: websocket_api.ActiveConnection, msg: dict) -> None:
    ds: DockStatus = hass.data[DOMAIN + "_dockstatus"]
    connection.send_result(msg["id"], {"stand": ds.stand})


def einrichten(hass: HomeAssistant) -> DockStatus:
    ds = DockStatus(hass)
    hass.data[DOMAIN + "_dockstatus"] = ds

    async def remote_status(call: ServiceCall) -> None:
        ds.melden(dict(call.data))

    async def einst_melden(call: ServiceCall) -> None:
        """Einstellungen ueber das Dock (2026-10-23): volle Werte (wie Ereignis esphome.remote_einstellungen) oder nur
        der Konfigurations-Stand - passt er, gelten die mit der Konfiguration geschickten Einstellungen als uebernommen."""
        import json
        from . import fnv1a
        kd = hass.data.get(DOMAIN)
        dev = str(call.data.get("geraet") or "")
        if kd is None or dev not in kd.devices:
            return
        h = str(call.data.get("hash") or "")
        try:
            werte = json.loads(call.data.get("werte") or "null")
        except ValueError:
            werte = None
        if isinstance(werte, dict) and werte:
            # Nur geaenderte Werte (2026-10-25, "teil"): in den zuletzt bekannten Stand einsortieren
            if str(call.data.get("teil") or "") == "1":
                werte = {**(kd.entry(dev).get("einst_ist") or {}), **werte}
            kd.einst_gemeldet(dev, werte, h)
            return
        e = kd.entry(dev)
        if h and h == fnv1a(kd.payload(dev)):
            e["einst_ist_rev"] = max([r for _, r in (e.get("einst") or {}).values()] + [0])
            kd.store.async_delay_save(lambda: kd.data, 5)
            hass.bus.async_fire(DOMAIN + "_einst", {"device": dev})
            _LOGGER.debug("Einstellungen von %s ueber Dock: Stand %s uebernommen", dev, h)

    hass.services.async_register(DOMAIN, "settings_report", einst_melden,
                                 schema=vol.Schema({vol.Required("geraet"): str}, extra=vol.ALLOW_EXTRA))
    async def remote_log(call: ServiceCall) -> None:
        ds.log_melden(dict(call.data))

    hass.services.async_register(DOMAIN, "remote_log", remote_log,
                                 schema=vol.Schema({vol.Required("geraet"): str}, extra=vol.ALLOW_EXTRA))
    async def wlan_kommt(call: ServiceCall) -> None:
        """Remote schaltet gleich ihr WLAN ein (Sprache an HA, kein Dock ...): die Bruecke verbindet HA, sobald sie da ist."""
        dev = str(call.data["geraet"])
        b = hass.data.get(DOMAIN + "_bruecke")
        links = b.mod.async_links(hass) if b is not None and b.mod else {}
        for r in (b.stand if b is not None else []):
            if f"remote-wz-{r['slug']}" == dev and (link := links.get(f"Remote {r['name']}")) is not None:
                hass.async_create_task(link.wlan_kommt())
                return
        _LOGGER.debug("wlan_kommt: keine Bruecke fuer %s", dev)

    hass.services.async_register(DOMAIN, "wifi_coming", wlan_kommt,
                                 schema=vol.Schema({vol.Required("geraet"): str}, extra=vol.ALLOW_EXTRA))
    async def remote_ereignis(call: ServiceCall) -> None:
        """Ereignis der Remote ueber das Dock (2026-11-17): ohne eigene HA-Verbindung kann die Remote keine Ereignisse
        feuern - das Dock ruft stattdessen diesen Dienst auf. Nur die Ereignisse, die die Integration selbst auswertet."""
        daten = {k: v for k, v in call.data.items() if k not in ("event", "d")}
        ev = str(call.data["event"])
        if ev not in EREIGNISSE_UEBER_DOCK:
            _LOGGER.warning("remote_event: %s ist nicht erlaubt", ev)
            return
        _LOGGER.debug("Ereignis %s von %s ueber %s", ev, daten.get("geraet"), call.data.get("d") or "Dock")
        hass.bus.async_fire(ev, daten)

    hass.services.async_register(DOMAIN, "remote_event", remote_ereignis,
                                 schema=vol.Schema({vol.Required("geraet"): str, vol.Required("event"): str}, extra=vol.ALLOW_EXTRA))
    hass.services.async_register(DOMAIN, "remote_status", remote_status,
                                 schema=vol.Schema({vol.Required("geraet"): str}, extra=vol.ALLOW_EXTRA))
    websocket_api.async_register_command(hass, ws_dockstatus_get)
    websocket_api.async_register_command(hass, ws_remote_log_get)
    @callback
    def _nur_akku(daten) -> bool:
        """Nur die ESPHome-Entitaeten Akkustand/-spannung der Remotes - ueber ihre echte entity_id, die einen Bereich
        davor oder (englisches HA) battery_level statt akkustand haben kann (dock_entitaeten.aufloesen)."""
        eid = str(daten.get("entity_id") or "")
        kd = hass.data.get(DOMAIN)
        if not eid.startswith("sensor.") or eid.startswith("sensor.esphomeremote_") or kd is None:
            return False
        from .dock_entitaeten import aufloesen   # noqa: PLC0415
        return any(eid == aufloesen(hass, f"sensor.{d.replace('-', '_')}_{WERTE[k][1]}")
                   for d in kd.devices for k in BEIDE_WEGE)

    hass.bus.async_listen(EVENT_STATE_CHANGED, ds.direkt, event_filter=_nur_akku)
    return ds
