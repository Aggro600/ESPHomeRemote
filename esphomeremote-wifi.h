// WLAN-Schnellstart (2026-09-30): Zugriff auf die Liste der WLAN-Netze (WiFiComponent::sta_),
// um die feste IP vor dem WLAN-Start abzuschalten (Schalter "WLAN-Schnellstart" -> DHCP).
// ESPHome bietet dafuer vor setup() keinen oeffentlichen Weg (get_sta() liefert dort noch nichts,
// die Klasse ist final). Standard-Kniff: explizite Template-Instanziierung darf private/protected
// Member benennen.
#pragma once
#include "esphome/components/wifi/wifi_component.h"
#include "esphome/core/hal.h"
#include "esphome/core/log.h"

#include <cstring>
#include <functional>
#include <string>
namespace wlan_zugriff {
struct Sta {
  using type = esphome::FixedVector<esphome::wifi::WiFiAP> esphome::wifi::WiFiComponent::*;
  friend type get(Sta);
};
template<typename Tag, typename Tag::type M> struct Rob {
  friend typename Tag::type get(Tag) { return M; }
};
template struct Rob<Sta, &esphome::wifi::WiFiComponent::sta_>;

// Entfernt die feste IP aus allen konfigurierten Netzen (-> DHCP). Nur vor dem WLAN-Start aufrufen.
inline void dhcp_statt_fester_ip() {
  auto *w = esphome::wifi::global_wifi_component;
  if (w == nullptr) return;
#ifdef USE_WIFI_MANUAL_IP   // ohne manual_ip in der YAML (IP vom Router) gibt es nichts abzuschalten
  for (auto &ap : w->*get(Sta{})) ap.set_manual_ip({});
#endif
}
// "Nur Bluetooth" (ha_tunnel, nur in den -halink-Konfigurationen): solange true, schaltet die Remote das WLAN
// nicht selbst ein (Aufwachen, Taste, Sparschalter). Sonst kaempfen Remote und Tunnel ums WLAN (2026-10-05).
inline bool g_nur_ble = false;
// Sprache ueber den Bluetooth-Tunnel (ha_tunnel, nur -halink): die -halink-Konfiguration setzt die Haken. Leer = aus.
inline std::function<bool()> g_link_voice_start;
// Sprache per HTTP ueber den Vermittler (2026-11-06, ha_tunnel voice_http_start): "assist" oder "durchsage" -
// WLAN, Bluetooth-Link oder Dock, was gerade geht. Nur mit der Bluetooth-Schicht (-halink) gesetzt.
inline std::function<bool(const char *)> g_http_voice_start;
inline std::function<void()> g_link_voice_stop;
// Home Assistant ueber den Bluetooth-Tunnel verbunden (ha_tunnel, nur -halink; Farbe des HA-Symbols). Leer = nie.
inline std::function<bool()> g_link_ha;
// Schalter "Nur Bluetooth" im Menue (Energie sparen): nur sichtbar, wenn der Tunnel den Haken setzt.
inline std::function<void(bool)> g_set_nur_ble;
// WLAN-Bedarf (2026-10-25, Funkkonzept "Dock, WLAN als Ausweg"): bei "WLAN aus" darf das WLAN bis g_bedarf_bis an
// sein - kein Dock eingerichtet oder erreicht, Sprache an HA, Firmware-Update. Die -halink-Konfiguration gibt es
// dem Tunnel als "WLAN erlaubt" weiter.
inline uint32_t g_bedarf_bis = 0;
// Neuer Bedarf (WLAN war aus): HA ueber das Dock vorwarnen, damit es sofort verbindet statt erst beim naechsten
// 15-s-Versuch (2026-10-25, Sprache an HA lief vorher in die 12-s-Frist). Gesetzt in remote.yaml.
inline std::function<void()> g_bedarf_neu;
// WLAN-Zustand (2026-10-29, Nutzer: "verwirrend"): Grund und Restzeit fuer Schnelleinstellungen, HA und Konfigurator.
// g_bedarf_grund: letzter Bedarf; g_fenster_*: naechstes Wartungsfenster (Dauer/Grund, vor script wartungsfenster setzen);
// g_still_bis: nach "WLAN jetzt aus" 10 min keinen automatischen Bedarf (sonst ging es bei Dock weg gleich wieder an).
inline const char *g_bedarf_grund = "";
inline uint32_t g_fenster_s = 180;
inline std::string g_fenster_grund = "Wartung";
inline std::string g_aktiv_grund = "Wartung";   // Grund des laufenden Fensters (Anzeige)
inline uint32_t g_still_bis = 0;
inline std::string g_zustand = "aus";   // aus | immer | geht aus | <Grund> (dann g_rest Sekunden)
inline uint32_t g_rest = 0;
// WLAN-Einschaltungen je Grund (2026-12-08, Nutzer: wie oft Notanker/Uhrzeit wirklich anspringen). Nur mit dem
// Entwicklermodus gesetzt (remote-dev-tests.yaml), geht dann im Dock-Stand als "z" an HA. Leer = aus.
inline std::string g_ein_text;
inline void fenster(uint32_t sek, const char *grund) { g_fenster_s = sek; g_fenster_grund = grund; }
// Kurzname fuer die Kachel der Schnelleinstellungen
inline const char *kurz(const std::string &g) {
  if (g.find("kein Dock") != std::string::npos) return "kein Dock";
  if (g.find("Dock") != std::string::npos) return "Dock weg";
  if (g.find("Sprache") != std::string::npos) return "Sprache";
  if (g.find("Konfiguration") != std::string::npos || g.find("Bild") != std::string::npos) return "Laden";
  if (g == "Konfigurator") return "Konfig.";
  if (g == "von Hand") return "an";
  return g.c_str();
}
inline void bedarf(uint32_t ms, const char *grund) {
  if ((int32_t) (esphome::millis() - g_still_bis) < 0 && strstr(grund, "Sprache") == nullptr) return;
  const uint32_t bis = esphome::millis() + ms;
  const bool neu = (int32_t) (esphome::millis() - g_bedarf_bis) >= 0;
  if (neu || (int32_t) (bis - g_bedarf_bis) > 0) { g_bedarf_bis = bis; g_bedarf_grund = grund; }
  if (neu) {
    ESP_LOGI("wlan", "WLAN-Bedarf: %s (%u s)", grund, (unsigned) (ms / 1000));
    if (g_bedarf_neu) g_bedarf_neu();
  }
}
inline bool bedarf_aktiv() { return g_bedarf_bis != 0 && (int32_t) (esphome::millis() - g_bedarf_bis) < 0; }
}  // namespace wlan_zugriff

// WLAN-Einschaltungen je Grund (2026-12-08): nur benutzt vom Entwickler-Paket (remote-dev-tests.yaml, interval), sonst
// wird nichts davon gebaut. RTC-Speicher: bleibt ueber Tiefschlaf und Neustart, weg erst ohne Strom.
#include <algorithm>
#include <ctime>
#include "esp_attr.h"
namespace wlan_zaehler {
struct Eintrag { char n[24]; uint16_t c; };
static const int MAX = 12;
static RTC_NOINIT_ATTR Eintrag g_e[MAX];
static RTC_NOINIT_ATTR uint32_t g_magic;
static RTC_NOINIT_ATTR uint32_t g_seit;
inline bool neu = false;
inline bool ok() { return g_magic == 0x57A1C0DEu; }
inline void reset() { memset(g_e, 0, sizeof(g_e)); g_seit = 0; g_magic = 0x57A1C0DEu; wlan_zugriff::g_ein_text.clear(); neu = true; }
inline std::string text() {
  if (!ok()) reset();
  if (g_seit == 0 && ::time(nullptr) > 1700000000) g_seit = (uint32_t) ::time(nullptr);
  int idx[MAX], n = 0;
  for (int i = 0; i < MAX; i++) if (g_e[i].c) idx[n++] = i;
  std::sort(idx, idx + n, [](int a, int b) { return g_e[a].c > g_e[b].c; });
  std::string t;
  for (int k = 0; k < n; k++) {
    char b[40]; snprintf(b, sizeof(b), "%s%s %u", t.empty() ? "" : ", ", g_e[idx[k]].n, (unsigned) g_e[idx[k]].c);
    if (t.size() + strlen(b) > 200) break;
    t += b;
  }
  if (t.empty()) t = "keine";
  if (g_seit) { time_t s = g_seit; struct tm lt; localtime_r(&s, &lt); char b[32]; strftime(b, sizeof(b), " (seit %d.%m. %H:%M)", &lt); t += b; }
  wlan_zugriff::g_ein_text = t;
  return t;
}
inline void zaehlen(const char *grund) {
  if (!ok()) reset();
  int frei = -1;
  for (int i = 0; i < MAX; i++) {
    if (g_e[i].c && strncmp(g_e[i].n, grund, sizeof(g_e[i].n) - 1) == 0) { if (g_e[i].c < 65535) g_e[i].c++; frei = -2; break; }
    if (!g_e[i].c && frei == -1) frei = i;
  }
  if (frei == -1) { strncpy(g_e[MAX - 1].n, "andere", sizeof(g_e[0].n)); frei = -3; g_e[MAX - 1].c++; }
  if (frei >= 0) { strncpy(g_e[frei].n, grund, sizeof(g_e[frei].n) - 1); g_e[frei].n[sizeof(g_e[frei].n) - 1] = 0; g_e[frei].c = 1; }
  text();
  neu = true;
}
}  // namespace wlan_zaehler

// Funkweg-Anzeige der Schnelleinstellungen (2026-10-31): Bluetooth-Geraete der Docks aus dem Dock-Stand ("bt",
// HA zustand.py): Dock -> Plaetze [Name, verbunden]. Index = Platz am Dock. Leer = (noch) nichts bekannt.
#include <map>
#include <utility>
#include <vector>
namespace funkweg {
inline std::map<std::string, std::vector<std::pair<std::string, bool>>> g_bt;
inline uint32_t g_bt_ms = 0;   // zuletzt bekommen
inline bool g_liste = false;   // Geraeteliste aufgeklappt
inline int32_t g_qs_top = -1;   // Uhr-Popup: festgehaltene Oberkante (2026-11-27), -1 = beim naechsten Oeffnen mittig
inline uint32_t g_wlan_scharf = 0;   // WLAN-Kachel bei "Update": Ausschalten braucht einen zweiten Tipp binnen 3 s (2026-11-20)
inline uint32_t g_dock_scharf = 0;   // Dock-Kachel: erster Tipp (Ausschalten braucht einen zweiten binnen 3 s)
}  // namespace funkweg

#include <string>
#include "lvgl.h"
// ---- Schnellerer Seitenaufbau beim Start (2026-09-30) ------------------------------------------
// LVGL 9.5: jedes Label, dessen Text sich aendert, haengt einen Rueckruf an das DISPLAY
// (LV_EVENT_UPDATE_LAYOUT_COMPLETED), der erst beim naechsten Layout-Durchlauf wieder entfernt wird.
// Beim Booten entstehen ~600 Labels, bevor je ein Layout laeuft -> die Liste wird lang, und JEDES
// Display-Ereignis (LV_EVENT_REFR_REQUEST bei jeder Stil-/Layout-Aenderung) laeuft sie komplett ab:
// quadratischer Aufwand, gemessen 4,3 s fuer den Seitenaufbau. Ein unsichtbares Label am Ende jeder
// Seite ruft diese Funktion beim Erzeugen auf (text: !lambda) und arbeitet die Liste ab -> 1,15 s.
inline std::string lv_label_rueckrufe_leeren() {
  lv_display_t *d = lv_display_get_default();
  if (d != nullptr) lv_display_send_event(d, LV_EVENT_UPDATE_LAYOUT_COMPLETED, nullptr);
  return std::string();
}
