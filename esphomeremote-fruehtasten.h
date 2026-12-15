#pragma once
// Fruehe Taste waehrend des Starts (2026-12-09, Nutzer: "die Taste nach dem Aufwachen fuehlt sich nicht nach 0,35 s an").
//
// Befund (Boot-Zeitplan, Remote 1): wird die Remote durch Hochheben geweckt und die Taste erst danach gedrueckt, ist der
// Schnellweg (esphomeremote-schnellweg.h) schon vorbei. Ab ~2 s waeren Funk (dock_direkt, 249) und Belegung (247.9) da,
// die Weck-Taste wurde aber nur an drei Stellen geprueft (on_boot 248, 244.4, 101). Dazwischen laufen am Stueck die
// Display-Initialisierung (~0,8 s) und der Aufbau der Oberflaeche (LVGL, ~1 s) - eine Taste wartete bis zu ~1 s.
//
// Loesung: ein kleiner Task ab on_boot 599 (Tastenchip eingerichtet; bis 2026-12-10 ab 247.9) bis zum Ende des Starts (on_boot -250). Er sieht alle 15 ms den INT-Pin des
// Tastenchips an (GPIO8, LOW = Ereignis) und ruft dann dieselbe Pruefung wie die on_boot-Stellen (weck_frueh_pruefen).
// - Nur nach dem Aufwachen aus dem Tiefschlaf (beim Kaltstart gibt es keine Weck-Taste).
// - Gegenseitiger Ausschluss mit den on_boot-Stellen ueber eine Sperre: dock_direkt und die Tastenbelegung sind nicht
//   fuer zwei Tasks gleichzeitig gebaut. Der Haupt-Task benutzt beides waehrend Display/LVGL nicht.
// - I2C: ESPHome nutzt den neuen ESP-IDF-Treiber (i2c_master_execute_defined_operations), der den Bus je Uebertragung
//   sperrt - Lesen aus diesem Task neben Touch/Bewegungssensor im Haupt-Task ist sicher.
// - Jede Weck-Taste wird nur einmal versucht (versucht), auch wenn INT bis zum Ende des Starts LOW bleibt.
#include <driver/gpio.h>
#include <esp_sleep.h>
#include <esp_timer.h>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>
#include <freertos/task.h>
#include <functional>

namespace fruehtasten {

inline SemaphoreHandle_t sperre_() {
  static SemaphoreHandle_t s = xSemaphoreCreateMutex();
  return s;
}
// Fuer die on_boot-Stellen und den Task: haelt die Sperre, solange das Objekt lebt
struct Sperre {
  Sperre() { xSemaphoreTake(sperre_(), portMAX_DELAY); }
  ~Sperre() { xSemaphoreGive(sperre_()); }
};

inline volatile bool laeuft = false;
inline volatile bool stopp = false;
inline uint8_t versucht = 0;          // diese Weck-Taste wurde schon geprueft (unter der Sperre benutzt)
// Uebergabe (2026-12-10): der Task laeuft schon ab on_boot 599 (Tastenchip eingerichtet) - der Weg haengt vom Stand
// des Starts ab (alles unter der Sperre gesetzt/gelesen):
//   vor dock_direkt (dock_da false): ueber den noch offenen Funk des Schnellwegs aus der Weck-Tabelle (nachsenden)
//   Belegung wird voll geladen (umbau): ueber dock_direkt aus der Weck-Tabelle (weck_tabelle_senden)
//   sonst: weck_frueh mit der Belegung (wie bisher)
inline bool dock_da = false;
inline bool umbau = false;
inline uint8_t versucht_b = 0, versucht_c = 0;   // je Abschnitt nur einmal versuchen
inline volatile uint8_t gesehen = 0;   // erste Weck-Taste schon gelesen (pruefen_ setzt es)
// Fuer TastenKonfig::direkt_sperren (voll_laden fasst dock_direkt an, waehrend der Task senden kann)
inline void sperren(bool an);
inline std::function<void()> pruefen_;
inline std::function<void()> noch_;   // Haltezeit: Weck-Taste noch gedrueckt (tca8418 weck_noch_jetzt)
inline std::function<void()> leer_;   // INT oben: Chip bis jetzt leer (tca8418 fifo_leer_jetzt, Doppeldruck 2026-12-15)

// Die Pruefung selbst (on_boot-Stellen und Task): unter der Sperre
inline void pruefen() {
  Sperre s;
  if (pruefen_) pruefen_();
}

inline void task_(void *) {
  // Einmal gleich zu Beginn: was zwischen Ende Schnellweg und hier gedrueckt wurde, hat der Tastentreiber beim
  // Einrichten (Stufe 600) schon aus dem FIFO gesichert - INT ist danach wieder HIGH
  {
    Sperre s;
    if (!stopp && pruefen_) pruefen_();
  }
  while (!stopp) {
    if (gpio_get_level(GPIO_NUM_8) != 0) {
      if (leer_) leer_();
      // INT oben und noch keine Weck-Taste: bis hier sicher nicht gedrueckt (Nur-kurz-Tasten, schnellweg::frei_ms)
      if (!gesehen) schnellweg::frei_ms = (int32_t) (esp_timer_get_time() / 1000);
      else if (noch_) noch_();
    } else {   // TCA8418-INT: Ereignis im FIFO
      Sperre s;
      if (!stopp && pruefen_) pruefen_();   // stopp erst unter der Sperre ansehen (stoppen() setzt es darunter)
    }
    vTaskDelay(pdMS_TO_TICKS(15));
  }
  laeuft = false;
  vTaskDelete(nullptr);
}

inline void sperren(bool an) {
  if (an) xSemaphoreTake(sperre_(), portMAX_DELAY);
  else xSemaphoreGive(sperre_());
}

// on_boot 599 nach dem Tastenchip: starten (nur nach dem Aufwachen; pruefen_ ist davor gesetzt)
inline void starten() {
  if (laeuft || !pruefen_ || esp_sleep_get_wakeup_cause() == ESP_SLEEP_WAKEUP_UNDEFINED) return;
  stopp = false;
  laeuft = true;
  // Prioritaet ueber dem Haupt-Task, unter WLAN/Bluetooth; ohne feste Kernbindung. 6 KB Stapel: die Belegung (JSON) und
  // dock_direkt (pumpen) laufen darin.
  if (xTaskCreate(task_, "fruehtasten", 6144, nullptr, 5, nullptr) != pdPASS) laeuft = false;
}
// on_boot -250: beenden, bevor loop() die Tasten normal auswertet. Die Sperre wartet, bis eine laufende Pruefung (mit
// pumpen() hoechstens ~0,6 s) fertig ist - danach fasst der Task dock_direkt und den Tastenchip nicht mehr an.
inline void stoppen() {
  {
    Sperre s;
    stopp = true;
  }
  for (int i = 0; i < 20 && laeuft; i++) vTaskDelay(pdMS_TO_TICKS(5));
}

}  // namespace fruehtasten
