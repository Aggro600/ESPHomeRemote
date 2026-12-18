"""OPEN-REMOTE: eigene Fassung von ESPHome-bluetooth_connection, je ESPHome-Version eine Variante (v2027_1, v2026_12, v2026_11).
Die C++-Dateien schalten per ESPHOME_VERSION_CODE um, dieses Modul per esphome.const.__version__."""
import importlib
import re

from esphome.const import __version__ as _ESPHOME_VERSION

_m = re.match(r"(\d+)\.(\d+)", _ESPHOME_VERSION)
_VERSION = (int(_m.group(1)), int(_m.group(2))) if _m else (0, 0)
_MODUL = next(name for ab, name in [((2027, 1), 'v2027_1'), ((2026, 12), 'v2026_12'), (None, 'v2026_11')] if ab is None or _VERSION >= ab)
_mod = importlib.import_module("." + _MODUL, __package__)
globals().update({k: v for k, v in vars(_mod).items() if not (k.startswith("__") and k.endswith("__"))})
