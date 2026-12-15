#pragma once

#include <functional>

#include <vector>
#include <string>

#include "esphome/core/component.h"
#include "esphome/core/automation.h"
#include "esphome/core/gpio.h"
#include "esphome/components/i2c/i2c.h"

namespace esphome {
namespace tca8418 {


// Listener interface for binary_sensor platform (one instance per watched keycode).
class TCA8418Listener {
 public:
  virtual void on_key(uint8_t keycode, bool pressed) {}
};

// on_key automation trigger. row/col are 0xFF for GPI-only keycodes (97-114)
// that are not part of the scanned matrix.
class TCA8418KeyTrigger : public Trigger<uint8_t, uint8_t, uint8_t, bool, bool> {};

// Driver for the TI TCA8418 keypad scan IC, supporting a mix of:
//  - a scanned row x column matrix (keycodes 1-80, per TI numbering
//    keycode = row*10 + col + 1, valid up to 8 rows x 10 columns)
//  - individual "extra" GPI pins outside the matrix (keycodes 97-114,
//    keycode = 97 + raw_pin_index, raw_pin_index 0-7 = ROW0-7, 8-17 = COL0-9)
//
// This combination is required for boards (e.g. OMOTE/OpenRemote Rev5/Rev6)
// that scan most buttons as a matrix but wire one or more special buttons
// (e.g. a dedicated power button) directly to a spare row/col pin instead.
// Schnellweg (2026-11-05): hat ein frueher Ablauf den FIFO nach dem Aufwachen schon gelesen (vor ESPHome), stehen die
// Ereignisse hier (RTC-Speicher). configure_() uebernimmt sie, als haette er sie selbst gelesen; gesendet = die
// Weck-Taste ging schon ans Dock (wie weck_erledigt).
struct FruehEreignisse {
  uint32_t magic;
  uint8_t n;
  uint8_t e[10];
  uint8_t gesendet;
  // Haltezeit der Weck-Taste (2026-12-10): ms seit Start - gedrueckt spaetestens (druck), sicher noch gedrueckt (noch)
  uint16_t druck_ms;
  uint16_t noch_ms;
  // Doppeldruck beim Aufwachen (2026-12-15): je Ereignis das Zeitfenster, in dem es passiert sein muss (ms seit Start) -
  // nach dem letzten leeren Lesen (von) und spaetestens beim Lesen (bis). von 0 = schon beim ersten Lesen da.
  uint16_t von[10];
  uint16_t bis[10];
  uint16_t zuletzt_ms;   // letztes Lesen des Schnellwegs (FIFO danach leer)
};
static const uint32_t FRUEH_MAGIC = 0x46525548u;   // "FRUH"
extern FruehEreignisse g_frueh_tasten;

class TCA8418Component : public Component, public i2c::I2CDevice {
 public:
  // FORK 2026-10-20: Taste, die die Remote aus dem Tiefschlaf geweckt hat (0 = keine/anderer Weckgrund) - gueltig ab
  // dem eigenen setup(). set_weck_verwerfen(true) vor dem ersten loop(): diese Taste weckt nur, wirkt aber nicht.
  uint8_t weck_taste() const { return this->weck_taste_; }
  // 2026-11-06: gerade wird der beim Aufwachen gespeicherte Druck der Weck-Taste ausgewertet - er gehoert zu einem
  // dunklen Display, auch wenn es beim Abarbeiten (Ende des Starts) schon an ist
  bool weck_druck() const { return this->weck_druck_; }
  void set_weck_verwerfen(bool v) { this->weck_verwerfen_ = v; }
  // 2026-10-23: Weck-Taste wurde schon waehrend des Starts gesendet (ueber das Dock) - ihr Druecken und Loslassen
  // fallen in loop() weg wie beim Verwerfen.
  void weck_erledigt() { this->weck_erledigt_ = true; }
  // Waehrend des Starts gedrueckte Tasten schon jetzt einsammeln (2026-10-23): liest den FIFO in die gesicherten
  // Ereignisse (loop() wertet sie wie gewohnt aus) und liefert die erste gedrueckte Taste - auch nach dem Aufwachen
  // durch Bewegung, wenn erst danach gedrueckt wurde. 0 = keine (oder schon frueh gesendet).
  uint8_t nachlesen();
  // INT oben, keine neuen Ereignisse: eine gedrueckte Weck-Taste ist sicher noch gedrueckt (Haltezeit, s. weck_noch_)
  void weck_noch_jetzt() { this->weck_noch_(millis()); }
  // INT oben (2026-12-15): bis jetzt kein neues Ereignis - engt das Zeitfenster des naechsten ein
  void fifo_leer_jetzt() { this->letzt_lesen_ms_ = millis(); }
  // Doppeldruck beim Aufwachen (2026-12-15): hat die Weck-Taste in der aktuellen Belegung eine Doppel-Aktion?
  // dbl_ms = key_dbl_ms. Ohne Pruefung bleibt es beim alten Verhalten (weitere Druecke beim Start fallen weg).
  void set_weck_doppel(std::function<bool(uint8_t)> f, uint32_t dbl_ms) {
    this->doppel_erlaubt_ = std::move(f);
    this->dbl_ms_ = dbl_ms;
  }
  // 2026-12-10: die Weck-Taste ist in den gesicherten Ereignissen schon wieder losgelassen (kurzer Druck moeglich)
  bool weck_losgelassen() const {
    bool gedrueckt = false;
    for (uint8_t e : this->weck_ereignisse_) {
      if ((e & 0x7F) != this->weck_taste_) continue;
      if (e & 0x80) gedrueckt = true;
      else if (gedrueckt) return true;
    }
    return false;
  }
  void set_rows(uint8_t rows) { this->rows_ = rows; }
  void set_columns(uint8_t columns) { this->columns_ = columns; }
  void set_extra_gpi_pins(const std::vector<uint8_t> &pins) { this->extra_gpi_pins_ = pins; }
  void set_interrupt_pin(InternalGPIOPin *pin) { this->interrupt_pin_ = pin; }
  void set_debounce_ms(uint32_t ms) { this->debounce_ms_ = ms; }
  void set_long_press_ms(uint32_t ms) { this->long_press_ms_ = ms; }

  void register_listener(TCA8418Listener *listener) { this->listeners_.push_back(listener); }
  void add_on_key_trigger(TCA8418KeyTrigger *trigger) { this->key_triggers_.push_back(trigger); }
  // FORK 2026-11-20: zurueckgehaltenen Tastendruck nachreichen (Umschalttaste Display/Geraet in Touchpad/Tastatur,
  // esphomeremote-mouse.h eingabewahl::umschalt_ereignis) - nur die on_key-Trigger, Listener gibt es keine
  void nachspielen(uint8_t keycode, bool pressed) {
    for (auto *trigger : this->key_triggers_) trigger->trigger(keycode, 0xFF, 0xFF, pressed, false);
  }

  void setup() override;
  void loop() override;
  void dump_config() override;
  float get_setup_priority() const override { return setup_priority::DATA; }

 protected:
  bool write_reg_(uint8_t reg, uint8_t value);
  bool read_reg_(uint8_t reg, uint8_t &value);
  void clear_interrupts_();
  bool configure_();
  void process_events_();
  void handle_event_(uint8_t event);
  static void IRAM_ATTR gpio_intr_(TCA8418Component *self);

  uint8_t rows_{5};
  uint8_t columns_{5};
  std::vector<uint8_t> extra_gpi_pins_{};
  InternalGPIOPin *interrupt_pin_{nullptr};
  volatile bool interrupt_pending_{false};
  uint8_t weck_taste_{0};             // Taste, die aus dem Tiefschlaf geweckt hat (0 = keine)
  bool weck_verwerfen_{false};
  bool weck_erledigt_{false};
  uint8_t loslassen_ignorieren_{0};
  std::vector<uint8_t> weck_ereignisse_;   // FIFO-Inhalt vom Aufwachen, vor dem Einstellen gesichert (FORK 2026-10-20)
  std::vector<uint32_t> weck_von_, weck_bis_;   // Zeitfenster je Ereignis (2026-12-15, s. FruehEreignisse)
  uint32_t letzt_lesen_ms_{0};                 // FIFO zuletzt leer gesehen (ms seit Start)
  std::function<bool(uint8_t)> doppel_erlaubt_;
  uint32_t dbl_ms_{160};
  void weck_merken_(uint8_t e, uint32_t von, uint32_t bis) {
    this->weck_ereignisse_.push_back(e);
    this->weck_von_.push_back(von);
    this->weck_bis_.push_back(bis);
  }
  bool weck_doppelt_(size_t los, size_t druck);
  bool weck_druck_{false};
  bool fifo_wake_{false};   // FIFO vom Aufwachen wird gerade ausgewertet (FORK 2026-10-20)
  // Haltezeit der Weck-Taste beim Start (2026-12-10, Nutzer: "Zurueck gehalten loeste nur Zurueck aus"): die gesicherten
  // Ereignisse kamen ohne Abstand - Druecken + Loslassen galt immer als kurz. druck = spaetestens gedrueckt, noch = zuletzt
  // sicher noch gedrueckt (ms seit Start); noch - druck >= LANG_MIN: das Loslassen beim Abspielen verzoegern.
  uint32_t weck_druck_ms_{0}, weck_noch_ms_{0};
  bool weck_los_{false};
  void weck_zeit_(uint8_t e, uint32_t t);
  void weck_noch_(uint32_t t) { if (this->weck_taste_ != 0 && !this->weck_los_ && this->weck_druck_ms_) this->weck_noch_ms_ = t; }
  uint32_t debounce_ms_{12};
  uint32_t long_press_ms_{500};

  std::vector<TCA8418Listener *> listeners_{};
  std::vector<TCA8418KeyTrigger *> key_triggers_{};

  // Indexed directly by TCA8418 keycode (1-127); small enough to keep as
  // plain fixed arrays rather than a map.
  uint32_t press_start_ms_[128] = {0};
  uint32_t last_event_ms_[128] = {0};
  bool pressed_state_[128] = {false};
};

}  // namespace tca8418
}  // namespace esphome
