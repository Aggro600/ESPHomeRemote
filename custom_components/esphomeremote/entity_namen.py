"""Englische Namen fuer die ESPHome-Entitaeten der Remotes und Docks (2026-12-16, Issue #12: "the esphome entries are
not translated at all").

Die Firmware benennt ihre Entitaeten deutsch. Diese Namen bleiben die festen Schluessel: Home Assistant bildet daraus die
unique_id (<mac>/0/<plattform>/<Name>) und die uebliche entity_id, ueber die dock_entitaeten.aufloesen() alles findet.
Die Firmware umzubenennen hiesse fuer jede bestehende Installation neue Entitaeten (Verlauf, Automationen weg).

Stattdessen, nur wenn Home Assistant NICHT auf Deutsch laeuft:
  - Anzeigename: im Entity-Registry `name` auf Englisch (frontend/i18n/entities.<sprache>.json) - aber nur, solange
    der Nutzer keinen eigenen vergeben hat (name leer oder gleich unserer Uebersetzung). Wechselt HA auf Deutsch,
    nimmt der naechste Start unsere Namen wieder weg.
  - entity_id: nur bei NEU angelegten Entitaeten (Registry-Ereignis "create") die englische, z. B.
    sensor.remote_wz_gast_battery_level statt ..._akkustand. Bestehende entity_ids bleiben, sonst brechen Automationen.
Erkannt werden Remotes und Docks am Hersteller "aggro600" (esphome: project: name: aggro600.esphomeremote[-dock]).
"""
from __future__ import annotations

import json
import logging
from pathlib import Path

from homeassistant.core import Event, HomeAssistant, callback
from homeassistant.helpers import device_registry as dr, entity_registry as er
from homeassistant.util import slugify

from .i18n import sprache

_LOGGER = logging.getLogger(__name__)
_PFAD = Path(__file__).parent / "frontend" / "i18n"
HERSTELLER = "aggro600"
_DATEN = "esphomeremote_entity_namen"


def _tabelle(sp: str) -> dict[str, str]:
    try:
        return json.loads((_PFAD / f"entities.{sp}.json").read_text(encoding="utf-8"))
    except (OSError, ValueError):
        return {}


def _alle_tabellen() -> dict[str, dict[str, str]]:
    """Alle Sprachen (zum Aufraeumen nach einem Sprachwechsel)."""
    out = {}
    for p in _PFAD.glob("entities.*.json"):
        out[p.name.split(".")[1]] = _tabelle(p.name.split(".")[1])
    return out


def _unser(reg_d: dr.DeviceRegistry, e: er.RegistryEntry) -> bool:
    if e.platform != "esphome" or not e.device_id or not e.original_name or e.translation_key:
        return False
    d = reg_d.async_get(e.device_id)
    return d is not None and d.manufacturer == HERSTELLER


def anwenden(hass: HomeAssistant, tabellen: dict[str, dict[str, str]]) -> int:
    """Anzeigenamen aller bestehenden Entitaeten setzen bzw. (Deutsch) zuruecknehmen. Rueckgabe: Anzahl Aenderungen."""
    sp = sprache(hass)
    tab = tabellen.get(sp, {}) if sp != "de" else {}
    unsere = {v for t in tabellen.values() for v in t.values()}   # Namen, die von uns stammen (jede Sprache)
    reg, reg_d = er.async_get(hass), dr.async_get(hass)
    n = 0
    for e in list(reg.entities.values()):
        if not _unser(reg_d, e):
            continue
        soll = tab.get(e.original_name)
        if soll == e.original_name:
            soll = None
        if e.name == soll:
            continue
        if e.name is not None and e.name not in unsere:
            continue   # eigener Name des Nutzers: nie anfassen
        reg.async_update_entity(e.entity_id, name=soll)
        n += 1
    return n


def einrichten(hass: HomeAssistant) -> None:
    """Beim Start: bestehende Namen abgleichen, neue Entitaeten beim Anlegen englisch benennen."""
    if hass.data.get(_DATEN):
        return
    hass.data[_DATEN] = True

    async def _start() -> None:
        tabellen = await hass.async_add_executor_job(_alle_tabellen)
        n = anwenden(hass, tabellen)
        if n:
            _LOGGER.info("ESPHome-Entitaeten: %d Anzeigenamen an die HA-Sprache angepasst", n)
        if sprache(hass) == "de":
            return
        tab = tabellen.get(sprache(hass), {})

        @callback
        def _neu(ev: Event) -> None:
            if ev.data.get("action") != "create":
                return
            reg, reg_d = er.async_get(hass), dr.async_get(hass)
            e = reg.async_get(ev.data["entity_id"])
            if e is None or not _unser(reg_d, e):
                return
            en = tab.get(e.original_name)
            if not en or en == e.original_name:
                return
            aend: dict = {"name": en} if e.name is None else {}
            # uebliche entity_id (<domain>.<geraet>_<deutscher name>) -> englische; abweichende (Bereich davor) bleiben
            ce = hass.config_entries.async_get_entry(e.config_entry_id) if e.config_entry_id else None
            g = str((ce.data.get("device_name") if ce else "") or "").replace("-", "_")
            if g and e.entity_id == f"{e.domain}.{g}_{slugify(e.original_name)}":
                neu_id = f"{e.domain}.{g}_{slugify(en)}"
                if reg.async_get(neu_id) is None and hass.states.get(neu_id) is None:
                    aend["new_entity_id"] = neu_id
            if aend:
                reg.async_update_entity(e.entity_id, **aend)

        hass.bus.async_listen(er.EVENT_ENTITY_REGISTRY_UPDATED, _neu)

    hass.async_create_task(_start())
