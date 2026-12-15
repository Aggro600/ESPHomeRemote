// Einstellungsseite "Smart Display" (2026-10-17, page_extras) und die Maus-/Eingabe-Teile der Bluetooth-Seite
// (Zeigertempo, Eingabe je Bluetooth-Platz) - dieselben Werte wie im Konfigurator (Einstellungen > Dock-Anzeige und
// Bluetooth & Maus, Seite Bluetooth). Abgleich mit HA ueber esphomeremote-settings-sync.h.
#pragma once
#include "esphomeremote-levels.h"

namespace extras {

// Stufen wie im Konfigurator (EINST_GRUPPEN)
static const int VON_V[] = {0, 5, 6, 7, 8, 9, 10, 12, 14, 16, 18};
static const stufen::Tabelle VON = {VON_V, 11};
static const int BIS_V[] = {12, 16, 18, 19, 20, 21, 22, 23, 24};
static const stufen::Tabelle BIS = {BIS_V, 9};
static const int TEMPO_V[] = {50, 75, 100, 125, 150, 200, 250};
static const stufen::Tabelle TEMPO = {TEMPO_V, 7};

inline void wert(lv_obj_t *l, const char *t, bool aktiv) {
  lv_label_set_text(l, t);
  lv_obj_set_style_text_color(l, lv_color_hex(aktiv ? 0x22C55E : 0x8B94A3), LV_PART_MAIN);
}

inline void an_aus(lv_obj_t *l, bool an) { wert(l, an ? "AN" : "AUS", an); }

// Platz i: 0 = nichts, 1 = Maus, 2 = volle Tastatur, 3 = beides
inline int platz_modus(int i) {
  return ((maus_slots->value() >> i) & 1) | (((voll_slots->value() >> i) & 1) << 1);
}

inline const char *platz_text(int m) {
  static const char *T[] = {"Nur Tasten", "Maus", "Tastatur", "Maus + Tastatur"};
  return T[m & 3];
}

inline void touchpad_auffrischen();

// Seite "Smart Display" auffrischen (auch fuers Konfigurator-Menue, Skript einst_extras)
inline void auffrischen() {
  an_aus(dock_an_lbl, dock_an->value());
  static const char *DISP[] = {"Wie sonst", "Bleibt an", "Zeitfenster"};
  const int d = std::max(0, std::min(2, (int) dock_disp->value()));
  wert(dock_disp_lbl, DISP[d], d != 0);
  char b[24];
  snprintf(b, sizeof(b), "%d Uhr", (int) dock_von->value());
  wert(dock_von_lbl, b, d == 2);
  snprintf(b, sizeof(b), "%d Uhr", (int) dock_bis->value());
  wert(dock_bis_lbl, b, d == 2);
  lv_slider_set_value(dock_von_sld, stufen::index(VON, dock_von->value()), LV_ANIM_OFF);
  lv_slider_set_value(dock_bis_sld, stufen::index(BIS, dock_bis->value()), LV_ANIM_OFF);
  lv_label_set_text(h_dock_an, dock_an->value()
      ? "Steht die Remote im Dock, zeigt sie Uhrzeit, Wetter, Raumklima, Termine und den Ladestand. Herausnehmen = sofort wieder Fernbedienung. Was angezeigt wird, stellst du im Konfigurator unter Dockingstation ein."
      : "AUS: Im Dock bleibt die normale Fernbedienung.");
  lv_label_set_text(h_dock_disp, d == 0 ? "Wie sonst: Das Display geht im Dock nach der normalen Zeit aus. Antippen oder eine Taste zeigt die Anzeige wieder."
                               : d == 1 ? "Bleibt an: Im Dock geht das Display nie aus (Helligkeit wie immer über den Lichtsensor)."
                                        : "Zeitfenster: Im Dock bleibt das Display in der Zeit unten an, sonst geht es wie gewohnt aus.");
  static const char *HAD[] = {"Aus", "Ohne HA", "Immer"};
  const int hd = std::max(0, std::min(2, (int) ha_dock->value()));
  wert(ha_dock_lbl, HAD[hd], hd != 0);
  lv_label_set_text(h_ha_dock, hd == 2 ? "Immer: HA-Befehle der Tasten und des Menüs gehen per Funk ans Dock - sofort, auch direkt nach dem Aufwachen. Antwortet kein Dock, wie bisher direkt an HA."
                             : hd == 1 ? "Ohne HA: Nur solange die Remote noch nicht mit HA verbunden ist (z. B. gleich nach dem Aufwachen), übers Dock."
                                       : "Aus: HA-Befehle gehen nur über die eigene Verbindung (Bluetooth/WLAN) und warten nach dem Aufwachen auf sie.");
  {
    const int m = ha_link_ruhe->value();
    char hb[16];
    if (m <= 0) snprintf(hb, sizeof(hb), "Immer"); else snprintf(hb, sizeof(hb), "%d min", m);
    wert(ha_link_lbl, hb, m > 0);
    lv_label_set_text(h_ha_link, m <= 0 ? "Aus: Die Verbindung zu HA bleibt bei dunklem Display im normalen Ruhetakt."
        : "So lange nach dem Ausgehen des Displays greift die Art unten.");
    static const char *ART[] = {"Normal", "Langsam", "Trennen"};
    const int a = std::max(0, std::min(2, (int) ha_link_modus->value()));
    wert(ha_linkm_lbl, ART[a], a != 0);
    lv_label_set_text(h_ha_linkm, a == 1 ? "Langsam: Die Verbindung bleibt, meldet sich aber nur etwa jede Sekunde. HA erreicht die Remote weiter (Klingel-Popup nach ~2 s), beim Aufwecken ist alles sofort da."
                               : a == 2 ? "Trennen: Spart am meisten. HA erreicht die Remote erst nach dem Wecken (auch kein Klingel-Popup); Befehle gehen solange über das Dock."
                                        : "Normal: kein Unterschied zum sonstigen Ruhezustand.");
  }
  an_aus(musik_dock_lbl, musik_dock->value());
  an_aus(musik_player_lbl, musik_player->value());
  lv_label_set_text(h_musik_dock, musik_dock->value()
      ? "Spielt der Player, zeigt die Remote im Dock statt des Smart Displays die Musik als Spektrum (über das Mikrofon). Ist die Musik aus, kommt nach 8 s das Smart Display zurück."
      : "AUS: Im Dock bleibt das Smart Display. Die Musik-Anzeige gibt es weiter über das Menü oder eine Taste.");
  lv_label_set_text(h_musik_player, musik_player->value()
      ? "Das Mikrofon hört nur zu, solange der Jetzt-läuft-Player spielt - sonst bleibt es aus."
      : "AUS: Die Anzeige hört immer zu, auch bei Musik, die HA nicht kennt (Radio, Plattenspieler).");

  touchpad_auffrischen();
}

// Bluetooth-Seite, Abschnitt "Maus & Tastatur je Geraet" (Skript einst_ble), dazu das Steuerkreuz im Touchpad
inline void touchpad_auffrischen() {
  char b[48];
  snprintf(b, sizeof(b), "%d %%", (int) maus_tempo->value());
  wert(maus_tempo_lbl, b, true);
  lv_slider_set_value(maus_tempo_sld, stufen::index(TEMPO, maus_tempo->value()), LV_ANIM_OFF);
  // Eingabeart je Platz (vier Knoepfe "Eingabe je Platz", 2026-10-22)
  {
    lv_obj_t *wl[4] = {ble_eing0_lbl, ble_eing1_lbl, ble_eing2_lbl, ble_eing3_lbl};
    for (int k = 0; k < 4; k++) {
      const int m = platz_modus(k);
      wert(wl[k], platz_text(m), m != 0);
    }
  }
  snprintf(b, sizeof(b), "%d %%", (int) maus_dpad_tempo->value());
  wert(maus_dpad_lbl2, b, maus_dpad->value());
  lv_slider_set_value(maus_dpad_sld, stufen::index(TEMPO, maus_dpad_tempo->value()), LV_ANIM_OFF);
  // Tastenmodus je Ansicht (2026-11-20, getrennt seit 2026-12-14)
  wert(maus_dpad_lbl, maus_dpad->value() ? "Display" : "Gerät", true);
  wert(tasten_kbd_lbl, tasten_kbd->value() ? "Display" : "Gerät", true);
  wert(tasten_zif_lbl, tasten_zif->value() ? "Display" : "Gerät", true);
  {
    static const char *AU[] = {"Wie Tastatur", "Display", "Gerät"};
    wert(tasten_auto_lbl, AU[std::max(0, std::min(2, (int) tasten_auto->value()))], true);
  }
  eingabewahl::modus_zeigen();
  static const char *ZU[] = {"Schließt Touchpad", "Zurück am Gerät", "Rechtsklick"};
  wert(maus_zurueck_lbl, ZU[std::max(0, std::min(2, (int) maus_zurueck->value()))], true);
  lv_label_set_text(h_maus_dpad, "Tasten je Ansicht: Display = Pfeile bewegen den Zeiger (Touchpad) bzw. wählen die Tasten auf dem Display, Gerät = alle Tasten steuern wie auf der Startseite das Gerät der Aktivität. \"Von selbst geöffnet\" gilt, wenn die Tastatur von selbst aufgeht (Textfeld am Streamer, Home Assistant). Umschalten in der Ansicht: Knopf oben rechts oder die Umschalttaste (Standard OK lang).");
  lv_label_set_text(h_plaetze, neustart_spaeter->is_running()
      ? "Maus geändert: Die Remote startet 8 s nach der letzten Änderung neu (die Bluetooth-Tabelle ändert sich). Danach das Gerät einmal neu koppeln."
      : "Platz antippen, dann Verbinden / Koppeln / Löschen. Eingabe je Platz antippen zum Weiterschalten: Nur Tasten (Fernseher, Streamer) > Maus (Touchpad) > Tastatur (Buchstaben, Makros) > Maus + Tastatur. Danach das Gerät einmal neu koppeln.");
}

// Platz i weiterschalten: Nur Tasten -> Maus -> Tastatur -> Maus + Tastatur. Kommt die Maus erstmals dazu
// oder faellt ganz weg, startet die Remote 3 s spaeter neu (Bluetooth-Tabelle aendert sich).
inline void platz_weiter(int i) {
  const int m = (platz_modus(i) + 1) & 3;
  const int bit = 1 << i;
  maus_slots->value() = (maus_slots->value() & ~bit) | ((m & 1) ? bit : 0);
  voll_slots->value() = (voll_slots->value() & ~bit) | ((m & 2) ? bit : 0);
  // Maus kommt dazu/faellt weg: Neustart erst nach 8 s Ruhe (jeder weitere Druck schiebt ihn hinaus)
  if (kb->set_slot_flags(maus_slots->value(), voll_slots->value()) || neustart_spaeter->is_running()) {
    neustart_spaeter->execute();
  }
  auffrischen();
  refresh_ble_slots->execute();
}

// Firmware-Update (Wartung & Tests): Stand anzeigen. stufe 0 = Info, 1 = laeuft, 2 = fertig, 3 = Fehler.
// Leerer Text = Erklaerung. Der Stand bleibt bis zum Neustart (nach einem Update startet die Remote ohnehin neu).
inline void fw_status(const std::string &text, int stufe) {
  stufe = std::max(0, std::min(3, stufe));
  fw_upd_text->value() = text;
  fw_upd_stufe->value() = stufe;
  const uint32_t FARBE[] = {0x8B94A3, akzent::farbe(), 0x22C55E, 0xEF4444};
  static const char *ZEICHEN[] = {">", "läuft", "fertig", "Fehler"};
  lv_label_set_text(fw_upd_lbl, ZEICHEN[stufe]);
  lv_obj_set_style_text_color(fw_upd_lbl, lv_color_hex(FARBE[stufe]), LV_PART_MAIN);
  lv_label_set_text(h_update, text.empty()
      ? "Holt die neueste Firmware aus Home Assistant und spielt sie auf. Die Remote bleibt dafür wach, das dauert einige Minuten. Danach startet sie neu. Im Konfigurator kannst du ein Update auch vormerken: Es startet, sobald die Remote das nächste Mal online ist."
      : text.c_str());
}

}  // namespace extras

namespace eingabewahl {
// Tastenmodus Display <-> Geraet umschalten (Kopfzeilen-Knopf, Umschalttaste, Funktion "eingabe_tasten")
// Schaltet die Einstellung der gerade offenen Ansicht (2026-12-14): Touchpad, Tastatur, Ziffern oder "von selbst".
// Ausserhalb der drei Ansichten (Funktion auf einer Taste): das Touchpad.
inline void tasten_umschalten() {
  const char *t;
  if (cur_page->value() == 41 && !gestenseite::namen_eingabe()) {
    const bool display = !kbd_display();
    if (kbd_auto()) {
      tasten_auto->value() = display ? 1 : 2;
      t = display ? "Von selbst geöffnet: Display" : "Von selbst geöffnet: Gerät";
    } else if (kbd_mode->value() == 0) {
      tasten_zif->value() = display;
      t = display ? "Ziffern: Display" : "Ziffern: Gerät";
    } else {
      tasten_kbd->value() = display;
      t = display ? "Tastatur: Display" : "Tastatur: Gerät";
    }
  } else {
    maus_dpad->value() = !maus_dpad->value();
    t = maus_dpad->value() ? "Touchpad: Display" : "Touchpad: Gerät";
  }
  modus_zeigen();
  extras::touchpad_auffrischen();
  gesten::hinweis(t);
  // Tastatur: Markierung in der Matrix/Kopfzeile weg, wenn die Tasten jetzt dem Geraet gehoeren
  if (cur_page->value() == 41 && !kbd_display()) {
    lv_buttonmatrix_clear_button_ctrl_all(kbd_matrix->obj, LV_BUTTONMATRIX_CTRL_CHECKED);
    kbd_sel->value() = -1;
    kbd_kopf->value() = -1;
  }
  touchpad::knopfmodus(false);
}
}  // namespace eingabewahl
