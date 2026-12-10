#include "tca8418.h"
#include <esp_sleep.h>

#include <algorithm>

#include "esphome/core/hal.h"
#include "esphome/core/log.h"

#include <esp_attr.h>

namespace esphome {
namespace tca8418 {

static const char *const TAG = "tca8418";
RTC_NOINIT_ATTR FruehEreignisse g_frueh_tasten;

// TCA8418 register map (TI datasheet SCPS215).
static const uint8_t REG_CFG = 0x01;
static const uint8_t REG_INT_STAT = 0x02;
static const uint8_t REG_KEY_LCK_EC = 0x03;
static const uint8_t REG_KEY_EVENT_A = 0x04;  // FIFO: re-read same address per event
static const uint8_t REG_GPIO_INT_STAT1 = 0x11;  // rows 0-7
static const uint8_t REG_GPIO_INT_STAT2 = 0x12;  // cols 0-7
static const uint8_t REG_GPIO_INT_STAT3 = 0x13;  // cols 8-9
static const uint8_t REG_GPIO_DIR1 = 0x23;        // rows 0-7 direction (0 = input)
static const uint8_t REG_GPIO_INT_LVL1 = 0x26;    // rows 0-7 int level (0 = falling/low)
static const uint8_t REG_GPIO_PULL1 = 0x2C;       // rows 0-7 pull-up (0 = enabled)
static const uint8_t REG_GPIO_INT_EN1 = 0x1A;  // rows 0-7
static const uint8_t REG_GPIO_INT_EN2 = 0x1B;  // cols 0-7
static const uint8_t REG_GPIO_INT_EN3 = 0x1C;  // cols 8-9
static const uint8_t REG_KP_GPIO1 = 0x1D;      // rows 0-7 matrix-enable
static const uint8_t REG_KP_GPIO2 = 0x1E;      // cols 0-7 matrix-enable
static const uint8_t REG_KP_GPIO3 = 0x1F;      // cols 8-9 matrix-enable
static const uint8_t REG_GPI_EM1 = 0x20;       // rows 0-7 GPI event mode
static const uint8_t REG_GPI_EM2 = 0x21;       // cols 0-7 GPI event mode
static const uint8_t REG_GPI_EM3 = 0x22;       // cols 8-9 GPI event mode

static const uint8_t CFG_KE_IEN = 0x01;
static const uint8_t CFG_GPI_IEN = 0x02;

static const uint8_t INT_STAT_CLEAR_ALL = 0x1F;
static const uint8_t INT_STAT_K_GPI_MASK = 0x03;  // K_INT | GPI_INT

bool TCA8418Component::write_reg_(uint8_t reg, uint8_t value) { return this->write_byte(reg, value); }
bool TCA8418Component::read_reg_(uint8_t reg, uint8_t &value) { return this->read_byte(reg, &value); }

// Releasing the INT line takes more than writing INT_STAT. Per the TI
// datasheet and confirmed in the OpenRemote firmware (changelog 3.35: "the INT
// line stayed asserted low from the TCA8418 keypad interrupt"), the GPIO
// interrupt-status registers 0x11-0x13 must be *read* to clear the underlying
// GPI flags before INT_STAT is written - otherwise INT stays low, no further
// falling edge is ever produced, and every key after the first goes unseen.
void TCA8418Component::clear_interrupts_() {
  uint8_t ignored = 0;
  this->read_reg_(REG_GPIO_INT_STAT1, ignored);
  this->read_reg_(REG_GPIO_INT_STAT2, ignored);
  this->read_reg_(REG_GPIO_INT_STAT3, ignored);
  this->write_reg_(REG_INT_STAT, INT_STAT_CLEAR_ALL);
}

void TCA8418Component::setup() {
  if (this->interrupt_pin_ != nullptr) {
    this->interrupt_pin_->setup();
    this->interrupt_pin_->pin_mode(gpio::FLAG_INPUT | gpio::FLAG_PULLUP);
  }

  if (!this->configure_()) {
    ESP_LOGE(TAG, "TCA8418 configuration failed");
    this->mark_failed();
    return;
  }

  if (this->interrupt_pin_ != nullptr) {
    this->interrupt_pin_->attach_interrupt(&TCA8418Component::gpio_intr_, this, gpio::INTERRUPT_FALLING_EDGE);
    // INT is open-drain active-low; if an event is already pending we won't see
    // a falling edge, so check the level once after attaching.
    if (!this->interrupt_pin_->digital_read()) {
      this->interrupt_pending_ = true;
    }
  }
}

void IRAM_ATTR TCA8418Component::gpio_intr_(TCA8418Component *self) { self->interrupt_pending_ = true; }

void TCA8418Component::loop() {
  // Gesicherte Ereignisse vom Aufwachen zuerst (FORK 2026-10-20) - ohne Entprellung, sie kommen ohne Abstand
  if (!this->weck_ereignisse_.empty()) {
    this->fifo_wake_ = true;
    // Weck-Taste verwerfen (Einstellung, 2026-10-20): ihr erstes Druecken und Loslassen fallen weg; ist sie noch
    // gedrueckt, wird das spaetere Loslassen ignoriert. Weitere Druecke derselben Taste zaehlen normal.
    const bool weg = (this->weck_verwerfen_ || this->weck_erledigt_) && this->weck_taste_ != 0;
    bool losgelassen = false;
    // Weitere Druecke der Weck-Taste waehrend des Starts (2026-11-06): man drueckt nochmal, weil das Display noch nicht
    // da ist. Sie kommen hier ohne Abstand an und galten als Doppeldruck (bei der Menuetaste "Display aus": an, sofort
    // wieder aus). Nur das erste Druecken und Loslassen zaehlt, die Wiederholungen fallen weg.
    bool weck_durch = false, extra_gedrueckt = false;
    uint8_t extra = 0;
    for (uint8_t e : this->weck_ereignisse_) {
      const uint8_t code = e & 0x7F;
      if (weg && !losgelassen && code == this->weck_taste_) {
        if (!(e & 0x80)) losgelassen = true;
        continue;
      }
      if (this->weck_taste_ != 0 && code == this->weck_taste_) {
        if (weck_durch) {
          if (e & 0x80) { extra_gedrueckt = true; extra++; } else extra_gedrueckt = false;
          continue;
        }
        if (!(e & 0x80)) {
          weck_durch = true;
          // Lange gehalten (sicher >= 400 ms, key_long_ms): Loslassen erst nach 600 ms abspielen, damit die Belegung
          // "gehalten" erkennt - sonst galt jeder Druck beim Start als kurz
          if (this->weck_druck_ms_ && this->weck_noch_ms_ >= this->weck_druck_ms_ + 400) {
            ESP_LOGI(TAG, "Weck-Taste %u beim Start gehalten (mind. %u ms) - als langer Druck", code,
                     (unsigned) (this->weck_noch_ms_ - this->weck_druck_ms_));
            this->weck_druck_ = true;
            this->set_timeout("weck_los", 600, [this, e]() {
              this->weck_druck_ = true;
              this->fifo_wake_ = true;   // ohne Entprellung
              this->handle_event_(e);
              this->fifo_wake_ = false;
              this->weck_druck_ = false;
            });
            this->weck_druck_ = false;
            continue;
          }
        }
        this->weck_druck_ = true;
        this->handle_event_(e);
        this->weck_druck_ = false;
        continue;
      }
      this->handle_event_(e);
    }
    if (weg && !losgelassen) this->loslassen_ignorieren_ = this->weck_taste_;
    else if (extra_gedrueckt) this->loslassen_ignorieren_ = this->weck_taste_;   // haelt sie noch: Loslassen nicht werten
    if (extra) ESP_LOGI(TAG, "Weck-Taste %u: %u weitere(r) Druck/Druecke beim Start nicht gewertet", this->weck_taste_, extra);
    if (weg) ESP_LOGI(TAG, this->weck_erledigt_ ? "Weck-Taste %u schon beim Start gesendet" : "Weck-Taste %u verworfen (nur wecken)",
                      this->weck_taste_);
    this->weck_ereignisse_.clear();
    this->fifo_wake_ = false;
  }
  // Level-driven, not purely edge-driven. The OpenRemote firmware polls the
  // INT pin's LOW level every loop rather than trusting an edge - a missed or
  // never-delivered falling edge (seen on this hardware) then still gets
  // serviced. The ISR flag is kept as a fast-path but is not the only trigger.
  if (this->interrupt_pin_ != nullptr) {
    if (!this->interrupt_pending_ && this->interrupt_pin_->digital_read()) {
      return;  // INT high (idle) and no pending flag - nothing to do
    }
  }
  this->process_events_();
}

void TCA8418Component::weck_zeit_(uint8_t e, uint32_t t) {
  if (this->weck_taste_ == 0 || (e & 0x7F) != this->weck_taste_) return;
  if (e & 0x80) {
    if (!this->weck_druck_ms_) this->weck_druck_ms_ = t ? t : 1;
  } else if (this->weck_druck_ms_) {
    this->weck_los_ = true;
  }
}

uint8_t TCA8418Component::nachlesen() {
  if (this->weck_erledigt_) return 0;
  uint8_t n = 0;
  const uint32_t t = millis();
  if (this->read_reg_(REG_KEY_LCK_EC, n)) {
    n &= 0x0F;
    for (uint8_t i = 0; i < n && i < 10; i++) {
      uint8_t e = 0;
      if (!this->read_reg_(REG_KEY_EVENT_A, e)) break;
      if ((e & 0x7F) != 0) this->weck_ereignisse_.push_back(e);
      if ((e & 0x80) && this->weck_taste_ == 0) this->weck_taste_ = e & 0x7F;
      this->weck_zeit_(e, t);
    }
    this->weck_noch_(t);
  }
  return this->weck_taste_;
}

bool TCA8418Component::configure_() {
  // FORK 2026-10-20: Nach dem Aufwachen aus dem Tiefschlaf stehen im FIFO die Weck-Taste und alles, was waehrend des
  // Starts gedrueckt wurde. ZUERST sichern - das Neu-Einstellen unten leert den FIFO (gemessen: Weckpin "Taste",
  // FIFO danach 0). loop() wertet die gesicherten Ereignisse dann normal aus.
  if (g_frueh_tasten.magic == FRUEH_MAGIC) {   // schon vom Schnellweg gelesen
    g_frueh_tasten.magic = 0;
    for (uint8_t i = 0; i < g_frueh_tasten.n && i < 10; i++) {
      const uint8_t e = g_frueh_tasten.e[i];
      if ((e & 0x7F) != 0) this->weck_ereignisse_.push_back(e);
      if ((e & 0x80) && this->weck_taste_ == 0) this->weck_taste_ = e & 0x7F;
      this->weck_zeit_(e, g_frueh_tasten.druck_ms);
    }
    if (this->weck_druck_ms_) this->weck_druck_ms_ = std::max<uint32_t>(1, g_frueh_tasten.druck_ms);
    if (g_frueh_tasten.noch_ms) this->weck_noch_(g_frueh_tasten.noch_ms);
    if (g_frueh_tasten.gesendet && this->weck_taste_ != 0) this->weck_erledigt_ = true;
    ESP_LOGI(TAG, "Schnellweg: %u Tastenereignis(se) uebernommen, Weck-Taste %u %s", (unsigned) g_frueh_tasten.n,
             this->weck_taste_, g_frueh_tasten.gesendet ? "schon gesendet" : "normal");
  }
  if (esp_sleep_get_wakeup_cause() != ESP_SLEEP_WAKEUP_UNDEFINED) {
    uint8_t n = 0;
    this->read_reg_(REG_KEY_LCK_EC, n);
    n &= 0x0F;
    for (uint8_t i = 0; i < n && i < 10; i++) {
      uint8_t e = 0;
      if (!this->read_reg_(REG_KEY_EVENT_A, e)) break;
      if ((e & 0x7F) != 0) this->weck_ereignisse_.push_back(e);
      if ((e & 0x80) && this->weck_taste_ == 0) this->weck_taste_ = e & 0x7F;   // erstes Druecken = Weck-Taste
      this->weck_zeit_(e, millis());
    }
    this->weck_noch_(millis());
    if (!this->weck_ereignisse_.empty())
      ESP_LOGI(TAG, "Aufgewacht: %u Tastenereignis(se) gesichert", (unsigned) this->weck_ereignisse_.size());
  }
  if (this->rows_ > 8 || this->columns_ > 10) {
    ESP_LOGE(TAG, "TCA8418 supports at most 8 rows and 10 columns (got %u x %u)", this->rows_, this->columns_);
    return false;
  }

  // Enable the requested rows/columns as scanned keypad matrix pins.
  const uint8_t kp_gpio1 = (this->rows_ >= 8) ? 0xFF : static_cast<uint8_t>((1u << this->rows_) - 1u);
  const uint8_t cols_lo = std::min<uint8_t>(this->columns_, 8);
  const uint8_t cols_hi = (this->columns_ > 8) ? static_cast<uint8_t>(this->columns_ - 8) : 0;
  const uint8_t kp_gpio2 = static_cast<uint8_t>((1u << cols_lo) - 1u);
  const uint8_t kp_gpio3 = static_cast<uint8_t>((1u << cols_hi) - 1u);

  if (!this->write_reg_(REG_KP_GPIO1, kp_gpio1)) return false;
  if (!this->write_reg_(REG_KP_GPIO2, kp_gpio2)) return false;
  if (!this->write_reg_(REG_KP_GPIO3, kp_gpio3)) return false;

  // Enable GPI event mode + interrupt for any extra individual pins outside
  // the matrix (e.g. a dedicated power button wired to a spare row pin).
  uint8_t gpi_em1 = 0, gpi_em2 = 0, gpi_em3 = 0;
  uint8_t int_en1 = 0, int_en2 = 0, int_en3 = 0;
  for (uint8_t pin : this->extra_gpi_pins_) {
    if (pin < 8) {
      gpi_em1 |= (1u << pin);
      int_en1 |= (1u << pin);
    } else if (pin < 16) {
      gpi_em2 |= (1u << (pin - 8));
      int_en2 |= (1u << (pin - 8));
    } else if (pin < 18) {
      gpi_em3 |= (1u << (pin - 16));
      int_en3 |= (1u << (pin - 16));
    } else {
      ESP_LOGW(TAG, "Ignoring out-of-range extra_gpi_pins entry %u (valid: 0-17)", pin);
    }
  }
  if (!this->write_reg_(REG_GPI_EM1, gpi_em1)) return false;
  if (!this->write_reg_(REG_GPI_EM2, gpi_em2)) return false;
  if (!this->write_reg_(REG_GPI_EM3, gpi_em3)) return false;
  if (!this->write_reg_(REG_GPIO_INT_EN1, int_en1)) return false;
  if (!this->write_reg_(REG_GPIO_INT_EN2, int_en2)) return false;
  if (!this->write_reg_(REG_GPIO_INT_EN3, int_en3)) return false;

  // Defensive: match the firmware's verified init even where these equal the
  // power-on defaults (row pins = inputs, falling-edge/low int level, pull-ups
  // enabled). Cheap, and removes any doubt about the chip's reset state.
  this->write_reg_(REG_GPIO_DIR1, 0x00);
  this->write_reg_(REG_GPIO_INT_LVL1, 0x00);
  this->write_reg_(REG_GPIO_PULL1, 0x00);

  if (!this->write_reg_(REG_CFG, CFG_KE_IEN | CFG_GPI_IEN)) return false;

  // Drain any stale FIFO entries and fully release INT before normal operation.
  // (Nach dem Aufwachen aus dem Tiefschlaf sind die Ereignisse schon vorher gesichert, s. Anfang von configure_.)
  uint8_t event_count = 0;
  this->read_reg_(REG_KEY_LCK_EC, event_count);
  event_count &= 0x0F;
  uint8_t dump = 0;
  for (uint8_t i = 0; i < event_count; i++) this->read_reg_(REG_KEY_EVENT_A, dump);
  this->clear_interrupts_();

  return true;
}

void TCA8418Component::process_events_() {
  this->interrupt_pending_ = false;
  struct WakeEnde { bool &f; ~WakeEnde() { f = false; } } wake_ende{this->fifo_wake_};   // gilt nur fuer diesen Durchlauf

  uint8_t int_stat = 0;
  if (!this->read_reg_(REG_INT_STAT, int_stat)) {
    this->status_set_warning();
    return;
  }
  if ((int_stat & INT_STAT_K_GPI_MASK) == 0) {
    // No key/GPI flag but we got here, so either a spurious ISR or INT is
    // stuck low for another reason. Run the full clear either way - reading
    // 0x11-0x13 is what actually releases a stuck line.
    this->clear_interrupts_();
    return;
  }

  uint8_t event_count = 0;
  if (!this->read_reg_(REG_KEY_LCK_EC, event_count)) {
    this->status_set_warning();
    return;
  }
  event_count &= 0x0F;

  for (uint8_t i = 0; i < event_count && i < 10; i++) {
    uint8_t event = 0;
    if (!this->read_reg_(REG_KEY_EVENT_A, event)) break;
    if ((event & 0x7F) == 0) continue;
    this->handle_event_(event);
  }

  this->clear_interrupts_();
  this->status_clear_warning();
}

void TCA8418Component::handle_event_(uint8_t event) {
  const uint32_t now = millis();
  const bool pressed = (event & 0x80) != 0;
  const uint8_t keycode = event & 0x7F;
  if (keycode == 0 || keycode >= 128) return;
  if (!pressed && keycode == this->loslassen_ignorieren_) {   // zur verworfenen Weck-Taste (s. loop)
    this->loslassen_ignorieren_ = 0;
    return;
  }

  // Gemerkte Ereignisse vom Aufwachen kommen ohne Abstand (Druecken + Loslassen gleichzeitig) - nicht entprellen,
  // sonst ginge das Loslassen verloren und die Taste bliebe "gedrueckt" (FORK 2026-10-20).
  if (!this->fifo_wake_ && this->debounce_ms_ > 0 && (now - this->last_event_ms_[keycode]) < this->debounce_ms_) {
    return;
  }
  this->last_event_ms_[keycode] = now;

  bool long_press = false;
  if (pressed) {
    this->pressed_state_[keycode] = true;
    this->press_start_ms_[keycode] = now;
  } else {
    if (this->pressed_state_[keycode] && this->long_press_ms_ > 0) {
      long_press = (now - this->press_start_ms_[keycode]) >= this->long_press_ms_;
    }
    this->pressed_state_[keycode] = false;
  }

  // Matrix keycodes: 1-80, TI numbering keycode = row*10 + col + 1.
  // GPI-only keycodes: 97-114 (raw pin 0-17); no row/col, reported as 0xFF.
  uint8_t row = 0xFF, col = 0xFF;
  if (keycode >= 1 && keycode <= 80) {
    row = static_cast<uint8_t>((keycode - 1) / 10);
    col = static_cast<uint8_t>((keycode - 1) % 10);
  }

  ESP_LOGD(TAG, "key event: keycode=%u pressed=%s row=%u col=%u long_press=%s", keycode,
           pressed ? "true" : "false", row, col, long_press ? "true" : "false");

  for (auto *listener : this->listeners_) listener->on_key(keycode, pressed);
  for (auto *trigger : this->key_triggers_) trigger->trigger(keycode, row, col, pressed, long_press);
}

void TCA8418Component::dump_config() {
  ESP_LOGCONFIG(TAG, "TCA8418:");
  LOG_I2C_DEVICE(this);
  if (this->is_failed()) {
    ESP_LOGE(TAG, "  Communication with TCA8418 failed!");
  }
  ESP_LOGCONFIG(TAG, "  Matrix: %u rows x %u columns", this->rows_, this->columns_);
  if (this->interrupt_pin_ != nullptr) {
    LOG_PIN("  Interrupt Pin: ", this->interrupt_pin_);
  } else {
    ESP_LOGCONFIG(TAG, "  Interrupt Pin: none (polling mode)");
  }
  ESP_LOGCONFIG(TAG, "  Debounce: %u ms", this->debounce_ms_);
  ESP_LOGCONFIG(TAG, "  Long press threshold: %u ms", this->long_press_ms_);
  if (!this->extra_gpi_pins_.empty()) {
    std::string pins;
    for (auto p : this->extra_gpi_pins_) {
      pins += std::to_string(p);
      pins += " ";
    }
    ESP_LOGCONFIG(TAG, "  Extra GPI pins (raw index): %s", pins.c_str());
  }
}

}  // namespace tca8418
}  // namespace esphome
