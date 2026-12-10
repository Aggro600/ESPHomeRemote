// Dock-Hardware-Test (2026-12-07): Hilfen fuer dock-hardware-test.yaml.
// CC1101 per Bit-Bang-SPI (ohne SPI-/cc1101-Komponente), damit jeder Leitungsfehler einzeln sichtbar wird:
//   CSN 7 -> nach dem Auswaehlen zieht der Chip SO (MISO 5) auf Low = Chip versorgt + CSN + MISO ok
//   Kennung lesen (PARTNUM 0x00, VERSION 0x14/0x04)          = SCK + MISO ok
//   Register schreiben und zuruecklesen                        = MOSI ok
//   GDO0 (GPIO10) / GDO2 (GPIO20) per IOCFG fest auf 0 und 1   = beide Datenleitungen ok
#pragma once
#include <string>
#include "driver/gpio.h"
#include "esp_rom_sys.h"
#include "esp_flash.h"
#include "esp_heap_caps.h"

namespace dtest {

static const gpio_num_t SCK = GPIO_NUM_4, MISO = GPIO_NUM_5, MOSI = GPIO_NUM_6, CSN = GPIO_NUM_7,
                        GDO0 = GPIO_NUM_10, GDO2 = GPIO_NUM_20;

inline void aus(gpio_num_t p, int v) {
  gpio_reset_pin(p);
  gpio_set_direction(p, GPIO_MODE_OUTPUT);
  gpio_set_level(p, v);
}
inline void ein(gpio_num_t p, gpio_pull_mode_t pull = GPIO_FLOATING) {
  gpio_reset_pin(p);
  gpio_set_direction(p, GPIO_MODE_INPUT);
  gpio_set_pull_mode(p, pull);
}

// Chip waehlen und warten, bis SO auf Low geht (Kristall laeuft, Chip bereit)
inline bool waehlen() {
  gpio_set_level(CSN, 0);
  for (int i = 0; i < 2000; i++) {
    if (gpio_get_level(MISO) == 0) return true;
    esp_rom_delay_us(1);
  }
  return false;
}
inline void abwaehlen() {
  gpio_set_level(CSN, 1);
  esp_rom_delay_us(5);
}
inline uint8_t byte(uint8_t b) {
  uint8_t r = 0;
  for (int i = 7; i >= 0; i--) {
    gpio_set_level(MOSI, (b >> i) & 1);
    esp_rom_delay_us(2);
    gpio_set_level(SCK, 1);
    esp_rom_delay_us(2);
    r = (r << 1) | gpio_get_level(MISO);
    gpio_set_level(SCK, 0);
  }
  return r;
}
inline uint8_t status(uint8_t a) {   // Statusregister 0x30..0x3D: Burst-Bit noetig
  waehlen(); byte(a | 0xC0); uint8_t v = byte(0); abwaehlen(); return v;
}
inline uint8_t lesen(uint8_t a) { waehlen(); byte(a | 0x80); uint8_t v = byte(0); abwaehlen(); return v; }
inline void schreiben(uint8_t a, uint8_t v) { waehlen(); byte(a); byte(v); abwaehlen(); }
inline void strobe(uint8_t s) { waehlen(); byte(s); abwaehlen(); }

struct Cc {
  bool bereit = false, kennung = false, mosi = false, gdo0 = false, gdo2 = false;
  uint8_t part = 0xFF, version = 0xFF;
  std::string text;
};

inline Cc &cc() { static Cc c; return c; }

inline void cc_pruefen() {
  Cc &c = cc();
  c = Cc();
  aus(CSN, 1); aus(SCK, 0); aus(MOSI, 0);
  ein(MISO, GPIO_PULLUP_ONLY);   // Pull-up: fehlt der Chip, bleibt MISO High (-> "antwortet nicht")
  ein(GDO0); ein(GDO2);
  // Einschalt-Reset laut Datenblatt: CSN kurz Low/High, dann SRES
  gpio_set_level(SCK, 1); gpio_set_level(MOSI, 0);
  gpio_set_level(CSN, 0); esp_rom_delay_us(10);
  gpio_set_level(CSN, 1); esp_rom_delay_us(45);
  gpio_set_level(SCK, 0);
  c.bereit = waehlen();
  if (c.bereit) { byte(0x30); abwaehlen(); }   // SRES
  else abwaehlen();
  esp_rom_delay_us(500);
  c.part = status(0x30);
  c.version = status(0x31);
  c.kennung = c.part == 0x00 && (c.version == 0x14 || c.version == 0x04 || c.version == 0x07);
  // MOSI: Register PKTLEN (0x06) schreiben und zuruecklesen, zwei Muster
  schreiben(0x06, 0xA5); const uint8_t r1 = lesen(0x06);
  schreiben(0x06, 0x5A); const uint8_t r2 = lesen(0x06);
  c.mosi = r1 == 0xA5 && r2 == 0x5A;
  // GDO2 (IOCFG2 0x00) und GDO0 (IOCFG0 0x02): 0x2F = fest Low, 0x6F = fest High (invertiert)
  auto gdo = [](uint8_t reg, gpio_num_t pin) {
    schreiben(reg, 0x2F); esp_rom_delay_us(50); const int lo = gpio_get_level(pin);
    schreiben(reg, 0x6F); esp_rom_delay_us(50); const int hi = gpio_get_level(pin);
    return lo == 0 && hi == 1;
  };
  c.gdo2 = c.mosi && gdo(0x00, GDO2);
  c.gdo0 = c.mosi && gdo(0x02, GDO0);
  strobe(0x30);   // zurueck auf Werkseinstellung
  gpio_set_level(CSN, 1);

  char b[200];
  if (!c.bereit) {
    snprintf(b, sizeof(b), "FEHLER - CC1101 antwortet nicht | prüfen: 3,3 V am Modul, CSN (GPIO7), MISO (GPIO5)");
  } else if (!c.kennung) {
    snprintf(b, sizeof(b), "FEHLER - Kennung falsch (PARTNUM %02X, VERSION %02X) | prüfen: SCK (GPIO4), MISO (GPIO5)",
             c.part, c.version);
  } else if (!c.mosi || !c.gdo0 || !c.gdo2) {
    std::string f;
    if (!c.mosi) f += "MOSI (GPIO6)";
    else {
      if (!c.gdo0) f += "GDO0 (GPIO10, Senden)";
      if (!c.gdo2) f += std::string(f.empty() ? "" : ", ") + "GDO2 (GPIO20, Empfang)";
    }
    snprintf(b, sizeof(b), "FEHLER - CC1101 Version %02X | prüfen: %s | OK: 3,3 V, CSN, SCK, MISO%s", c.version,
             f.c_str(), c.mosi ? ", MOSI" : "");
  } else {
    snprintf(b, sizeof(b), "OK - CC1101 Version %02X | 3,3 V, CSN, SCK, MISO, MOSI, GDO0, GDO2", c.version);
  }
  c.text = b;
}

inline std::string speicher_text() {
  uint32_t flash = 0;
  esp_flash_get_size(nullptr, &flash);
  const size_t frei = heap_caps_get_free_size(MALLOC_CAP_INTERNAL);
  char b[96];
  snprintf(b, sizeof(b), "%s - Flash %u MB, frei %u kB", flash >= 4u * 1024 * 1024 ? "OK" : "FEHLER",
           (unsigned) (flash / (1024 * 1024)), (unsigned) (frei / 1024));
  return b;
}

}  // namespace dtest
