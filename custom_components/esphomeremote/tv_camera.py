"""Kamera als Overlay auf dem Fernseher ueber die eigene Streamer-App (2026-11-01).

Nutzer: "Kamera-Popup wie HA TV Dashboard, aber mit unserer App - nur als Overlay, das laufende Video (YouTube ...)
darf nicht pausieren; verschiedene Groessen und (fast) Vollbild."

Die App (Bedienungshilfe-Dienst) legt ein Overlay-Fenster ueber alles, das nie den Fokus nimmt. Darin eine kleine
Webseite, die das Video holt:
  1. WebRTC (kaum Verzoegerung): die Seite schickt ihr SDP-Angebot an /api/esphomeremote/tvkamera/<geheim>/offer,
     HA reicht es an die Kamera weiter (wie das Frontend: Camera.async_handle_async_webrtc_offer, z. B. go2rtc/Frigate)
     und gibt Antwort + ICE-Kandidaten zurueck. Kein HA-Zugangsschluessel auf dem Fernseher - nur das Geheimnis in der
     Adresse, das HA bei jedem Aufruf per ADB mitgibt (neu nach jedem HA-Start).
  2. HLS (ein paar Sekunden Verzoegerung): /hls liefert die Stream-Adresse von HA (traegt ihr eigenes Token).
  3. Standbilder: /bild liefert ein JPEG der Kamera (alle 1-2 s neu geladen).
Gesteuert per ADB: am broadcast -a de.esphomeremote.streamer.CAMERA ... (features.py, Dienst kamera_tv).
"""
from __future__ import annotations

import asyncio
import logging
import secrets
import uuid

from aiohttp import web

from homeassistant.components.http import HomeAssistantView
from homeassistant.core import HomeAssistant

_LOGGER = logging.getLogger(__name__)
DOMAIN = "esphomeremote"
GEHEIM = secrets.token_urlsafe(24)
PFAD = f"/api/{DOMAIN}/tvkamera"


def basis_url(hass: HomeAssistant, host: str) -> str:
    return f"http://{host}{PFAD}/{GEHEIM}"


def _kamera(hass: HomeAssistant, entity_id: str):
    comp = hass.data.get("camera")
    return comp.get_entity(entity_id) if comp is not None else None


async def _offer(hass: HomeAssistant, entity_id: str, sdp: str) -> dict:
    from homeassistant.components import camera as cam

    c = _kamera(hass, entity_id)
    if c is None:
        return {"fehler": f"{entity_id} nicht gefunden"}
    typen = getattr(getattr(c, "camera_capabilities", None), "frontend_stream_types", set()) or set()
    if not any(str(t).lower().endswith("web_rtc") or str(t) == "web_rtc" for t in typen):
        return {"fehler": "Kamera kann kein WebRTC"}
    sid = uuid.uuid4().hex
    fertig = asyncio.Event()
    antwort: dict = {"kandidaten": [], "sitzung": sid}
    letzter = {"t": 0.0}
    loop = asyncio.get_running_loop()

    def nachricht(m) -> None:
        name = type(m).__name__
        if name == "WebRTCAnswer":
            antwort["sdp"] = m.answer
        elif name == "WebRTCCandidate":
            k = m.candidate
            if isinstance(k, str):
                antwort["kandidaten"].append({"candidate": k, "sdpMLineIndex": 0})
            else:
                antwort["kandidaten"].append({"candidate": getattr(k, "candidate", ""), "sdpMid": getattr(k, "sdp_mid", None),
                                             "sdpMLineIndex": getattr(k, "sdp_m_line_index", 0)})
        elif name == "WebRTCError":
            antwort["fehler"] = f"{getattr(m, 'code', '')} {getattr(m, 'message', '')}".strip()
            fertig.set()
        letzter["t"] = loop.time()

    try:
        await c.async_handle_async_webrtc_offer(sdp, sid, nachricht)
    except Exception as err:  # noqa: BLE001
        return {"fehler": f"WebRTC: {err}"}
    # Antwort abwarten, dann noch Kandidaten sammeln, bis 0,5 s keiner mehr kam (hoechstens 3 s)
    ende = loop.time() + 3.0
    while loop.time() < ende and not fertig.is_set():
        if "sdp" in antwort and loop.time() - letzter["t"] > 0.5:
            break
        await asyncio.sleep(0.05)
    if "sdp" not in antwort and "fehler" not in antwort:
        antwort["fehler"] = "keine Antwort von der Kamera"
    return antwort


async def _leiste_laden(hass: HomeAssistant) -> None:
    """Zuletzt gesehene Endzeiten der Leisten-Sensoren aus dem Speicher (einmal nach dem Start): nach einem HA-Neustart
    steht z. B. die Bambu-Endzeit sofort auf "unknown", und der Recorder zeichnet sie nicht unbedingt auf."""
    if DOMAIN + "_leiste_zuletzt" in hass.data:
        return
    from homeassistant.helpers.storage import Store   # noqa: PLC0415
    from homeassistant.util import dt as dt_util   # noqa: PLC0415
    store = hass.data[DOMAIN + "_leiste_store"] = Store(hass, 1, DOMAIN + "_leiste")
    merk = {}
    for eid, v in ((await store.async_load()) or {}).items():
        if ende := dt_util.parse_datetime(str(v.get("ende") or "")):
            merk[eid] = {"dauer": int(v.get("dauer") or 0), "ende": ende}
    hass.data.setdefault(DOMAIN + "_leiste_zuletzt", merk)


def _leiste_merken(hass: HomeAssistant, eid: str, dauer: int, ende) -> None:
    merk = hass.data.setdefault(DOMAIN + "_leiste_zuletzt", {})
    alt = merk.get(eid)
    merk[eid] = {"dauer": dauer, "ende": ende}
    store = hass.data.get(DOMAIN + "_leiste_store")
    # Speichern nur, wenn sich die Endzeit um mehr als eine Minute verschiebt (sie wird alle 30 s abgefragt)
    if store and (not alt or abs((alt["ende"] - ende).total_seconds()) > 60):
        store.async_delay_save(lambda: {k: {"dauer": v["dauer"], "ende": v["ende"].isoformat()} for k, v in merk.items()}, 10)


def _leiste(hass: HomeAssistant, kamera: str) -> dict:
    """Leiste fuer diese Kamera (Konfigurator: Kamera auf dem Fernseher, je Kamera "Leiste"): Restzeit (s), Dauer (s),
    Anteil 0..1, Endzeit als Text, Lage. {} = keine Leiste. Fertig seit mehr als 2 h: ausgeblendet."""
    f = hass.data.get(DOMAIN + "_funktionen")
    if f is None:
        return {}
    cfg = next((((k.get("kameras") or {}).get(kamera) or {}) for _, k in f._tvs()
                if ((k.get("kameras") or {}).get(kamera) or {}).get("leiste")), None)
    if not cfg:
        return {}
    st = hass.states.get(cfg["leiste"])
    if st is None:
        return {}
    from .widgets import countdown, timer_eintrag, uhrzeit_text   # noqa: PLC0415
    from homeassistant.util import dt as dt_util   # noqa: PLC0415
    if st.entity_id.startswith("timer."):
        rest, dauer, _n = timer_eintrag(st)
        if st.state == "idle":
            return {}
        from datetime import timedelta   # noqa: PLC0415
        ende = dt_util.utcnow() + timedelta(seconds=rest)
        c = {"rest": rest, "dauer": dauer, "ende": ende, "anteil": (1 - rest / dauer) if dauer else 0}
        laeuft = st.state == "active"
    else:
        c = countdown(hass, st)
        merk = hass.data.setdefault(DOMAIN + "_leiste_zuletzt", {})
        if c is not None:
            _leiste_merken(hass, st.entity_id, c["dauer"], c["ende"])
        elif st.state in ("unknown", "unavailable", ""):
            # Nach dem Ende leeren manche Integrationen die Endzeit (Bambu Lab: "unknown"). Dann bis 2 h danach
            # "Fertig" zeigen (2026-12-09, Nutzer sah die Leiste und die Druckbetttemperatur danach nicht mehr):
            # Endzeit = zuletzt gesehene, sonst der Zeitpunkt, zu dem der Sensor leer wurde.
            alt = merk.get(st.entity_id)
            if alt:
                c = {"rest": 0, "dauer": alt["dauer"], "ende": min(alt["ende"], st.last_changed), "anteil": 1.0}
        if c is None:
            return {}
        laeuft = c["rest"] > 0
        if not laeuft and (dt_util.utcnow() - c["ende"]).total_seconds() > 7200:
            return {}
    aus = {"rest": c["rest"], "dauer": c["dauer"], "anteil": round(c["anteil"], 4), "ende": uhrzeit_text(c["ende"]),
           "laeuft": laeuft, "pause": st.state == "paused", "lage": cfg.get("leiste_lage") or "bottom"}
    if wert := _leiste_wert(hass, cfg):
        aus["wert"] = wert
    return aus


def _leiste_wert(hass: HomeAssistant, cfg: dict) -> dict | None:
    """Zusatzwert neben der Leiste (2026-12-08, z. B. Druckbetttemperatur): {"name", "text", "wann"} oder None.
    Name = Entitaetsname ohne Geraet (Druckbetttemperatur), Zahlen ohne Nachkommastellen ab 10."""
    eid = cfg.get("leiste_wert")
    st = hass.states.get(eid) if eid else None
    if st is None or st.state in ("unknown", "unavailable", ""):
        return None
    from homeassistant.helpers import entity_registry as er   # noqa: PLC0415
    ein = er.async_get(hass).async_get(eid)
    name = (ein and (ein.name or ein.original_name)) or st.attributes.get("friendly_name") or eid
    text = st.state
    try:
        z = float(st.state)
        text = f"{z:.0f}" if abs(z) >= 10 or z == int(z) else f"{z:.1f}".replace(".", ",")
    except ValueError:
        pass
    if einheit := st.attributes.get("unit_of_measurement"):
        text += ("" if einheit == "%" else " ") + einheit
    return {"name": str(name)[:30], "text": text[:20], "wann": cfg.get("leiste_wert_wann") or "fertig"}


class TvKameraView(HomeAssistantView):
    """Ohne HA-Anmeldung (der Fernseher hat keinen Schluessel) - geschuetzt durch das Geheimnis in der Adresse."""

    url = PFAD + "/{geheim}/{art}"
    name = f"api:{DOMAIN}:tvkamera"
    requires_auth = False

    def __init__(self, hass: HomeAssistant) -> None:
        self.hass = hass

    async def post(self, request: web.Request, geheim: str, art: str) -> web.Response:
        if not secrets.compare_digest(geheim, GEHEIM):
            return web.Response(status=404)
        if art == "offer":
            try:
                d = await request.json()
            except ValueError:
                return web.json_response({"fehler": "kein JSON"}, status=400)
            e, sdp = str(d.get("kamera") or ""), str(d.get("sdp") or "")
            if not e.startswith("camera.") or not sdp:
                return web.json_response({"fehler": "kamera/sdp fehlt"}, status=400)
            return web.json_response(await _offer(self.hass, e, sdp))
        if art == "schluss":
            try:
                d = await request.json()
            except ValueError:
                d = {}
            c = _kamera(self.hass, str(d.get("kamera") or ""))
            if c is not None and d.get("sitzung"):
                try:
                    c.close_webrtc_session(str(d["sitzung"]))
                except Exception:  # noqa: BLE001
                    pass
            return web.json_response({"ok": True})
        return web.Response(status=404)

    async def get(self, request: web.Request, geheim: str, art: str) -> web.Response:
        if not secrets.compare_digest(geheim, GEHEIM):
            return web.Response(status=404)
        e = request.query.get("kamera", "")
        if not e.startswith("camera."):
            return web.Response(status=400)
        if art == "bild":
            from homeassistant.components.camera import async_get_image

            try:
                b = await async_get_image(self.hass, e, timeout=8)
            except Exception as err:  # noqa: BLE001
                return web.Response(status=503, text=str(err))
            return web.Response(body=b.content, content_type=b.content_type or "image/jpeg",
                                headers={"Cache-Control": "no-store"})
        if art == "leiste":   # Fortschritts-Leiste im Kamerabild (2026-12-08)
            await _leiste_laden(self.hass)
            return web.json_response(_leiste(self.hass, e), headers={"Cache-Control": "no-store"})
        if art == "hls":
            from homeassistant.components.camera import async_request_stream

            try:
                url = await async_request_stream(self.hass, e, "hls")
            except Exception as err:  # noqa: BLE001
                return web.json_response({"fehler": str(err)})
            return web.json_response({"url": url})
        return web.Response(status=404)


# ---------------------------------------------------------------- je Fernseher (2026-11-05)
# Basis <PFAD>/<geheim>/t/<tv>: Einstellungen dieses Fernsehers. Bildquelle "sub" + go2rtc-Adresse: Bild direkt von
# go2rtc, und zwar vom Substream (<kamera>_sub, sonst eigener go2rtc-Name der Kamera, sonst <kamera>). Grund: der
# MagentaTV Stick (Gen 2) dekodiert die 2560x1920 des Hauptstreams nicht - WebRTC verbunden, aber kein Bild, nur das
# Play-Symbol der WebView. Sonst ("voll") wie bisher ueber die Kamera in Home Assistant.
_STREAMS: dict[str, tuple[float, set]] = {}


async def _go2rtc_streams(hass: HomeAssistant, basis: str) -> set:
    import time
    from homeassistant.helpers.aiohttp_client import async_get_clientsession

    t, namen = _STREAMS.get(basis, (0.0, set()))
    if time.monotonic() - t < 60:
        return namen
    try:
        async with async_get_clientsession(hass).get(f"{basis}/api/streams", timeout=5) as r:
            namen = set((await r.json(content_type=None)) or {})
    except Exception:  # noqa: BLE001
        pass
    _STREAMS[basis] = (time.monotonic(), namen)
    return namen


def _tv_einst(hass: HomeAssistant, tv: str) -> dict | None:
    f = hass.data.get(DOMAIN + "_funktionen")
    return f._tv_cfg("" if tv == "_" else tv) if f is not None else None


async def _quelle(hass: HomeAssistant, k: dict, e: str) -> str:
    obj = e.split(".", 1)[1]
    eigen = ((k.get("kameras") or {}).get(e) or {}).get("src") or ""
    namen = await _go2rtc_streams(hass, k["go2rtc"].rstrip("/"))
    for n in (f"{obj}_sub", f"{eigen}_sub" if eigen else "", eigen, obj):
        if n and n in namen:
            return n
    return eigen or obj


class TvKameraTvView(TvKameraView):
    url = PFAD + "/{geheim}/t/{tv}/{art}"
    name = f"api:{DOMAIN}:tvkamera_tv"

    def _sub(self, tv: str) -> dict | None:
        k = _tv_einst(self.hass, tv)
        return k if k and k.get("quelle") == "sub" and k.get("go2rtc") else None

    async def post(self, request: web.Request, geheim: str, tv: str, art: str) -> web.Response:
        k = self._sub(tv)
        if k is None or art != "offer" or not secrets.compare_digest(geheim, GEHEIM):
            return await super().post(request, geheim, art)
        from homeassistant.helpers.aiohttp_client import async_get_clientsession

        try:
            d = await request.json()
        except ValueError:
            return web.json_response({"fehler": "kein JSON"}, status=400)
        e, sdp = str(d.get("kamera") or ""), str(d.get("sdp") or "")
        if not e.startswith("camera.") or not sdp:
            return web.json_response({"fehler": "kamera/sdp fehlt"}, status=400)
        src = await _quelle(self.hass, k, e)
        try:
            async with async_get_clientsession(self.hass).post(f"{k['go2rtc'].rstrip('/')}/api/webrtc", params={"src": src},
                                                               json={"type": "offer", "sdp": sdp}, timeout=10) as r:
                a = await r.json(content_type=None)
        except Exception as err:  # noqa: BLE001
            return web.json_response({"fehler": f"go2rtc: {err}"})
        if not isinstance(a, dict) or not a.get("sdp"):
            return web.json_response({"fehler": f"go2rtc: {str(a)[:200]}"})
        return web.json_response({"sdp": a["sdp"], "kandidaten": [], "sitzung": ""})

    async def get(self, request: web.Request, geheim: str, tv: str, art: str) -> web.Response:
        k = self._sub(tv)
        if k is None or art not in ("hls", "bild") or not secrets.compare_digest(geheim, GEHEIM):
            return await super().get(request, geheim, art)
        e = request.query.get("kamera", "")
        if not e.startswith("camera."):
            return web.Response(status=400)
        src, basis = await _quelle(self.hass, k, e), k["go2rtc"].rstrip("/")
        if art == "hls":
            return web.json_response({"url": f"{basis}/api/stream.m3u8?src={src}"})
        from homeassistant.helpers.aiohttp_client import async_get_clientsession

        try:
            async with async_get_clientsession(self.hass).get(f"{basis}/api/frame.jpeg", params={"src": src}, timeout=8) as r:
                body = await r.read()
        except Exception as err:  # noqa: BLE001
            return web.Response(status=503, text=str(err))
        return web.Response(body=body, content_type="image/jpeg", headers={"Cache-Control": "no-store"})


def einrichten(hass: HomeAssistant) -> None:
    hass.http.register_view(TvKameraView(hass))
    hass.http.register_view(TvKameraTvView(hass))
