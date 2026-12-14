/**************************************************************************/
/*!
  Author: Gustavo Ambrozio
  Based on work by: Atsushi Sasaki (https://github.com/aselectroworks/Arduino-FT6336U)
*/
/**************************************************************************/

#pragma once

#include "esphome/components/i2c/i2c.h"
#include "esphome/components/touchscreen/touchscreen.h"
#include "esphome/core/component.h"

namespace esphome::ft63x6 {

using namespace touchscreen;

static const uint8_t FT6X36_DEFAULT_THRESHOLD = 22;

class FT63X6Touchscreen final : public Touchscreen, public i2c::I2CDevice {
 public:
  void setup() override;
  void dump_config() override;

  void set_interrupt_pin(InternalGPIOPin *pin) { this->interrupt_pin_ = pin; }
  void set_reset_pin(GPIOPin *pin) { this->reset_pin_ = pin; }
  void set_threshold(uint8_t threshold) { this->threshold_ = threshold; }
  // Groesste Entfernung vom Aufsetzpunkt der letzten Beruehrung (Rohpixel), inkl. Abhebe-Position des Chips
  uint16_t weg() const { return this->max_weg_; }
  // Letzte Beruehrung (2026-10-17, schnelles Wischen): Weg vom Aufsetzen bis zum Abheben (Rohpixel) und Dauer
  int16_t wisch_dx() const { return this->w_dx_; }
  int16_t wisch_dy() const { return this->w_dy_; }
  uint32_t wisch_ms() const { return this->w_ms_; }
  // Strenge Pruefung gegen Geistertipps (2026-12-14, Adafruit-Display 2770 / CH280QV10-CT, wie die
  // OpenRemote-Firmware ab 3.20/3.21): jede Messung wird sofort noch einmal gelesen und zaehlt nur, wenn beide
  // gleich sind; ein neuer Tipp zaehlt erst, wenn die naechste Abfrage ihn an fast derselben Stelle bestaetigt.
  // Kostet eine Abfrage (10 ms) Verzoegerung beim Aufsetzen. Wird aus der YAML gesetzt, kein gespeicherter Zeiger.
  void set_streng(bool streng) { this->streng_ = streng; this->kandidat_ = false; }
  bool streng() const { return this->streng_; }
  uint8_t chip_id() const { return this->chip_id_; }
  uint32_t verworfen() const { return this->verworfen_; }   // Geistertipps, die die strenge Pruefung abgefangen hat

 protected:
  void hard_reset_();
  void update_touches() override;

  InternalGPIOPin *interrupt_pin_{nullptr};
  GPIOPin *reset_pin_{nullptr};
  uint8_t threshold_{FT6X36_DEFAULT_THRESHOLD};

  uint8_t read_touch_number_();

  uint16_t read_touch_x_(uint8_t touch);
  uint16_t read_touch_y_(uint8_t touch);
  uint8_t read_touch_event_(uint8_t touch);
  uint8_t read_touch_id_(uint8_t touch);
  uint8_t read_touch_weight_(uint8_t touch);
  uint8_t read_touch_misc_(uint8_t touch);

  uint8_t read_byte_(uint8_t addr);

  // Kurze Aussetzer ueberbruecken (2026-10-11): meldet der Chip mitten im Wischen kurz "kein Finger", hielt LVGL
  // das fuer Loslassen + neues Druecken und stoppte das Scrollen. Erst nach HALTE_MS ohne Finger gilt er als weg.
  static constexpr uint32_t HALTE_MS = 45;
  bool aktiv_{false};
  bool in_luecke_{false};
  uint32_t zuletzt_ms_{0};
  // Auswertung je Beruehrung (Log beim Loslassen, nur bei Wischen)
  uint32_t start_ms_{0};
  uint16_t abfragen_{0}, punkte_{0}, luecken_{0}, fehler_{0};
  uint16_t x0_{0}, y0_{0}, lx_{0}, ly_{0};
  uint16_t max_weg_{0};
  int16_t w_dx_{0}, w_dy_{0};
  uint32_t w_ms_{0};
  void weg_merken_(uint16_t x, uint16_t y);
  bool streng_{false};
  bool kandidat_{false};
  uint16_t kx_{0}, ky_{0};
  uint8_t chip_id_{0};
  uint32_t verworfen_{0};
};

}  // namespace esphome::ft63x6
