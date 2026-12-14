"""Hardware-Variante je Remote (2026-12-14): Display BuyDisplay/Adafruit und Mikrofon (Rev5/Rev6) haengen am Geraet -
sie laufen im Abgleich nie mit und werden nicht auf neue Remotes kopiert."""
from __future__ import annotations

from custom_components.esphomeremote.defaults import EINST_STANDARD
from custom_components.esphomeremote.sync import GERAET, Sync, ohne_geraet


def test_ohne_geraet_entfernt_hardware():
    werte = {"disp_bri": 80, "hw_display": 1, "hw_mic": 2, "mic_erkannt": 2, "ps_deep": True}
    assert ohne_geraet(werte) == {"disp_bri": 80, "ps_deep": True}
    assert ohne_geraet(None) == {}


def test_hardware_nicht_im_standard():
    assert not set(GERAET) & set(EINST_STANDARD)


class _Kd:
    def __init__(self):
        self.data = {}
        self.devices = ["a", "b"]


def test_abgleich_filtert_hardware_auch_wenn_angewaehlt():
    s = Sync(_Kd())
    s.d["aus"] = []   # alles angewaehlt
    assert s._filtern({"hw_display": 1, "hw_mic": 0, "mic_erkannt": 1, "kbd_bri": 40}) == {"kbd_bri": 40}
