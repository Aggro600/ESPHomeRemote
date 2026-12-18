"""Tasten-Konfigurator: Belegung der Remote-Tasten zur Laufzeit (aus Home Assistant).

Gegenstueck in HA: custom_components/esphomeremote (Panel "Fernbedienung").
Die Ausfuehrung der einzelnen Schritte (BLE, HA, Remote-Funktionen, IR) steckt im
YAML-Header esphomeremote-keys.h, weil sie an YAML-ids haengt.
"""
import esphome.codegen as cg
import esphome.config_validation as cv
from esphome.components import socket, text_sensor
from esphome.const import CONF_ID

AUTO_LOAD = ["json", "text_sensor", "remote_base"]

tk_ns = cg.esphome_ns.namespace("tasten_konfig")
kb_ns = cg.esphome_ns.namespace("espidf_ble_keyboard")
EspidfBleKeyboard = kb_ns.class_("EspidfBleKeyboard", cg.Component)
rt_ns = cg.esphome_ns.namespace("remote_transmitter")
RemoteTransmitter = rt_ns.class_("RemoteTransmitterComponent", cg.Component)
DockDirekt = cg.esphome_ns.namespace("dock_direkt").class_("DockDirekt", cg.Component)
TastenKonfig = tk_ns.class_("TastenKonfig", cg.Component)

CONFIG_SCHEMA = cv.All(cv.Schema(
    {
        cv.GenerateID(): cv.declare_id(TastenKonfig),
        cv.Required("host"): cv.string,
        cv.Required("key"): cv.string,
        cv.Optional("long_ms", default=400): cv.int_range(100, 3000),
        cv.Optional("dbl_ms", default=160): cv.int_range(50, 1000),
        cv.Optional("status"): cv.use_id(text_sensor.TextSensor),
        cv.Optional("transfer"): cv.use_id(text_sensor.TextSensor),
        cv.Required("keyboard"): cv.use_id(EspidfBleKeyboard),
        cv.Optional("transmitter"): cv.use_id(RemoteTransmitter),
        # Direkter Funkweg zum Dock (components/dock_direct, 2026-10-18)
        cv.Optional("direkt"): cv.use_id(DockDirekt),
    }
).extend(cv.COMPONENT_SCHEMA),
    # Eigener HTTP-Download (esp_http_client) + Reserve fuer online_image/http_request, die
    # sich bei ESPHome nicht anmelden: sonst ist der Socket-Pool (Standard 10) mit API-Clients voll
    # und jeder Download scheitert mit ESP_ERR_HTTP_CONNECT.
    socket.consume_sockets(3, "key_config"),
)


async def to_code(config):
    # ESP-IDF 6 (ESPHome 2026.12, GCC 15) auf Xtensa (Remote = ESP32-S3): grosse Funktionen der Remote liegen sonst zu
    # weit von ihrem Literal-Pool weg ("l32r: literal target out of range") - Literale in den Code-Abschnitt legen.
    try:
        from esphome.components.esp32 import get_esp32_variant, idf_version

        if idf_version() >= cv.Version(6, 0, 0) and get_esp32_variant() in ("ESP32", "ESP32S2", "ESP32S3"):
            # add_build_flag reicht ab 2026.12 nur -D/-W/-Wl weiter; C++-Flags gehen ungefiltert durch
            cg.add_cxx_build_flag("-mtext-section-literals")
    except (ImportError, KeyError, AttributeError):
        pass
    var = cg.new_Pvariable(config[CONF_ID])
    await cg.register_component(var, config)
    cg.add(var.set_host(config["host"]))
    cg.add(var.set_key(config["key"]))
    cg.add(var.set_times(config["long_ms"], config["dbl_ms"]))
    kb = await cg.get_variable(config["keyboard"])
    cg.add(var.set_keyboard(kb))
    if "transmitter" in config:
        tx = await cg.get_variable(config["transmitter"])
        cg.add(var.set_transmitter(tx))
        cg.add_define("TK_USE_IR")
    if "direkt" in config:
        cg.add(var.set_direkt(await cg.get_variable(config["direkt"])))
        cg.add_define("TK_USE_DIREKT")
    if "transfer" in config:
        tt = await cg.get_variable(config["transfer"])
        cg.add(var.set_transfer(tt))
    if "status" in config:
        ts = await cg.get_variable(config["status"])
        cg.add(var.set_status(ts))
