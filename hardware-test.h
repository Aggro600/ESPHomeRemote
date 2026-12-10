// Hardware-Test (hardware-test.yaml, vorher platinen-test.yaml): Auswertung der Tastenpruefung (ptest) und der
// uebrigen Bauteile (hwt).
// Tastentabelle aus esphomeremote-docs/esphomeremote-project-status.md, Leitungsnamen aus der Rev6-Netzliste:
// Zeile r -> SW_E, SW_D, SW_C, SW_B, SW_A (r = 0..4), Spalte c -> SW_1..SW_5 (c = 0..4).
#pragma once
#include <string>
#include "esphome/core/hal.h"
#include "esphome/core/log.h"

namespace ptest {

struct Taste {
  uint8_t code;
  const char *s;
  const char *name;
};

static const Taste TASTEN[] = {
    {5, "S25", "Stop"},          {4, "S24", "Rewind"},         {2, "S22", "Play"},
    {11, "S16", "Forward"},      {3, "S23", "Menü"},          {31, "S6", "Info"},
    {14, "S19", "D-Pad hoch"},   {35, "S10", "D-Pad runter"},  {15, "S20", "D-Pad links"},
    {32, "S7", "D-Pad rechts"},  {34, "S9", "OK"},             {13, "S18", "Zurück"},
    {41, "S1", "Return"},        {33, "S8", "Lauter"},         {43, "S3", "Leiser"},
    {44, "S4", "Stumm"},         {42, "S2", "Kanal hoch"},     {22, "S12", "Kanal runter"},
    {45, "S5", "Aufnahme"},      {23, "S13", "Rot"},           {25, "S15", "Grün"},
    {24, "S14", "Gelb"},         {21, "S11", "Blau"},          {102, "S17", "Ein/Aus"},
};
static const int ANZAHL = sizeof(TASTEN) / sizeof(TASTEN[0]);

struct Stand {
  uint32_t ok{0};                // Bit i = Taste i mindestens einmal sauber gedrueckt
  uint32_t unten{0};             // Bit i = Taste i gerade gedrueckt
  uint32_t seit[ANZAHL]{};       // Zeitpunkt des Drueckens
  uint16_t anzahl[ANZAHL]{};     // wie oft gedrueckt
  uint16_t kurz[ANZAHL]{};       // Druecke unter 40 ms - Kontakt prellt/wackelt
};
inline Stand &st() { static Stand s; return s; }

inline int index_von(uint8_t code) {
  for (int i = 0; i < ANZAHL; i++)
    if (TASTEN[i].code == code) return i;
  return -1;
}

inline std::string leitungen(uint8_t code) {
  if (code == 102) return "SW_PWR";
  const int r = (code - 1) / 10, c = (code - 1) % 10;
  char b[16];
  snprintf(b, sizeof(b), "SW_%c + SW_%d", 'E' - r, c + 1);
  return b;
}

inline int geprueft() { return __builtin_popcount(st().ok); }

// Stand je Taste fuer den Konfigurator (Reihenfolge wie TASTEN): 1 = ok, 0 = fehlt, w = wackelt (nur zu kurze
// Druecke), k = klemmt (seit > 10 s unten)
inline std::string stand() {
  std::string out;
  for (int i = 0; i < ANZAHL; i++) {
    const Stand &s = st();
    if ((s.unten & (1u << i)) && esphome::millis() - s.seit[i] > 10000) out += 'k';
    else if (s.ok & (1u << i)) out += '1';
    else if (s.kurz[i]) out += 'w';
    else out += '0';
  }
  return out;
}

inline std::string fehlende() {
  std::string out;
  for (int i = 0; i < ANZAHL; i++) {
    if (st().ok & (1u << i)) continue;
    if (!out.empty()) out += ", ";
    out += TASTEN[i].s;
    out += " ";
    out += TASTEN[i].name;
  }
  return out.empty() ? "keine" : out;
}

// Fallen ALLE Tasten einer Leitung aus, liegt es an der Leitung bzw. am TCA8418, nicht an den Tastern.
inline std::string leitungs_hinweis() {
  std::string out;
  auto pruefe = [&](const char *name, bool (*gehoert)(uint8_t)) {
    int n = 0, fehlt = 0;
    for (int i = 0; i < ANZAHL; i++) {
      if (TASTEN[i].code == 102 || !gehoert(TASTEN[i].code)) continue;
      n++;
      if (!(st().ok & (1u << i))) fehlt++;
    }
    if (n > 1 && fehlt == n) {
      if (!out.empty()) out += ", ";
      out += name;
    }
  };
  static const char *zeilen[] = {"SW_E", "SW_D", "SW_C", "SW_B", "SW_A"};
  static const char *spalten[] = {"SW_1", "SW_2", "SW_3", "SW_4", "SW_5"};
  static int k;
  for (k = 0; k < 5; k++) pruefe(zeilen[k], [](uint8_t c) { return (c - 1) / 10 == k; });
  for (k = 0; k < 5; k++) pruefe(spalten[k], [](uint8_t c) { return (c - 1) % 10 == k; });
  return out;
}


// ---- Gesten wie in der Remote-Firmware (2026-11-30): einzeln / doppelt / lang ----------------------------------
// Zeiten wie templates/remote.yaml (key_long_ms, key_dbl_ms): lang feuert schon beim Halten, doppelt, wenn der zweite
// Druck derselben Taste hoechstens DOPPEL_MS nach dem Loslassen beginnt, sonst nach dieser Wartezeit einzeln.
static const uint32_t LANG_MS = 400, DOPPEL_MS = 160;
struct Geste {
  int unten{-1};        // gehaltene Taste (Index) oder -1
  uint32_t ab{0};       // seit wann gehalten
  bool erledigt{false}; // dieser Druck ist schon als lang/doppelt gemeldet
  int wartet{-1};       // losgelassen, wartet auf einen zweiten Druck
  uint32_t los{0}, dauer{0};
  bool neu{false};      // Ergebnis noch nicht angezeigt
  int taste{-1}, art{0};  // art 0 einzeln, 1 lang, 2 doppelt
  uint32_t ms{0}, nr{0};
};
inline Geste &ge() { static Geste g; return g; }
static const char *const ART[] = {"einzeln", "lang", "doppelt"};

inline void geste_melden(int i, int art, uint32_t ms) {
  Geste &g = ge();
  g.neu = true; g.taste = i; g.art = art; g.ms = ms; g.nr++;
  ESP_LOGI("geste", "Nr. %u  %-3s %-13s %s (%u ms)", (unsigned) g.nr, TASTEN[i].s, TASTEN[i].name, ART[art], (unsigned) ms);
}
inline void geste_druck(int i, uint32_t jetzt) {
  Geste &g = ge();
  if (g.wartet >= 0) {
    if (g.wartet == i && jetzt - g.los <= DOPPEL_MS) {
      g.wartet = -1;
      geste_melden(i, 2, jetzt - g.los);
      g.unten = i; g.ab = jetzt; g.erledigt = true;
      return;
    }
    geste_melden(g.wartet, 0, g.dauer);   // andere Taste: der erste Druck war einzeln
    g.wartet = -1;
  }
  g.unten = i; g.ab = jetzt; g.erledigt = false;
}
inline void geste_los(int i, uint32_t jetzt) {
  Geste &g = ge();
  if (g.unten != i) return;
  g.unten = -1;
  if (g.erledigt) return;
  g.wartet = i; g.los = jetzt; g.dauer = jetzt - g.ab;
}
// alle 20 ms: true = neues Ergebnis zum Anzeigen
inline bool geste_takt(uint32_t jetzt) {
  Geste &g = ge();
  if (g.unten >= 0 && !g.erledigt && jetzt - g.ab >= LANG_MS) { g.erledigt = true; geste_melden(g.unten, 1, jetzt - g.ab); }
  if (g.wartet >= 0 && jetzt - g.los > DOPPEL_MS) { geste_melden(g.wartet, 0, g.dauer); g.wartet = -1; }
  const bool n = g.neu;
  g.neu = false;
  return n;
}
inline std::string geste_zeit() {
  const Geste &g = ge();
  char b[40];
  if (g.art == 1) snprintf(b, sizeof(b), "gehalten > %u ms", (unsigned) LANG_MS);
  else if (g.art == 2) snprintf(b, sizeof(b), "Pause %u ms", (unsigned) g.ms);
  else snprintf(b, sizeof(b), "gehalten %u ms", (unsigned) g.ms);
  return b;
}
// fuer Home Assistant (Sensor "Letzte Taste"); die Nummer laesst auch zwei gleiche Druecke nacheinander sichtbar werden
inline std::string geste_text() {
  const Geste &g = ge();
  if (g.taste < 0) return "noch keine - eine Taste drücken";
  char b[96];
  snprintf(b, sizeof(b), "%s (%s): %s - %s · Nr. %u", TASTEN[g.taste].name, TASTEN[g.taste].s, ART[g.art],
           geste_zeit().c_str(), (unsigned) g.nr);
  return b;
}

inline void ereignis(uint8_t code, bool gedrueckt) {
  const int i = index_von(code);
  if (i < 0) {
    ESP_LOGW("tasten", "Unbekannter Code %d %s", code, gedrueckt ? "gedrueckt" : "losgelassen");
    return;
  }
  const Taste &t = TASTEN[i];
  Stand &s = st();
  if (gedrueckt) geste_druck(i, esphome::millis());
  else geste_los(i, esphome::millis());
  if (gedrueckt) {
    s.unten |= 1u << i;
    s.seit[i] = esphome::millis();
    return;
  }
  if (!(s.unten & (1u << i))) return;
  s.unten &= ~(1u << i);
  const uint32_t dauer = esphome::millis() - s.seit[i];
  s.anzahl[i]++;
  const bool neu = !(s.ok & (1u << i));
  if (dauer < 40) {
    s.kurz[i]++;
    ESP_LOGW("tasten", "%-3s %-13s Code %3d  nur %u ms - Kontakt wackelt? (%s)", t.s, t.name, code,
             (unsigned) dauer, leitungen(code).c_str());
    return;
  }
  s.ok |= 1u << i;
  ESP_LOGI("tasten", "%-3s %-13s Code %3d  OK  %u ms%s   [%d/%d]", t.s, t.name, code, (unsigned) dauer,
           neu ? "  NEU" : "", geprueft(), ANZAHL);
  if (neu && geprueft() == ANZAHL) ESP_LOGW("tasten", "=== ALLE %d TASTEN OK ===", ANZAHL);
}

// Regelmaessige Zusammenfassung - wer das Log erst spaeter oeffnet, sieht so trotzdem alles.
inline void bericht() {
  Stand &s = st();
  ESP_LOGW("tasten", "--- Tasten: %d/%d geprueft ---", geprueft(), ANZAHL);
  if (geprueft() < ANZAHL) ESP_LOGW("tasten", "Fehlen noch: %s", fehlende().c_str());
  const std::string l = leitungs_hinweis();
  if (!l.empty() && geprueft() > 0)
    ESP_LOGW("tasten", "Alle Tasten an Leitung %s fehlen - Leitung/TCA8418 pruefen, nicht die Taster", l.c_str());
  for (int i = 0; i < ANZAHL; i++) {
    if (s.kurz[i] > 0)
      ESP_LOGW("tasten", "%s %s: %u von %u Druecken zu kurz - Taster wackelt", TASTEN[i].s, TASTEN[i].name,
               s.kurz[i], s.anzahl[i]);
    if ((s.unten & (1u << i)) && esphome::millis() - s.seit[i] > 10000)
      ESP_LOGW("tasten", "%s %s haengt seit %u s gedrueckt - Taster klemmt oder Kurzschluss", TASTEN[i].s,
               TASTEN[i].name, (unsigned) ((esphome::millis() - s.seit[i]) / 1000));
  }
}

}  // namespace ptest

// ---- Uebrige Bauteile (2026-10-22) -----------------------------------------------------------------------------
#include "esphome/components/i2c/i2c.h"
#include "esphome/components/display/display.h"
#include <esp_heap_caps.h>
#include <esp_flash.h>
#include <cstring>
#include <vector>
#include "esphome/components/font/font.h"
#include <cmath>
#include <initializer_list>
#include <esp_sleep.h>
#include <driver/gpio.h>
#include <driver/rtc_io.h>

namespace hwt {

// I2C-Teilnehmer der Platine (Rev6)
struct Teil { uint8_t adr; const char *name; };
static const Teil I2C_TEILE[] = {{0x34, "Tastenchip TCA8418"}, {0x36, "Akku-Messchip MAX17048"},
                                 {0x19, "Bewegungssensor LIS3DH"}, {0x38, "Touch FT6336"}};

inline esphome::i2c::I2CDevice &geraet(esphome::i2c::I2CBus *bus, uint8_t adr) {
  static esphome::i2c::I2CDevice d;
  d.set_i2c_bus(bus);
  d.set_i2c_address(adr);
  return d;
}

inline bool da(esphome::i2c::I2CBus *bus, uint8_t adr) { return geraet(bus, adr).write(nullptr, 0) == esphome::i2c::ERROR_OK; }

inline std::string i2c_pruefen(esphome::i2c::I2CBus *bus) {
  std::string fehlt;
  for (const auto &t : I2C_TEILE)
    if (!da(bus, t.adr)) { if (!fehlt.empty()) fehlt += ", "; char b[48]; snprintf(b, sizeof(b), "%s (0x%02X)", t.name, t.adr); fehlt += b; }
  return fehlt.empty() ? std::string("OK - alle 4 Chips antworten") : "FEHLER - antwortet nicht: " + fehlt;
}

inline bool reg_lesen(esphome::i2c::I2CBus *bus, uint8_t adr, uint8_t reg, uint8_t *d, size_t n) {
  return geraet(bus, adr).read_register(reg, d, n) == esphome::i2c::ERROR_OK;
}
inline bool reg_schreiben(esphome::i2c::I2CBus *bus, uint8_t adr, uint8_t reg, uint8_t v) {
  return geraet(bus, adr).write_register(reg, &v, 1) == esphome::i2c::ERROR_OK;
}

// Bewegungssensor: Kennung, Schwerkraft (Betrag ~1 g in Ruhe) und Interrupt-Leitung INT1 -> GPIO2
struct Bewegung { bool id_ok{false}; float g{NAN}; bool int_gesehen{false}; bool scharf{false}; };
inline Bewegung &bew() { static Bewegung b; return b; }

inline void bewegung_start(esphome::i2c::I2CBus *bus) {
  uint8_t who = 0;
  bew().id_ok = reg_lesen(bus, 0x19, 0x0F, &who, 1) && who == 0x33;
  reg_schreiben(bus, 0x19, 0x20, 0x57);   // CTRL_REG1: 100 Hz, X/Y/Z an
  reg_schreiben(bus, 0x19, 0x23, 0x88);   // CTRL_REG4: BDU, +-2 g, hohe Aufloesung
  reg_schreiben(bus, 0x19, 0x21, 0x01);   // CTRL_REG2: Hochpass fuer INT1 (nur Bewegung, nicht die Schwerkraft)
  reg_schreiben(bus, 0x19, 0x22, 0x40);   // CTRL_REG3: IA1 -> INT1
  reg_schreiben(bus, 0x19, 0x24, 0x08);   // CTRL_REG5: INT1 haelt bis zum Lesen von INT1_SRC
  reg_schreiben(bus, 0x19, 0x32, 0x10);   // INT1_THS: ~250 mg
  reg_schreiben(bus, 0x19, 0x33, 0x00);   // INT1_DURATION
  reg_schreiben(bus, 0x19, 0x30, 0x2A);   // INT1_CFG: X/Y/Z hoch
  uint8_t x; reg_lesen(bus, 0x19, 0x31, &x, 1);   // alten Interrupt loeschen
  bew().scharf = true;
}

inline void bewegung_messen(esphome::i2c::I2CBus *bus) {
  uint8_t d[6];
  if (!reg_lesen(bus, 0x19, 0x28 | 0x80, d, 6)) return;
  float s = 0;
  for (int i = 0; i < 3; i++) { const int16_t v = (int16_t) (d[2 * i] | (d[2 * i + 1] << 8)) >> 4; const float g = v / 1000.0f; s += g * g; }
  bew().g = sqrtf(s);
}

inline std::string bewegung_text() {
  const Bewegung &b = bew();
  if (!b.id_ok) return "FEHLER - Chip antwortet nicht oder falsche Kennung";
  if (std::isnan(b.g)) return "Test läuft";
  char z[96];
  if (b.g < 0.8f || b.g > 1.2f) { snprintf(z, sizeof(z), "FEHLER - Schwerkraft %.2f g statt ~1 g (Remote ruhig hinlegen)", b.g); return z; }
  if (!b.int_gesehen) { snprintf(z, sizeof(z), "prüfen: Remote kurz schütteln (Schwerkraft %.2f g ok)", b.g); return z; }
  snprintf(z, sizeof(z), "OK - %.2f g, Weck-Leitung INT1 geht", b.g);
  return z;
}

// Speicher: PSRAM 8 MB und Flash 16 MB (Modul N16R8)
inline std::string speicher_text() {
  const size_t ps = heap_caps_get_total_size(MALLOC_CAP_SPIRAM);
  uint32_t fl = 0;
  // physische Groesse (JEDEC-Kennung des Chips), nicht die aus dem Image-Kopf - die stand bis 2026-11-30 auf dem
  // ESPHome-Standard 4 MB, weil flash_size in hardware-test.yaml fehlte, und meldete so jede Platine als Fehler
  if (esp_flash_get_physical_size(nullptr, &fl) != ESP_OK) esp_flash_get_size(nullptr, &fl);
  char z[96];
  const bool ok = ps >= 7u * 1024 * 1024 && fl >= 16u * 1024 * 1024;
  snprintf(z, sizeof(z), "%s - PSRAM %u MB, Flash %u MB", ok ? "OK" : "FEHLER", (unsigned) (ps >> 20), (unsigned) (fl >> 20));
  return z;
}

// Testbild: Farbbalken in der Mitte, vier Touch-Ziele in den Ecken (weiss = offen, gruen = getroffen)
inline uint8_t &ecken() { static uint8_t e = 0; return e; }

inline void rechteck(esphome::display::Display *d, int x, int y, int w, int h, uint16_t farbe) {
  static uint16_t zeile[240];
  const uint16_t be = (uint16_t) ((farbe >> 8) | (farbe << 8));
  for (int i = 0; i < w; i++) zeile[i] = be;
  for (int r = 0; r < h; r++)
    d->draw_pixels_at(x, y + r, w, 1, (const uint8_t *) zeile, esphome::display::COLOR_ORDER_RGB,
                      esphome::display::COLOR_BITNESS_565, true, 0, 0, 0);
}

inline void testbild(esphome::display::Display *d) {
  rechteck(d, 0, 0, 240, 320, 0x0000);
  static const uint16_t FARBEN[] = {0xF800, 0x07E0, 0x001F, 0xFFFF, 0xFFE0, 0x07FF, 0xF81F, 0x7BEF};
  for (int i = 0; i < 8; i++) rechteck(d, 0, 60 + i * 25, 240, 25, FARBEN[i]);
  rechteck(d, 0, 0, 240, 2, 0xFFFF); rechteck(d, 0, 318, 240, 2, 0xFFFF);   // Rand: Bild ganz zu sehen?
  rechteck(d, 0, 0, 2, 320, 0xFFFF); rechteck(d, 238, 0, 2, 320, 0xFFFF);
}

inline void ecke_zeichnen(esphome::display::Display *d, int i) {
  const int x = (i & 1) ? 190 : 10, y = (i & 2) ? 270 : 10;
  rechteck(d, x, y, 40, 40, (ecken() & (1 << i)) ? 0x07E0 : 0xFFFF);
}

// Bildschirm (2026-11-30): 0 = Testbild (Farbbalken, Touch-Ecken), 1 = Uebersicht (alle Bauteile, Tasten, letzte
// Geste). Mitte antippen wechselt hin, in der Uebersicht wechselt jedes Antippen zurueck. Nach dem vierten Eck-Treffer
// geht es von selbst in die Uebersicht. Die Wahl merkt sich die Platine (globals bild_modus) ueber Neustarts.
inline int &modus() { static int m = 0; return m; }
inline bool &wechsel() { static bool w = false; return w; }      // Bildschirm neu aufbauen
inline bool &schmutz() { static bool s = false; return s; }      // Uebersicht neu zeichnen
inline uint32_t &auto_ab() { static uint32_t t = 0; return t; }  // nach den vier Ecken: ab hier in die Uebersicht
// Tippbare Knoepfe der Uebersicht (Sichtpruefungen direkt am Geraet bestaetigen) - beim Zeichnen gefuellt
struct Knopf { int x, y, w, h, aktion; };
inline std::vector<Knopf> &knoepfe() { static std::vector<Knopf> k; return k; }
// Aktion fuer hardware-test.yaml (interval 20ms): 1 Display OK, 2 Display Fehler, 3 Testbild, 4 Licht OK,
// 5 Licht Fehler, 6 Licht zeigen, 7 IR OK, 8 IR Fehler, 9 IR senden, 10 Tiefschlaf (zweimal tippen),
// 11 Auswahl aufheben, 100 + i Zeile i gewaehlt
inline int &aktion() { static int a = 0; return a; }
inline int &schlaf_stufe();
inline void schlaf_abbrechen();
inline uint32_t &schlaf_frage();
inline void modus_setzen(int m) {
  if (modus() == m) return;
  modus() = m;
  wechsel() = true;
}
inline bool auto_pruefen(uint32_t jetzt) {
  if (auto_ab() == 0 || jetzt < auto_ab()) return false;
  auto_ab() = 0;
  modus_setzen(1);
  return true;
}

inline void beruehrt(esphome::display::Display *d, int x, int y) {
  static uint32_t zuletzt = 0;
  const uint32_t jetzt = esphome::millis();
  const bool entprellt = jetzt - zuletzt > 600;
  zuletzt = jetzt;
  if (schlaf_stufe() == 1) { if (entprellt) schlaf_abbrechen(); return; }
  if (schlaf_stufe() == 2) return;
  if (modus() == 1) {
    if (!entprellt) return;
    if (y < 38) { modus_setzen(0); return; }   // Kopfzeile: zurueck zum Testbild
    for (auto &k : knoepfe()) {
      const int zu = k.aktion >= 100 ? 0 : 4;   // Zeilen liegen dicht - ohne Zuschlag
      if (x >= k.x - 3 && x < k.x + k.w + 3 && y >= k.y - zu && y < k.y + k.h + zu) { aktion() = k.aktion; return; }
    }
    return;
  }
  if (x >= 60 && x < 180 && y >= 100 && y < 220) {
    if (entprellt) modus_setzen(1);
    return;
  }
  const int i = (x >= 120 ? 1 : 0) | (y >= 160 ? 2 : 0);
  if (ecken() & (1 << i)) return;
  ecken() |= 1 << i;
  ecke_zeichnen(d, i);
  ESP_LOGI("touch", "Ecke %d getroffen (%d/%d), %d von 4", i + 1, x, y, __builtin_popcount(ecken()));
  if (ecken() == 0x0F) auto_ab() = jetzt + 1500;
}

inline std::string touch_text(bool chip) {
  if (!chip) return "FEHLER - Touch-Chip antwortet nicht";
  const int n = __builtin_popcount(ecken());
  if (n == 4) return "OK - alle 4 Ecken getroffen";
  char z[80];
  snprintf(z, sizeof(z), "prüfen: die weißen Quadrate in den Ecken antippen (%d von 4)", n);
  return z;
}


// ---- Letzte Taste auf dem Display (2026-11-30) -------------------------------------------------------------------
// Der Treiber schreibt Rechtecke direkt aufs Panel (kein Bildspeicher, den print() nutzen koennte). Deshalb malt die
// Schrift in eine kleine Leinwand (eigene Display-Klasse) und die geht danach zeilenweise ans Panel.
class Leinwand : public esphome::display::Display {
 public:
  Leinwand(int w, int h) : w_(w), h_(h) {
    px_ = (uint16_t *) heap_caps_malloc(w * h * 2, MALLOC_CAP_SPIRAM);
  }
  using esphome::display::Display::draw_pixel_at;
  void draw_pixel_at(int x, int y, esphome::Color c) override {
    if (px_ == nullptr || x < 0 || y < 0 || x >= w_ || y >= h_) return;
    const uint16_t v = esphome::display::ColorUtil::color_to_565(c);
    px_[y * w_ + x] = (uint16_t) ((v >> 8) | (v << 8));
  }
  esphome::display::DisplayType get_display_type() override { return esphome::display::DisplayType::DISPLAY_TYPE_COLOR; }
  int get_width_internal() override { return w_; }
  int get_height_internal() override { return h_; }
  void update() override {}
  void flaeche(int x, int y, int w, int h, esphome::Color c) {
    for (int r = y; r < y + h; r++)
      for (int k = x; k < x + w; k++) draw_pixel_at(k, r, c);
  }
  void senden(esphome::display::Display *d, int x0, int y0) {
    if (px_ == nullptr) return;
    static uint16_t zeile[240];
    for (int r = 0; r < h_; r++) {
      memcpy(zeile, px_ + r * w_, w_ * 2);   // aus dem PSRAM in internes RAM, von dort holt es die DMA
      d->draw_pixels_at(x0, y0 + r, w_, 1, (const uint8_t *) zeile, esphome::display::COLOR_ORDER_RGB,
                        esphome::display::COLOR_BITNESS_565, true, 0, 0, 0);
    }
  }
  bool ok() const { return px_ != nullptr; }

 protected:
  int w_, h_;
  uint16_t *px_{nullptr};
};

// Kasten mitten ueber den Farbbalken; erscheint erst mit dem ersten Tastendruck, die Balken bleiben bis dahin ganz.
inline void taste_zeigen(esphome::display::Display *d, esphome::font::Font *gross, esphome::font::Font *klein) {
  using esphome::Color;
  using esphome::display::TextAlign;
  static Leinwand *lw = nullptr;
  if (lw == nullptr) lw = new Leinwand(220, 112);
  if (!lw->ok()) return;
  const ptest::Geste &g = ptest::ge();
  if (g.taste < 0) return;
  static const Color FARBE[] = {Color(0x22, 0xC5, 0x5E), Color(0xEF, 0x9F, 0x1A), Color(0x3B, 0x82, 0xF6)};
  static const char *const WORT[] = {"EINZELN", "LANG", "DOPPELT"};
  const Color bg(0x10, 0x14, 0x1C), grau(0x8B, 0x94, 0xA3);
  lw->flaeche(0, 0, 220, 112, FARBE[g.art]);   // farbiger Rahmen
  lw->flaeche(3, 3, 214, 106, bg);
  lw->print(110, 8, gross, Color(0xFF, 0xFF, 0xFF), TextAlign::TOP_CENTER, ptest::TASTEN[g.taste].name, bg);
  lw->print(110, 42, gross, FARBE[g.art], TextAlign::TOP_CENTER, WORT[g.art], bg);
  char z[64];
  snprintf(z, sizeof(z), "%s · %s · Nr. %u", ptest::TASTEN[g.taste].s, ptest::geste_zeit().c_str(), (unsigned) g.nr);
  lw->print(110, 82, klein, grau, TextAlign::TOP_CENTER, z, bg);
  lw->senden(d, 10, 104);
}

// Hinweis im Testbild (oben zwischen den Ecken)
inline void testbild_hinweis(esphome::display::Display *d, esphome::font::Font *f) {
  using esphome::Color;
  using esphome::display::TextAlign;
  static Leinwand *lw = nullptr;
  if (lw == nullptr) lw = new Leinwand(136, 36);
  if (!lw->ok()) return;
  const Color bg(0, 0, 0);
  lw->flaeche(0, 0, 136, 36, bg);
  lw->print(68, 2, f, Color(0xFF, 0xFF, 0xFF), TextAlign::TOP_CENTER, "Touch: Ecken tippen", bg);
  lw->print(68, 19, f, Color(0xFF, 0xD0, 0x40), TextAlign::TOP_CENTER, "Mitte: Übersicht", bg);
  lw->senden(d, 52, 14);
}

inline void testbild_voll(esphome::display::Display *d, esphome::font::Font *f) {
  testbild(d);
  // Tippflaeche "Mitte" sichtbar machen (60..180 / 100..220, s. beruehrt)
  rechteck(d, 60, 100, 120, 3, 0x0000); rechteck(d, 60, 217, 120, 3, 0x0000);
  rechteck(d, 60, 100, 3, 120, 0x0000); rechteck(d, 177, 100, 3, 120, 0x0000);
  for (int i = 0; i < 4; i++) ecke_zeichnen(d, i);
  testbild_hinweis(d, f);
}

// Kurznamen fuer das Tastenraster (Reihenfolge wie ptest::TASTEN)
static const char *const KURZ[] = {"Stop", "Rew", "Play", "Fwd", "Menü", "Info", "Hoch", "Runt", "Links", "Rechts",
                                   "OK", "Zur.", "Ret.", "Vol+", "Vol-", "Stumm", "Ch+", "Ch-", "Rec", "Rot",
                                   "Grün", "Gelb", "Blau", "Ein"};

// rechts: Wert statt "OK/prüfen" in der Uebersicht (z. B. Akku "87 % · 3,95 V", Laden "lädt"), leer = Ergebniswort
struct Zeile { std::string name, wert, rechts{}; };
// Gewaehlte Zeile der Uebersicht (2026-12-09, Nutzer: "man tippt irgendwo und weiss gar nicht, wo"): jede Zeile ist
// antippbar, die Leiste unten erklaert sie dann und zeigt ihre Knoepfe. -1 = keine (Leiste: naechste Sichtpruefung).
inline int &gewaehlt() { static int g = -1; return g; }
inline std::string &gewaehlt_name() { static std::string n; return n; }
inline std::vector<std::string> &namen() { static std::vector<std::string> n; return n; }   // Zeilen der Uebersicht

// Uebersicht: alle Bauteile mit Ergebnis, die 24 Tasten (gruen = geprueft, weiss = gerade gedrueckt), die letzte Geste
// und unten die naechste Sichtpruefung zum Antippen (Display, Beleuchtung, IR-Sender)
inline void uebersicht(esphome::display::Display *d, const std::vector<Zeile> &zeilen, esphome::font::Font *mini,
                       esphome::font::Font *winz) {
  using esphome::Color;
  using esphome::display::TextAlign;
  static Leinwand *lw = nullptr;
  if (lw == nullptr) lw = new Leinwand(240, 320);
  if (!lw->ok()) return;
  const Color bg(0x0B, 0x0E, 0x14), kopf(0x1A, 0x20, 0x2C), weiss(0xFF, 0xFF, 0xFF), grau(0x8B, 0x94, 0xA3);
  const Color gruen(0x22, 0xC5, 0x5E), rot(0xEF, 0x44, 0x44), orange(0xEF, 0x9F, 0x1A), blau(0x3B, 0x82, 0xF6);
  lw->flaeche(0, 0, 240, 320, bg);
  lw->flaeche(0, 0, 240, 37, kopf);
  lw->print(6, 3, mini, weiss, TextAlign::TOP_LEFT, "Hardware-Test", kopf);
  int ok = 0, fehler = 0, offen = 0;
  for (auto &z : zeilen) {
    if (z.wert.rfind("OK", 0) == 0) ok++;
    else if (z.wert.rfind("FEHLER", 0) == 0) fehler++;
    else offen++;
  }
  char b[96];
  if (fehler) snprintf(b, sizeof(b), "%d Fehler", fehler);
  else if (offen) snprintf(b, sizeof(b), "%d offen", offen);
  else snprintf(b, sizeof(b), "alles OK");
  lw->print(234, 3, mini, fehler ? rot : (offen ? orange : gruen), TextAlign::TOP_RIGHT, b, kopf);
  // letzte Geste in der zweiten Kopfzeile
  const ptest::Geste &g = ptest::ge();
  if (g.taste < 0) {
    lw->print(120, 20, winz, grau, TextAlign::TOP_CENTER, "Taste drücken: einzeln, doppelt, lang", kopf);
  } else {
    static const Color FARBE[] = {gruen, orange, blau};
    snprintf(b, sizeof(b), "%s: %s · Nr. %u", ptest::TASTEN[g.taste].name, ptest::ART[g.art], (unsigned) g.nr);
    lw->print(120, 19, mini, FARBE[g.art], TextAlign::TOP_CENTER, b, kopf);
  }
  int y = 40;
  const Zeile *frage = nullptr;
  knoepfe().clear();
  namen().clear();
  for (auto &z : zeilen) namen().push_back(z.name);
  // gewaehlte Zeile per Name halten (die Liste ist immer dieselbe, aber sicher ist sicher)
  if (gewaehlt() >= 0 && (gewaehlt() >= (int) zeilen.size() || zeilen[gewaehlt()].name != gewaehlt_name())) gewaehlt() = -1;
  const Color sel(0x24, 0x33, 0x4D);
  for (size_t i = 0; i < zeilen.size(); i++) {
    const Zeile &z = zeilen[i];
    const char *k = "läuft";
    Color f = grau;
    if (z.wert.rfind("OK", 0) == 0) { k = "OK"; f = gruen; }
    else if (z.wert.rfind("FEHLER", 0) == 0) { k = "Fehler"; f = rot; }
    else if (z.wert.rfind("prüfen", 0) == 0) {
      k = "prüfen"; f = orange;
      if (frage == nullptr && (z.name == "Display" || z.name == "Beleuchtung" || z.name == "IR-Sender" || z.name == "Touch")) frage = &z;
    }
    else if (z.wert == "unavailable" || z.wert.empty()) { k = "-"; }
    const bool ist = (int) i == gewaehlt();
    const Color zb = ist ? sel : bg;
    if (ist) lw->flaeche(0, y - 1, 240, 13, sel);
    lw->flaeche(4, y + 4, 5, 5, f);
    lw->print(14, y, mini, weiss, TextAlign::TOP_LEFT, z.name.c_str(), zb);
    lw->print(234, y, mini, f, TextAlign::TOP_RIGHT, z.rechts.empty() ? k : z.rechts.c_str(), zb);
    knoepfe().push_back({0, y, 240, 12, 100 + (int) i});   // Zeile antippen: unten erklaeren
    y += 13;
  }
  if (gewaehlt() >= 0) frage = &zeilen[gewaehlt()];
  // Tastenraster 6 x 4
  const std::string st = ptest::stand();
  const uint32_t unten = ptest::st().unten;
  const int y0 = y + 2;
  for (int i = 0; i < ptest::ANZAHL; i++) {
    const int x = (i % 6) * 40, yy = y0 + (i / 6) * 15;
    Color f(0x2A, 0x31, 0x3D), t = grau;
    if (unten & (1u << i)) { f = weiss; t = Color(0, 0, 0); }
    else if (st[i] == '1') { f = Color(0x15, 0x6B, 0x34); t = weiss; }
    else if (st[i] == 'w') { f = orange; t = Color(0, 0, 0); }
    else if (st[i] == 'k') { f = rot; t = weiss; }
    lw->flaeche(x + 1, yy, 38, 14, f);
    lw->print(x + 20, yy + 2, winz, t, TextAlign::TOP_CENTER, KURZ[i], f);
  }
  // Leiste unten: naechste Sichtpruefung zum Antippen, sonst Hinweis
  const int yb = y0 + 4 * 15 + 1;
  lw->flaeche(0, yb, 240, 320 - yb, kopf);
  auto knopf = [&](int x, int w, const char *text, Color f, int akt) {
    const int ky = yb + 3, kh = 320 - yb - 6;
    lw->flaeche(x, ky, w, kh, f);
    lw->print(x + w / 2, ky + (kh - 13) / 2, mini, weiss, TextAlign::TOP_CENTER, text, f);
    knoepfe().push_back({x, ky, w, kh, akt});
  };
  const Color knopf_grau(0x3A, 0x42, 0x50), knopf_gruen(0x15, 0x80, 0x3D), knopf_rot(0xB9, 0x1C, 0x1C);
  // Text links in der Leiste: Ueberschrift + bis zu zwei Zeilen, umgebrochen auf die Breite b_txt
  auto text = [&](const std::string &titel, const std::string &t, int b_txt, Color tf) {
    lw->print(4, yb + 2, winz, weiss, TextAlign::TOP_LEFT, titel.c_str(), kopf);
    std::string zeile, rest = t;
    int n = 0, yy = yb + 13;
    while (!rest.empty() && n < 2) {
      // so viele Woerter wie passen
      size_t pos = 0, gut = std::string::npos;
      while (true) {
        size_t sp = rest.find(' ', pos);
        std::string probe = rest.substr(0, sp);
        int x1, y1, w, h;
        lw->get_text_bounds(0, 0, probe.c_str(), winz, TextAlign::TOP_LEFT, &x1, &y1, &w, &h);
        if (w > b_txt) break;
        gut = sp;
        if (sp == std::string::npos) break;
        pos = sp + 1;
      }
      if (gut == std::string::npos && n == 1) { zeile = rest; rest.clear(); }
      else if (gut == std::string::npos) { size_t sp = rest.find(' '); zeile = rest.substr(0, sp); rest = sp == std::string::npos ? "" : rest.substr(sp + 1); }
      else { zeile = rest.substr(0, gut); rest = rest.substr(gut + 1); }
      if (n == 1 && !rest.empty()) zeile += " ...";   // f_winz hat kein Auslassungszeichen
      lw->print(4, yy, winz, tf, TextAlign::TOP_LEFT, zeile.c_str(), kopf);
      yy += 11;
      n++;
    }
  };
  if (frage != nullptr && (frage->name == "Display" || frage->name == "Beleuchtung" || frage->name == "IR-Sender") &&
      frage->wert.rfind("OK", 0) != 0) {
    // Sichtpruefung: Frage + [Zeigen/Bild/Senden] [Ja] [Nein]
    const char *z1 = "Farben + weißer", *z2 = "Rand zu sehen?";
    int basis = 1;
    const char *extra = "Bild";
    if (frage->name == "Beleuchtung") { z1 = "Hell-dunkel-hell?"; z2 = "Tasten-LEDs an?"; basis = 4; extra = "Nochmal"; }
    else if (frage->name == "IR-Sender") { z1 = "LED blinkt?"; z2 = "(Handykamera)"; basis = 7; extra = "Senden"; }
    lw->print(4, yb + 2, winz, weiss, TextAlign::TOP_LEFT, frage->name.c_str(), kopf);
    lw->print(4, yb + 13, winz, orange, TextAlign::TOP_LEFT, z1, kopf);
    lw->print(4, yb + 24, winz, orange, TextAlign::TOP_LEFT, z2, kopf);
    knopf(96, 48, extra, knopf_grau, basis == 1 ? 3 : basis + 2);
    knopf(147, 40, "Ja", knopf_gruen, basis);
    knopf(190, 46, "Nein", knopf_rot, basis + 1);
  } else if (frage != nullptr && frage->name == "Touch" && frage->wert.rfind("OK", 0) != 0) {
    lw->print(4, yb + 2, winz, weiss, TextAlign::TOP_LEFT, "Touch", kopf);
    lw->print(4, yb + 13, winz, orange, TextAlign::TOP_LEFT, "4 weiße Ecken", kopf);
    lw->print(4, yb + 24, winz, orange, TextAlign::TOP_LEFT, "im Testbild tippen", kopf);
    knopf(140, 96, "Zum Testbild", knopf_grau, 3);
  } else if (gewaehlt() >= 0) {
    // gewaehlte Zeile erklaeren (ganzer Text des Ergebnisses), [x] hebt die Auswahl auf
    std::string t = frage->wert;
    for (const char *vor : {"OK - ", "FEHLER - ", "prüfen: "}) if (t.rfind(vor, 0) == 0) { t = t.substr(strlen(vor)); break; }
    const Color tf = frage->wert.rfind("OK", 0) == 0 ? gruen : frage->wert.rfind("FEHLER", 0) == 0 ? rot : orange;
    text(frage->name, t, 196, tf);
    knopf(204, 32, "x", knopf_grau, 11);
  } else {
    lw->print(4, yb + 4, winz, grau, TextAlign::TOP_LEFT, "Zeile antippen:", kopf);
    lw->print(4, yb + 17, winz, grau, TextAlign::TOP_LEFT, "was tun?", kopf);
    const bool frage_offen = schlaf_frage() != 0;
    knopf(82, 66, "Testbild", knopf_grau, 3);
    knopf(152, 84, frage_offen ? "Sicher?" : "Tiefschlaf", frage_offen ? Color(0xB4, 0x53, 0x09) : Color(0x1E, 0x3A, 0x8A), 10);
  }
  lw->senden(d, 0, 0);
}

// ---- Tiefschlaf (2026-11-30, Nutzerwunsch) ------------------------------------------------------------------------
// Ganz tief schlafen, Wecken NUR ueber das USB-Kabel (TP4056 ~CHRG an GPIO1 geht beim Laden auf LOW) oder die
// Reset-Taste S26. Ausloesen: Knopf "Tiefschlaf" in der Uebersicht (zweimal tippen), Ein/Aus 3 s halten oder der
// HA-Knopf "Tiefschlaf". Steckt das Kabel noch, wartet die Platine, bis es 2 s ab ist (sonst weckte es sofort).
// Grenze: Bei vollem Akku laedt der TP4056 nicht mehr, ~CHRG bleibt hochohmig - dann weckt Einstecken nicht,
// nur Reset (S26).
inline int &schlaf_stufe() { static int s = 0; return s; }          // 0 wach, 1 wartet aufs Abziehen, 2 schlaeft gleich
inline uint32_t &schlaf_frage() { static uint32_t t = 0; return t; } // erster Tipp auf "Tiefschlaf" (zweiter bestaetigt)
inline uint32_t &schlaf_zeit() { static uint32_t t = 0; return t; }
inline void schlaf_wunsch() {
  if (schlaf_stufe() != 0) return;
  schlaf_stufe() = 1;
  schlaf_zeit() = 0;
  ESP_LOGW("schlaf", "Tiefschlaf angefordert - Wecken per USB-Kabel oder Reset (S26)");
}
inline void schlaf_bild(esphome::display::Display *d, esphome::font::Font *mini, esphome::font::Font *winz,
                        const char *titel, std::initializer_list<const char *> zeilen, esphome::Color tf) {
  using esphome::Color;
  using esphome::display::TextAlign;
  static Leinwand *lw = nullptr;
  if (lw == nullptr) lw = new Leinwand(240, 320);
  if (!lw->ok()) return;
  const Color bg(0x0B, 0x0E, 0x14), grau(0xB0, 0xB8, 0xC4);
  lw->flaeche(0, 0, 240, 320, bg);
  lw->print(120, 90, mini, tf, TextAlign::TOP_CENTER, titel, bg);
  int y = 130;
  for (auto *z : zeilen) { lw->print(120, y, winz, grau, TextAlign::TOP_CENTER, z, bg); y += 16; }
  lw->senden(d, 0, 0);
}
inline void tiefschlaf(esphome::i2c::I2CBus *bus) {
  reg_schreiben(bus, 0x19, 0x22, 0x00);   // LIS3DH: kein Interrupt
  reg_schreiben(bus, 0x19, 0x20, 0x00);   // LIS3DH: Power-down (~0,5 uA)
  gpio_set_direction(GPIO_NUM_45, GPIO_MODE_OUTPUT); gpio_set_level(GPIO_NUM_45, 0);   // Mikrofon stromlos (Strapping-Pin: nicht halten)
  // wie peripherie_fuer_schlaf() in esphomeremote-pm.h
  const gpio_num_t lcd[] = {GPIO_NUM_39, GPIO_NUM_40, GPIO_NUM_41, GPIO_NUM_42, GPIO_NUM_48, GPIO_NUM_47,
                            GPIO_NUM_21, GPIO_NUM_14, GPIO_NUM_13, GPIO_NUM_12, GPIO_NUM_11, GPIO_NUM_10};
  for (auto p : lcd) { gpio_set_direction(p, GPIO_MODE_OUTPUT); gpio_set_level(p, 0); }
  gpio_set_direction(GPIO_NUM_38, GPIO_MODE_OUTPUT); gpio_set_level(GPIO_NUM_38, 1);   // +VSW aus (Panel, Touch, I2C-Pull-ups)
  gpio_set_direction(GPIO_NUM_46, GPIO_MODE_OUTPUT); gpio_set_level(GPIO_NUM_46, 0);   // Tastenlicht aus
  gpio_set_direction(GPIO_NUM_16, GPIO_MODE_OUTPUT); gpio_set_level(GPIO_NUM_16, 1);   // Speicherkarte stromlos
  gpio_set_direction(GPIO_NUM_6, GPIO_MODE_OUTPUT);  gpio_set_level(GPIO_NUM_6, 0);    // IR-Empfaenger stromlos
  gpio_set_direction(GPIO_NUM_5, GPIO_MODE_OUTPUT);  gpio_set_level(GPIO_NUM_5, 1);    // IR-LED aus
  gpio_reset_pin(GPIO_NUM_4);
  gpio_reset_pin(GPIO_NUM_19);
  gpio_reset_pin(GPIO_NUM_20);
  for (auto p : {GPIO_NUM_38, GPIO_NUM_16, GPIO_NUM_6, GPIO_NUM_5}) gpio_hold_en(p);
  gpio_deep_sleep_hold_en();
  rtc_gpio_init(GPIO_NUM_9);                                   // Display-Beleuchtung aus halten (invertiert)
  rtc_gpio_set_direction(GPIO_NUM_9, RTC_GPIO_MODE_OUTPUT_ONLY);
  rtc_gpio_set_level(GPIO_NUM_9, 1);
  rtc_gpio_hold_en(GPIO_NUM_9);
  rtc_gpio_init(GPIO_NUM_1);                                   // USB/Laden: Pull-up, LOW weckt
  rtc_gpio_set_direction(GPIO_NUM_1, RTC_GPIO_MODE_INPUT_ONLY);
  rtc_gpio_pulldown_dis(GPIO_NUM_1);
  rtc_gpio_pullup_en(GPIO_NUM_1);
  rtc_gpio_hold_en(GPIO_NUM_1);
  esp_sleep_disable_wakeup_source(ESP_SLEEP_WAKEUP_ALL);
  esp_sleep_enable_ext1_wakeup(1ULL << 1, ESP_EXT1_WAKEUP_ANY_LOW);
  ESP_LOGW("schlaf", "Tiefschlaf - gute Nacht");
  esphome::delay(80);
  esp_deep_sleep_start();
}
// Nach dem Aufwachen (on_boot 1100): Haltungen loesen
inline void schlaf_aufwachen() {
  gpio_deep_sleep_hold_dis();
  for (auto p : {GPIO_NUM_16, GPIO_NUM_6, GPIO_NUM_5}) gpio_hold_dis(p);
  rtc_gpio_hold_dis(GPIO_NUM_9);
  rtc_gpio_deinit(GPIO_NUM_9);
  rtc_gpio_hold_dis(GPIO_NUM_1);
  rtc_gpio_deinit(GPIO_NUM_1);
}
inline const char *weckgrund() {
  switch (esp_sleep_get_wakeup_cause()) {
    case ESP_SLEEP_WAKEUP_EXT1: return "aus dem Tiefschlaf: USB-Kabel";
    case ESP_SLEEP_WAKEUP_UNDEFINED: return "Einschalten oder Reset";
    default: return "aus dem Schlaf (anderer Grund)";
  }
}
// alle 20 ms, solange schlaf_stufe() > 0. Gibt true zurueck, solange die Platine den Bildschirm braucht.
inline void schlaf_takt(esphome::display::Display *d, esphome::font::Font *mini, esphome::font::Font *winz,
                        esphome::i2c::I2CBus *bus, bool kabel, bool akku, uint32_t jetzt) {
  static int gezeigt = -1;
  const esphome::Color weiss(0xFF, 0xFF, 0xFF), orange(0xEF, 0x9F, 0x1A), blau(0x60, 0xA5, 0xFA);
  if (schlaf_stufe() == 1) {
    if (kabel) {
      schlaf_zeit() = 0;
      if (gezeigt != 1) {
        gezeigt = 1;
        if (akku) schlaf_bild(d, mini, winz, "Tiefschlaf", {"USB-Kabel abziehen,", "dann schläft sie ein.", "", "Antippen: abbrechen"}, orange);
        else schlaf_bild(d, mini, winz, "Tiefschlaf", {"Kein Akku erkannt:", "beim Abziehen geht sie", "einfach aus.", "", "Antippen: abbrechen"}, orange);
      }
      return;
    }
    if (schlaf_zeit() == 0) schlaf_zeit() = jetzt;
    if (jetzt - schlaf_zeit() < 2000) return;   // Kabel muss 2 s ab sein (CHRG flackert beim Abziehen)
    schlaf_stufe() = 2;
    schlaf_zeit() = jetzt;
    gezeigt = 2;
    schlaf_bild(d, mini, winz, "Schläft ...", {"Aufwecken:", "USB-Kabel einstecken", "oder Reset-Taste (S26)", "",
                                                "Akku voll? Dann weckt", "das Kabel nicht - Reset."}, blau);
    return;
  }
  if (schlaf_stufe() == 2 && jetzt - schlaf_zeit() > 3000) tiefschlaf(bus);
  (void) weiss;
}
inline void schlaf_abbrechen() {
  schlaf_stufe() = 0;
  schlaf_frage() = 0;
  wechsel() = true;
  if (modus() == 1) schmutz() = true;
  ESP_LOGI("schlaf", "Tiefschlaf abgebrochen");
}
}  // namespace hwt
