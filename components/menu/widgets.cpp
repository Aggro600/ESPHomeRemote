// Widgets fuer Menue- und Startseiten (2026-10-27, Nutzerwunsch wie im OpenRemote-Original): Uhr, Wetter, Akku,
// Medien, Timer, Kamera und Kombi (bis zu drei Teile nebeneinander). Gross ab zwei Rasterzeilen, sonst schmal.
// Daten: Zustaende per HTTP wie alle Kacheln (StatesView liefert Wetter/Timer mit Zusatzfeldern), Bilder ueber den
// Endpunkt /api/esphomeremote/bild (Kamera-Schnappschuss, Cover) in zwei Bildplaetzen der YAML (wbild_0/1).
#include "menu.h"
#include "language.h"   // Texte auf Englisch, wenn gewaehlt (2026-11-01)
#include "esphome/components/key_config/key_config.h"
#include "esphome/core/log.h"
#include "esphome/core/hal.h"
#include <cmath>

namespace esphome {
namespace menue {

static const char *const TAG = "menue.widget";
static const int ZEILE = 40, LUECKE = 4;
static const uint32_t C_TEXT = 0xF1F3F5, C_GRAU = 0x8B94A3, C_KARTE = 0x1A1F27, C_GRUEN = 0x22C55E;
static std::string g_wkey[2];   // was gerade im Bildplatz liegt (Entitaet + Titel bzw. Kamera)

static lv_obj_t *wtext_(lv_obj_t *p, const char *t, const lv_font_t *f, uint32_t farbe) {
  lv_obj_t *l = lv_label_create(p);
  if (f) lv_obj_set_style_text_font(l, f, 0);
  lv_obj_set_style_text_color(l, lv_color_hex(farbe), 0);
  lv_label_set_text(l, t);
  return l;
}
// Einzeilig mit "..." - kuerzt nur bei fester Hoehe, sonst bricht LVGL um und der Text laeuft in die Zeilen darunter
static void punkte_(lv_obj_t *l) {
  lv_label_set_long_mode(l, LV_LABEL_LONG_DOT);
  lv_obj_set_height(l, lv_font_get_line_height(lv_obj_get_style_text_font(l, LV_PART_MAIN)));
}
static lv_obj_t *wbox_(lv_obj_t *p) {
  lv_obj_t *o = lv_obj_create(p);
  lv_obj_remove_style_all(o);
  lv_obj_clear_flag(o, (lv_obj_flag_t) (LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE));
  return o;
}
static lv_obj_t *wbalken_(lv_obj_t *p, int breite, uint32_t farbe) {
  lv_obj_t *b = lv_bar_create(p);
  lv_obj_set_size(b, breite, 4);
  lv_bar_set_range(b, 0, 1000);
  lv_obj_set_style_bg_color(b, lv_color_hex(0x4B5563), LV_PART_MAIN);
  lv_obj_set_style_bg_color(b, lv_color_hex(farbe), LV_PART_INDICATOR);
  lv_obj_set_style_radius(b, 2, LV_PART_MAIN);
  lv_obj_set_style_radius(b, 2, LV_PART_INDICATOR);
  return b;
}
static std::string utf8_(uint32_t cp) {
  std::string s;
  s += (char) (0xF0 | (cp >> 18));
  s += (char) (0x80 | ((cp >> 12) & 0x3F));
  s += (char) (0x80 | ((cp >> 6) & 0x3F));
  s += (char) (0x80 | (cp & 0x3F));
  return s;
}

// HA-Wetterzustand -> Symbol (mdi) und deutscher Text
struct WetterInfo { const char *zustand; uint32_t cp; const char *text; };
static const WetterInfo WETTER[] = {
    {"sunny", 0xF0599, "Sonnig"}, {"clear-night", 0xF0594, "Klar"}, {"partlycloudy", 0xF0595, "Teils bewölkt"},
    {"cloudy", 0xF0590, "Bewölkt"}, {"fog", 0xF0591, "Nebel"}, {"hail", 0xF0592, "Hagel"},
    {"lightning", 0xF0593, "Gewitter"}, {"lightning-rainy", 0xF067E, "Gewitter, Regen"}, {"pouring", 0xF0596, "Starkregen"},
    {"rainy", 0xF0597, "Regen"}, {"snowy", 0xF0598, "Schnee"}, {"snowy-rainy", 0xF067F, "Schneeregen"},
    {"windy", 0xF059D, "Windig"}, {"windy-variant", 0xF059E, "Windig, bewölkt"}, {"exceptional", 0xF0F37, "Unwetter"}};
static const WetterInfo &wetter_(const char *z) {
  for (const auto &w : WETTER) if (!strcmp(w.zustand, z)) return w;
  static const WetterInfo unbekannt{"", 0xF0590, "–"};
  return unbekannt;
}

uint8_t Menue::widget_maske_(const Item &it) const {
  if (it.wart != W_KOMBI) return 1 << it.wart;
  uint8_t m = 0;
  for (JsonVariantConst v : it.j["teile"].as<JsonArrayConst>()) {
    const char *t = v | "";
    if (!strcmp(t, "uhr")) m |= 1 << W_UHR;
    else if (!strcmp(t, "wetter")) m |= 1 << W_WETTER;
    else if (!strcmp(t, "akku")) m |= 1 << W_AKKU;
    else if (!strcmp(t, "medien")) m |= 1 << W_MEDIEN;
  }
  if (m == 0) m = (1 << W_UHR) | (1 << W_WETTER);
  if (m & (1 << W_MEDIEN)) {
    const char *mz = it.j["mz"] | "immer";
    const bool laeuft = medien_laeuft_(it.j["me"] | "");
    if (!strcmp(mz, "nur") && !laeuft && m != (1 << W_MEDIEN)) m &= ~(1 << W_MEDIEN);
    else if (!strcmp(mz, "ueber") && laeuft) m = 1 << W_MEDIEN;
    else if (!strcmp(mz, "ueber") && !laeuft && m != (1 << W_MEDIEN)) m &= ~(1 << W_MEDIEN);
  }
  return m;
}

bool Menue::medien_laeuft_(const char *e) const {
  if (e == nullptr || !*e) return false;
  auto f = zustand_cache_.find(PStr(e));
  return f != zustand_cache_.end() && (f->second.state == "playing" || f->second.state == "paused" || f->second.state == "buffering");
}

bool Menue::widget_weg_(JsonObjectConst j) const {
  if (strcmp(j["art"] | "", "medien") != 0 || strcmp(j["leer"] | "", "weg") != 0) return false;
  return !medien_laeuft_(j["entity"] | "");
}

void Menue::widget_karte_(Item &it) {
  static const struct { const char *n; WidgetArt a; } ARTEN[] = {{"uhr", W_UHR}, {"wetter", W_WETTER}, {"akku", W_AKKU},
      {"medien", W_MEDIEN}, {"timer", W_TIMER}, {"kamera", W_KAMERA}, {"kombi", W_KOMBI}, {"licht", W_LICHT},
      {"touchpad", W_TPAD}, {"scroll", W_TSCROLL}, {"mausknopf", W_MKNOPF}};
  const char *art = it.j["art"] | "uhr";
  it.wart = W_UHR;
  for (auto &a : ARTEN) if (!strcmp(a.n, art)) it.wart = a.a;
  lv_obj_t *k = lv_obj_create(root_);
  lv_obj_remove_style_all(k);
  lv_obj_set_style_bg_opa(k, LV_OPA_COVER, 0);
  lv_obj_set_style_bg_color(k, lv_color_hex(C_KARTE), 0);
  lv_obj_set_style_radius(k, 10, 0);
  lv_obj_set_style_border_width(k, 2, 0);
  lv_obj_set_style_border_color(k, lv_color_hex(C_KARTE), 0);
  lv_obj_set_style_clip_corner(k, true, 0);
  lv_obj_set_pos(k, 6 + (int) (it.x * zelle_), 2 + it.y * ZEILE);
  lv_obj_set_size(k, (int) (it.w * zelle_) - LUECKE, it.h * ZEILE - LUECKE);
  lv_obj_clear_flag(k, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_add_flag(k, LV_OBJ_FLAG_SCROLL_ON_FOCUS);
  it.obj = k;
  it.bg = C_KARTE;
  // Bildplatz: Kamera immer, Medien nur gross und breit genug fuer das Cover
  const bool bild = it.wart == W_KAMERA || (it.h >= 2 && it.w >= 5 && (it.wart == W_MEDIEN || it.wart == W_KOMBI)) ||
                    (it.h >= 2 && it.wart == W_MEDIEN && !strcmp(it.j["stil"] | "", "karte"));
  if (bild && wslots_frei_ < 2 && wbild_laden) {
    it.wslot = wslots_frei_++;
    g_wkey[it.wslot].clear();
  }
  widget_teile_(it);
}

void Menue::widget_teile_(Item &it) {
  lv_obj_clean(it.obj);
  for (auto &o : it.wo) o = nullptr;
  if (it.wart == W_LICHT) { licht_bauen_(it); return; }
  if (it.wart >= W_TPAD) { maus_bauen_(it); return; }
  const uint8_t m = widget_maske_(it);
  it.wbau = m;
  const bool gross = it.h >= 2;
  const int W = (int) (it.w * zelle_) - LUECKE - 4, H = it.h * ZEILE - LUECKE - 4;
  // Reihenfolge: wie in "teile", sonst die eine Art
  uint8_t folge[4];
  int n = 0;
  if (it.wart == W_KOMBI) {
    for (JsonVariantConst v : it.j["teile"].as<JsonArrayConst>()) {
      const char *t = v | "";
      const uint8_t a = !strcmp(t, "uhr") ? W_UHR : !strcmp(t, "wetter") ? W_WETTER : !strcmp(t, "akku") ? W_AKKU
                        : !strcmp(t, "medien") ? W_MEDIEN : W_KEIN;
      if (a != W_KEIN && (m & (1 << a)) && n < 3) folge[n++] = a;
    }
    if (n == 0) for (uint8_t a : {W_UHR, W_WETTER}) if (m & (1 << a)) folge[n++] = a;
  } else {
    folge[n++] = it.wart;
  }
  const int spalte = n > 0 ? (W - (n - 1) * 4) / n : W;
  for (int i = 0; i < n; i++) {
    lv_obj_t *c = wbox_(it.obj);
    lv_obj_set_pos(c, 2 + i * (spalte + 4), 2);
    lv_obj_set_size(c, spalte, H);
    if (i > 0) {   // feine Trennlinie zwischen den Teilen
      lv_obj_t *t = wbox_(it.obj);
      lv_obj_set_style_bg_opa(t, LV_OPA_COVER, 0);
      lv_obj_set_style_bg_color(t, lv_color_hex(0x2E3643), 0);
      lv_obj_set_size(t, 1, H - 12);
      lv_obj_set_pos(t, 2 + i * (spalte + 4) - 2, 8);
    }
    widget_teil_(it, c, folge[i], spalte, H, gross);
  }
}

void Menue::widget_teil_(Item &it, lv_obj_t *p, uint8_t art, int breite, int hoehe, bool gross) {
  const lv_font_t *f_gr = f_gross_ ? f_gross_ : f_text_, *f_xl = f_xl_ ? f_xl_ : f_gr, *f_xs = f_xs_ ? f_xs_ : f_klein_;
  switch (art) {
    case W_UHR: {
      if (gross) {
        const bool riesig = f_uhr_ != nullptr && breite >= 130 && hoehe >= 70;
        it.wo[WR_ZEIT] = wtext_(p, "--:--", riesig ? f_uhr_ : f_xl, C_TEXT);
        lv_obj_align(it.wo[WR_ZEIT], LV_ALIGN_CENTER, 0, strcmp(it.j["datum"] | "nach", "aus") ? -10 : 0);
        if (strcmp(it.j["datum"] | "nach", "aus")) {
          it.wo[WR_DATUM] = wtext_(p, "", f_klein_, C_GRAU);
          lv_obj_set_width(it.wo[WR_DATUM], breite);
          lv_obj_set_style_text_align(it.wo[WR_DATUM], LV_TEXT_ALIGN_CENTER, 0);
          punkte_(it.wo[WR_DATUM]);
          lv_obj_align_to(it.wo[WR_DATUM], it.wo[WR_ZEIT], LV_ALIGN_OUT_BOTTOM_MID, 0, 0);
          if (!strcmp(it.j["datum"] | "nach", "vor")) {   // Datum ueber der Uhrzeit
            lv_obj_align(it.wo[WR_ZEIT], LV_ALIGN_CENTER, 0, 8);
            lv_obj_align_to(it.wo[WR_DATUM], it.wo[WR_ZEIT], LV_ALIGN_OUT_TOP_MID, 0, 0);
          }
        }
      } else {
        it.wo[WR_ZEIT] = wtext_(p, "--:--", f_gr, C_TEXT);
        const bool vor = !strcmp(it.j["datum"] | "nach", "vor");
        lv_obj_align(it.wo[WR_ZEIT], vor ? LV_ALIGN_RIGHT_MID : LV_ALIGN_LEFT_MID, vor ? -4 : 4, 0);
        if (strcmp(it.j["datum"] | "nach", "aus") && breite >= 110) {
          it.wo[WR_DATUM] = wtext_(p, "", f_klein_, C_GRAU);
          lv_obj_align(it.wo[WR_DATUM], vor ? LV_ALIGN_LEFT_MID : LV_ALIGN_RIGHT_MID, vor ? 4 : -4, 0);
        }
      }
      break;
    }
    case W_WETTER: {
      if (gross && f_wetter_ != nullptr) {
        it.wo[WR_W_ICON] = wtext_(p, utf8_(0xF0590).c_str(), f_wetter_, C_TEXT);
        it.wo[WR_W_TEMP] = wtext_(p, "–", f_xl, C_TEXT);
        it.wo[WR_W_TEXT] = wtext_(p, "", f_klein_, C_GRAU);
        punkte_(it.wo[WR_W_TEXT]);
        lv_obj_set_width(it.wo[WR_W_TEXT], breite - 4);
        const bool fc = breite >= 150 && hoehe >= 96;   // Vorhersage unten, wenn Platz ist
        lv_obj_align(it.wo[WR_W_ICON], LV_ALIGN_TOP_LEFT, 2, fc ? 0 : hoehe / 2 - 34);
        lv_obj_align_to(it.wo[WR_W_TEMP], it.wo[WR_W_ICON], LV_ALIGN_OUT_RIGHT_MID, 6, 0);
        lv_obj_align_to(it.wo[WR_W_TEXT], it.wo[WR_W_ICON], LV_ALIGN_OUT_BOTTOM_LEFT, 2, -2);
        if (fc) {
          lv_obj_t *r = wbox_(p);
          lv_obj_set_size(r, breite, 34);
          lv_obj_align(r, LV_ALIGN_BOTTOM_LEFT, 0, 0);
          lv_obj_set_layout(r, LV_LAYOUT_FLEX);
          lv_obj_set_flex_flow(r, LV_FLEX_FLOW_ROW);
          lv_obj_set_flex_align(r, LV_FLEX_ALIGN_SPACE_EVENLY, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
          it.wo[WR_W_FC] = r;
        }
      } else {
        it.wo[WR_W_ICON] = wtext_(p, "", f_icon_ ? f_icon_ : f_text_, C_TEXT);
        lv_obj_align(it.wo[WR_W_ICON], LV_ALIGN_LEFT_MID, 2, 0);
        it.wo[WR_W_TEMP] = wtext_(p, "–", f_text_, C_TEXT);
        lv_obj_align(it.wo[WR_W_TEMP], LV_ALIGN_LEFT_MID, 28, 0);
        if (breite >= 120) {
          it.wo[WR_W_TEXT] = wtext_(p, "", f_klein_, C_GRAU);
          punkte_(it.wo[WR_W_TEXT]);
          lv_obj_set_width(it.wo[WR_W_TEXT], breite - 92);
          lv_obj_align(it.wo[WR_W_TEXT], LV_ALIGN_RIGHT_MID, -4, 0);
          lv_obj_set_style_text_align(it.wo[WR_W_TEXT], LV_TEXT_ALIGN_RIGHT, 0);
        }
      }
      break;
    }
    case W_AKKU: {
      const char *gl = icon_("battery");
      it.wo[WR_A_ICON] = wtext_(p, gl ? gl : "", f_icon_ ? f_icon_ : f_text_, C_TEXT);
      if (gross) {
        it.wo[WR_A_WERT] = wtext_(p, "–", f_xl, C_TEXT);
        lv_obj_align(it.wo[WR_A_WERT], LV_ALIGN_CENTER, 0, -8);
        lv_obj_align_to(it.wo[WR_A_ICON], it.wo[WR_A_WERT], LV_ALIGN_OUT_TOP_MID, 0, -2);
        it.wo[WR_A_BAR] = wbalken_(p, std::min(breite - 16, 120), C_GRUEN);
        lv_obj_set_height(it.wo[WR_A_BAR], 6);
        lv_obj_align(it.wo[WR_A_BAR], LV_ALIGN_BOTTOM_MID, 0, -8);
      } else {
        lv_obj_align(it.wo[WR_A_ICON], LV_ALIGN_LEFT_MID, 2, 0);
        it.wo[WR_A_WERT] = wtext_(p, "–", f_text_, C_TEXT);
        lv_obj_align(it.wo[WR_A_WERT], LV_ALIGN_LEFT_MID, 28, 0);
      }
      break;
    }
    case W_MEDIEN: {
      const int idx = (int) (&it - items_.data());
      // Knopf (prev/play/next) mit eigenem Klick; user_data = Index * 4 + Funktion
      auto knopf = [&](lv_obj_t *par, const char *icon, int fn, int groesse) {
        lv_obj_t *b = lv_obj_create(par);
        lv_obj_remove_style_all(b);
        lv_obj_set_size(b, groesse, groesse);
        lv_obj_set_style_radius(b, groesse / 2, 0);
        lv_obj_set_style_bg_opa(b, LV_OPA_COVER, 0);
        lv_obj_set_style_bg_color(b, lv_color_hex(fn == 1 ? akzent_ : 0x232A35), 0);
        lv_obj_set_style_bg_color(b, lv_color_hex(0x4B5563), LV_STATE_PRESSED);
        lv_obj_clear_flag(b, LV_OBJ_FLAG_SCROLLABLE);
        lv_obj_add_flag(b, LV_OBJ_FLAG_CLICKABLE);
        const char *gl = icon_(icon);
        lv_obj_t *l = wtext_(b, gl ? gl : "", f_icon_ ? f_icon_ : f_text_, C_TEXT);
        lv_obj_center(l);
        lv_obj_set_user_data(b, (void *) (intptr_t) (idx * 8 + fn));
        lv_obj_add_event_cb(b, Menue::wknopf_cb_, LV_EVENT_CLICKED, this);
        return b;
      };
      // Darstellung "karte" (2026-10-30, wie die eingebaute Startseite): Cover fuellt die Karte, unten abgedunkelt mit
      // Titel/Interpret, Fortschritt und Zurueck/Play/Weiter (+ Leiser/Lauter, wenn breit genug)
      if (gross && !strcmp(it.j["stil"] | "", "karte")) {
        lv_obj_set_style_pad_all(p, 0, 0);
        lv_obj_set_pos(p, -2, -2);
        lv_obj_set_size(p, breite + 4, hoehe + 4);
        const char *gl = icon_("music-note");
        lv_obj_align(wtext_(p, gl ? gl : "", f_icon_ ? f_icon_ : f_text_, 0x4B5563), LV_ALIGN_CENTER, 0, -hoehe / 5);
        if (it.wslot >= 0) {
          it.wo[WR_M_BILD] = lv_image_create(p);
          lv_obj_center(it.wo[WR_M_BILD]);
          lv_obj_add_flag(it.wo[WR_M_BILD], LV_OBJ_FLAG_HIDDEN);
        }
        const int g = std::min(34, std::max(26, hoehe / 4));
        const int unten = std::min(hoehe + 4, g + 52);   // abgedunkelter Bereich unten
        lv_obj_t *sc = wbox_(p);
        lv_obj_set_size(sc, breite + 4, unten + 24);
        lv_obj_align(sc, LV_ALIGN_BOTTOM_MID, 0, 0);
        lv_obj_set_style_bg_color(sc, lv_color_hex(0x000000), 0);
        lv_obj_set_style_bg_grad_color(sc, lv_color_hex(0x000000), 0);
        lv_obj_set_style_bg_main_opa(sc, LV_OPA_TRANSP, 0);
        lv_obj_set_style_bg_grad_opa(sc, LV_OPA_80, 0);
        lv_obj_set_style_bg_main_stop(sc, 0, 0);
        lv_obj_set_style_bg_grad_stop(sc, 110, 0);
        lv_obj_set_style_bg_grad_dir(sc, LV_GRAD_DIR_VER, 0);
        lv_obj_set_style_bg_opa(sc, LV_OPA_COVER, 0);
        const int tb = breite - 12;
        it.wo[WR_M_TITEL] = wtext_(p, "Nichts läuft", f_text_, C_TEXT);
        punkte_(it.wo[WR_M_TITEL]);
        lv_obj_set_width(it.wo[WR_M_TITEL], tb);
        lv_obj_align(it.wo[WR_M_TITEL], LV_ALIGN_BOTTOM_LEFT, 8, -(g + 26));
        it.wo[WR_M_SUB] = wtext_(p, "", f_klein_, 0xCBD5E1);
        punkte_(it.wo[WR_M_SUB]);
        lv_obj_set_width(it.wo[WR_M_SUB], tb);
        lv_obj_align(it.wo[WR_M_SUB], LV_ALIGN_BOTTOM_LEFT, 8, -(g + 10));
        lv_obj_t *r = wbox_(p);
        lv_obj_set_size(r, breite - 4, g);
        lv_obj_align(r, LV_ALIGN_BOTTOM_MID, 0, -6);
        lv_obj_set_layout(r, LV_LAYOUT_FLEX);
        lv_obj_set_flex_flow(r, LV_FLEX_FLOW_ROW);
        lv_obj_set_flex_align(r, LV_FLEX_ALIGN_SPACE_EVENLY, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
        const bool laut = (it.j["laut"] | true) && breite >= 5 * (g + 6);
        if (laut) knopf(r, "volume-minus", 4, g - 4);
        knopf(r, "skip-previous", 0, g);
        it.wo[WR_M_PLAY] = lv_obj_get_child(knopf(r, "play-pause", 1, g), 0);
        knopf(r, "skip-next", 2, g);
        if (laut) knopf(r, "volume-plus", 3, g - 4);
        it.wo[WR_M_BAR] = wbalken_(p, breite + 4, 0xEF4444);
        lv_obj_set_style_radius(it.wo[WR_M_BAR], 0, LV_PART_MAIN);
        lv_obj_set_style_radius(it.wo[WR_M_BAR], 0, LV_PART_INDICATOR);
        lv_obj_set_height(it.wo[WR_M_BAR], 3);
        lv_obj_align(it.wo[WR_M_BAR], LV_ALIGN_BOTTOM_MID, 0, 0);
        lv_obj_add_flag(it.wo[WR_M_BAR], LV_OBJ_FLAG_HIDDEN);
        break;
      }
      int x0 = 0;
      if (gross && it.wslot >= 0 && breite >= 180) {   // Cover links, quadratisch
        const int s = hoehe - 4;
        lv_obj_t *rahmen = wbox_(p);
        lv_obj_set_size(rahmen, s, s);
        lv_obj_set_pos(rahmen, 0, 2);
        lv_obj_set_style_radius(rahmen, 8, 0);
        lv_obj_set_style_clip_corner(rahmen, true, 0);
        lv_obj_set_style_bg_opa(rahmen, LV_OPA_COVER, 0);
        lv_obj_set_style_bg_color(rahmen, lv_color_hex(0x0E1116), 0);
        const char *gl = icon_("music-note");
        lv_obj_center(wtext_(rahmen, gl ? gl : "", f_icon_ ? f_icon_ : f_text_, C_GRAU));
        it.wo[WR_M_BILD] = lv_image_create(rahmen);
        lv_obj_center(it.wo[WR_M_BILD]);
        lv_obj_add_flag(it.wo[WR_M_BILD], LV_OBJ_FLAG_HIDDEN);
        x0 = s + 8;
      }
      const int bw = breite - x0 - (x0 > 0 ? 6 : 0);   // neben dem Cover rechts etwas Luft zum Kartenrand
      if (gross) {
        it.wo[WR_M_TITEL] = wtext_(p, "Nichts läuft", f_text_, C_TEXT);
        punkte_(it.wo[WR_M_TITEL]);
        lv_obj_set_width(it.wo[WR_M_TITEL], bw);
        lv_obj_set_pos(it.wo[WR_M_TITEL], x0, 2);
        it.wo[WR_M_SUB] = wtext_(p, "", f_klein_, C_GRAU);
        punkte_(it.wo[WR_M_SUB]);
        lv_obj_set_width(it.wo[WR_M_SUB], bw);
        lv_obj_set_pos(it.wo[WR_M_SUB], x0, 22);
        it.wo[WR_M_BAR] = wbalken_(p, bw, 0xEF4444);
        lv_obj_set_pos(it.wo[WR_M_BAR], x0, 42);
        lv_obj_add_flag(it.wo[WR_M_BAR], LV_OBJ_FLAG_HIDDEN);
        if (hoehe >= 70) {
          const int g = std::min(34, (bw - 8) / 3);
          lv_obj_t *r = wbox_(p);
          lv_obj_set_size(r, bw, g);
          lv_obj_set_pos(r, x0, hoehe - g - 2);
          lv_obj_set_layout(r, LV_LAYOUT_FLEX);
          lv_obj_set_flex_flow(r, LV_FLEX_FLOW_ROW);
          lv_obj_set_flex_align(r, LV_FLEX_ALIGN_SPACE_EVENLY, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
          knopf(r, "skip-previous", 0, g);
          it.wo[WR_M_PLAY] = lv_obj_get_child(knopf(r, "play-pause", 1, g), 0);
          knopf(r, "skip-next", 2, g);
        }
      } else {
        lv_obj_t *b = knopf(p, "play-pause", 1, std::min(30, hoehe - 2));
        lv_obj_align(b, LV_ALIGN_LEFT_MID, 0, 0);
        it.wo[WR_M_PLAY] = lv_obj_get_child(b, 0);
        it.wo[WR_M_TITEL] = wtext_(p, "Nichts läuft", f_klein_, C_TEXT);
        punkte_(it.wo[WR_M_TITEL]);
        lv_obj_set_width(it.wo[WR_M_TITEL], breite - 38);
        lv_obj_align(it.wo[WR_M_TITEL], LV_ALIGN_TOP_LEFT, 36, 0);
        it.wo[WR_M_SUB] = wtext_(p, "", f_xs, C_GRAU);
        punkte_(it.wo[WR_M_SUB]);
        lv_obj_set_width(it.wo[WR_M_SUB], breite - 38);
        lv_obj_align(it.wo[WR_M_SUB], LV_ALIGN_BOTTOM_LEFT, 36, 0);
      }
      break;
    }
    case W_TIMER: {
      if (gross) {
        it.wo[WR_T_NAME] = wtext_(p, it.j["label"] | "Timer", f_klein_, C_GRAU);
        punkte_(it.wo[WR_T_NAME]);
        lv_obj_set_width(it.wo[WR_T_NAME], breite - 4);
        lv_obj_align(it.wo[WR_T_NAME], LV_ALIGN_TOP_LEFT, 2, 0);
        it.wo[WR_T_ZEIT] = wtext_(p, "--:--", f_uhr_ != nullptr && breite >= 150 && hoehe >= 70 ? f_uhr_ : f_xl, C_TEXT);
        lv_obj_align(it.wo[WR_T_ZEIT], LV_ALIGN_CENTER, 0, 2);
        it.wo[WR_T_BAR] = wbalken_(p, breite - 8, akzent_);
        lv_obj_align(it.wo[WR_T_BAR], LV_ALIGN_BOTTOM_MID, 0, -4);
      } else {
        const char *gl = icon_("timer-outline");
        lv_obj_align(wtext_(p, gl ? gl : "", f_icon_ ? f_icon_ : f_text_, akzent_), LV_ALIGN_LEFT_MID, 2, 0);
        it.wo[WR_T_NAME] = wtext_(p, it.j["label"] | "Timer", f_klein_, C_GRAU);
        punkte_(it.wo[WR_T_NAME]);
        lv_obj_set_width(it.wo[WR_T_NAME], breite - 110);
        lv_obj_align(it.wo[WR_T_NAME], LV_ALIGN_LEFT_MID, 28, 0);
        it.wo[WR_T_ZEIT] = wtext_(p, "--:--", f_gr, C_TEXT);
        lv_obj_align(it.wo[WR_T_ZEIT], LV_ALIGN_RIGHT_MID, -4, 0);
      }
      break;
    }
    case W_KAMERA: {
      lv_obj_set_style_bg_color(it.obj, lv_color_hex(0x000000), 0);
      lv_obj_set_style_border_color(it.obj, lv_color_hex(0x000000), 0);
      it.bg = 0x000000;
      it.wo[WR_K_PH] = wtext_(p, it.wslot >= 0 ? "Bild wird geladen ..." : "Kein Bildplatz frei", f_klein_, C_GRAU);
      lv_obj_center(it.wo[WR_K_PH]);
      it.wo[WR_K_BILD] = lv_image_create(it.obj);   // ueber die ganze Karte (ohne Spalten-Innenrand)
      lv_obj_center(it.wo[WR_K_BILD]);
      lv_obj_add_flag(it.wo[WR_K_BILD], LV_OBJ_FLAG_HIDDEN);
      const char *n = it.j["label"] | "";
      if (*n) {
        lv_obj_t *l = wtext_(it.obj, n, f_xs, C_TEXT);
        lv_obj_set_style_bg_opa(l, LV_OPA_60, 0);
        lv_obj_set_style_bg_color(l, lv_color_hex(0x000000), 0);
        lv_obj_set_style_pad_hor(l, 4, 0);
        lv_obj_align(l, LV_ALIGN_BOTTOM_LEFT, 4, -3);
      }
      break;
    }
    default:
      break;
  }
}

void Menue::widget_zustand_(Item &it) {
  if (it.obj == nullptr) return;
  if (it.wart == W_LICHT) { licht_zustand_(it); return; }
  if (it.wart >= W_TPAD) return;   // Touchpad-Teile haben keinen Zustand
  // Kombi: Medien kommt/geht mit der Wiedergabe -> Inhalt neu aufbauen
  if (it.wart == W_KOMBI && widget_maske_(it) != it.wbau) widget_teile_(it);
  const char *e = it.j["entity"] | "";
  char b[64];
  // Wetter
  if (it.wo[WR_W_TEMP] != nullptr) {
    const char *we = it.wart == W_KOMBI ? (it.j["we"] | "") : e;
    auto f = zustand_cache_.find(PStr(we));
    if (f != zustand_cache_.end()) {
      const EntZustand &z = f->second;
      const WetterInfo &w = wetter_(z.state.c_str());
      const auto ta = z.attr.find(PStr("temperature"));
      const char *t = ta != z.attr.end() ? ta->second.c_str() : "";
      if (*t) {
        snprintf(b, sizeof(b), "%s°", t);
        for (char *c = b; *c; c++) if (*c == '.') *c = ',';
      } else {
        snprintf(b, sizeof(b), "–");
      }
      lv_label_set_text(it.wo[WR_W_TEMP], b);
      if (lv_obj_get_style_text_font(it.wo[WR_W_ICON], LV_PART_MAIN) == f_wetter_ && f_wetter_ != nullptr) {
        lv_label_set_text(it.wo[WR_W_ICON], utf8_(w.cp).c_str());
      } else {
        // schmal: Symbol aus der Menue-Schrift (Namen weather-*)
        static const struct { uint32_t cp; const char *n; } NAMEN[] = {
            {0xF0599, "weather-sunny"}, {0xF0594, "weather-night"}, {0xF0595, "weather-partly-cloudy"},
            {0xF0590, "weather-cloudy"}, {0xF0591, "weather-fog"}, {0xF0592, "weather-hail"},
            {0xF0593, "weather-lightning"}, {0xF067E, "weather-lightning-rainy"}, {0xF0596, "weather-pouring"},
            {0xF0597, "weather-rainy"}, {0xF0598, "weather-snowy"}, {0xF067F, "weather-snowy-rainy"},
            {0xF059D, "weather-windy"}, {0xF059E, "weather-windy-variant"}, {0xF0F37, "weather-sunny-alert"}};
        const char *gl = nullptr;
        for (auto &n : NAMEN) if (n.cp == w.cp) gl = icon_(n.n);
        lv_label_set_text(it.wo[WR_W_ICON], gl ? gl : "");
      }
      if (it.wo[WR_W_TEXT] != nullptr) {
        const auto fa = z.attr.find(PStr("humidity"));
        if (it.h >= 2 && fa != z.attr.end() && !fa->second.empty()) snprintf(b, sizeof(b), "%s · %s %%", w.text, fa->second.c_str());
        else snprintf(b, sizeof(b), "%s", w.text);
        lv_label_set_text(it.wo[WR_W_TEXT], b);
      }
      if (it.wo[WR_W_FC] != nullptr) {
        lv_obj_clean(it.wo[WR_W_FC]);
        const auto fc = z.attr.find(PStr("fc"));
        std::string rest = fc != z.attr.end() ? fc->second.c_str() : "";
        int n = 0;
        while (!rest.empty() && n < 4) {
          const size_t sem = rest.find(';');
          std::string tag = rest.substr(0, sem);
          rest = sem == std::string::npos ? "" : rest.substr(sem + 1);
          if (n++ == 0) continue;   // heute steht schon oben
          char tg[8] = "", zs[24] = "";
          int mx = -99, mn = -99;
          if (sscanf(tag.c_str(), "%7[^|]|%23[^|]|%d|%d", tg, zs, &mx, &mn) < 2) continue;
          lv_obj_t *s = wbox_(it.wo[WR_W_FC]);
          lv_obj_set_size(s, LV_SIZE_CONTENT, 34);
          lv_obj_set_layout(s, LV_LAYOUT_FLEX);
          lv_obj_set_flex_flow(s, LV_FLEX_FLOW_ROW);
          lv_obj_set_flex_align(s, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
          lv_obj_set_style_pad_column(s, 2, 0);
          wtext_(s, tg, f_xs_ ? f_xs_ : f_klein_, C_GRAU);
          const WetterInfo &wi = wetter_(zs);
          static const struct { uint32_t cp; const char *n; } KN[] = {
              {0xF0599, "weather-sunny"}, {0xF0594, "weather-night"}, {0xF0595, "weather-partly-cloudy"},
              {0xF0590, "weather-cloudy"}, {0xF0591, "weather-fog"}, {0xF0592, "weather-hail"},
              {0xF0593, "weather-lightning"}, {0xF067E, "weather-lightning-rainy"}, {0xF0596, "weather-pouring"},
              {0xF0597, "weather-rainy"}, {0xF0598, "weather-snowy"}, {0xF067F, "weather-snowy-rainy"},
              {0xF059D, "weather-windy"}, {0xF059E, "weather-windy-variant"}, {0xF0F37, "weather-sunny-alert"}};
          const char *gl = nullptr;
          for (auto &k : KN) if (k.cp == wi.cp) gl = icon_(k.n);
          if (gl) wtext_(s, gl, f_icon_, C_TEXT);
          if (mx > -99) {
            snprintf(b, sizeof(b), mn > -99 ? "%d°/%d°" : "%d°", mx, mn);
            wtext_(s, b, f_xs_ ? f_xs_ : f_klein_, C_TEXT);
          }
        }
      }
    }
  }
  // Medien
  if (it.wo[WR_M_TITEL] != nullptr) {
    const char *me = it.wart == W_KOMBI ? (it.j["me"] | "") : e;
    auto f = zustand_cache_.find(PStr(me));
    const bool laeuft = medien_laeuft_(me);
    std::string titel, sub;
    if (f != zustand_cache_.end()) {
      const EntZustand &z = f->second;
      auto at = [&](const char *k) { auto x = z.attr.find(PStr(k)); return x != z.attr.end() ? std::string(x->second.c_str()) : std::string(); };
      titel = at("media_title");
      sub = at("media_artist");
      if (sub.empty()) sub = at("app_name");
      if (titel.empty() && laeuft) titel = at("app_name");
    }
    lv_label_set_text(it.wo[WR_M_TITEL], laeuft && !titel.empty() ? titel.c_str() : (laeuft ? "Wiedergabe" : "Nichts läuft"));
    if (it.wo[WR_M_SUB] != nullptr) lv_label_set_text(it.wo[WR_M_SUB], laeuft ? sub.c_str() : "");
    if (it.wo[WR_M_PLAY] != nullptr) {
      const bool spielt = f != zustand_cache_.end() && f->second.state == "playing";
      const char *gl = icon_(spielt ? "pause" : "play");
      if (gl) lv_label_set_text(it.wo[WR_M_PLAY], gl);
    }
    if (it.wo[WR_M_BILD] != nullptr && it.wslot >= 0) {
      const std::string key = laeuft ? std::string(me) + "|" + titel : std::string();
      if (key.empty()) { lv_obj_add_flag(it.wo[WR_M_BILD], LV_OBJ_FLAG_HIDDEN); g_wkey[it.wslot].clear(); }
      else if (key != g_wkey[it.wslot]) { g_wkey[it.wslot] = key; widget_bild_(it, true); }
    }
  }
  widget_tick_();
}

// Jede Sekunde: Uhr, Akku, Timer-Countdown, Medien-Fortschritt, Kamera nachladen
void Menue::widget_tick_() {
  int h = 0, mi = 0, wt = 0, tg = 0, mo = 0;
  const bool zeit_ok = zeit && zeit(h, mi, wt, tg, mo);
  int pct = -1;
  bool laedt = false;
  if (akku) akku(pct, laedt);
  static const char *const WTAG[] = {"Mo", "Di", "Mi", "Do", "Fr", "Sa", "So"};
  static const char *const MON[] = {"Jan", "Feb", "Mär", "Apr", "Mai", "Jun", "Jul", "Aug", "Sep", "Okt", "Nov", "Dez"};
  char b[48];
  for (auto &it : items_) {
    if (it.typ != T_WIDGET || it.obj == nullptr) continue;
    if (it.wo[WR_ZEIT] != nullptr) {
      if (zeit_ok) snprintf(b, sizeof(b), "%02d:%02d", h, mi); else snprintf(b, sizeof(b), "--:--");
      if (strcmp(lv_label_get_text(it.wo[WR_ZEIT]), b)) lv_label_set_text(it.wo[WR_ZEIT], b);
      if (it.wo[WR_DATUM] != nullptr && zeit_ok && wt >= 0 && wt < 7 && mo >= 1 && mo <= 12) {
        snprintf(b, sizeof(b), sprache::englisch() ? "%s, %d %s" : "%s, %d. %s", sprache::tr(WTAG[wt]), tg, sprache::tr(MON[mo - 1]));
        if (strcmp(lv_label_get_text(it.wo[WR_DATUM]), b)) lv_label_set_text(it.wo[WR_DATUM], b);
      }
    }
    if (it.wo[WR_A_WERT] != nullptr && pct >= 0) {
      snprintf(b, sizeof(b), "%d %%", pct);
      lv_label_set_text(it.wo[WR_A_WERT], b);
      const char *gl = icon_(laedt ? "battery-charging" : "battery");
      if (gl && it.wo[WR_A_ICON] != nullptr) {
        lv_label_set_text(it.wo[WR_A_ICON], gl);
        lv_obj_set_style_text_color(it.wo[WR_A_ICON], lv_color_hex(laedt ? C_GRUEN : pct <= 15 ? 0xEF4444 : C_TEXT), 0);
      }
      if (it.wo[WR_A_BAR] != nullptr) {
        lv_bar_set_value(it.wo[WR_A_BAR], pct * 10, LV_ANIM_OFF);
        lv_obj_set_style_bg_color(it.wo[WR_A_BAR], lv_color_hex(pct <= 15 ? 0xEF4444 : pct <= 30 ? 0xF59E0B : C_GRUEN), LV_PART_INDICATOR);
      }
    }
    if (it.wo[WR_T_ZEIT] != nullptr) {
      auto f = zustand_cache_.find(PStr(it.j["entity"] | ""));
      if (f != zustand_cache_.end()) {
        const EntZustand &z = f->second;
        auto zahl = [&](const char *k) { auto x = z.attr.find(PStr(k)); return x != z.attr.end() ? atoi(x->second.c_str()) : 0; };
        int rest = zahl("rest");
        const int dauer = zahl("dauer");
        // Countdown aus einem Endzeit-/Restzeit-Sensor (2026-12-08): laeuft, solange Restzeit da ist
        auto cdx = z.attr.find(PStr("cd"));
        const bool cd = cdx != z.attr.end() && cdx->second == "1";
        const bool laeuft = cd ? rest > 0 : z.state == "active";
        if (laeuft) rest = std::max(0, rest - (int) ((millis() - z.pos_ms) / 1000));
        if (cd && rest <= 0) snprintf(b, sizeof(b), "%s", "Fertig");
        else if (rest >= 3600) snprintf(b, sizeof(b), "%d:%02d:%02d", rest / 3600, rest / 60 % 60, rest % 60);
        else snprintf(b, sizeof(b), "%d:%02d", rest / 60, rest % 60);
        lv_label_set_text(it.wo[WR_T_ZEIT], b);
        lv_obj_set_style_text_color(it.wo[WR_T_ZEIT], lv_color_hex(laeuft ? C_TEXT : C_GRAU), 0);
        if (it.wo[WR_T_BAR] != nullptr)
          lv_bar_set_value(it.wo[WR_T_BAR], cd && rest <= 0 && dauer > 0 ? 1000 : dauer > 0 ? std::max(0, (dauer - rest)) * 1000 / dauer : 0, LV_ANIM_OFF);
        if (it.wo[WR_T_NAME] != nullptr && (cd || !*(it.j["label"] | ""))) {
          auto n = z.attr.find(PStr("name"));
          const char *lb = it.j["label"] | "";
          std::string t = *lb ? lb : (n != z.attr.end() ? n->second.c_str() : "Timer");
          if (cd) {   // "3D-Drucker · fertig 18:17"
            auto en = z.attr.find(PStr("ende"));
            if (laeuft && en != z.attr.end() && !en->second.empty()) t += std::string(sprache::tr(" · fertig ")) + en->second.c_str();
            else if (!laeuft) t += sprache::tr(" · fertig");
          } else if (z.state == "paused") t += sprache::tr(" · Pause");
          else if (z.state == "idle") t += sprache::tr(" · aus");
          lv_label_set_text(it.wo[WR_T_NAME], t.c_str());
        }
      }
    }
    if (it.wo[WR_M_BAR] != nullptr) {
      auto f = zustand_cache_.find(PStr(it.wart == W_KOMBI ? (it.j["me"] | "") : (it.j["entity"] | "")));
      bool zeig = false;
      if (f != zustand_cache_.end()) {
        const EntZustand &z = f->second;
        auto x = z.attr.find(PStr("media_position")), d = z.attr.find(PStr("media_duration"));
        float pos = x != z.attr.end() ? atof(x->second.c_str()) : -1, dur = d != z.attr.end() ? atof(d->second.c_str()) : 0;
        if (pos >= 0 && dur > 0) {
          if (z.state == "playing") pos += (millis() - z.pos_ms) / 1000.0f;
          lv_bar_set_value(it.wo[WR_M_BAR], (int) std::min(1000.0f, pos * 1000 / dur), LV_ANIM_OFF);
          zeig = true;
        }
      }
      if (zeig) lv_obj_remove_flag(it.wo[WR_M_BAR], LV_OBJ_FLAG_HIDDEN); else lv_obj_add_flag(it.wo[WR_M_BAR], LV_OBJ_FLAG_HIDDEN);
    }
    if (it.wart == W_KAMERA && it.wslot >= 0 && (it.wtakt_ms == 0 || (int32_t) (millis() - it.wtakt_ms) >= 0)) {
      const int takt = std::max(3, (int) (it.j["takt"] | 10));
      it.wtakt_ms = millis() + takt * 1000;
      if (it.wtakt_ms == 0) it.wtakt_ms = 1;
      widget_bild_(it, true);
    }
  }
}

void Menue::widget_bild_(Item &it, bool sofort) {
  if (it.wslot < 0 || !wbild_laden || tk_ == nullptr) return;
  const char *e = it.wart == W_KAMERA ? (it.j["entity"] | "") : it.wart == W_KOMBI ? (it.j["me"] | "") : (it.j["entity"] | "");
  if (!*e) return;
  int w, h;
  if (it.wart == W_KAMERA || (it.wart == W_MEDIEN && !strcmp(it.j["stil"] | "", "karte"))) {   // Karte: Cover fuellt alles
    w = (int) (it.w * zelle_) - LUECKE; h = it.h * ZEILE - LUECKE;
  } else { w = h = it.h * ZEILE - LUECKE - 8; }   // Cover quadratisch
  char q[48];
  snprintf(q, sizeof(q), "&w=%d&h=%d&m=%s", w, h, (it.wart == W_KAMERA || it.wart == W_MEDIEN) && !strcmp(it.j["bild"] | "", "ganz") ? "ganz" : "voll");   // Medien: Cover ganz/voll (2026-10-31)
  const std::string url = "http://" + tk_->host() + "/api/esphomeremote/bild?k=" + tk_->schluessel() + "&e=" + e + q;
  if (it.wart == W_KAMERA) g_wkey[it.wslot] = e;
  wbild_laden(it.wslot, url);
  (void) sofort;
}

void Menue::wbild_fertig(int slot) {
  if (!wbild || root_ == nullptr || lv_screen_active() != lv_obj_get_screen(root_)) return;
  const void *src = wbild(slot);
  if (src == nullptr) return;
  for (auto &it : items_) {
    if (it.typ != T_WIDGET || it.wslot != slot) continue;
    lv_obj_t *img = it.wart == W_KAMERA ? it.wo[WR_K_BILD] : it.wo[WR_M_BILD];
    if (img == nullptr) continue;
    lv_image_set_src(img, src);
    lv_obj_center(img);
    lv_obj_remove_flag(img, LV_OBJ_FLAG_HIDDEN);
    if (it.wo[WR_K_PH] != nullptr) lv_obj_add_flag(it.wo[WR_K_PH], LV_OBJ_FLAG_HIDDEN);
  }
}

void Menue::widget_ausloesen_(Item &it, int richtung) {
  if (it.wart == W_LICHT) {
    // 2026-11-01 (Nutzer): OK kurz = Unterseite (falls eingetragen, sonst an/aus), OK lang = an/aus (Menue::taste),
    // Links/Rechts = dunkler/heller - auch ohne sichtbaren Regler (kleine Karte), dann vom bekannten Stand aus
    if (richtung == 0) {
      if (licht_ok_(it)) return;   // Palette / Szene unter dem Steuerkreuz
      const std::string ziel = it.j["ziel"] | "";
      if (!ziel.empty() && seite_index_(ziel.c_str()) >= 0) { unterseite_oeffnen_(ziel); return; }
      licht_senden_(it, "toggle", "");
      return;
    }
    if (it.lteil != 0 && it.lteil != 2 && licht_taste_(it, richtung, 0)) return;
    const int jetzt = it.wo[WR_L_HELL] != nullptr ? (int) lv_slider_get_value(it.wo[WR_L_HELL]) : licht_hell_jetzt_(it);
    const int v = std::max(0, std::min(100, jetzt + richtung * 10));   // 0 = aus
    if (it.wo[WR_L_HELL] != nullptr) lv_slider_set_value(it.wo[WR_L_HELL], v, LV_ANIM_ON);
    licht_senden_(it, "brightness", std::to_string(v));
    licht_zustand_(it);
    return;
  }
  const char *e = it.wart == W_KOMBI ? (it.j["me"] | "") : (it.j["entity"] | "");
  if (!*e) return;
  if (it.wart == W_TIMER) {
    if (strncmp(e, "timer.", 6) != 0) { abf_ab_ = millis() + 700; return; }   // Countdown-Sensor: nichts zu schalten
    auto f = zustand_cache_.find(PStr(e));
    const bool laeuft = f != zustand_cache_.end() && f->second.state == "active";
    tk_->ha_aufruf(laeuft ? "timer.pause" : "timer.start", {{"entity_id", e}});
  } else if (it.wart == W_MEDIEN || (it.wart == W_KOMBI && (it.wbau & (1 << W_MEDIEN)))) {
    // Antippen/OK oeffnet ein Popup (Konfigurator "Antippen", 2026-11-01), sonst Play/Pause
    const char *tipp = it.j["tipp"] | "";
    if (richtung == 0 && *tipp && popup_auf) { popup_auf(tipp, true); return; }
    if (medien_taste && medien_taste(e, richtung == -1 ? 2 : richtung == 1 ? 1 : richtung == 3 ? 3 : richtung == 4 ? 4 : 0)) { abf_ab_ = millis() + 700; return; }
    const char *svc = richtung == -1 ? "media_player.media_previous_track" : richtung == 1 ? "media_player.media_next_track"
                      : richtung == 3 ? "media_player.volume_up" : richtung == 4 ? "media_player.volume_down" : "media_player.media_play_pause";
    tk_->ha_aufruf(svc, {{"entity_id", e}});
  }
  abf_ab_ = millis() + 700;
}

void Menue::wknopf_cb_(lv_event_t *e) {
  auto *self = (Menue *) lv_event_get_user_data(e);
  const int v = (int) (intptr_t) lv_obj_get_user_data((lv_obj_t *) lv_event_get_current_target(e));
  const int i = v / 8, fn = v % 8;
  if (i < 0 || i >= (int) self->items_.size()) return;
  lv_event_stop_bubbling(e);
  // fn 0 zurueck, 1 Play/Pause, 2 weiter, 3 lauter, 4 leiser -> richtung -1, 0, 1, 3, 4
  self->widget_ausloesen_(self->items_[i], fn <= 2 ? fn - 1 : fn);
}


// ============================================================================ Licht (2026-10-29)
// Kopf (Schalter in Lampenfarbe, Name, Zustand, Prozent) | Lampen | Helligkeit | Farbtemperatur | Farbton | Palette | Szenen.
// Was nicht in die Hoehe passt, entfaellt von unten. Kann die gewaehlte Lampe etwas nicht, ist die Zeile gedimmt.
namespace {
enum LCode : int { LC_POWER = 0, LC_KOPF = 1, LC_HELL = 2, LC_TEMP = 3, LC_FARBE = 4, LC_CHIP = 8, LC_PAL = 25, LC_SZENE = 40 };
struct PalEintrag { bool kelvin; int wert; uint32_t farbe; };
const PalEintrag PALETTE[] = {{true, 2200, 0xFF9F45}, {true, 2700, 0xFFB46B}, {true, 4000, 0xFFE4C4}, {true, 6500, 0xE6F0FF},
                              {false, 0, 0xFF3B30}, {false, 30, 0xFF9500}, {false, 120, 0x34C759}, {false, 210, 0x0A84FF},
                              {false, 280, 0xBF5AF2}, {false, 330, 0xFF2D78}};
const uint32_t REGENBOGEN[] = {0xFF0000, 0xFFFF00, 0x00FF00, 0x00FFFF, 0x0000FF, 0xFF00FF, 0xFF0000};
uint32_t kelvin_rgb(int k) {   // Naeherung (Tanner Helland) - nur fuer die Anzeige
  const float t = k / 100.0f;
  float r, g, b;
  if (t <= 66) { r = 255; g = 99.47f * logf(t) - 161.12f; b = t <= 19 ? 0 : 138.52f * logf(t - 10) - 305.04f; }
  else { r = 329.7f * powf(t - 60, -0.1332f); g = 288.12f * powf(t - 60, -0.0755f); b = 255; }
  auto c = [](float v) { return (uint32_t) std::max(0.0f, std::min(255.0f, v)); };
  return (c(r) << 16) | (c(g) << 8) | c(b);
}
uint32_t hsv_rgb(int h, int s) { return lv_color_to_u32(lv_color_hsv_to_rgb((uint16_t) (h % 360), (uint8_t) s, 100)) & 0xFFFFFF; }
lv_obj_t *lbox(lv_obj_t *p, int x, int y, int w, int h, uint32_t farbe, int radius) {
  lv_obj_t *o = lv_obj_create(p);
  lv_obj_remove_style_all(o);
  lv_obj_clear_flag(o, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_set_pos(o, x, y);
  lv_obj_set_size(o, w, h);
  lv_obj_set_style_bg_opa(o, LV_OPA_COVER, 0);
  lv_obj_set_style_bg_color(o, lv_color_hex(farbe), 0);
  lv_obj_set_style_radius(o, radius, 0);
  return o;
}
std::string kurzname(const char *e) {   // light.kuche_deckenlampe -> "kuche deckenlampe"
  const char *p = strchr(e, '.');
  std::string s = p ? p + 1 : e;
  for (auto &c : s) if (c == '_') c = ' ';
  return s;
}
}  // namespace

std::string Menue::licht_ziele_(const Item &it, bool fuer_aufruf) const {
  JsonArrayConst la = it.j["lichter"];
  if (it.lwahl >= 0 && it.lwahl < (int) la.size()) return la[it.lwahl]["e"] | "";
  const char *g = it.j["gruppe"] | "";
  if (fuer_aufruf && *g) return g;
  std::string s;
  for (JsonObjectConst l : la) { if (!s.empty()) s += ","; s += l["e"] | ""; }
  return s;
}

void Menue::licht_bauen_(Item &it) {
  const int idx = &it - items_.data();
  const int W = (int) (it.w * zelle_) - LUECKE - 4, H = it.h * ZEILE - LUECKE - 4;
  JsonArrayConst la = it.j["lichter"];
  const int n = std::min<int>(la.size(), 15);
  JsonArrayConst tl = it.j["lteile"];
  auto teil = [&](const char *t) {
    if (tl.isNull()) return true;
    for (JsonVariantConst v : tl) if (!strcmp(v | "", t)) return true;
    return false;
  };
  auto klick = [&](lv_obj_t *o, int code) {
    lv_obj_add_flag(o, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_user_data(o, (void *) (intptr_t) (idx * 64 + code));
    lv_obj_add_event_cb(o, Menue::licht_cb_, LV_EVENT_CLICKED, this);
  };
  const lv_font_t *f_xs = f_xs_ ? f_xs_ : f_klein_, *f_ic = f_icon_ ? f_icon_ : f_text_;
  const bool ziel = *(it.j["ziel"] | "");
  int y = 2;
  // Kopf: runder Schalter (Lampenfarbe, wenn an), Name + Zustand, Prozent, ">" bei Unterseite
  lv_obj_t *pw = lbox(it.obj, 3, y, 30, 30, 0x2E3643, LV_RADIUS_CIRCLE);
  klick(pw, LC_POWER);
  lv_obj_set_ext_click_area(pw, 4);
  const char *gl = icon_("lightbulb");
  it.wo[WR_L_POWER] = pw;
  it.wo[WR_L_ICON] = wtext_(pw, gl ? gl : "", f_ic, C_TEXT);
  lv_obj_center(it.wo[WR_L_ICON]);
  lv_obj_t *kopf = wbox_(it.obj);
  lv_obj_set_pos(kopf, 40, y);
  lv_obj_set_size(kopf, W - 40, 30);
  if (ziel) klick(kopf, LC_KOPF);
  const char *label = it.j["label"] | "Licht";
  const int tb = W - 40 - (ziel ? 62 : 48);
  it.wo[WR_L_NAME] = wtext_(kopf, label, f_text_, C_TEXT);
  lv_obj_set_width(it.wo[WR_L_NAME], tb);
  punkte_(it.wo[WR_L_NAME]);
  lv_obj_align(it.wo[WR_L_NAME], LV_ALIGN_TOP_LEFT, 0, -1);
  it.wo[WR_L_INFO] = wtext_(kopf, "", f_xs, C_GRAU);
  lv_obj_set_width(it.wo[WR_L_INFO], tb);
  punkte_(it.wo[WR_L_INFO]);
  lv_obj_align(it.wo[WR_L_INFO], LV_ALIGN_BOTTOM_LEFT, 0, 1);
  it.wo[WR_L_PCT] = wtext_(kopf, "", f_text_, C_TEXT);
  lv_obj_align(it.wo[WR_L_PCT], LV_ALIGN_RIGHT_MID, ziel ? -16 : -4, 0);
  if (ziel) {
    const char *ch = icon_("chevron-right");
    lv_obj_align(wtext_(kopf, ch ? ch : ">", ch ? f_ic : f_text_, C_GRAU), LV_ALIGN_RIGHT_MID, 2, 0);
  }
  y += 34;
  auto platz = [&](int h) { return y + h <= H + 2; };
  // Lampen als Chips ("Alle" + je Lampe), waagerecht scrollbar
  if (n > 1 && teil("lampen") && platz(26)) {
    lv_obj_t *r = lv_obj_create(it.obj);
    lv_obj_remove_style_all(r);
    lv_obj_set_pos(r, 3, y);
    lv_obj_set_size(r, W - 4, 26);
    lv_obj_set_layout(r, LV_LAYOUT_FLEX);
    lv_obj_set_flex_flow(r, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(r, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_column(r, 4, 0);
    lv_obj_set_scroll_dir(r, LV_DIR_HOR);
    lv_obj_set_scrollbar_mode(r, LV_SCROLLBAR_MODE_OFF);
    lv_obj_remove_flag(r, LV_OBJ_FLAG_SCROLL_CHAIN_HOR);
    it.wo[WR_L_CHIPS] = r;
    for (int i = -1; i < n; i++) {
      lv_obj_t *c = lv_obj_create(r);
      lv_obj_remove_style_all(c);
      lv_obj_set_size(c, LV_SIZE_CONTENT, 24);
      lv_obj_set_style_radius(c, 12, 0);
      lv_obj_set_style_bg_opa(c, LV_OPA_COVER, 0);
      lv_obj_set_style_bg_color(c, lv_color_hex(0x2E3643), 0);
      lv_obj_set_style_pad_hor(c, 10, 0);
      lv_obj_remove_flag(c, LV_OBJ_FLAG_SCROLLABLE);
      lv_obj_add_flag(c, LV_OBJ_FLAG_SCROLL_ON_FOCUS);
      std::string nm = i < 0 ? std::string("Alle") : std::string(la[i]["n"] | "");
      if (nm.empty()) {
        const EntZustand *z = ez_(la[i]["e"] | "");
        nm = kurzname(la[i]["e"] | "");
        if (z != nullptr) { auto a = z->attr.find(PStr("name")); if (a != z->attr.end() && !a->second.empty()) nm = a->second.c_str(); }
      }
      lv_obj_center(wtext_(c, nm.c_str(), f_klein_, C_TEXT));
      klick(c, LC_CHIP + i + 1);
    }
    y += 30;
  }
  // Regler: Symbol links, Schieber; Farbe/Temperatur mit Verlauf im Hintergrund
  auto regler = [&](int code, int lo, int hi, const char *icon, bool verlauf) {
    const char *g = icon_(icon);
    lv_obj_t *ic = wtext_(it.obj, g ? g : "", f_ic, C_GRAU);
    lv_obj_set_pos(ic, 6, y + 1);
    const int x0 = 34, sw = W - x0 - 12;
    if (verlauf && code == LC_FARBE) {   // Farbton: 6 Verlaufsstuecke (LVGL kann hier nur 2 Farben je Verlauf)
      for (int s = 0; s < 6; s++) {
        const int xa = x0 + s * sw / 6, xb = x0 + (s + 1) * sw / 6;
        lv_obj_t *b = lbox(it.obj, xa, y + 8, xb - xa + (s < 5 ? 1 : 0), 10, REGENBOGEN[s], s == 0 || s == 5 ? 5 : 0);
        lv_obj_set_style_bg_grad_color(b, lv_color_hex(REGENBOGEN[s + 1]), 0);
        lv_obj_set_style_bg_grad_dir(b, LV_GRAD_DIR_HOR, 0);
      }
    }
    lv_obj_t *sl = lv_slider_create(it.obj);
    lv_slider_set_range(sl, lo, hi);
    lv_obj_set_size(sl, sw, 10);
    lv_obj_set_pos(sl, x0, y + 8);
    lv_obj_set_style_radius(sl, 5, LV_PART_MAIN);
    lv_obj_set_style_radius(sl, 5, LV_PART_INDICATOR);
    lv_obj_set_style_bg_opa(sl, LV_OPA_COVER, LV_PART_MAIN);
    lv_obj_set_style_bg_color(sl, lv_color_hex(0x4B5563), LV_PART_MAIN);
    lv_obj_set_style_bg_color(sl, lv_color_hex(0xFFD58A), LV_PART_INDICATOR);
    lv_obj_set_style_bg_color(sl, lv_color_hex(C_TEXT), LV_PART_KNOB);
    lv_obj_set_style_pad_all(sl, 5, LV_PART_KNOB);
    lv_obj_set_style_border_width(sl, 2, LV_PART_KNOB);
    lv_obj_set_style_border_color(sl, lv_color_hex(0x111111), LV_PART_KNOB);
    if (verlauf) {
      lv_obj_set_style_bg_opa(sl, LV_OPA_TRANSP, LV_PART_INDICATOR);
      if (code == LC_FARBE) lv_obj_set_style_bg_opa(sl, LV_OPA_TRANSP, LV_PART_MAIN);
      else {
        lv_obj_set_style_bg_color(sl, lv_color_hex(0xFF9F45), LV_PART_MAIN);
        lv_obj_set_style_bg_grad_color(sl, lv_color_hex(0xDDE8FF), LV_PART_MAIN);
        lv_obj_set_style_bg_grad_dir(sl, LV_GRAD_DIR_HOR, LV_PART_MAIN);
      }
    }
    lv_obj_set_ext_click_area(sl, 8);
    lv_obj_remove_flag(sl, LV_OBJ_FLAG_SCROLL_CHAIN);
    lv_obj_set_user_data(sl, (void *) (intptr_t) (idx * 64 + code));
    lv_obj_add_event_cb(sl, Menue::licht_cb_, LV_EVENT_VALUE_CHANGED, this);
    lv_obj_add_event_cb(sl, Menue::licht_cb_, LV_EVENT_RELEASED, this);
    y += 28;
    return sl;
  };
  if (teil("hell") && platz(24)) it.wo[WR_L_HELL] = regler(LC_HELL, 0, 100, "brightness-6", false);   // 0 = aus (2026-12-01)
  if (teil("temp") && platz(24)) it.wo[WR_L_TEMP] = regler(LC_TEMP, 2000, 6500, "thermometer", true);
  if (teil("farbe") && platz(24)) it.wo[WR_L_FARBE] = regler(LC_FARBE, 0, 359, "palette", true);
  // Palette: Weisstoene und Farben zum Antippen
  if (teil("palette") && platz(24)) {
    lv_obj_t *r = wbox_(it.obj);
    lv_obj_set_pos(r, 3, y);
    lv_obj_set_size(r, W - 4, 24);
    lv_obj_set_layout(r, LV_LAYOUT_FLEX);
    lv_obj_set_flex_flow(r, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(r, LV_FLEX_ALIGN_SPACE_EVENLY, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    it.wo[WR_L_PAL] = r;
    const int d = std::min(20, (W - 4) / 10 - 3);
    for (int i = 0; i < (int) (sizeof(PALETTE) / sizeof(PALETTE[0])); i++) {
      lv_obj_t *c = lbox(r, 0, 0, d, d, PALETTE[i].farbe, LV_RADIUS_CIRCLE);
      lv_obj_set_style_border_width(c, 2, 0);
      lv_obj_set_style_border_color(c, lv_color_hex(0x111111), 0);
      lv_obj_set_ext_click_area(c, 3);
      klick(c, LC_PAL + i);
    }
    y += 28;
  }
  // Szenen: Knoepfe, umbrechend, so viele Zeilen wie Platz ist
  JsonArrayConst sz = it.j["szenen"];
  if (!sz.isNull() && sz.size() > 0 && teil("szenen") && platz(26)) {
    lv_obj_t *r = wbox_(it.obj);
    lv_obj_set_pos(r, 3, y);
    lv_obj_set_size(r, W - 4, std::max(26, ((H + 2 - y) / 30) * 30 - 4));
    lv_obj_set_layout(r, LV_LAYOUT_FLEX);
    lv_obj_set_flex_flow(r, LV_FLEX_FLOW_ROW_WRAP);
    lv_obj_set_style_pad_column(r, 4, 0);
    lv_obj_set_style_pad_row(r, 4, 0);
    it.wo[WR_L_SZENEN] = r;
    int i = 0;
    for (JsonObjectConst s : sz) {
      if (i >= 8) break;
      lv_obj_t *b = lbox(r, 0, 0, 10, 26, 0x2E3643, 8);
      lv_obj_set_size(b, LV_SIZE_CONTENT, 26);
      lv_obj_set_style_pad_hor(b, 10, 0);
      lv_obj_set_style_bg_color(b, lv_color_hex(hl_), LV_STATE_PRESSED);
      std::string nm = s["n"] | "";
      if (nm.empty()) nm = kurzname(s["e"] | "");
      lv_obj_center(wtext_(b, nm.c_str(), f_klein_, C_TEXT));
      klick(b, LC_SZENE + i++);
    }
  }
  licht_zustand_(it);
}

void Menue::licht_zustand_(Item &it) {
  if (it.obj == nullptr || it.wo[WR_L_POWER] == nullptr) return;
  JsonArrayConst la = it.j["lichter"];
  const int n = std::min<int>(la.size(), 15);
  int an = 0, bri_sum = 0, bri_n = 0, caps = 0, erreichbar = 0;
  const EntZustand *zeig = nullptr;   // Lampe, deren Farbe/Werte gezeigt werden
  for (int i = 0; i < n; i++) {
    if (it.lwahl >= 0 && i != it.lwahl) continue;
    const EntZustand *z = ez_(la[i]["e"] | "");
    if (z == nullptr) continue;
    if (z->state != "unavailable") erreichbar++;
    auto c = z->attr.find(PStr("caps"));
    if (c != z->attr.end()) caps |= atoi(c->second.c_str());
    if (z->state == "on") {
      an++;
      if (z->bri >= 0) { bri_sum += z->bri; bri_n++; }
      if (zeig == nullptr) zeig = z;
    }
  }
  const char *g = it.j["gruppe"] | "";
  if (it.lwahl < 0 && *g) {   // Gruppe: ihre Helligkeit/Farbe ist der Mittelwert der Lampen (HA)
    const EntZustand *z = ez_(g);
    if (z != nullptr && z->state == "on") { zeig = z; if (z->bri >= 0) { bri_sum = z->bri; bri_n = 1; } }
  }
  auto attr = [](const EntZustand *z, const char *k, int std) {
    if (z == nullptr) return std;
    auto a = z->attr.find(PStr(k));
    return a != z->attr.end() && !a->second.empty() ? atoi(a->second.c_str()) : std;
  };
  // Farbe der Lampe fuer Schalter und Regler
  uint32_t farbe = 0xFFC870;
  const int h = attr(zeig, "h", -1), sat = attr(zeig, "s", -1), k = attr(zeig, "k", -1);
  std::string cm;
  if (zeig != nullptr) { auto a = zeig->attr.find(PStr("cm")); if (a != zeig->attr.end()) cm = a->second.c_str(); }
  if (cm == "color_temp" && k > 0) farbe = kelvin_rgb(k);
  else if (h >= 0 && sat >= 0 && cm != "brightness" && cm != "onoff" && cm != "white") farbe = hsv_rgb(h, std::max(sat, 25));
  else if (k > 0) farbe = kelvin_rgb(k);
  lv_obj_set_style_bg_color(it.wo[WR_L_POWER], lv_color_hex(an ? farbe : 0x2E3643), 0);
  const char *gl = icon_(an ? "lightbulb-on" : "lightbulb");
  if (gl) lv_label_set_text(it.wo[WR_L_ICON], gl);
  lv_obj_set_style_text_color(it.wo[WR_L_ICON], lv_color_hex(an ? 0x1A1A1A : C_TEXT), 0);
  char b[40];
  const int pct = bri_n ? (bri_sum / bri_n * 100 + 127) / 255 : -1;
  if (it.lwahl < 0 && n > 1) {
    if (an) snprintf(b, sizeof(b), sprache::tr("%d von %d an"), an, n);
    else snprintf(b, sizeof(b), erreichbar ? "alle aus" : "–");
  } else {
    const EntZustand *z = it.lwahl >= 0 ? ez_(la[it.lwahl]["e"] | "") : (n ? ez_(la[0]["e"] | "") : nullptr);
    snprintf(b, sizeof(b), "%s%s", it.lwahl >= 0 ? "" : "", z == nullptr ? "–" : z->state == "on" ? "an" : z->state == "unavailable" ? "nicht erreichbar" : "aus");
    if (it.lwahl >= 0) {
      std::string t = std::string(la[it.lwahl]["n"] | "");
      if (t.empty() && z) { auto a = z->attr.find(PStr("name")); t = a != z->attr.end() ? a->second.c_str() : kurzname(la[it.lwahl]["e"] | ""); }
      t += " · ";
      t += b;
      snprintf(b, sizeof(b), "%s", t.c_str());
    }
  }
  lv_label_set_text(it.wo[WR_L_INFO], b);
  if (an && pct >= 0) snprintf(b, sizeof(b), "%d %%", pct); else b[0] = 0;
  lv_label_set_text(it.wo[WR_L_PCT], b);
  // Regler (nicht, waehrend man zieht)
  auto frei = [](lv_obj_t *o) { return o != nullptr && !lv_obj_has_state(o, LV_STATE_PRESSED); };
  auto kann = [](lv_obj_t *o, bool ok) {
    if (o == nullptr) return;
    lv_obj_set_style_opa(o, ok ? LV_OPA_COVER : LV_OPA_30, 0);
    if (ok) lv_obj_remove_state(o, LV_STATE_DISABLED); else lv_obj_add_state(o, LV_STATE_DISABLED);
  };
  const bool unbekannt = caps == 0 && zeig == nullptr;   // noch keine Daten: alles bedienbar lassen
  // aus = ganz links (2026-11-01: nach dem Ausschalten blieb der Regler auf dem alten Wert stehen)
  if (frei(it.wo[WR_L_HELL]) && (pct >= 0 || !an)) lv_slider_set_value(it.wo[WR_L_HELL], an ? std::max(1, pct) : 0, LV_ANIM_ON);
  if (it.wo[WR_L_HELL]) lv_obj_set_style_bg_color(it.wo[WR_L_HELL], lv_color_hex(an ? farbe : 0x6B7280), LV_PART_INDICATOR);
  kann(it.wo[WR_L_HELL], unbekannt || (caps & 1));
  if (it.wo[WR_L_TEMP] != nullptr) {
    const int kmin = attr(zeig, "kmin", 2000), kmax = attr(zeig, "kmax", 6500);
    if (frei(it.wo[WR_L_TEMP])) {
      lv_slider_set_range(it.wo[WR_L_TEMP], kmin, std::max(kmin + 100, kmax));
      if (k > 0) lv_slider_set_value(it.wo[WR_L_TEMP], k, LV_ANIM_ON);
    }
    kann(it.wo[WR_L_TEMP], unbekannt || (caps & 6));
  }
  if (it.wo[WR_L_FARBE] != nullptr) {
    if (frei(it.wo[WR_L_FARBE]) && h >= 0 && cm != "color_temp") lv_slider_set_value(it.wo[WR_L_FARBE], h, LV_ANIM_ON);
    kann(it.wo[WR_L_FARBE], unbekannt || (caps & 4));
  }
  if (it.wo[WR_L_PAL] != nullptr) {
    for (int i = 0; i < (int) lv_obj_get_child_count(it.wo[WR_L_PAL]); i++)
      kann(lv_obj_get_child(it.wo[WR_L_PAL], i), unbekannt || (PALETTE[i].kelvin ? (caps & 6) : (caps & 4)));
  }
  if (it.wo[WR_L_CHIPS] != nullptr) {
    for (int i = -1; i < n && i + 1 < (int) lv_obj_get_child_count(it.wo[WR_L_CHIPS]); i++) {
      lv_obj_t *c = lv_obj_get_child(it.wo[WR_L_CHIPS], i + 1);
      const EntZustand *z = i >= 0 ? ez_(la[i]["e"] | "") : nullptr;
      const bool ein = i < 0 ? an > 0 || it.lwahl >= 0 : (z != nullptr && z->state == "on");
      lv_obj_set_style_bg_color(c, lv_color_hex(it.lwahl == i ? hl_ : 0x2E3643), 0);
      lv_obj_t *l = lv_obj_get_child(c, 0);
      if (l) lv_obj_set_style_text_color(l, lv_color_hex(it.lwahl == i || ein ? C_TEXT : C_GRAU), 0);
    }
  }
}

// Unterseite oeffnen - verzoegert (aus einem LVGL-Ereignis heraus wird die Seite dabei neu gebaut)
// Touchpad-Teile (2026-11-01, Nutzer: Touchpad frei anordnen wie andere Menueseiten): Flaeche, Scroll-Streifen und
// Mausknoepfe als Widgets. Die Logik (Zeigertempo, Tippen = Klick, Schwung ...) liegt in esphomeremote-mouse.h
// (maus_ereignis); hier nur Aussehen und das Weiterreichen der Beruehrungen.
void Menue::maus_bauen_(Item &it) {
  lv_obj_t *k = it.obj;
  const bool rechts = !strcmp(it.j["knopf"] | "links", "rechts");
  const int art = it.wart == W_TPAD ? 0 : it.wart == W_TSCROLL ? 1 : rechts ? 3 : 2;
  lv_obj_set_style_bg_color(k, lv_color_hex(art == 0 ? 0x1A1F27 : 0x232A35), 0);
  lv_obj_set_style_border_color(k, lv_color_hex(art == 0 ? 0x2A3240 : 0x232A35), 0);
  lv_obj_set_style_border_width(k, art == 0 ? 1 : 0, 0);
  lv_obj_set_style_radius(k, art == 0 ? 12 : 10, 0);
  if (art >= 2) lv_obj_set_style_bg_color(k, lv_color_hex(hl_), LV_STATE_PRESSED);
  lv_obj_add_flag(k, (lv_obj_flag_t) (LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_PRESS_LOCK));
  lv_obj_clear_flag(k, (lv_obj_flag_t) (LV_OBJ_FLAG_SCROLL_CHAIN | LV_OBJ_FLAG_GESTURE_BUBBLE | LV_OBJ_FLAG_SCROLL_ON_FOCUS));
  lv_obj_set_user_data(k, (void *) (intptr_t) art);
  // Symbol: Zeiger, Pfeil hoch/runter, Maus links/rechts (oder eigenes Symbol/Text des Eintrags)
  const char *ic = *(it.j["icon"] | "") ? it.j["icon"] | "" : art == 0 ? "cursor-move" : art == 1 ? "arrow-up-down"
                   : rechts ? "mouse-right-click-outline" : "mouse-left-click-outline";
  const char *sym = symbol(ic);
  lv_obj_t *l = lv_label_create(k);
  lv_obj_set_style_text_font(l, sym != nullptr && f_icon_ ? f_icon_ : f_text_, 0);
  lv_obj_set_style_text_color(l, lv_color_hex(art == 0 ? 0x2A3240 : art == 1 ? 0x8B94A3 : 0xD0D4DA), 0);
  lv_label_set_text(l, sym != nullptr ? sym : (it.j["label"] | ""));
  lv_obj_center(l);
  lv_obj_add_event_cb(k, [](lv_event_t *e) {
    auto *m = (Menue *) lv_event_get_user_data(e);
    lv_obj_t *o = (lv_obj_t *) lv_event_get_current_target(e);
    if (m->maus_ereignis) m->maus_ereignis(e, (int) (intptr_t) lv_obj_get_user_data(o));
  }, LV_EVENT_ALL, this);
}

void Menue::unterseite_oeffnen_(const std::string &z) {
  static std::string ziel;
  ziel = z;
  lv_async_call([](void *p) {
    auto *m = (Menue *) p;
    if (m->seite_index_(ziel.c_str()) < 0) return;
    if (m->nur_anzeige_) { if (m->seite_oeffnen) m->seite_oeffnen(ziel); return; }
    if (m->fokus_ >= 0 && !m->stapel_.empty()) m->fokus_mem_[PStr(m->stapel_.back().c_str())] = m->fokus_;
    m->stapel_.push_back(ziel.c_str());
    m->rutsch_ = 1;
    m->bauen_();
    m->rutschen_(1);
  }, this);
}

// Steuerkreuz im Licht-Widget (2026-11-01, Nutzer: "jeden Slider, jede Farbe auswaehlen und bestaetigen"):
// Hoch/Runter wechselt die Zeile im Widget (am Rand geht es zum naechsten Eintrag), Links/Rechts verstellt den Regler
// bzw. waehlt Lampe/Farbe/Szene, OK bestaetigt. Karten mit Unterseite (Liste der Raeume) haben nur den Kopf:
// Links/Rechts dimmt, OK oeffnet die Unterseite, OK lang schaltet.
static std::vector<int8_t> licht_zeilen(const Item &it) {
  std::vector<int8_t> z{0};
  if (*(it.j["ziel"] | "")) return z;
  const int wr[] = {WR_L_CHIPS, WR_L_HELL, WR_L_TEMP, WR_L_FARBE, WR_L_PAL, WR_L_SZENEN};
  for (int i = 0; i < 6; i++) if (it.wo[wr[i]] != nullptr) z.push_back((int8_t) (i + 1));
  return z;
}

void Menue::licht_fokus_zeigen_(Item &it, bool an) {
  auto rand = [&](lv_obj_t *o, bool r) {
    if (o == nullptr) return;
    lv_obj_set_style_outline_width(o, r ? 2 : 0, 0);
    lv_obj_set_style_outline_color(o, lv_color_hex(0xFFFFFF), 0);
    lv_obj_set_style_outline_pad(o, 2, 0);
  };
  for (int w : {WR_L_HELL, WR_L_TEMP, WR_L_FARBE}) rand(it.wo[w], an && it.lteil == w - WR_L_HELL + 2);
  // Knoepfe in Zeilen (2026-12-01): Rahmen innen statt Umriss - die Zeile schnitt den Umriss ab
  for (int w : {WR_L_CHIPS, WR_L_PAL, WR_L_SZENEN}) {
    lv_obj_t *r = it.wo[w];
    if (r == nullptr) continue;
    const int sel = w == WR_L_CHIPS ? it.lwahl + 1 : it.lsel;
    const int8_t zeile = w == WR_L_CHIPS ? 1 : w == WR_L_PAL ? 5 : 6;
    for (int i = 0; i < (int) lv_obj_get_child_count(r); i++) {
      lv_obj_t *c = lv_obj_get_child(r, i);
      const bool m = an && it.lteil == zeile && i == sel;
      lv_obj_set_style_outline_width(c, 0, 0);
      lv_obj_set_style_border_width(c, m ? 2 : (w == WR_L_PAL ? 2 : 0), 0);
      lv_obj_set_style_border_color(c, lv_color_hex(m ? 0xFFFFFF : 0x111111), 0);
      if (m) lv_obj_scroll_to_view(c, LV_ANIM_ON);
    }
  }
  // Grosse Karte (2026-12-01, Nutzer): statt der ganzen Karte nur die Kopfzeile markieren
  if (licht_innen_(it) && it.wo[WR_L_NAME] != nullptr) {
    lv_obj_t *kopf = lv_obj_get_parent(it.wo[WR_L_NAME]);
    const bool m = an && it.lteil == 0;
    lv_obj_set_style_border_width(kopf, m ? 2 : 0, 0);
    lv_obj_set_style_border_color(kopf, lv_color_hex(hl_), 0);
    lv_obj_set_style_radius(kopf, 8, 0);
    lv_obj_set_style_pad_hor(kopf, m ? 4 : 0, 0);
    rand(it.wo[WR_L_POWER], m);
  }
}

// Licht-Karte mit Zeilen zum Ansteuern (ohne Unterseite): Markierung innen statt um die ganze Karte
bool Menue::licht_innen_(const Item &it) const {
  return it.typ == T_WIDGET && it.wart == W_LICHT && !*(it.j["ziel"] | "") && licht_zeilen(it).size() > 1;
}

// OK auf Palette oder Szene (Zeile unter dem Steuerkreuz); false = normales OK (Kopf/Regler)
bool Menue::licht_ok_(Item &it) {
  if (it.lteil == 5 && it.wo[WR_L_PAL] != nullptr) {
    const PalEintrag &p = PALETTE[std::max(0, std::min<int>(it.lsel, sizeof(PALETTE) / sizeof(PALETTE[0]) - 1))];
    licht_senden_(it, p.kelvin ? "kelvin" : "color", p.kelvin ? std::to_string(p.wert) : std::to_string(p.wert) + ",100");
    return true;
  }
  if (it.lteil == 6 && it.wo[WR_L_SZENEN] != nullptr) {
    const char *s = it.j["szenen"][(int) it.lsel]["e"] | "";
    if (*s) tk_->ha_aufruf("esphomeremote.light", {{"entity_id", s}, {"action", "scene"}, {"value", s}});
    abf_ab_ = millis() + 1200;
    return true;
  }
  return false;
}

bool Menue::licht_taste_(Item &it, int dx, int dy) {
  const std::vector<int8_t> z = licht_zeilen(it);
  int p = 0;
  for (size_t i = 0; i < z.size(); i++) if (z[i] == it.lteil) p = (int) i;
  if (dy != 0) {
    // Szenen ueber mehrere Zeilen (2026-12-01): erst innerhalb der Knoepfe hoch/runter, zum naechstgelegenen
    if (it.lteil == 6 && it.wo[WR_L_SZENEN] != nullptr) {
      lv_obj_t *r = it.wo[WR_L_SZENEN];
      lv_obj_update_layout(r);
      const int n = (int) lv_obj_get_child_count(r);
      if (it.lsel >= 0 && it.lsel < n) {
        lv_obj_t *a = lv_obj_get_child(r, it.lsel);
        const int ay = lv_obj_get_y(a), ax = lv_obj_get_x(a) + lv_obj_get_width(a) / 2;
        int best = -1, by = 0, bd = 0;
        for (int i = 0; i < n; i++) {
          lv_obj_t *c = lv_obj_get_child(r, i);
          const int cy = lv_obj_get_y(c);
          if (dy > 0 ? cy <= ay : cy >= ay) continue;
          const int d = abs(lv_obj_get_x(c) + lv_obj_get_width(c) / 2 - ax);
          const bool naeher = best < 0 || (dy > 0 ? cy < by : cy > by) || (cy == by && d < bd);
          if (naeher) { best = i; by = cy; bd = d; }
        }
        if (best >= 0) { it.lsel = (int8_t) best; licht_fokus_zeigen_(it, true); return true; }
      }
    }
    const int np = p + (dy > 0 ? 1 : -1);
    if (np < 0 || np >= (int) z.size()) { it.lteil = 0; licht_fokus_zeigen_(it, false); return false; }   // raus aus dem Widget
    it.lteil = z[np];
    it.lsel = 0;
    licht_fokus_zeigen_(it, true);
    return true;
  }
  if (dx == 0) return false;
  const int r = dx > 0 ? 1 : -1;
  auto wert = [&](lv_obj_t *sl, int schritt, bool rund) {
    const int lo = lv_slider_get_min_value(sl), hi = lv_slider_get_max_value(sl);
    int v = lv_slider_get_value(sl) + r * schritt;
    v = rund ? (v < lo ? hi : v > hi ? lo : v) : std::max(lo, std::min(hi, v));
    lv_slider_set_value(sl, v, LV_ANIM_ON);
    return v;
  };
  switch (it.lteil) {
    case 1: {   // Lampe waehlen (-1 = alle)
      const int n = std::min<int>(it.j["lichter"].size(), 15);
      int w = it.lwahl + r;
      if (w < -1) w = n - 1;
      if (w >= n) w = -1;
      it.lwahl = (int8_t) w;
      licht_zustand_(it);
      break;
    }
    case 3:
      if (it.wo[WR_L_TEMP] && !lv_obj_has_state(it.wo[WR_L_TEMP], LV_STATE_DISABLED))
        licht_senden_(it, "kelvin", std::to_string(wert(it.wo[WR_L_TEMP], 250, false)));
      break;
    case 4:
      if (it.wo[WR_L_FARBE] && !lv_obj_has_state(it.wo[WR_L_FARBE], LV_STATE_DISABLED))
        licht_senden_(it, "color", std::to_string(wert(it.wo[WR_L_FARBE], 20, true)) + ",100");
      break;
    case 5: case 6: {
      lv_obj_t *row = it.wo[it.lteil == 5 ? WR_L_PAL : WR_L_SZENEN];
      const int n = row ? (int) lv_obj_get_child_count(row) : 0;
      if (n > 0) it.lsel = (int8_t) ((it.lsel + r + n) % n);
      break;
    }
    default: {   // Kopf und Helligkeit: dimmen
      const int jetzt = it.wo[WR_L_HELL] != nullptr ? (int) lv_slider_get_value(it.wo[WR_L_HELL]) : licht_hell_jetzt_(it);
      const int v = std::max(0, std::min(100, jetzt + r * 10));   // 0 = aus
      if (it.wo[WR_L_HELL] != nullptr) lv_slider_set_value(it.wo[WR_L_HELL], v, LV_ANIM_ON);
      licht_senden_(it, "brightness", std::to_string(v));
      licht_zustand_(it);
    }
  }
  licht_fokus_zeigen_(it, true);
  abf_ab_ = millis() + 900;
  return true;
}

// Hellste eingeschaltete (gewaehlte) Lampe in %, 0 = alle aus (fuer Links/Rechts ohne sichtbaren Regler)
int Menue::licht_hell_jetzt_(Item &it) {
  JsonArrayConst la = it.j["lichter"];
  int b = 0;
  for (int i = 0; i < (int) la.size(); i++) {
    if (it.lwahl >= 0 && i != it.lwahl) continue;
    const EntZustand *z = ez_(la[i]["e"] | "");
    if (z != nullptr && z->state == "on") b = std::max(b, z->bri >= 0 ? (z->bri * 100 + 127) / 255 : 100);
  }
  return b;
}

void Menue::licht_senden_(Item &it, const char *aktion, const std::string &wert) {
  std::string ziele = licht_ziele_(it, true);
  if (ziele.empty() || tk_ == nullptr) return;
  // Helligkeit fuer "Alle" (2026-12-01, Nutzer): nur die Lampen, die schon an sind - sind alle aus, alle
  const bool hell = !strcmp(aktion, "brightness");
  std::vector<int> nur_an;
  if (hell && it.lwahl < 0) {
    JsonArrayConst la0 = it.j["lichter"];
    for (int i = 0; i < (int) la0.size(); i++) {
      const EntZustand *z = ez_(la0[i]["e"] | "");
      if (z != nullptr && z->state == "on") nur_an.push_back(i);
    }
    if (!nur_an.empty() && (int) nur_an.size() < (int) la0.size()) {
      ziele.clear();
      for (int i : nur_an) { if (!ziele.empty()) ziele += ","; ziele += la0[i]["e"] | ""; }
    } else nur_an.clear();   // alle an oder alle aus: wie bisher (Gruppe)
  }
  tk_->ha_aufruf("esphomeremote.light", {{"entity_id", ziele}, {"action", aktion}, {"value", wert}});
  // Gleich zeigen, was passieren wird (die Abfrage bestaetigt es kurz danach)
  JsonArrayConst la = it.j["lichter"];
  bool irgendwas = false;
  for (int i = 0; i < (int) la.size(); i++) {
    if (it.lwahl >= 0 && i != it.lwahl) continue;
    const EntZustand *z = ez_(la[i]["e"] | "");
    irgendwas |= z != nullptr && z->state == "on";
  }
  const int pz = atoi(wert.c_str());
  for (int i = 0; i < (int) la.size(); i++) {
    if (it.lwahl >= 0 && i != it.lwahl) continue;
    if (!nur_an.empty() && std::find(nur_an.begin(), nur_an.end(), i) == nur_an.end()) continue;
    EntZustand &z = zustand_cache_[PStr(la[i]["e"] | "")];
    if (z.state == "unavailable") continue;
    if (!strcmp(aktion, "toggle")) z.state = irgendwas ? "off" : "on";
    else if (hell) { z.state = pz > 0 ? "on" : "off"; if (pz > 0) z.bri = pz * 255 / 100; }
    else z.state = "on";
  }
  const char *g = it.j["gruppe"] | "";
  if (*g && it.lwahl < 0) {
    EntZustand &z = zustand_cache_[PStr(g)];
    if (!strcmp(aktion, "toggle")) z.state = irgendwas ? "off" : "on";
    else if (hell && pz <= 0) z.state = nur_an.empty() ? "off" : z.state;
    else { z.state = "on"; if (hell) z.bri = pz * 255 / 100; }
  }
  licht_zustand_(it);
  abf_ab_ = millis() + 800;
}

void Menue::licht_cb_(lv_event_t *e) {
  auto *self = (Menue *) lv_event_get_user_data(e);
  lv_obj_t *o = (lv_obj_t *) lv_event_get_current_target(e);
  const int v = (int) (intptr_t) lv_obj_get_user_data(o), i = v / 64, code = v % 64;
  if (i < 0 || i >= (int) self->items_.size()) return;
  Item &it = self->items_[i];
  const lv_event_code_t c = lv_event_get_code(e);
  lv_event_stop_bubbling(e);
  if (code == LC_HELL || code == LC_TEMP || code == LC_FARBE) {
    if (lv_obj_has_state(o, LV_STATE_DISABLED)) return;
    // beim Ziehen hoechstens alle 350 ms, beim Loslassen immer
    if (c != LV_EVENT_RELEASED && millis() - it.lsend_ms < 350) return;
    it.lsend_ms = millis();
    const int w = lv_slider_get_value(o);
    if (code == LC_HELL) self->licht_senden_(it, "brightness", std::to_string(w));
    else if (code == LC_TEMP) self->licht_senden_(it, "kelvin", std::to_string(w));
    else self->licht_senden_(it, "color", std::to_string(w) + ",100");
    return;
  }
  if (c != LV_EVENT_CLICKED) return;
  self->fokus_setzen_(i);
  if (code == LC_POWER) {
    self->licht_senden_(it, "toggle", "");
  } else if (code == LC_KOPF) {   // Unterseite
    self->unterseite_oeffnen_(it.j["ziel"] | "");
  } else if (code >= LC_CHIP && code < LC_PAL) {
    it.lwahl = code - LC_CHIP - 1;
    self->licht_zustand_(it);
  } else if (code >= LC_PAL && code < LC_SZENE) {
    if (lv_obj_has_state(o, LV_STATE_DISABLED)) return;
    const PalEintrag &p = PALETTE[code - LC_PAL];
    self->licht_senden_(it, p.kelvin ? "kelvin" : "color", p.kelvin ? std::to_string(p.wert) : std::to_string(p.wert) + ",100");
  } else if (code >= LC_SZENE) {
    const char *s = it.j["szenen"][code - LC_SZENE]["e"] | "";
    if (*s) self->tk_->ha_aufruf("esphomeremote.light", {{"entity_id", s}, {"action", "scene"}, {"value", s}});
    self->abf_ab_ = millis() + 1200;
  }
}

}  // namespace menue
}  // namespace esphome
