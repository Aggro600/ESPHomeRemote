"""Firmware-Tab (2026-10-16): Remotes und Docks zentral aktualisieren.

Quelle der Firmware:
  Remotes: Vorlagen templates/remote.yaml + templates/remote-halink.yaml, tools/remotes.py erzeugt daraus fuer jede
           Remote (tools/remotes.json) remote-wz-<x>.yaml und remote-wz-<x>-halink.yaml. Geflasht wird die -halink-Datei.
  Docks:   dock-<x>.yaml bindet templates/dock-base.yaml ein.
Ob ein Update ansteht, sagt der ESPHome Device Builder (Add-on): Konfig-Hash der Datei gegen den Hash auf dem Geraet
(has_pending_changes). Gebaut und geflasht wird ueber dessen WebSocket-API (ws://127.0.0.1:<ingress_port>/ws).

Wege:
  "OTA"      per WLAN. Remote mit WLAN aus: vorher das Wartungsfenster per HA-Taste oeffnen (geht ueber Bluetooth).
  "/dev/tty" USB am HA-Rechner (nur Espressif-Ports, nie z. B. den Zigbee-Stick).
  ""         nur bauen - fuer USB im Browser (Web Serial, Panel) oder Download (factory.bin).

Update von der Remote aus (2026-10-17): Wartung & Tests > "Firmware aktualisieren" schickt esphome.remote_update ->
derselbe Ablauf wie "OTA". Im Konfigurator laesst sich ein Update vormerken (Remote gerade offline): es startet beim
naechsten esphome.remote_verbunden. Den Stand bekommt die Remote ueber ihre API-Aktion fw_status(meldung, stufe).
"""

from __future__ import annotations
from .i18n import t as _t

import asyncio
from collections import deque
import json
import logging
import os
from pathlib import Path
import re
import time
import uuid
from typing import Any

import aiohttp
import voluptuous as vol

from homeassistant.components import websocket_api
from homeassistant.components.http import HomeAssistantView
from homeassistant.core import HomeAssistant, callback
from homeassistant.helpers.aiohttp_client import async_get_clientsession
from homeassistant.helpers.storage import Store

_LOGGER = logging.getLogger(__name__)
DOMAIN = "esphomeremote"
ADDON = os.environ.get("ESPHOME_ADDON", "5c53de3b_esphome")
ESPHOME_DIR = Path("/config/esphome")   # wird beim Start auf hass.config.path("esphome") gesetzt (ordner_setzen)


def ordner_setzen(hass: HomeAssistant) -> Path:
    """ESPHome-Ordner aus der HA-Konfiguration (2026-11-12): bis dahin fest /config/esphome - bei HA Core (~/.homeassistant)
    oder einem anders eingehaengten Container zeigte alles ins Leere. Andere Module lesen firmware.ESPHOME_DIR zur
    Laufzeit (nicht per from-import kopiert), damit die Aenderung ueberall ankommt."""
    global ESPHOME_DIR
    ESPHOME_DIR = Path(hass.config.path("esphome"))
    return ESPHOME_DIR


ZWEIGE = ("stabil", "beta")
_PAKET_REF = re.compile(r"^(\s+ref:\s*)(stabil|beta)\s*$", re.M)


KANAL = "stabil"   # Firmware-Kanal (2026-11-12): Option "kanal" des Eintrags, gesetzt von kanal_setzen()


def zweig(hass: HomeAssistant | None = None) -> str:
    """Zweig auf GitHub, den neue Geraetedateien holen: stabil (alle) oder beta (Vorab)."""
    return KANAL


def kanal_setzen(k: str) -> None:
    global KANAL
    KANAL = k if k in ZWEIGE else "stabil"


def kanal_umstellen(neu: str) -> list[str]:
    """Alle Geraetedateien, die die Firmware von GitHub holen, auf den Zweig des Kanals stellen. Gibt die geaenderten
    Dateien zurueck. Laeuft im Executor."""
    geaendert = []
    for f in sorted(ESPHOME_DIR.glob("*.yaml")):
        try:
            t = f.read_text(encoding="utf-8")
        except OSError:
            continue
        if "github.com/Aggro600/ESPHomeRemote" not in t:
            continue
        n = _PAKET_REF.sub(lambda m: m.group(1) + neu, t)
        if n != t:
            f.write_text(n, encoding="utf-8")
            geaendert.append(f.name)
    return geaendert


def supervisor(hass: HomeAssistant) -> bool:
    """Laeuft HA als OS/Supervised (dann gibt es das ESPHome-Add-on, das baut und flasht)?"""
    from homeassistant.helpers.hassio import is_hassio
    return is_hassio(hass)


async def addon_info(hass: HomeAssistant) -> dict:
    """Stand des ESPHome-Add-ons ueber den Supervisor-Client von HA (2026-12-07, Issue #10: HA 2026.12 warnt bei
    eigenen Aufrufen mit SUPERVISOR_TOKEN; ab 2027.6 gehen sie nicht mehr - der Client nutzt den Socket)."""
    from homeassistant.components.hassio import get_supervisor_client
    i = await get_supervisor_client(hass).addons.addon_info(ADDON)
    return {"state": str(getattr(i.state, "value", i.state)), "ingress_port": i.ingress_port, "version": i.version}
DOCK_BASIS = "templates/dock-base.yaml"
# Dock-Nachbau (2026-11-01): anderer ESP32 ohne Platine - nur der Kern (Proxy, Bluetooth-Tastatur, Funk der Remote)
DOCK_KERN = "templates/dock-core.yaml"
# Chip -> (Name wie esptool, ESPHome-Board). Original-Dock = ESP32-C3 mit Platine (dock-base.yaml)
DOCK_CHIPS = {"esp32c3": ("ESP32-C3", "esp32-c3-devkitm-1"), "esp32": ("ESP32", "esp32dev"),
              "esp32s3": ("ESP32-S3", "esp32-s3-devkitc-1"), "esp32c6": ("ESP32-C6", "esp32-c6-devkitc-1")}
ESPRESSIF_VID = 0x303A
_DASH_ENDE = {"completed", "failed", "cancelled", "canceled", "error"}
# Gesperrt wird nur noch von Hand im Firmware-Bereich (die Vorgabe "Remote 1 gesperrt" vom 13.10. galt der alten,
# defekten Platine - neue Remote von Remote 1 darf geflasht werden)

_jobs: dict[str, dict] = {}


# ---------------------------------------------------------------------------------------------- Add-on
async def _port(hass: HomeAssistant) -> int:
    p = hass.data.get(DOMAIN + "_dashport")
    if p:
        return p
    if not supervisor(hass):
        raise RuntimeError(_t(hass, "Kein Supervisor (Home Assistant Container oder Core): Bauen und Aufspielen aus dem Konfigurator "
                              "brauchen Home Assistant OS oder Supervised mit dem ESPHome-Add-on. Die Gerätedateien liegen in "
                              f"{ESPHOME_DIR} – baue sie mit deinem eigenen ESPHome: esphome run <datei>.yaml"))
    d = await addon_info(hass)
    if d.get("state") != "started":
        raise RuntimeError("ESPHome-Add-on laeuft nicht")
    hass.data[DOMAIN + "_dashport"] = d["ingress_port"]
    return d["ingress_port"]


class Dash:
    """Eine Verbindung zur WebSocket-API des Device Builders."""

    def __init__(self, hass: HomeAssistant) -> None:
        self.hass = hass
        self.ws: aiohttp.ClientWebSocketResponse | None = None
        self.n = 0

    async def __aenter__(self) -> Dash:
        s = async_get_clientsession(self.hass)
        self.ws = await s.ws_connect(f"http://127.0.0.1:{await _port(self.hass)}/ws", heartbeat=30,
                                     max_msg_size=16 * 1024 * 1024)
        while True:   # Begruessung {"server_version": ...}
            m = await asyncio.wait_for(self.ws.receive_json(), 10)
            if "server_version" in m:
                return self

    async def __aexit__(self, *a) -> None:
        if self.ws is not None:
            await self.ws.close()

    async def senden(self, cmd: str, args: dict | None = None) -> str:
        self.n += 1
        mid = str(self.n)
        m: dict[str, Any] = {"command": cmd, "message_id": mid}
        if args:
            m["args"] = args
        await self.ws.send_json(m)
        return mid

    async def befehl(self, cmd: str, args: dict | None = None, timeout: float = 30) -> Any:
        mid = await self.senden(cmd, args)
        ende = time.monotonic() + timeout
        while True:
            m = await asyncio.wait_for(self.ws.receive_json(), max(0.1, ende - time.monotonic()))
            if m.get("message_id") != mid or "event" in m:
                continue
            if "error_code" in m:
                raise RuntimeError(f"{cmd}: {m.get('details') or m['error_code']}")
            return m.get("result")


async def dash(hass: HomeAssistant, cmd: str, args: dict | None = None, timeout: float = 30) -> Any:
    async with Dash(hass) as d:
        return await d.befehl(cmd, args, timeout)


async def esp_ports(hass: HomeAssistant) -> list[dict]:
    """Serielle Ports des Add-ons - nur Espressif-USB (C3/S3 mit eingebautem USB)."""
    return [p for p in (await dash(hass, "config/serial_ports") or []) if p.get("vid") == ESPRESSIF_VID]


# ---------------------------------------------------------------------------------------------- Geraete
def _lesen(pfad: Path) -> str:
    try:
        return pfad.read_text(encoding="utf-8")
    except OSError:
        return ""


def dock_dateien() -> list[dict]:
    out = []
    for f in sorted(ESPHOME_DIR.glob("*.yaml")):
        t = _lesen(f)   # jeder Dateiname (2026-10-26: von Hand angelegte Docks hiessen nicht immer dock-...)
        nachbau = "dock-core.yaml" in t   # templates/dock-core.yaml oder esphomeremote-dock-core.yaml (GitHub)
        if "dock-base.yaml" not in t and DOCK_PAKET not in t and DOCK_PAKET_ALT not in t and not nachbau:   # eigene Docks und GitHub
            continue
        name = re.search(r"^\s+name:\s*(\S+)", t, re.M)
        fn = re.search(r"^\s+friendly_name:\s*(.+)$", t, re.M)
        chip = re.search(r"^\s+dock_variant:\s*(\S+)", t, re.M)
        out.append({"art": "dock", "datei": f.name, "name": name.group(1) if name else f.stem,
                    "nachbau": nachbau, "chip": chip.group(1) if nachbau and chip else "esp32c3",
                    "friendly": fn.group(1).strip().strip("\"'") if fn else f.stem,
                    # angelegt vor 2026.10.26.3: bindet die lokale Vorlage ein, die es nur beim Entwickler gibt
                    "alt": ("!include templates/dock-base.yaml" in t and not (ESPHOME_DIR / DOCK_BASIS).exists())
                    or ("!include templates/dock-core.yaml" in t and not (ESPHOME_DIR / DOCK_KERN).exists())
                    or (DOCK_PAKET_ALT in t and DOCK_PAKET not in t)})   # 2026-10-27: alter Dateiname im Repo
    return out


def remote_dateien() -> list[dict]:
    out = []
    for f in sorted(ESPHOME_DIR.glob("remote-wz-*.yaml")):
        if re.search(r"-(halink|sd)\.yaml$", f.name):
            continue
        slug = f.stem.removeprefix("remote-wz-")
        flash = ESPHOME_DIR / f"remote-wz-{slug}-halink.yaml"
        out.append({"art": "remote", "datei": flash.name if flash.exists() else f.name, "name": f.stem,
                    "slug": slug, "friendly": "Remote " + slug.capitalize()})
    # Remotes anderer Nutzer (2026-10-26): Datei mit dem Paket esphomeremote-firmware.yaml aus dem Repo
    # (esphomeremote.yaml; bis 2026-10-27 hiessen sie open-remote-firmware.yaml / open-remote.yaml)
    for f in sorted(ESPHOME_DIR.glob("*.yaml")):
        if f.name.startswith(("remote-wz-", "secrets")):
            continue
        t = _lesen(f)
        if REMOTE_PAKET not in t and REMOTE_PAKET_ALT not in t:
            continue
        sub = lambda k, d: (re.search(rf"^\s+{k}:\s*\"?([^\"#\n]+?)\"?\s*(#.*)?$", t, re.M) or [None, d])[1]
        name = sub("device_name", f.stem)
        out.append({"art": "remote", "datei": f.name, "name": name, "slug": name.replace("-", "_"),
                    "ha": sub("ha_name", name.replace("-", "_")), "friendly": sub("friendly_name", name),
                    # aeltere Datei: Firmware von @master, ohne durchgereichte Passwoerter (!secret im Paket) oder alter Name
                    "alt": "konfig_key:" not in t or "@master" in t or REMOTE_PAKET not in t})
    return out


def test_dateien() -> list[dict]:
    """Hardware-Test (2026-10-22, vorher Platinen-Test nur Mikrofon): hardware-test*.yaml - prueft eine Remote-Platine
    Bauteil fuer Bauteil. Ergebnisse kommen aus den Entitaeten des Geraets (liste: "test")."""
    out = []
    # Dock-Test (2026-12-07): dock-hardware-test*.yaml, gleiche Anzeige, eigene Bauteile ("dock": True)
    for f in sorted(ESPHOME_DIR.glob("hardware-test*.yaml")) + sorted(ESPHOME_DIR.glob("dock-hardware-test*.yaml")):
        t = _lesen(f)
        name = re.search(r"^\s+name:\s*(\S+)", t, re.M)
        fn = re.search(r"^\s+friendly_name:\s*(.+)$", t, re.M)
        out.append({"art": "test", "datei": f.name, "name": name.group(1) if name else f.stem,
                    "friendly": fn.group(1).strip().strip("\"'") if fn else f.stem,
                    "dock": f.name.startswith("dock-")})
    return out


def alle_dateien() -> list[dict]:
    return remote_dateien() + dock_dateien() + test_dateien()


def _test_stand(hass: HomeAssistant, entry) -> dict:
    """Ergebnisse des Hardware-Tests aus den Entitaeten des Geraets. Der Konfigurator liest die Zustaende live aus
    hass.states (entity) und ordnet sie nach Namen; knoepfe = Name -> button-Entitaet (OK/Fehler, IR senden ...)."""
    from homeassistant.helpers import entity_registry as er

    werte, knopf, knoepfe = [], None, {}
    for e in er.async_entries_for_config_entry(er.async_get(hass), entry.entry_id):
        st = hass.states.get(e.entity_id)
        name = e.original_name or e.entity_id
        if e.domain == "button":
            knoepfe[name] = e.entity_id
            if "wiederholen" in e.entity_id:
                knopf = e.entity_id
        elif e.domain == "sensor" and st is not None:
            werte.append({"name": name, "wert": st.state, "diag": bool(e.entity_category), "entity": e.entity_id})
    werte.sort(key=lambda x: (x["diag"], not x["name"].startswith("Pad"), x["name"]))
    return {"werte": werte, "knopf": knopf, "knoepfe": knoepfe}


def entwickler() -> bool | None:
    """Entwicklermodus (2026-10-18): Testwerkzeuge remote-dev-tests.yaml mitbauen? tools/developer.json, fehlt = an.
    None ohne Entwickler-Fassung (2026-11-09: tools/remotes.py fehlt) - dann blendet der Konfigurator den Schalter aus,
    vorher sah ihn jeder HACS-Nutzer und bekam beim Umschalten nur einen Fehler."""
    if not (ESPHOME_DIR / "tools" / "remotes.py").exists():
        return None
    try:
        return bool(json.loads((ESPHOME_DIR / "tools" / "developer.json").read_text(encoding="utf-8")).get("an", True))
    except (OSError, ValueError):
        return True


async def remotes_erzeugen() -> str:
    """tools/remotes.py: remote-wz-<x>.yaml und -halink.yaml aus templates/remote*.yaml neu schreiben."""
    skript = ESPHOME_DIR / "tools" / "remotes.py"
    if not await asyncio.get_running_loop().run_in_executor(None, skript.exists):
        return ""
    p = await asyncio.create_subprocess_exec("python3", str(skript), stdout=asyncio.subprocess.PIPE,
                                             stderr=asyncio.subprocess.STDOUT)
    out, _ = await p.communicate()
    return out.decode(errors="replace").strip()


def _port_offen(host: str, port: int, timeout: float = 1.5) -> bool:
    import socket

    try:
        with socket.create_connection((host, port), timeout):
            return True
    except OSError:
        return False


def _mac_an(ip: str) -> str | None:
    """MAC-Adresse hinter einer IP aus dem ARP-Speicher (nach einem Verbindungsversuch gefuellt)."""
    try:
        with open("/proc/net/arp", encoding="ascii") as f:
            for z in f.read().splitlines()[1:]:
                t = z.split()
                if len(t) >= 4 and t[0] == ip and t[3] != "00:00:00:00:00:00":
                    return t[3].lower()
    except OSError:
        pass
    return None


def _erwartete_mac(hass: HomeAssistant, name: str) -> str | None:
    """WLAN-MAC des Geraets laut ESPHome-Integration (unique_id des Eintrags)."""
    for e in hass.config_entries.async_entries("esphome"):
        if e.data.get("device_name") == name and e.unique_id and re.fullmatch(r"([0-9a-f]{2}:){5}[0-9a-f]{2}", e.unique_id):
            return e.unique_id
    return None


# ---------------------------------------------------------------------------------------------- Jobs
# Art eines Auftrags fuer die Anzeige (2026-11-05): bauen | wlan | usb_ha | usb_browser | download | vorgemerkt
ARTEN = ("bauen", "wlan", "usb_ha", "usb_browser", "download", "vorgemerkt")


def _job(titel: str, dateien: list[str], port: str, art: str = "") -> dict:
    jid = uuid.uuid4().hex[:12]
    if art not in ARTEN:
        art = "bauen" if port == "" else "wlan" if port == "OTA" else "usb_ha"
    j = {"job_id": jid, "titel": titel, "dateien": dateien, "port": port, "art": art, "status": "wartet",
         "schritt": "In der Warteschlange", "progress": None, "log": deque(maxlen=500), "fehler": "", "fertig": False,
         "t0": time.time(), "t_start": None, "t_ende": None, "aktuell": None, "ergebnisse": {}}
    _jobs[jid] = j
    return j


def _log(j: dict, z: str) -> None:
    """Eine Ausgabezeile merken. Wagenruecklauf (\\r) wie im Terminal: Fortschrittsanzeigen (Upload 1% ... 100%)
    ueberschreiben die vorige Zeile statt jede Stufe als neue Zeile anzuhaengen."""
    z = re.sub(r"\\033\[[0-9;]*[A-Za-z]|\x1b\[[0-9;]*[A-Za-z]", "", str(z or "")).rstrip("\n")
    cr = "\r" in z
    ueber = cr and (j.get("_cr_ende") or j.get("_cr_zeile"))   # nur Fortschritt ersetzt Fortschritt
    j["_cr_ende"], j["_cr_zeile"] = z.endswith("\r"), cr
    if cr:
        teile = [t for t in z.split("\r") if t.strip()]
        z = teile[-1] if teile else ""
    z = z.rstrip()
    if not z:
        return
    if ueber and j["log"]:
        j["log"][-1] = z[:300]
    else:
        j["log"].append(z[:300])


async def _dash_job(hass: HomeAssistant, j: dict, cmd: str, args: dict) -> bool:
    """Einen Auftrag im Device Builder starten und bis zum Ende mitlesen. True = erfolgreich.
    firmware/install legt zwei Auftraege an: bauen (Antwort) und hochladen (depends_on = Bau-Auftrag) - beide verfolgen."""
    async with Dash(hass) as d:
        r = await d.befehl(cmd, args)
    j["dash_job"] = r["job_id"]
    if not await _folgen(hass, j, r["job_id"], r.get("status")):
        return False
    if cmd != "firmware/install":
        return True
    async with Dash(hass) as d:
        for _ in range(10):
            jobs = await d.befehl("firmware/get_jobs", {})
            up = next((x for x in jobs or [] if x.get("depends_on") == r["job_id"]), None)
            if up:
                break
            await asyncio.sleep(1)
    if up is None:
        j["fehler"] = "Hochladen wurde nicht gestartet"
        return False
    j["dash_job"] = up["job_id"]
    j["schritt"] = j["schritt"].replace("bauen und installieren", "hochladen")
    j["progress"] = None
    return await _folgen(hass, j, up["job_id"], up.get("status"))


async def _folgen(hass: HomeAssistant, j: dict, djid: str, status: str | None) -> bool:
    """Auftrag bis zum Ende verfolgen. Reisst die Verbindung zum Device Builder ab (Volllast beim Kompilieren,
    Add-on-Neustart), laeuft der Auftrag dort weiter - dann neu verbinden und weiterlesen statt aufzugeben (2026-10-18:
    der Einrichtungs-Assistent blieb sonst ohne Ende und ohne Knopf stehen)."""
    abbrueche, mitlesen = 0, True
    while status not in _DASH_ENDE:
        try:
            status = await _folgen_verbindung(hass, j, djid, status, mitlesen)
        except asyncio.CancelledError:
            raise
        except Exception as err:  # noqa: BLE001 - Verbindung weg: der Auftrag laeuft im Add-on weiter
            abbrueche += 1
            if abbrueche > 30:
                j["fehler"] = f"Verbindung zum ESPHome-Add-on verloren ({err})"
                return False
            _log(j, f"Verbindung zum ESPHome-Add-on unterbrochen - lese weiter ({abbrueche}) ...")
            mitlesen = False   # die Ausgabe nicht doppelt holen, nur noch den Stand abfragen
            await asyncio.sleep(5)
    return status == "completed"


async def _folgen_verbindung(hass: HomeAssistant, j: dict, djid: str, status: str | None, mitlesen: bool) -> str | None:
    async with Dash(hass) as d:
        folge = await d.senden("firmware/follow_job", {"job_id": djid}) if mitlesen else None
        abfrage, naechste = None, 0.0
        while status not in _DASH_ENDE:
            if abfrage is None and time.monotonic() >= naechste:
                abfrage = await d.senden("firmware/get_job", {"job_id": djid})
                naechste = time.monotonic() + 2
            try:
                m = await asyncio.wait_for(d.ws.receive_json(), 2)
            except asyncio.TimeoutError:
                continue
            mid = m.get("message_id")
            if folge and mid == folge and m.get("event") == "output":
                data = m.get("data")
                for z in (data if isinstance(data, list) else [data]):
                    _log(j, z)
            elif mid == abfrage and ("result" in m or "error_code" in m):
                abfrage = None
                g = m.get("result") or {}
                status = g.get("status") or status
                if isinstance(g.get("progress"), (int, float)):
                    j["progress"] = g["progress"]
                if status in _DASH_ENDE and status != "completed":
                    j["fehler"] = g.get("failure_reason") or g.get("error") or f"Exit {g.get('exit_code')}"
                    if not mitlesen:   # Ende der Ausgabe nachtragen (fuer die Fehlersuche und den 2. Versuch)
                        for z in (g.get("output") or [])[-40:]:
                            _log(j, z)
        return status


async def _mit_versuch(hass: HomeAssistant, j: dict, name: str, text: str, cmd: str, args: dict) -> bool:
    """Auftrag im Device Builder, bei bekanntem Bau-Aussetzer (erste Uebersetzung nach einer Aenderung) ein 2. Versuch."""
    for versuch in (1, 2):
        j["schritt"] = f"{name}: {text}" + (" (2. Versuch)" if versuch == 2 else "")
        if await _dash_job(hass, j, cmd, args):
            return True
        rest = "\n".join(list(j["log"])[-40:])
        if versuch == 1 and re.search(r"No such file or directory|Exit 2\b|exit code 2|MDNSComponent", rest + j["fehler"]):
            _log(j, "Bau-Aussetzer - zweiter Versuch")
            if "MDNSComponent" in rest and args.get("configuration"):
                # Veralteter Build-Stand nach einer YAML-Aenderung (mDNS aus): nur Aufraeumen hilft (2026-10-18)
                try:
                    await dash(hass, "firmware/clean", {"configuration": args["configuration"]})
                    _log(j, "Build-Ordner aufgeraeumt")
                except Exception as err:  # noqa: BLE001
                    _log(j, f"Aufraeumen fehlgeschlagen: {err}")
            j["fehler"] = ""
            continue
        return False
    return False


async def _geraet(hass: HomeAssistant, j: dict, g: dict, port: str, info: dict) -> bool:
    """Ein Geraet bauen/flashen (mit Wartungsfenster und einem zweiten Versuch bei Bau-Aussetzern)."""
    datei = g["datei"]
    j["aktuell"] = datei
    j["progress"] = None
    j["fehler"] = ""
    name = g.get("friendly") or datei
    if g["art"] == "remote":
        j["schritt"] = f"{name}: Remote-Dateien aus der Vorlage erzeugen"
        _log(j, await remotes_erzeugen())
    ziel = port
    if g["art"] == "remote" and port == "OTA":
        # Erst bauen (dauert Minuten), dann das 3-min-WLAN-Fenster oeffnen - sonst ist es vor dem Hochladen zu
        if not await _mit_versuch(hass, j, name, "bauen", "firmware/compile", {"configuration": datei}):
            j["ergebnisse"][datei] = j["fehler"] or "Fehler"
            return False
    if port == "OTA":
        ip = info.get("ip") or ((info.get("runtime_state") or {}).get("ip_addresses") or [None])[0]
        # Remotes: feste IP aus secrets.yaml (das Dashboard merkt sich sonst eine alte Adresse, 2026-10-17: .60 statt .160)
        b = hass.data.get("esphomeremote_bruecke")
        fest = (b.info().get(g.get("name") or "") or {}).get("ip") if b and g["art"] == "remote" else None
        ip = fest or ip
        ziel = ip or "OTA"
        if g["art"] == "remote" and ip and not await hass.async_add_executor_job(_port_offen, ip, 3232):
            from . import wlan_fenster   # noqa: PLC0415 - Kreisimport vermeiden
            ds = hass.data.get("esphomeremote_dockstand")
            dev = g.get("name") or ""
            # WLAN fuer das Update (2026-10-29): Fenster 10 min "Update" - endet mit dem Neustart nach dem Flashen
            # (Nur Bluetooth), bei Fehler schaltet der Auftrag es danach aus. Alte Firmware: Knopf, 3 min.
            j["schritt"] = f"{name}: WLAN fuer das Update einschalten"
            _log(j, j["schritt"])
            weg = await wlan_fenster(hass, dev, 600, "Update") if dev else None
            if weg == "direkt":
                frist, ueber_dock = 120, False
            elif weg == "dock":
                j["schritt"] = f"{name}: WLAN ueber das Dock angefordert - Remote kurz benutzen (Taste druecken)"
                _log(j, j["schritt"])
                frist, ueber_dock = 900, True
            else:
                j["fehler"] = f"{name} ist nicht erreichbar - eine Taste druecken und nochmal"
                return False
            ende = time.monotonic() + frist
            try:
                while not await hass.async_add_executor_job(_port_offen, ip, 3232):
                    if time.monotonic() > ende:
                        j["fehler"] = f"{name}: WLAN kam nicht ({frist // 60} min)"
                        return False
                    await asyncio.sleep(3)
            finally:
                if ueber_dock:
                    ds.wartung_fertig(dev)
            _log(j, f"{name}: WLAN da ({ip})")
        # Antwortet unter der IP wirklich dieses Geraet? (2026-10-16: ein neues Dock bekam per DHCP die erste Remote feste
        # IP - ohne Pruefung waere die Remote-Firmware an das Dock gegangen)
        soll = _erwartete_mac(hass, g.get("name") or "")
        if ip and soll:
            await hass.async_add_executor_job(_port_offen, ip, 3232)
            ist = await hass.async_add_executor_job(_mac_an, ip)
            if ist and ist != soll:
                j["fehler"] = (f"{name}: unter {ip} antwortet ein anderes Geraet ({ist.upper()}, erwartet {soll.upper()}) - "
                               "IP-Konflikt, nicht geflasht")
                return False
    if port:
        ok = await _mit_versuch(hass, j, name, "bauen und installieren", "firmware/install",
                                {"configuration": datei, "port": ziel, "force_local": False, "bootloader": False})
        # Geraet fragt noch nach dem OTA-Passwort (Firmware vor der Umstellung auf ota: encryption, 2026-11-03):
        # zwei Schritte nacheinander - erst der Uebergang (beantwortet das Passwort einmal), dann die eigentliche Datei
        if (not ok and port == "OTA" and not g.get("ota_uebergang")
                and re.search(r"requests password|Authentication invalid", "\n".join(list(j["log"])[-80:]) + j["fehler"])):
            ok = await _ota_uebergang(hass, j, g, port, info)
            j["ergebnisse"][datei] = "ok" if ok else (j["fehler"] or "Fehler")
            return ok
    else:
        ok = await _mit_versuch(hass, j, name, "bauen", "firmware/compile", {"configuration": datei})
    j["ergebnisse"][datei] = "ok" if ok else (j["fehler"] or "Fehler")
    if g["art"] == "remote" and port == "OTA" and g.get("name"):
        # WLAN danach (2026-10-29): Fehler -> gleich aus; geklappt -> der Neustart beendet das Update-Fenster, auf Wunsch
        # danach noch ein Fenster (nachher Minuten)
        from . import wlan_fenster   # noqa: PLC0415
        nachher = int(j.get("wlan_nachher") or 0)
        try:
            if not ok:
                await wlan_fenster(hass, g["name"], 0)
                _log(j, f"{name}: WLAN wieder aus")
            elif nachher:
                await asyncio.sleep(20)   # Neustart abwarten
                await wlan_fenster(hass, g["name"], nachher * 60, "Konfigurator")
                _log(j, f"{name}: WLAN bleibt noch {nachher} min an")
            else:
                _log(j, f"{name}: WLAN geht mit dem Neustart wieder aus")
        except Exception as err:  # noqa: BLE001
            _log(j, f"{name}: WLAN danach: {err}")
    if ok and port:   # aufgespielte Version merken - Remotes ueber das Dock melden sie HA selten (keine API-Verbindung)
        from homeassistant.loader import async_get_integration
        v = str((await async_get_integration(hass, DOMAIN)).version or "")
        st, d = await _speicher(hass)
        d.setdefault("versionen", {})[datei] = v
        await st.async_save(d)
    return ok


UEBERGANG_OTA = """# Automatisch erzeugt (Integration ESPHomeRemote, OTA-Umstellung) - wird nach dem Update geloescht.
# Das Geraet fragt beim Update noch nach dem Passwort: diese Huelle beantwortet es einmal (allow_plaintext_upload),
# die aufgespielte Firmware hat dann nur noch die Verschluesselung ueber den API-Schluessel.
packages:
  geraet: !include {datei}
ota:
  - platform: esphome
    password: !secret ota_pw
    encryption:
      allow_plaintext_upload: true
"""


async def _ota_uebergang(hass: HomeAssistant, j: dict, g: dict, port: str, info: dict) -> bool:
    """Zwei Updates hintereinander (2026-11-03, Nutzer: "erst das eine, das zweite erst, wenn das erste fertig ist"):
    1. Huelle <datei>-ota-uebergang.yaml mit Passwort fuer die alte Firmware, 2. die eigentliche Datei ohne Passwort.
    Schritt 2 laeuft nur, wenn Schritt 1 geklappt hat; die Huelle wird in jedem Fall wieder entfernt."""
    datei, name = g["datei"], g.get("friendly") or g["datei"]
    huelle = Path(datei).stem + "-ota-uebergang.yaml"
    pfad = ESPHOME_DIR / huelle
    _log(j, f"{name}: fragt noch nach dem OTA-Passwort - Umstellung in zwei Schritten (1/2: Uebergang)")
    await hass.async_add_executor_job(pfad.write_text, UEBERGANG_OTA.format(datei=datei), "utf-8")
    try:
        j["fehler"] = ""
        ok = await _geraet(hass, j, {**g, "datei": huelle, "ota_uebergang": True}, port, info)
        j["ergebnisse"].pop(huelle, None)
        if not ok:
            _log(j, f"{name}: Uebergang fehlgeschlagen - Schritt 2 entfaellt")
            return False
        _log(j, f"{name}: Schritt 1 fertig - warte auf den Neustart, dann 2/2: eigentliche Firmware")
        await asyncio.sleep(25)
        j["fehler"] = ""
        return await _geraet(hass, j, {**g, "ota_uebergang": True}, port, info)
    finally:
        def weg() -> None:
            pfad.unlink(missing_ok=True)
            (ESPHOME_DIR / ".esphome" / "storage" / f"{huelle}.json").unlink(missing_ok=True)
        await hass.async_add_executor_job(weg)


# Warteschlange (2026-10-30, Nutzer: nicht warten muessen, bis ein Auftrag fertig ist): Auftraege laufen nacheinander -
# das ESPHome-Add-on baut ohnehin nur eins auf einmal, zwei Builds parallel stritten sich um Prozessor und Speicher.


def _offen(datei: str) -> dict | None:
    """Wartender oder laufender Auftrag fuer diese Datei (keinen zweiten einreihen)."""
    return next((j for j in _jobs.values() if not j["fertig"] and datei in j["dateien"]), None)


# Gemeinsame Warteschlange fuer Remotes und Docks (2026-11-05, Nutzer: "sortieren und bearbeiten, wieder rausloeschen,
# Position veraendern"): _reihe = wartende Auftraege in Reihenfolge, _laeuft = der eine laufende. Statt einer Sperre
# (strikt der Reihe nach) wartet jeder Auftrag, bis er vorne steht und nichts laeuft.
_reihe: list[str] = []
_lauf: dict = {"id": None}
_tasks: dict = {}   # job_id -> laufender asyncio-Task (zum Abbrechen)
_bed: asyncio.Condition | None = None
_FELDER = ("job_id", "titel", "dateien", "port", "art", "status", "schritt", "progress", "fehler", "t0", "t_start", "t_ende")


def _bedingung() -> asyncio.Condition:
    global _bed
    if _bed is None:
        _bed = asyncio.Condition()
    return _bed


async def _anstossen() -> None:
    c = _bedingung()
    async with c:
        c.notify_all()


def _schlange_liste() -> list[dict]:
    """Laufender Auftrag zuerst, dann die wartenden in ihrer Reihenfolge."""
    ids = ([_lauf["id"]] if _lauf["id"] in _jobs else []) + [i for i in _reihe if i in _jobs]
    return [{**{k: _jobs[i].get(k) for k in _FELDER}, "platz": n} for n, i in enumerate(ids)]


def _fertige_liste() -> list[dict]:
    f = sorted((j for j in _jobs.values() if j["fertig"] and not j.get("ausgeblendet")), key=lambda x: x.get("t_ende") or 0, reverse=True)
    return [{k: j.get(k) for k in _FELDER} for j in f[:8]]


def _aufraeumen() -> None:
    """Hoechstens 30 fertige Auftraege (mit Protokoll) behalten."""
    f = sorted((j for j in _jobs.values() if j["fertig"]), key=lambda x: x.get("t_ende") or 0)
    for j in f[:-30]:
        _jobs.pop(j["job_id"], None)


async def _ablauf(hass: HomeAssistant, j: dict, geraete: list[dict], port: str) -> None:
    c = _bedingung()
    async with c:
        await c.wait_for(lambda: j.get("abgebrochen") or (_lauf["id"] is None and _reihe and _reihe[0] == j["job_id"]))
        if j["job_id"] in _reihe:
            _reihe.remove(j["job_id"])
        if j.get("abgebrochen"):
            c.notify_all()
            return
        _lauf["id"] = j["job_id"]
    j["status"], j["schritt"], j["t_start"] = "laeuft", "Startet", time.time()
    _tasks[j["job_id"]] = asyncio.current_task()
    try:
        await _ablauf_jetzt(hass, j, geraete, port)
    except asyncio.CancelledError:
        # Laufenden Auftrag abgebrochen (2026-11-07, Konfigurator "Abbrechen") - nur dann schlucken, sonst (HA beendet) weiterreichen
        if not j.get("abgebrochen"):
            raise
        # Ergebnis fuer das gerade bearbeitete Geraet (2026-11-09): sonst blieb die Kachel der Remote auf "laeuft", und
        # ihr Update-WLAN (10 min) lief weiter - beim Abbruch gleich ausschalten
        d = j.get("aktuell")
        g = next((x for x in geraete if d and (x["datei"] == d or d.startswith(Path(x["datei"]).stem))), None)
        if g is not None:
            j["ergebnisse"][g["datei"]] = "Abgebrochen"
            if g["art"] == "remote" and port == "OTA" and g.get("name"):
                from . import wlan_fenster   # noqa: PLC0415
                try:
                    await wlan_fenster(hass, g["name"], 0)
                except Exception as err:  # noqa: BLE001
                    _log(j, f"WLAN aus nach Abbruch: {err}")
        j.update(status="fehler", fehler="Abgebrochen", schritt="Abgebrochen", fertig=True, aktuell=None)
        _log(j, "Abgebrochen")
    finally:
        _tasks.pop(j["job_id"], None)
        j["t_ende"] = time.time()
        _aufraeumen()
        async with c:
            _lauf["id"] = None
            c.notify_all()


async def _ablauf_jetzt(hass: HomeAssistant, j: dict, geraete: list[dict], port: str) -> None:
    try:
        infos = {}
        try:
            for x in (await dash(hass, "devices/list")).get("configured", []):
                infos[x.get("configuration")] = x
        except Exception as err:  # noqa: BLE001
            _log(j, f"Geraeteliste: {err}")
        fehler = []
        for g in geraete:
            if not await _geraet(hass, j, g, port, infos.get(g["datei"]) or {}):
                fehler.append(f"{g.get('friendly') or g['datei']}: {j['fehler'] or 'Fehler'}")
        j["status"] = "fehler" if fehler else "fertig"
        j["fehler"] = "; ".join(fehler)
        j["schritt"] = "Fertig" if not fehler else "Fehler"
    except Exception as err:  # noqa: BLE001
        _LOGGER.exception("Firmware-Auftrag")
        j["status"], j["fehler"] = "fehler", str(err)
    j["fertig"] = True
    j["aktuell"] = None


# ---------------------------------------------------------------------------------------------- Websocket
async def _speicher(hass: HomeAssistant) -> tuple[Store, dict]:
    st = hass.data.get(DOMAIN + "_fwstore")
    if st is None:
        st = hass.data[DOMAIN + "_fwstore"] = Store(hass, 1, DOMAIN + "_firmware")
    # Ein gemeinsames dict im Speicher (2026-12-07): vorher las jeder Aufruf neu von der Platte - mehrere
    # Vormerkungen gleichzeitig ueberschrieben sich dann gegenseitig (zuletzt gespeicherte Liste gewann)
    d = hass.data.get(DOMAIN + "_fwdaten")
    if d is None:
        d = hass.data.setdefault(DOMAIN + "_fwdaten", await st.async_load() or {})
    d.setdefault("gesperrt", [])
    d.setdefault("vorgemerkt", [])
    return st, d


async def _gesperrt(hass: HomeAssistant) -> tuple[Store, list[str]]:
    st, d = await _speicher(hass)
    return st, d["gesperrt"]


def _vorherige(hass: HomeAssistant, e) -> tuple[str, str]:
    if e is None:
        return "", ""
    from homeassistant.helpers import entity_registry as er
    reg = er.async_get(hass)
    text = knopf = ""
    for ent in er.async_entries_for_config_entry(reg, e.entry_id):
        if not str(ent.unique_id).endswith("vorherige_firmware"):
            continue
        if ent.domain == "text_sensor" or ent.domain == "sensor":
            st = hass.states.get(ent.entity_id)
            if st and st.state not in ("unavailable", "unknown", ""):
                text = st.state
        elif ent.domain == "button":
            knopf = ent.entity_id
    return text, (knopf if text else "")


async def liste(hass: HomeAssistant) -> dict:
    dateien = await hass.async_add_executor_job(alle_dateien)
    infos, ports, fehler = {}, [], ""
    try:
        async with Dash(hass) as d:
            for x in (await d.befehl("devices/list")).get("configured", []):
                infos[x.get("configuration")] = x
            ports = [p for p in (await d.befehl("config/serial_ports") or []) if p.get("vid") == ESPRESSIF_VID]
    except Exception as err:  # noqa: BLE001
        fehler = f"ESPHome-Add-on: {err}"
    _, sp = await _speicher(hass)
    gesperrt, vorgemerkt = sp["gesperrt"], sp["vorgemerkt"]
    eintraege = {e.data.get("device_name"): e for e in hass.config_entries.async_entries("esphome")}
    # Versionen (2026-10-26): Projektversion der Firmware (HA-Geraet "sw_version" = "<version> (ESPHome x)") gegen die
    # Version der Integration (manifest.json) - die bringt jedes Release mit
    from homeassistant.helpers import device_registry as dr
    from homeassistant.loader import async_get_integration
    soll = str((await async_get_integration(hass, DOMAIN)).version or "")
    reg = dr.async_get(hass)
    gemerkt = sp.get("versionen") or {}
    def fw_version(e, datei: str) -> str:
        # Projektversion legt HA als hw_version ab (manufacturer/model aus project.name); aufgespielt ueber den
        # Konfigurator: gemerkte Version (neuer Stand, falls HA das Geraet seitdem nicht direkt gesehen hat)
        v = ""
        if e is not None:
            for d in dr.async_entries_for_config_entry(reg, e.entry_id):
                if re.fullmatch(r"\d{4}\.\d+\.\d+(\.\d+)?", d.hw_version or ""):
                    v = d.hw_version
        g = gemerkt.get(datei, "")
        return max(v, g, key=lambda x: [int(t) for t in x.split(".")] if x else [])
    out = []
    for f in dateien:
        g = infos.get(f["datei"]) or {}
        rt = g.get("runtime_state") or {}
        dev_name = f["name"]
        e = eintraege.get(dev_name)
        x = {**f, "ip": g.get("ip") or (rt.get("ip_addresses") or [None])[0], "online": rt.get("state") == "online",
             "version": rt.get("deployed_version") or "", "geflasht": bool(rt.get("deployed_config_hash")),
             "update": bool(g.get("has_pending_changes")) and bool(rt.get("deployed_config_hash")),
             "hash_ist": rt.get("deployed_config_hash") or "", "hash_soll": g.get("expected_config_hash") or "",
             "in_ha": e is not None, "gesperrt": f["datei"] in gesperrt, "vorgemerkt": f["datei"] in vorgemerkt,
             "fw": fw_version(e, f["datei"])}
        x["veraltet"] = bool(soll) and x["geflasht"] and f["art"] in ("remote", "dock") and x["fw"] != soll
        # Vorherige Firmware (2026-11-12, Rollback): die Firmware meldet, was in der zweiten App-Partition liegt, und hat
        # einen Knopf, der dorthin zurueckstartet - beides als Entitaeten des ESPHome-Eintrags
        x["vorher"], x["vorher_knopf"] = _vorherige(hass, e)
        if f["art"] == "test":
            x["test"] = _test_stand(hass, e) if e else None
        elif f["art"] == "dock":
            slug = dev_name.replace("-", "_")
            from .dock_entitaeten import dock_entitaet   # noqa: PLC0415
            sender = dock_entitaet(hass, slug, "IR-Sender", "infrared")
            x["sender"] = sender if hass.states.get(sender) else None
            x["bt_mac"] = e.data.get("bluetooth_mac_address") if e else None
        else:
            pre = f.get("ha") or f"remote_wz_{f['slug']}"
            from .dock_entitaeten import aufloesen   # noqa: PLC0415
            ha = hass.states.get(aufloesen(hass, f"binary_sensor.{pre}_ha_verbunden"))
            wlan = hass.states.get(aufloesen(hass, f"binary_sensor.{pre}_wlan_aktiv"))
            x["ha_da"] = bool(ha and ha.state == "on")
            b = hass.data.get("esphomeremote_bruecke")
            x["bruecke"] = b.info().get(dev_name) if b else None
            x["wlan"] = bool(wlan and wlan.state == "on")
            # "online" (per WLAN erreichbar) sagt die Remote selbst, wenn sie mit HA verbunden ist: der Ping-Stand des
            # Add-ons hing nach "Nur Bluetooth" minutenlang auf "online" (2026-10-18), obwohl die IP nicht antwortete.
            if wlan and wlan.state in ("on", "off"):
                x["online"] = x["wlan"]
        out.append(x)
    laufend = _schlange_liste()
    from .reparaturen import nach_liste
    nach_liste(hass, out, await hass.async_add_executor_job(altlasten))
    return {"geraete": out, "ports": ports, "fehler": fehler, "jobs": laufend, "fertige": _fertige_liste(), "version": soll,
            "kanal": zweig(),
            "lokal": await hass.async_add_executor_job(lambda: (ESPHOME_DIR / "templates" / "remote.yaml").exists()),
            "entwickler": await hass.async_add_executor_job(entwickler),
            "altlasten": await hass.async_add_executor_job(altlasten)}


@websocket_api.websocket_command({vol.Required("type"): "esphomeremote/fw_liste"})
@websocket_api.require_admin
@websocket_api.async_response
async def ws_liste(hass: HomeAssistant, connection: websocket_api.ActiveConnection, msg: dict) -> None:
    connection.send_result(msg["id"], await liste(hass))


@websocket_api.websocket_command({vol.Required("type"): "esphomeremote/fw_installieren",
                                  vol.Required("dateien"): [str], vol.Required("port"): str,
                                  vol.Optional("wlan_nachher", default=0): vol.All(int, vol.Range(min=0, max=480)),
                                  vol.Optional("art", default=""): str})
@websocket_api.require_admin
@websocket_api.async_response
async def ws_installieren(hass: HomeAssistant, connection: websocket_api.ActiveConnection, msg: dict) -> None:
    port = msg["port"]
    bekannt = {g["datei"]: g for g in await hass.async_add_executor_job(alle_dateien)}
    geraete = [bekannt[d] for d in msg["dateien"] if d in bekannt]
    if not geraete or len(geraete) != len(msg["dateien"]):
        connection.send_error(msg["id"], "datei", "Unbekannte Firmware-Datei")
        return
    if port not in ("", "OTA"):
        try:
            ok = any(p.get("port") == port for p in await esp_ports(hass))
        except Exception:  # noqa: BLE001
            ok = False
        if not ok or len(geraete) != 1:
            connection.send_error(msg["id"], "port", f"{port} ist kein ESP32-USB-Port")
            return
    _, gesperrt = await _gesperrt(hass)
    if port and any(g["datei"] in gesperrt for g in geraete):
        connection.send_error(msg["id"], "gesperrt", "Gesperrt (z. B. Platine defekt) - erst entsperren")
        return
    # Warteschlange: laeuft schon einer, reiht sich dieser ein; fuer dieselbe Datei nicht doppelt
    if len(geraete) == 1 and (o := _offen(geraete[0]["datei"])) is not None and o["port"] == port:
        connection.send_result(msg["id"], {"job_id": o["job_id"], "schon": True, "platz": _platz(o)})
        return
    j = _starten(hass, geraete, port, msg["wlan_nachher"], msg["art"])
    connection.send_result(msg["id"], {"job_id": j["job_id"], "platz": _platz(j)})


def _platz(j: dict) -> int:
    """0 = laeuft, 1.. = so viele stehen davor (der laufende mitgezaehlt)."""
    if j["job_id"] == _lauf["id"]:
        return 0
    return (_reihe.index(j["job_id"]) if j["job_id"] in _reihe else len(_reihe)) + (1 if _lauf["id"] else 0)


def _starten(hass: HomeAssistant, geraete: list[dict], port: str, wlan_nachher: int = 0, art: str = "") -> dict:
    titel = (geraete[0].get("friendly") or geraete[0]["datei"]) if len(geraete) == 1 else f"{len(geraete)} Geraete"
    j = _job(titel, [g["datei"] for g in geraete], port, art)
    _reihe.append(j["job_id"])
    j["wlan_nachher"] = wlan_nachher   # Minuten WLAN nach dem Update (0 = nur fuers Update, 2026-10-29)
    hass.async_create_background_task(_ablauf(hass, j, geraete, port), f"{DOMAIN} firmware {j['job_id']}")
    # Remotes per WLAN: Stand laufend auf der Remote zeigen (Wartung & Tests)
    if port == "OTA":
        for g in geraete:
            if g["art"] == "remote":
                hass.async_create_background_task(_melden(hass, j, g), f"{DOMAIN} firmware status {g['name']}")
    return j


# ---------------------------------------------------------------------------------------------- Update von der Remote
_letzte_info: dict[str, float] = {}       # Geraet -> Zeit der letzten "Update da?"-Meldung (hoechstens alle 10 min)
_letzter_versuch: dict[str, float] = {}   # Geraet -> letzter Start eines vorgemerkten Updates


async def _an_remote(hass: HomeAssistant, g: dict, text: str, stufe: int) -> None:
    """Stand an die Remote (API-Aktion fw_status; aeltere Firmware ohne die Aktion: nichts)."""
    dienst = f"{g['name'].replace('-', '_')}_fw_status"
    text = _t(hass, text)   # Meldung auf dem Display in der Sprache von HA (2026-11-01)
    if not hass.services.has_service("esphome", dienst):
        return
    try:
        await asyncio.wait_for(hass.services.async_call("esphome", dienst, {"meldung": text[:300], "stufe": stufe},
                                                        blocking=True), 10)
    except Exception:  # noqa: BLE001 - Remote gerade weg (z. B. Neustart nach dem Hochladen)
        pass


def _klartext(schritt: str, name: str) -> str:
    t = schritt.removeprefix(f"{name}: ")
    return {"bauen": "Home Assistant baut die Firmware. Das dauert einige Minuten.",
            "bauen (2. Versuch)": "Home Assistant baut die Firmware (2. Versuch).",
            "bauen und installieren": "Firmware ist gebaut und wird gleich übertragen.",
            "bauen und installieren (2. Versuch)": "Firmware wird gleich übertragen (2. Versuch).",
            "Remote-Dateien aus der Vorlage erzeugen": "Update wird vorbereitet.",
            "WLAN fuer das Update einschalten": "WLAN wird für die Übertragung eingeschaltet.",
            "hochladen": "Firmware wird übertragen. Die Remote startet danach neu."}.get(
        t, t[:1].upper() + t[1:] + "." if t else "Update läuft.")


async def _melden(hass: HomeAssistant, j: dict, g: dict) -> None:
    """Waehrend des Auftrags: Stand an die Remote, bei Aenderung sofort, sonst jede Minute (haelt sie wach)."""
    name = g.get("friendly") or g["datei"]
    alt, zuletzt = None, 0.0
    while not j["fertig"]:
        if j.get("aktuell") == g["datei"]:
            text = _klartext(j.get("schritt") or "", name)
            if isinstance(j.get("progress"), (int, float)) and "übertragen" in text:
                text = f"Firmware wird übertragen: {int(j['progress'])} %. Die Remote startet danach neu."
            if text != alt or time.monotonic() - zuletzt > 60:
                alt, zuletzt = text, time.monotonic()
                await _an_remote(hass, g, text, 1)
        await asyncio.sleep(3)
    erg = j["ergebnisse"].get(g["datei"])
    if erg == "ok":
        await _vorgemerkt_entfernen(hass, g["datei"])
        await _an_remote(hass, g, "Fertig. Die Remote startet mit der neuen Firmware neu.", 2)
    elif erg is not None:
        await _an_remote(hass, g, f"Update fehlgeschlagen: {erg}", 3)


async def remote_update(hass: HomeAssistant, geraet: str, quelle: str) -> str | None:
    """Update einer Remote per WLAN starten. Rueckgabe: Fehlertext oder None."""
    g = next((x for x in await hass.async_add_executor_job(remote_dateien) if x["name"] == geraet), None)
    if g is None:
        return "unbekannte Remote"
    _, sp = await _speicher(hass)
    if g["datei"] in sp["gesperrt"]:
        await _an_remote(hass, g, "Im Konfigurator gesperrt (Firmware > Sperren) - erst dort entsperren.", 3)
        return "gesperrt"
    if (o := _offen(g["datei"])) is not None and o["port"] == "OTA":
        return None   # wartet oder laeuft schon fuer diese Remote
    if o is not None and o["port"] == "" and o["status"] == "wartet" and len(o["dateien"]) == 1:   # nur eigener Bau-Auftrag
        # Wartender Bau-Auftrag (vorgemerkt) - das Update per WLAN baut selbst: ersetzen statt doppelt (2026-11-06)
        o.update(fertig=True, status="fertig", schritt="Ersetzt durch das Update per WLAN", t_ende=time.time(), ausgeblendet=True,
                 abgebrochen=True)   # 2026-11-09: sonst wartete sein _ablauf fuer immer
        if o["job_id"] in _reihe:
            _reihe.remove(o["job_id"])
        await _anstossen()
    if any(not x["fertig"] for x in _jobs.values()):
        await _an_remote(hass, g, "Update ist eingereiht – es laufen noch andere Aufträge davor.", 1)
    _LOGGER.info("Firmware-Update fuer %s (%s)", geraet, quelle)
    _starten(hass, [g], "OTA")
    return None


async def _vorgemerkt_entfernen(hass: HomeAssistant, datei: str) -> None:
    st, sp = await _speicher(hass)
    if datei in sp["vorgemerkt"]:
        sp["vorgemerkt"].remove(datei)
        await st.async_save(sp)


async def _ereignis_update(hass: HomeAssistant, event) -> None:
    geraet = event.data.get("geraet") or ""
    fehler = await remote_update(hass, geraet, "Remote")
    if fehler:
        _LOGGER.info("Firmware-Update fuer %s nicht gestartet: %s", geraet, fehler)


async def _ereignis_verbunden(hass: HomeAssistant, event) -> None:
    """Remote ist (wieder) da: vorgemerktes Update starten, sonst hoechstens alle 10 min sagen, ob eins ansteht."""
    geraet = event.data.get("geraet") or ""
    g = next((x for x in await hass.async_add_executor_job(remote_dateien) if x["name"] == geraet), None)
    if g is None:
        return
    _, sp = await _speicher(hass)
    if g["datei"] in sp["vorgemerkt"] and _offen(g["datei"]) is None:
        # Vormerkung bleibt bis zum Erfolg (entfernt in _melden); nach einem Fehlschlag fruehestens nach 30 min neu
        if time.monotonic() - _letzter_versuch.get(geraet, -1e9) > 1800:
            _letzter_versuch[geraet] = time.monotonic()
            await asyncio.sleep(5)   # erst ankommen lassen (Einstellungen, Helligkeit ...)
            await remote_update(hass, geraet, "vorgemerkt")
            return
    if any(not x["fertig"] and g["datei"] in x["dateien"] for x in _jobs.values()):
        return
    if time.monotonic() - _letzte_info.get(geraet, -1e9) < 600:
        return
    _letzte_info[geraet] = time.monotonic()
    try:
        infos = {x.get("configuration"): x for x in (await dash(hass, "devices/list")).get("configured", [])}
    except Exception:  # noqa: BLE001
        return
    x = infos.get(g["datei"]) or {}
    da = bool(x.get("has_pending_changes")) and bool((x.get("runtime_state") or {}).get("deployed_config_hash"))
    await _an_remote(hass, g, "Ein Update ist verfügbar." if da else "Die Firmware ist aktuell.", 0)


@websocket_api.websocket_command({vol.Required("type"): "esphomeremote/fw_test_wiederholen",
                                  vol.Required("datei"): str})
@websocket_api.require_admin
@websocket_api.async_response
async def ws_test_wiederholen(hass: HomeAssistant, connection: websocket_api.ActiveConnection, msg: dict) -> None:
    f = next((x for x in await hass.async_add_executor_job(test_dateien) if x["datei"] == msg["datei"]), None)
    e = next((e for e in hass.config_entries.async_entries("esphome") if f and e.data.get("device_name") == f["name"]), None)
    knopf = _test_stand(hass, e)["knopf"] if e else None
    if knopf is None:
        connection.send_error(msg["id"], "test", "Platine ist nicht in Home Assistant eingebunden")
        return
    await hass.services.async_call("button", "press", {"entity_id": knopf}, blocking=True)
    connection.send_result(msg["id"], {"ok": True})


@websocket_api.websocket_command({vol.Required("type"): "esphomeremote/fw_vormerken",
                                  vol.Required("datei"): str, vol.Required("an"): bool})
@websocket_api.require_admin
@websocket_api.async_response
async def ws_vormerken(hass: HomeAssistant, connection: websocket_api.ActiveConnection, msg: dict) -> None:
    if msg["datei"] not in {g["datei"] for g in await hass.async_add_executor_job(remote_dateien)}:
        connection.send_error(msg["id"], "datei", "Nur Remotes lassen sich vormerken")
        return
    st, sp = await _speicher(hass)
    s = set(sp["vorgemerkt"])
    (s.add if msg["an"] else s.discard)(msg["datei"])
    sp["vorgemerkt"] = sorted(s)
    await st.async_save(sp)
    # Vormerken (2026-10-26): gleich bauen - das Aufspielen dauert dann nur noch das Hochladen, sobald die Remote
    # benutzt wird (Dock meldet sie wach) oder sich mit HA verbindet
    job = None
    if msg["an"] and _offen(msg["datei"]) is None:   # in die Warteschlange (2026-10-30), auch wenn gerade etwas laeuft
        g = next(x for x in await hass.async_add_executor_job(remote_dateien) if x["datei"] == msg["datei"])
        job = _starten(hass, [g], "", art="vorgemerkt")["job_id"]
    connection.send_result(msg["id"], {"vorgemerkt": sp["vorgemerkt"], "job_id": job})


@websocket_api.websocket_command({vol.Required("type"): "esphomeremote/fw_abbrechen", vol.Required("job_id"): str})
@websocket_api.require_admin
@websocket_api.async_response
async def ws_abbrechen(hass: HomeAssistant, connection: websocket_api.ActiveConnection, msg: dict) -> None:
    """Wartenden Auftrag aus der Warteschlange nehmen, laufenden abbrechen (2026-11-07: auch den Bau im Device Builder
    beenden); fertigen aus der Liste ausblenden."""
    j = _jobs.get(msg["job_id"])
    if j is not None and j["fertig"]:
        j["ausgeblendet"] = True
    elif j is not None and j["status"] == "laeuft":
        j["abgebrochen"] = True
        if dj := j.get("dash_job"):
            try:
                await dash(hass, "firmware/cancel", {"job_id": dj})
            except Exception as err:  # noqa: BLE001 - schon fertig o. ae.
                _LOGGER.debug("firmware/cancel %s: %s", dj, err)
        if (t := _tasks.get(j["job_id"])) is not None:
            t.cancel()
    elif j is None or j["status"] != "wartet":
        connection.send_error(msg["id"], "job", "Nur wartende Aufträge lassen sich herausnehmen")
        return
    else:
        j.update(abgebrochen=True, fertig=True, status="fehler", fehler="Aus der Warteschlange genommen", schritt="Herausgenommen",
                 t_ende=time.time(), ausgeblendet=True)
        if j["job_id"] in _reihe:
            _reihe.remove(j["job_id"])
        await _anstossen()
    connection.send_result(msg["id"], {"jobs": _schlange_liste(), "fertige": _fertige_liste()})


@websocket_api.websocket_command({vol.Required("type"): "esphomeremote/fw_verschieben", vol.Required("job_id"): str,
                                  vol.Required("wohin"): vol.In(["hoch", "runter", "oben", "unten"])})
@websocket_api.require_admin
@websocket_api.async_response
async def ws_verschieben(hass: HomeAssistant, connection: websocket_api.ActiveConnection, msg: dict) -> None:
    """Wartenden Auftrag in der Warteschlange verschieben (2026-11-05)."""
    i = msg["job_id"]
    if i not in _reihe:
        connection.send_error(msg["id"], "job", "Nur wartende Aufträge lassen sich verschieben")
        return
    n = _reihe.index(i)
    _reihe.remove(i)
    ziel = {"hoch": max(0, n - 1), "runter": min(len(_reihe), n + 1), "oben": 0, "unten": len(_reihe)}[msg["wohin"]]
    _reihe.insert(ziel, i)
    await _anstossen()
    connection.send_result(msg["id"], {"jobs": _schlange_liste(), "fertige": _fertige_liste()})


@websocket_api.websocket_command({vol.Required("type"): "esphomeremote/fw_schlange"})
@websocket_api.require_admin
@callback
def ws_schlange(hass: HomeAssistant, connection: websocket_api.ActiveConnection, msg: dict) -> None:
    connection.send_result(msg["id"], {"jobs": _schlange_liste(), "fertige": _fertige_liste()})


@websocket_api.websocket_command({vol.Required("type"): "esphomeremote/fw_job", vol.Required("job_id"): str})
@websocket_api.require_admin
@callback
def ws_job(hass: HomeAssistant, connection: websocket_api.ActiveConnection, msg: dict) -> None:
    j = _jobs.get(msg["job_id"])
    if j is None:
        connection.send_error(msg["id"], "job", "Unbekannter Auftrag")
        return
    connection.send_result(msg["id"], {k: (list(v)[-80:] if k == "log" else v) for k, v in j.items()})


@websocket_api.websocket_command({vol.Required("type"): "esphomeremote/fw_sperren",
                                  vol.Required("datei"): str, vol.Required("gesperrt"): bool})
@websocket_api.require_admin
@websocket_api.async_response
async def ws_sperren(hass: HomeAssistant, connection: websocket_api.ActiveConnection, msg: dict) -> None:
    st, sp = await _speicher(hass)
    s = set(sp["gesperrt"])
    (s.add if msg["gesperrt"] else s.discard)(msg["datei"])
    sp["gesperrt"] = sorted(s)
    await st.async_save(sp)
    connection.send_result(msg["id"], {"gesperrt": sorted(s)})


@websocket_api.websocket_command({vol.Required("type"): "esphomeremote/fw_entwickler", vol.Required("an"): bool})
@websocket_api.require_admin
@websocket_api.async_response
async def ws_entwickler(hass: HomeAssistant, connection: websocket_api.ActiveConnection, msg: dict) -> None:
    """Entwicklermodus an/aus: tools/remotes.py --entwickler schreibt die Einstellung und erzeugt die Remote-Dateien neu."""
    skript = ESPHOME_DIR / "tools" / "remotes.py"
    if not await hass.async_add_executor_job(skript.exists):
        connection.send_error(msg["id"], "entwickler", "Nur in der Entwickler-Fassung (tools/remotes.py fehlt)")
        return
    p = await asyncio.create_subprocess_exec("python3", str(skript), "--entwickler", "an" if msg["an"] else "aus",
                                             stdout=asyncio.subprocess.PIPE, stderr=asyncio.subprocess.STDOUT)
    out = (await p.communicate())[0].decode(errors="replace").strip()
    if p.returncode != 0:
        connection.send_error(msg["id"], "entwickler", out or "fehlgeschlagen")
        return
    connection.send_result(msg["id"], {"entwickler": msg["an"], "text": out})


# Paket-Dateien im Repo (2026-10-27 umbenannt; die alten Namen liefert das Repo vorerst weiter mit)
REMOTE_PAKET, REMOTE_PAKET_ALT = "esphomeremote-firmware.yaml", "open-remote-firmware.yaml"
DOCK_PAKET, DOCK_PAKET_ALT = "esphomeremote-dock-firmware.yaml", "open-dock-firmware.yaml"
GITHUB_PAKET = ("packages:\n  {k}:\n    url: https://github.com/Aggro600/ESPHomeRemote\n    ref: {z}\n"
                "    files: [{f}]\n    refresh: 0s\n")


def umstellen(datei: str, z: str = "stabil") -> str:
    """Alte Dock-/Remote-Datei auf die Firmware von GitHub umschreiben (2026-10-26). Die alte bleibt als <datei>.alt."""
    pfad = ESPHOME_DIR / datei
    t = pfad.read_text(encoding="utf-8")
    sub = lambda k, d: (re.search(rf"^\s+{k}:\s*\"?([^\"#\n]+?)\"?\s*(#.*)?$", t, re.M) or [None, d])[1].strip()
    datum = time.strftime("%Y-%m-%d")
    if "dock-base.yaml" in t or DOCK_PAKET in t or DOCK_PAKET_ALT in t or "dock-core.yaml" in t:
        name, fr = sub("name", pfad.stem), sub("friendly_name", pfad.stem)
        # Dock-Nachbau (2026-11-01): nur der Kern, Chip bleibt
        kern = "dock-core.yaml" in t
        paket = "esphomeremote-dock-core.yaml" if kern else DOCK_PAKET
        chip = (f"  dock_board: {sub('dock_board', 'esp32-c3-devkitm-1')}\n  dock_variant: {sub('dock_variant', 'esp32c3')}\n"
                if kern else "")
        neu = (f"# {fr} - umgestellt im Konfigurator ({datum}): Firmware von GitHub ({paket}, Zweig {z}).\n"
               f"substitutions:\n  name: {name}\n  friendly_name: {fr}\n" + chip +
               "  wifi_ssid:         !secret wifi_ssid\n  wifi_password:     !secret wifi_password\n"
               "  ota_pw:            !secret ota_pw\n  direkt_schluessel: !secret direkt_schluessel\n\n"
               + GITHUB_PAKET.format(k="basis", f=paket, z=z))
    elif REMOTE_PAKET in t or REMOTE_PAKET_ALT in t:
        dev = sub("device_name", pfad.stem)
        fr, ha = sub("friendly_name", dev), sub("ha_name", dev.replace("-", "_"))
        neu = (f"# {fr} - umgestellt im Konfigurator ({datum}): Firmware von GitHub (Zweig {z}).\n"
               f"substitutions:\n  device_name:   \"{dev}\"\n  friendly_name: \"{fr}\"\n  ha_name:       \"{ha}\"\n"
               "  wifi_ssid:         !secret wifi_ssid\n  wifi_password:     !secret wifi_password\n  ota_pw:            !secret ota_pw\n"
               "  ap_password:       !secret ap_password\n  direkt_schluessel: !secret direkt_schluessel\n"
               "  konfig_key:        !secret esphomeremote_key\n\n"
               + GITHUB_PAKET.format(k="firmware", f=REMOTE_PAKET, z=z)
               + "\nwifi:\n  ssid: !secret wifi_ssid\n  password: !secret wifi_password\n")
    else:
        raise ValueError("Keine Dock- oder Remote-Datei aus dem Repo")
    (ESPHOME_DIR / (datei + ".alt")).write_text(t, encoding="utf-8")
    pfad.write_text(neu, encoding="utf-8")
    return neu


@websocket_api.websocket_command({vol.Required("type"): "esphomeremote/fw_umstellen", vol.Required("datei"): str})
@websocket_api.require_admin
@websocket_api.async_response
async def ws_umstellen(hass: HomeAssistant, connection: websocket_api.ActiveConnection, msg: dict) -> None:
    bekannt = {g["datei"] for g in await hass.async_add_executor_job(alle_dateien)}
    if msg["datei"] not in bekannt:
        connection.send_error(msg["id"], "datei", "Unbekannte Datei")
        return
    try:
        await hass.async_add_executor_job(umstellen, msg["datei"], zweig())
    except (OSError, ValueError) as err:
        connection.send_error(msg["id"], "umstellen", str(err))
        return
    connection.send_result(msg["id"], {"ok": True, "sicherung": msg["datei"] + ".alt"})


class FirmwareView(HomeAssistantView):
    """Fertige Firmware (factory.bin, ab Adresse 0) - fuer USB im Browser (Web Serial) oder zum Herunterladen."""

    url = "/api/esphomeremote/firmware/{datei}"

    name = "api:esphomeremote:firmware"
    requires_auth = True

    def __init__(self, hass: HomeAssistant) -> None:
        self.hass = hass

    async def get(self, request, datei: str):
        from aiohttp import web

        if not any(f["datei"] == datei for f in await self.hass.async_add_executor_job(alle_dateien)):
            return web.Response(status=404, text="unbekannte Firmware")
        try:
            r = await dash(self.hass, "firmware/download_token", {"configuration": datei, "file": "firmware.factory.bin"})
            s = async_get_clientsession(self.hass)
            async with s.get(f"http://127.0.0.1:{await _port(self.hass)}/api/firmware/download",
                             params={"token": r["token"]}) as resp:
                if resp.status != 200:
                    return web.Response(status=resp.status, text="Firmware nicht verfuegbar - erst bauen")
                daten = await resp.read()
        except Exception as err:  # noqa: BLE001
            return web.Response(status=502, text=str(err))
        name = datei.removesuffix(".yaml") + ".factory.bin"
        return web.Response(body=daten, content_type="application/octet-stream",
                            headers={"Content-Disposition": f'attachment; filename="{name}"'})


# Alte Kopien im ESPHome-Ordner (2026-10-28, Tester: "menue: expected a dictionary" nach einem Update): ESPHome sucht
# Dateien eines GitHub-Pakets (Header, Schriften, frueher auch die Komponenten) ZUERST im ESPHome-Ordner des Nutzers
# und erst dann im Paket. Liegen dort alte Kopien von uns, baut das Update mit altem Code. Gilt nicht fuer den
# Entwickler-Stand (templates/remote.yaml) und nicht, solange eine Geraete-Datei den lokalen Stand noch einbindet.
KOMPONENTEN = ("atv_voice", "bluetooth_connection", "dock_direkt", "dock_hid", "espidf_ble_keyboard", "ft63x6", "ha_tunnel",
               "ili9341_i80", "lis3dh", "max17048", "menue", "network", "online_image", "sd_card", "tasten_konfig", "tca8418")
SCHRIFTEN = ("Audiowide-Regular.ttf", "mdi-subset.ttf")


def altlasten() -> list[str]:
    if (ESPHOME_DIR / "templates" / "remote.yaml").exists():
        return []
    for f in ESPHOME_DIR.glob("*.yaml"):
        t = _lesen(f)
        if "path: components" in t or "!include templates/" in t:
            return []
    out = [f"components/{k}" for k in KOMPONENTEN if (ESPHOME_DIR / "components" / k).is_dir()]
    out += sorted(f.name for f in ESPHOME_DIR.glob("*.h") if re.fullmatch(r"(esphomeremote|open-remote)-[\w-]+\.h", f.name))
    out += [f"fonts/{s}" for s in SCHRIFTEN if (ESPHOME_DIR / "fonts" / s).is_file()]
    return out


def altlasten_wegraeumen() -> str:
    ziel = ESPHOME_DIR / "archive" / f"esphomeremote-alt-{time.strftime('%Y%m%d-%H%M%S')}"
    for rel in altlasten():
        dst = ziel / rel
        dst.parent.mkdir(parents=True, exist_ok=True)
        (ESPHOME_DIR / rel).rename(dst)
    for leer in ("components", "fonts"):
        d = ESPHOME_DIR / leer
        if d.is_dir() and not any(d.iterdir()):
            d.rmdir()
    return str(ziel.relative_to(ESPHOME_DIR))


@websocket_api.websocket_command({vol.Required("type"): "esphomeremote/fw_aufraeumen"})
@websocket_api.require_admin
@websocket_api.async_response
async def ws_aufraeumen(hass: HomeAssistant, connection: websocket_api.ActiveConnection, msg: dict) -> None:
    ordner = await hass.async_add_executor_job(altlasten_wegraeumen)
    connection.send_result(msg["id"], {"ordner": ordner})


# Hardware-Test fuer alle (2026-12-10, Nutzer: "Warum soll der Hardware-Test nur lokal bleiben? ... Fuer Dock und
# Remote"): ohne Entwickler-Einrichtung legt der Konfigurator eine kleine Datei an, die den Test als Paket von GitHub
# holt (wie neue Remotes/Docks). Name/friendly_name stehen hier, damit test_dateien() sie findet.
TEST_PAKETE = {False: ("hardware-test.yaml", "remote-hardware-test", "Remote Hardware-Test", "esphomeremote-hardware-test.yaml"),
               True: ("dock-hardware-test.yaml", "dock-hardware-test", "Dock Hardware-Test", "esphomeremote-dock-hardware-test.yaml")}


def test_anlegen(dock: bool) -> str:
    datei, name, friendly, paket = TEST_PAKETE[dock]
    pfad = ESPHOME_DIR / datei
    if pfad.exists():
        raise ValueError(f"{datei} gibt es schon")
    try:
        sec = (ESPHOME_DIR / "secrets.yaml").read_text(encoding="utf-8")
    except OSError:
        sec = ""
    fehlt = [k for k in ("wifi_ssid", "wifi_password", "ota_pw", "ap_password") if not re.search(rf"^{k}\s*:", sec, re.M)]
    if fehlt:
        raise ValueError("In der secrets.yaml des ESPHome-Add-ons fehlen: " + ", ".join(fehlt) + " (siehe README, Schritt 3)")
    pfad.write_text(
        f"# {friendly} - angelegt im Konfigurator ({time.strftime('%Y-%m-%d')}). Test von GitHub (Zweig {zweig()}).\n"
        "# Danach die eigentliche Firmware wieder aufspielen. Die Datei kann liegen bleiben (fuer die naechste Platine).\n"
        f"esphome:\n  name: {name}\n  friendly_name: {friendly}\n\n"
        "substitutions:\n  wifi_ssid:     !secret wifi_ssid\n  wifi_password: !secret wifi_password\n"
        "  ota_pw:        !secret ota_pw\n  ap_password:   !secret ap_password\n\n"
        f"packages:\n  test:\n    url: https://github.com/Aggro600/ESPHomeRemote\n    ref: {zweig()}\n"
        f"    files: [{paket}]\n    refresh: 0s\n", encoding="utf-8")
    return datei


@websocket_api.websocket_command({vol.Required("type"): "esphomeremote/fw_test_anlegen", vol.Required("dock"): bool})
@websocket_api.require_admin
@websocket_api.async_response
async def ws_test_anlegen(hass: HomeAssistant, connection: websocket_api.ActiveConnection, msg: dict) -> None:
    try:
        datei = await hass.async_add_executor_job(test_anlegen, msg["dock"])
    except ValueError as err:
        connection.send_error(msg["id"], "test", str(err))
        return
    connection.send_result(msg["id"], {"datei": datei})


def registrieren(hass: HomeAssistant) -> None:
    for fn in (ws_liste, ws_installieren, ws_job, ws_abbrechen, ws_verschieben, ws_schlange, ws_sperren, ws_vormerken, ws_test_wiederholen, ws_entwickler, ws_umstellen, ws_aufraeumen, ws_test_anlegen):
        websocket_api.async_register_command(hass, fn)
    hass.http.register_view(FirmwareView(hass))

    async def update(event) -> None:
        await _ereignis_update(hass, event)

    async def verbunden(event) -> None:
        await _ereignis_verbunden(hass, event)

    hass.bus.async_listen("esphome.remote_update", update)
    hass.bus.async_listen("esphome.remote_verbunden", verbunden)

    # Vorgemerkt + Remote wird gerade benutzt (meldet sich ueber das Dock): jetzt aufspielen (2026-10-26). Vorher kam
    # das Update nur mit esphome.remote_verbunden - Remotes, die nur ueber das Dock reden, verbinden sich fast nie.
    from datetime import timedelta
    from homeassistant.helpers.event import async_track_time_interval

    async def wach_pruefen(_now) -> None:
        _, sp = await _speicher(hass)
        if not sp["vorgemerkt"]:
            return
        ds = hass.data.get(DOMAIN + "_dockstatus")
        for g in await hass.async_add_executor_job(remote_dateien):
            if g["datei"] not in sp["vorgemerkt"] or (_offen(g["datei"]) or {}).get("port") == "OTA":
                continue
            z = (ds.stand.get(g["name"]) or {}).get("zeit", 0) if ds else 0
            if time.time() - z > 45 or time.monotonic() - _letzter_versuch.get(g["name"], -1e9) < 600:
                continue
            _letzter_versuch[g["name"]] = time.monotonic()
            _LOGGER.info("Vorgemerktes Update fuer %s: Remote ist wach", g["name"])
            await remote_update(hass, g["name"], "vorgemerkt")
            return

    async_track_time_interval(hass, wach_pruefen, timedelta(seconds=30))
