"""ESPHome-Entitaeten der Remotes/Docks in der HA-Sprache benennen (2026-12-16, Issue #12)."""
from __future__ import annotations

import json


def _geraet(hass, name: str, hersteller: str = "aggro600"):
    from homeassistant.helpers import device_registry as dr
    from pytest_homeassistant_custom_component.common import MockConfigEntry

    ce = MockConfigEntry(domain="esphome", data={"device_name": name}, unique_id=f"mac-{name}")
    ce.add_to_hass(hass)
    d = dr.async_get(hass).async_get_or_create(config_entry_id=ce.entry_id, identifiers={("esphome", name)},
                                               manufacturer=hersteller, model="esphomeremote", name=name)
    return ce, d


async def test_tabelle_vollstaendig(integration_pfad):
    """Jeder Entitaetsname aus den Firmware-Vorlagen hat eine englische Uebersetzung (neue Entitaet -> hier eintragen)."""
    import re
    tab = json.loads((integration_pfad / "frontend" / "i18n" / "entities.en.json").read_text(encoding="utf-8"))
    wurzel = integration_pfad.parent.parent   # /config (esphome/templates) oder das Repo (templates)
    vorlagen = next((w for w in (wurzel / "esphome" / "templates", wurzel / "templates") if w.is_dir()), None)
    namen = set()
    for f in ("remote.yaml", "remote-halink.yaml", "dock-base.yaml", "dock-core.yaml", "dock-board.yaml"):
        p = (vorlagen / f) if vorlagen else wurzel / "fehlt"
        if not p.exists():
            continue
        for zeile in p.read_text(encoding="utf-8").splitlines():
            m = re.match(r'\s+(?:- )?name:\s*"?([^"#\n]+?)"?\s*(?:#.*)?$', zeile)
            if m and not m.group(1).startswith(("!lambda", "${", "aggro600.")) and "remotename" not in m.group(1):
                namen.add(m.group(1).strip())
    if not namen:
        return   # Vorlagen nicht im Testbaum
    fehlt = sorted(n for n in namen if n not in tab)
    assert not fehlt, f"entities.en.json: keine Uebersetzung fuer {fehlt[:10]}"
    assert not [v for v in tab.values() if re.search(r"[äöüß]", v)], "Umlaute in entities.en.json"


async def test_englisch_bestehende_nur_anzeigename(hass):
    from homeassistant.helpers import entity_registry as er

    from custom_components.esphomeremote import entity_namen

    hass.config.language = "en"
    ce, d = _geraet(hass, "remote-wz-test")
    reg = er.async_get(hass)
    reg.async_get_or_create("sensor", "esphome", "akku", config_entry=ce, device_id=d.id, original_name="Akkustand",
                            suggested_object_id="remote_wz_test_akkustand")
    reg.async_get_or_create("sensor", "esphome", "eigen", config_entry=ce, device_id=d.id, original_name="Laufzeit",
                            suggested_object_id="remote_wz_test_laufzeit")
    reg.async_update_entity("sensor.remote_wz_test_laufzeit", name="Meine Laufzeit")
    tab = {"en": {"Akkustand": "Battery level", "Laufzeit": "Uptime"}}
    assert entity_namen.anwenden(hass, tab) == 1
    e = reg.async_get("sensor.remote_wz_test_akkustand")
    assert e.name == "Battery level" and e.entity_id == "sensor.remote_wz_test_akkustand"   # ID bleibt
    assert reg.async_get("sensor.remote_wz_test_laufzeit").name == "Meine Laufzeit"   # Nutzername bleibt

    # zurueck auf Deutsch: unsere Namen verschwinden, der des Nutzers bleibt
    hass.config.language = "de"
    assert entity_namen.anwenden(hass, tab) == 1
    assert reg.async_get("sensor.remote_wz_test_akkustand").name is None
    assert reg.async_get("sensor.remote_wz_test_laufzeit").name == "Meine Laufzeit"


async def test_fremde_geraete_unberuehrt(hass):
    from homeassistant.helpers import entity_registry as er

    from custom_components.esphomeremote import entity_namen

    hass.config.language = "en"
    ce, d = _geraet(hass, "kueche", hersteller="jemand")
    reg = er.async_get(hass)
    reg.async_get_or_create("sensor", "esphome", "x", config_entry=ce, device_id=d.id, original_name="Akkustand",
                            suggested_object_id="kueche_akkustand")
    assert entity_namen.anwenden(hass, {"en": {"Akkustand": "Battery level"}}) == 0
    assert reg.async_get("sensor.kueche_akkustand").name is None


async def test_neue_entitaet_englische_id(hass):
    from homeassistant.helpers import entity_registry as er

    from custom_components.esphomeremote import entity_namen
    from custom_components.esphomeremote.dock_entitaeten import aufloesen

    hass.config.language = "en"
    hass.data.pop(entity_namen._DATEN, None)
    entity_namen.einrichten(hass)
    await hass.async_block_till_done()
    ce, d = _geraet(hass, "remote-wz-neu")
    reg = er.async_get(hass)
    reg.async_get_or_create("sensor", "esphome", "akku", config_entry=ce, device_id=d.id, original_name="Akkustand",
                            suggested_object_id="remote_wz_neu_akkustand")
    await hass.async_block_till_done()
    e = reg.async_get("sensor.remote_wz_neu_battery_level")
    assert e is not None and e.name == "Battery level"
    # die Integration findet sie weiter ueber die uebliche (deutsche) ID
    assert aufloesen(hass, "sensor.remote_wz_neu_akkustand") == "sensor.remote_wz_neu_battery_level"


async def test_deutsch_neue_entitaet_unveraendert(hass):
    from homeassistant.helpers import entity_registry as er

    from custom_components.esphomeremote import entity_namen

    hass.config.language = "de"
    hass.data.pop(entity_namen._DATEN, None)
    entity_namen.einrichten(hass)
    await hass.async_block_till_done()
    ce, d = _geraet(hass, "remote-wz-de")
    reg = er.async_get(hass)
    reg.async_get_or_create("sensor", "esphome", "akku", config_entry=ce, device_id=d.id, original_name="Akkustand",
                            suggested_object_id="remote_wz_de_akkustand")
    await hass.async_block_till_done()
    e = reg.async_get("sensor.remote_wz_de_akkustand")
    assert e is not None and e.name is None
