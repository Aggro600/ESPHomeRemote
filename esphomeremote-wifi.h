// WLAN-Schnellstart (2026-09-30): Zugriff auf die Liste der WLAN-Netze (WiFiComponent::sta_),
// um die feste IP vor dem WLAN-Start abzuschalten (Schalter "WLAN-Schnellstart" -> DHCP).
// ESPHome bietet dafuer vor setup() keinen oeffentlichen Weg (get_sta() liefert dort noch nichts,
// die Klasse ist final). Standard-Kniff: explizite Template-Instanziierung darf private/protected
// Member benennen.
#pragma once
#include "esphome/components/wifi/wifi_component.h"
#include "esphome/core/hal.h"
#include "esphome/core/log.h"
#include "esphome/core/version.h"

#include <cstdio>
#include <cstring>
#include <functional>
#include <string>
#include <esp_idf_version.h>
#if ESP_IDF_VERSION_MAJOR >= 6
// ESP-IDF 6 (ESPHome 2026.12) deklariert open_memstream nicht mehr, die C-Bibliothek hat es weiter (PM-Bericht in
// remote-dev-tests.yaml)
extern "C" FILE *open_memstream(char **, size_t *);
#endif
namespace wlan_zugriff {
struct Sta {
#if ESPHOME_VERSION_CODE >= VERSION_CODE(2026, 12, 0)   // ab ESPHome 2026.12 feste Groesse statt FixedVector
  using type = esphome::StaticVector<esphome::wifi::WiFiAP, WIFI_NETWORK_COUNT> esphome::wifi::WiFiComponent::*;
#else
  using type = esphome::FixedVector<esphome::wifi::WiFiAP> esphome::wifi::WiFiComponent::*;
#endif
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

// Funk-Messung (Entwicklermodus, 2026-12-08, Nutzer: Bluetooth oder ESP-NOW zum Dock?). remote-dev-tests.yaml misst nach
// jedem Start: wann das Dock per ESP-NOW zuerst bestaetigt hat, wann Bluetooth bereit war / zuerst warb / zuerst mit
// einem Geraet verbunden war (ms seit Start). Mit Schalter "Entwicklung: Funk-Messung" weckt sich die Remote zusaetzlich
// alle timer_s Sekunden selbst (dunkel), hoechstens 40-mal. RTC_DATA: bleibt ueber den Tiefschlaf, weg nach Reset.
namespace funkmess {
struct E { uint8_t grund; uint16_t ack, stack, werb, verb; };   // 0xFFFF = kam nicht
static const int MAX = 40;
static RTC_DATA_ATTR uint32_t timer_s = 0;
static RTC_DATA_ATTR uint32_t timer_wecken = 0;
static RTC_DATA_ATTR uint32_t n = 0;
static RTC_DATA_ATTR E e[MAX];
inline std::string text;   // fuer HA (Dock-Stand "m" und Sensor)
inline void reset() { n = 0; timer_wecken = 0; text.clear(); }
inline const char *gname(uint8_t g) { return g == 1 ? "T" : g == 2 ? "K" : g == 3 ? "B" : g == 4 ? "L" : "S"; }
// Median/Min/Max eines Feldes ueber alle Messungen, die es hatten
inline std::string stat(const char *name, uint16_t E::*f) {
  std::vector<uint16_t> v;
  const int m = (int) std::min<uint32_t>(n, MAX);
  for (int i = 0; i < m; i++) if (e[i].*f != 0xFFFF) v.push_back(e[i].*f);
  char b[64];
  if (v.empty()) { snprintf(b, sizeof(b), "%s -", name); return b; }
  std::sort(v.begin(), v.end());
  snprintf(b, sizeof(b), "%s %u (%u-%u, %u/%d)", name, (unsigned) v[v.size() / 2], (unsigned) v.front(), (unsigned) v.back(), (unsigned) v.size(), m);
  return b;
}
inline void merken(const E &x) {
  e[n % MAX] = x;
  n++;
  if (x.grund == 1 && ++timer_wecken >= MAX) timer_s = 0;   // genug: Timer-Wecken aus
  char b[48];
  auto z = [](uint16_t v) { return v == 0xFFFF ? std::string("-") : std::to_string(v); };
  snprintf(b, sizeof(b), " | zuletzt %s %s/%s/%s/%s", gname(x.grund), z(x.ack).c_str(), z(x.stack).c_str(), z(x.werb).c_str(), z(x.verb).c_str());
  int nt = 0; for (int i = 0; i < (int) std::min<uint32_t>(n, MAX); i++) if (e[i].grund == 1) nt++;
  text = std::to_string(n) + "x (T" + std::to_string(nt) + "): " + stat("ESP-NOW-ACK", &E::ack) + ", " + stat("BT-Stack", &E::stack) + ", " + stat("BT-Werbung", &E::werb) + ", " +
         stat("BT-verb.", &E::verb) + b;
  if (text.size() > 250) text.resize(250);
}
}  // namespace funkmess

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
