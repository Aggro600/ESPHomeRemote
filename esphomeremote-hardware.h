// Hardware-Varianten (2026-12-14): OMOTE Rev5 und OpenRemote Rev6, Display von BuyDisplay oder Adafruit.
//
// Beide Platinen sind bis auf das Mikrofon (nur Rev6) und den Dock-Ladeeingang (nur Rev6) gleich verdrahtet.
// Unterschiede, um die sich die Firmware kuemmert:
//   - Display: BuyDisplay ER-TFT028A2-4 (IPS) braucht umgekehrte Farben, das Adafruit-Panel 2770 nicht. Sein Touch
//     liefert ab und zu Geistertipps - dafuer die strenge Pruefung im Touch-Treiber (wie OpenRemote-Firmware 3.20/3.21).
//   - Mikrofon: fehlt auf Rev5. Automatik misst nach dem Start einmal kurz; ohne Mikrofon sind Sprache, Spektrum und
//     Mikrofon-Taste gesperrt (der Schalter "Mikrofon" in den Einstellungen bleibt, wie er ist - er laeuft im Abgleich).
// Globals: hw_display (0 BuyDisplay, 1 Adafruit), hw_mic (0 automatisch, 1 vorhanden, 2 nicht vorhanden),
//          mic_erkannt (0 noch nicht gemessen, 1 gefunden, 2 kein Signal). Alle je Remote, nie im Abgleich.
// Notfall: Rot + Blau 5 s halten schaltet das Display um (falls die Farben nach dem Flashen nicht stimmen).
#pragma once

#include <esp_system.h>

namespace gesten { inline void hinweis(const std::string &text); }   // esphomeremote-gestures.h, spaeter eingebunden

namespace hw {

static const char *const TAG = "hardware";

inline bool adafruit() { return hw_display->value() == 1; }
inline bool mic_da() {
  const int m = hw_mic->value();
  return m == 1 || (m == 0 && mic_erkannt->value() != 2);
}

// Kurztext fuer die Remote und den Konfigurator
inline const char *display_name() { return adafruit() ? "Adafruit" : "BuyDisplay"; }
// Display-Chip (2026-12-15): beim Kaltstart erkannt (ili9341_i80 chip_erkennen_). Angezeigt nur, wenn es nicht der
// uebliche ILI9341 ist - fuer alle bisherigen Remotes aendert sich nichts.
inline bool st7789() { return main_display->chip() == 1; }
inline std::string display_text() { return std::string(display_name()) + (st7789() ? " · ST7789" : ""); }
inline const char *mic_text() {
  switch (hw_mic->value()) {
    case 1: return "Vorhanden";
    case 2: return "Nicht vorhanden";
    default: return mic_erkannt->value() == 2 ? "Auto: fehlt" : mic_erkannt->value() == 1 ? "Auto: gefunden" : "Auto";
  }
}

// Farben und Touch-Pruefung passend zum Display. Vor dem Display-Start (on_boot 260) setzt das nur die Startwerte.
inline void anzeige_anwenden() {
  main_display->farben_umkehren(!adafruit());
  main_touch->set_streng(adafruit());
}

// Kurze Meldung oben auf dem Display (Toast der Gesten-Anzeige)
inline void melden(const std::string &t) { gesten::hinweis(t); }

inline void display_setzen(int v, bool melden_ja) {
  v = v == 1 ? 1 : 0;
  if (hw_display->value() != v) {
    hw_display->value() = v;
    global_preferences->sync();
  }
  anzeige_anwenden();
  ESP_LOGI(TAG, "Display: %s", display_name());
  if (melden_ja) melden(std::string("Display: ") + display_name());
}

// ---------------------------------------------------------------- Mikrofon-Erkennung
// Ein echtes MEMS-Mikrofon rauscht immer (auch im stillen Raum aendern sich die unteren Bits staendig). Ohne
// Mikrofon liegt die Datenleitung fest (Rev5: SD-MISO, gleicher Pin) - alle Proben gleich, meist 0 oder -1.
struct MicTest {
  bool registriert{false}, laeuft{false};
  uint32_t n{0}, wechsel{0};
  int32_t mn{0}, mx{0}, letzt{0};
};
inline MicTest &mt() { static MicTest m; return m; }

inline void mic_test_daten(const std::vector<uint8_t> &d) {
  auto &m = mt();
  if (!m.laeuft) return;
  for (size_t i = 0; i + 3 < d.size(); i += 4) {
    int32_t v;
    memcpy(&v, &d[i], 4);
    v >>= 8;
    if (m.n == 0) { m.mn = m.mx = m.letzt = v; }
    if (v < m.mn) m.mn = v;
    if (v > m.mx) m.mx = v;
    if (v != m.letzt) m.wechsel++;
    m.letzt = v;
    m.n++;
  }
}

// Darf jetzt gemessen werden? Nicht waehrend Sprache, Musik-Anzeige oder SD-Karte (teilen sich die Leitungen).
inline bool mic_test_noetig() {
  if (hw_mic->value() != 0 || mic_erkannt->value() == 1) return false;
  // Schon als "fehlt" gemessen: nur nach einem echten Einschalten/Neustart noch einmal, nicht bei jedem Aufwachen
  if (mic_erkannt->value() == 2 && esp_reset_reason() == ESP_RST_DEEPSLEEP) return false;
  return true;
}
inline bool mic_test_moeglich() {
  return !sdkarte->is_mounted() && !voice->mic_blocked() && remote_mic->is_stopped() && !voice->is_streaming() &&
         !ha_voice->is_running();
}
inline void mic_test_start() {
  auto &m = mt();
  if (!m.registriert) {
    m.registriert = true;
    remote_mic->add_data_callback([](const std::vector<uint8_t> &d) { mic_test_daten(d); });
  }
  m.n = m.wechsel = 0;
  m.laeuft = true;
  remote_mic->start();
}
// Ergebnis: true = es gab Daten (gemessen), false = Mikrofon lieferte gar nichts (spaeter noch einmal)
inline bool mic_test_ende() {
  auto &m = mt();
  m.laeuft = false;
  remote_mic->stop();
  if (m.n < 1000) {
    ESP_LOGW(TAG, "Mikrofon-Erkennung: zu wenig Proben (%u) - naechster Start", (unsigned) m.n);
    return false;
  }
  const bool da = (m.mx - m.mn) > 40 && m.wechsel > m.n / 20;
  ESP_LOGI(TAG, "Mikrofon-Erkennung: %s (%u Proben, Spanne %d, %u Wechsel)", da ? "Mikrofon gefunden" : "kein Signal",
           (unsigned) m.n, (int) (m.mx - m.mn), (unsigned) m.wechsel);
  const int neu = da ? 1 : 2;
  if (mic_erkannt->value() != neu) {
    mic_erkannt->value() = neu;
    global_preferences->sync();
  }
  return true;
}

// ---------------------------------------------------------------- Notfall-Kombination Rot + Blau
static const uint8_t K_ROT = 23, K_BLAU = 21;
static const uint32_t KOMBI_MS = 5000;
struct Kombi {
  bool rot{false}, blau{false};
  uint32_t seit{0};
  bool erledigt{false};
};
inline Kombi &kb() { static Kombi k; return k; }

// Aus on_key, fuer jede Taste. Loest aus, sobald beide 5 s gehalten sind (Pruefung in pruefen(), aus dem Takt).
inline void taste(int code, bool gedrueckt) {
  auto &k = kb();
  if (code == K_ROT) k.rot = gedrueckt;
  else if (code == K_BLAU) k.blau = gedrueckt;
  else return;
  if (k.rot && k.blau) {
    if (k.seit == 0) {
      k.seit = millis() | 1;
      k.erledigt = false;
    }
  } else {
    k.seit = 0;
  }
}
inline void pruefen() {
  auto &k = kb();
  if (k.seit == 0 || k.erledigt || millis() - k.seit < KOMBI_MS) return;
  k.erledigt = true;
  ESP_LOGI(TAG, "Rot + Blau gehalten: Display umschalten");
  display_setzen(adafruit() ? 0 : 1, true);
}

}  // namespace hw
