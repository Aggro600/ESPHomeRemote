<p align="center">🇬🇧 <a href="https://github.com/Aggro600/ESPHomeRemote/blob/master/docs/guide.md">English</a> · <b>🇩🇪 Deutsch</b></p>

# ESPHomeRemote – Anleitung

Alles, was über den [Schnellstart](https://github.com/Aggro600/ESPHomeRemote/blob/master/README.de.md#schnellstart) hinausgeht. Zurück zur [Startseite](https://github.com/Aggro600/ESPHomeRemote/blob/master/README.de.md).

**Inhalt:** [Erste Einrichtung in Kürze](#erste-einrichtung-in-kürze) · [Dockingstation](#dockingstation-optional) · [Hardware-Test](#hardware-test-optional) · [Streamer-App](#streamer-app-optional) ·
[Auf dem Fernseher](#auf-dem-fernseher-menü-kameras-soundbar) · [Showtime](#showtime-youtube-auf-der-remote) · [Updates](#updates) ·
[Konfigurator](#der-konfigurator) · [Bedienung](#bedienung-in-kürze) · [Probleme lösen](#probleme-lösen) · [Häufige Fragen](#häufige-fragen) ·
[Mehr Bilder](#mehr-bilder) · [Für Entwickler](#für-entwickler)

---

## Erste Einrichtung in Kürze

Remote und Dock zum ersten Mal aufspielen – nur die wichtigen Schritte. Ausführlich: [Schnellstart](https://github.com/Aggro600/ESPHomeRemote/blob/master/README.de.md#schnellstart).

**Du brauchst:** Home Assistant **OS oder Supervised** mit dem Add-on **ESPHome Device Builder** und dem **Marketplace** (ab 2026.11 eingebaut, davor **HACS**) (Container oder Core: [siehe unten](#home-assistant-container-oder-core)) · ein **USB-C-Datenkabel** · einen PC mit **Chrome oder Edge** · ein **2,4-GHz-WLAN**.

**A · Einmal vorbereiten**
1. **ESPHome:** *Einstellungen → Add-ons → Add-on Store → ESPHome Device Builder* → **Installieren** → **Starten**.
2. **Integration:** unter *Einstellungen → **Marketplace*** (bis 2026.10: **HACS**) nach **ESPHomeRemote** suchen → **Herunterladen** → Home Assistant **neu starten**.
3. **Hinzufügen:** *Einstellungen → Geräte & Dienste → + Integration hinzufügen → ESPHomeRemote* → zweimal **Absenden**.
   Den Haken **„Fehlende Zeilen in die ESPHome-Secrets eintragen“** anlassen – die Schlüssel werden erzeugt.
4. **WLAN:** im ESPHome-Add-on oben rechts **Secrets** → `wifi_ssid` und `wifi_password` eintragen → **Speichern**.

**B · Remote und Dock** (Seitenleiste **Fernbedienung → Firmware**)
1. **+ Neue Fernbedienung** → Name → **Anlegen und Firmware bauen** (beim ersten Mal ca. 10 Minuten).
2. **Weiter zum Flashen** → Remote per USB an den PC → **Verbinden & flashen** → Port wählen (meist „USB JTAG/serial debug unit“).
   Oder die Remote in den Home-Assistant-Server stecken → **Über den Server flashen**.
3. *Einstellungen → Geräte & Dienste*: das neue Gerät **Hinzufügen**. Dann beim Gerät **Konfigurieren** →
   **„Dem Gerät erlauben, Home-Assistant-Aktionen auszuführen“** einschalten – sonst schalten die Tasten nichts.
4. **Dock (optional):** **+ Neues Dock** → Name und Chip → per USB flashen → einbinden wie die Remote.
5. **Los geht's:** an der Remote *Menü → Einstellungen → Bluetooth → Neu koppeln* und am Fernseher **ESPHomeRemote** wählen;
   im Konfigurator unter **Tasten** belegen → **Speichern**.

**Stolpersteine:** kein Gerät in der USB-Liste → anderes Kabel (Datenkabel!) und anderen Anschluss · kein USB-Knopf → Home Assistant über **https** öffnen ·
Remote kommt nicht ins WLAN → 2,4 GHz? Name und Passwort in den Secrets? · Bild wie ein Negativ → **Rot + Blau 5 s halten**.

### Home Assistant Container oder Core
Ohne Supervisor gibt es kein ESPHome-Add-on – der Konfigurator kann dann nicht selbst bauen. Schritte A2–A3 gehen genauso;
gebaut wird mit einem eigenen ESPHome (**2026.11 oder neuer**), das den Ordner `esphome` deiner HA-Konfiguration nutzt (dort legt der Konfigurator die Gerätedateien und `secrets.yaml` an):
```
docker run -d --name esphome --restart unless-stopped --net=host -e TZ=Europe/Berlin \
  -v /PFAD/ZU/HA-CONFIG/esphome:/config ghcr.io/esphome/esphome:stable
```
1. In `secrets.yaml` `wifi_ssid` und `wifi_password` eintragen, falls sie fehlen.
2. Im Konfigurator **+ Neue Fernbedienung** anlegen (legt die Datei an), dann `http://<server>:6052` öffnen →
   Gerät → **⋮ → Installieren → Manual download** (*Factory*) → Datei in Chrome/Edge auf **[web.esphome.io](https://web.esphome.io)** aufspielen.
3. Weiter wie B3. Updates danach im ESPHome-Dashboard: *Installieren → Wirelessly*.

## Dockingstation (optional)
Im Konfigurator: **Werkstatt → Neues Dock** legt die Gerätedatei an und spielt sie per USB auf – der Chip wird
automatisch erkannt. Das Dock nutzt dieselben Secrets wie die Remote.
IR-LED am Kabel (z. B. in einen Schrank) oder mehr IR-Leistung? Siehe [Dock: externe und zusätzliche IR-LEDs](dock-ir-led.de.md).

## Hardware-Test (optional)
Platine selbst bestückt oder nach dem Löten prüfen? Im Konfigurator: **Werkstatt → Hardware-Test → Remote-Test anlegen /
Dock-Test anlegen**, dann **Per USB flashen** und **In Home Assistant einbinden**. Der Test prüft jedes Bauteil einzeln
(Remote: I2C-Chips, Speicher, Akku und Laden, Mikrofon-Pads, Speicherkarte, Display, Beleuchtung, Touch,
Bewegungssensor, alle 24 Tasten, IR senden/empfangen, WLAN; Dock: 433-MHz-Chip Leitung für Leitung, Status-LEDs,
IR-LED, Tasten, Ladekontakte, Speicher, WLAN) und sagt live, was du jeweils tun musst. Danach die normale Firmware
wieder aufspielen.

## Streamer-App (optional)

Für das Menü auf dem Fernseher, die Kamera auf dem Fernseher, die Soundbar per HDMI-CEC, Titel, Cover und das
Tastatur-Popup von einem Android-TV-Streamer: am Streamer die Entwickleroptionen und USB-Debugging einschalten, in Home
Assistant die Integration **Android Debug Bridge** mit seiner IP hinzufügen, dann im Konfigurator *Wiedergabe →
Streamer anlegen* → **Einrichten**. Die App kommt mit der Integration mit; Updates und Deinstallieren gehen dort genauso.
Auf dem Fernseher zeigt sie unter „ESPHomeRemote Streamer“, ob alles läuft. Jede Streamer-Karte hat dann **Menü auf dem
Fernseher** (Taste, Größe, Lage, Einblenddauer, **Menü bearbeiten**) und **Soundbar / AV-Receiver per HDMI**.

## Auf dem Fernseher: Menü, Kameras, Soundbar

- **Menü auf dem Fernseher** – mit demselben Editor wie für die Remote gebaut (Seiten, Kacheln, Licht, Szenen, Rollos,
  Kameras, Lautstärke, Türöffner mit Ja/Nein-Abfrage), geöffnet mit einer Taste der Streamer-Fernbedienung oder aus
  Home Assistant (`esphomeremote.streamer_menu`). Größe 30 % bis ganzer Bildschirm, neun Lagen, Einblenddauer einstellbar.
- **Kamera auf dem Fernseher** – Bild im Bild über allem, was läuft, auf mehreren Fernsehern, mit Größe, Ecke und
  Einblenddauer – fest im Konfigurator oder je Aufruf (`esphomeremote.camera_tv` mit `size`, `position`, `seconds`).
- **Hinweise auf dem Fernseher** – ein kleines Banner gleitet oben ins Bild, z. B. „Waschmaschine fertig“, mit
  Symbol, Farbe und optional Bild oder Kamera-Schnappschuss (`esphomeremote.tv_notice`, Streamer-App 1.23+).
- **Soundbar per HDMI-CEC** – Soundbar oder AV-Receiver am HDMI-ARC des Fernsehers über den Streamer ein- und
  ausschalten, ohne Infrarot (`switch.…_soundbar`, `esphomeremote.streamer_cec`).

## Showtime: YouTube auf der Remote

Deine YouTube-Listen auf dem Display der Remote – **Empfohlen, Abos, Ähnliche (zum gerade in SmartTube laufenden Video),
Weiterschauen, Später ansehen, Verlauf, Mag ich und deine Playlists** – mit Vorschaubild, Titel, Kanal und Länge. Video antippen (oder OK) und
es läuft in **SmartTube** auf dem Streamer, im Vollbild; der Streamer wacht auf und schaltet den Fernseher per HDMI-CEC ein.

- **Anmelden wie am Fernseher** – Konfigurator-Seite *Showtime → Mit YouTube anmelden*. Es erscheint ein Code;
  am Handy `google.com/device` öffnen, Code eingeben und mit dem Google-Konto bestätigen (am besten dasselbe wie in
  SmartTube). Das Passwort gibst du nur bei Google ein – Home Assistant speichert einen Zugangsschlüssel, kein Passwort,
  keine Cookies. *Abmelden* löscht ihn.
- **Auf der Remote** – Spezialseite *Showtime (YouTube)* in ein Menü hängen oder einer Taste die Funktion *Showtime
  zeigen* geben. Hoch/runter wählt und blättert, links/rechts wechselt die Liste, OK/Antippen spielt ab bzw. öffnet eine
  Playlist, Zurück verlässt die Playlist. Wischen: links/rechts Liste, hoch/runter Seite.
- **Aktionsmenü** – OK lang drücken (oder Video lang antippen): *Abspielen*, **Als nächstes (Ende)** (hängt das Video
  mit kurzem Hinweis an SmartTubes Warteschlange, SmartTube ab 32.80 – SmartTube erlaubt nur das Anhängen ans Ende),
  *Ähnliche Videos*, *Kanal öffnen*, *Später ansehen* (hinzufügen/entfernen) und *Mag ich*.
- **Konfigurator-Seite *Showtime*** – Listen an/aus und Reihenfolge, welche Liste beim Öffnen kommt (zuletzt gezeigte,
  eine feste oder *Ähnliche*, wenn gerade ein Video läuft), was die Remote nach dem Start zeigt (bleiben, *Jetzt läuft*,
  Startseite), Shorts ausblenden, gesehene ausblenden, Testfeld. Angefangene Videos zeigen einen roten Balken;
  *Weiterschauen* setzt ungefähr dort fort, wo du aufgehört hast.
- **Automationen** – `esphomeremote.showtime` spielt jede Video-ID oder jeden YouTube-Link (`video`, optional `streamer`,
  `queue: true` = als nächstes abspielen).
- Braucht einen Streamer mit ADB (siehe *Streamer-App*) und installiertes SmartTube.

## Updates

- **Konfigurator:** Home Assistant meldet neue Versionen wie bei jeder Integration aus dem Marketplace (*Einstellungen → Updates*),
  mit der Liste, was neu ist. Installieren, Home Assistant neu starten – fertig.
- **Fernbedienungen und Docks:** danach im Konfigurator unter *Firmware* steht „Neue Version …“ –
  **Alle aktualisieren** baut und spielt sie auf (schlafende Remotes kurz anfassen).
- **Vor 2026.11.5.4 installiert?** Jede Remote **einmal per USB-Kabel** aufspielen (*Firmware*-Seite der Remote → **USB**,
  Chrome oder Edge): Das schnellere Aufwachen braucht einen neuen Bootloader, und der geht nicht per WLAN. WLAN-Updates
  gehen auch ohne – die Remote wacht dann nur etwa 0,5 s langsamer auf. Neue Installationen haben ihn schon.
- Die Firmware kommt vom Zweig `stabil` (letzter Release).
- Was neu ist: [CHANGELOG.md](https://github.com/Aggro600/ESPHomeRemote/blob/master/CHANGELOG.md).


## Der Konfigurator

In der Seitenleiste **„Fernbedienung“** – am Handy und am PC. Links stehen deine Remotes und Docks; aufklappen
zeigt ihre Seiten:

**Je Remote**

| Seite | Was du dort machst |
|---|---|
| **Übersicht** | Zustand, Verbindung (Dock, WLAN, Bluetooth), Firmware und Abkürzungen zu allen Seiten. |
| **Tasten** | Jede Taste je Aktivität: kurz / doppelt / lang. Bluetooth, Home Assistant, Infrarot, 433 MHz, Funktionen der Remote, der **App-Assistent**. Aktivitäten, Folgemodi, Tabelle, Popup beim erneuten Antippen der laufenden Aktivität. |
| **Startseite** | Eine Startseite je Aktivität mit Einträgen und Widgets – oder die eingebaute anpassen. Was das Antippen des Covers öffnet. An andere Remotes übertragen. |
| **Smart Display** | Was die Remote im Dock zeigt: Teile und Reihenfolge, Musik-Ansicht (Spektrum, Titel, Cover), Steuerleiste, Zeiten. |
| **Menü** | Seiten, Unterseiten und Popups (Klingel, Timer, Bildmodus …) im Raster mit Vorschau. Seiten an andere Remotes übertragen. |
| **Gesten** | Schütteln, Kippen und eigene Gesten; Touchpad-Makros. |
| **Bluetooth / Infrarot** | Plätze koppeln, Eingabeart je Gerät, IR-Weg (Remote, Dock, andere IR-Sender). |
| **Verknüpfungen** | Welche Geräte aus Home Assistant die Remote nutzt: „Jetzt läuft“-Player, Fernseher, Multiroom, Lautsprecher für den Assistenten, Streamer, Timer. |
| **Akku** | Verlauf, Verbrauch je Zustand, Ladungen, warum sie nicht geschlafen hat. |
| **Firmware** | Version, Update per WLAN oder USB. |
| **Einstellungen** | Alle Einstellungen der Remote, sofort wirksam; Übersicht „Welcher Funk wofür?“. |

**Je Dock:** Übersicht · Bluetooth (Geräte am Dock) · Infrarot (IR-Geräte) · Firmware · Einstellungen (LED,
Farben, Suchtempo – auch „Aus – keine Suche“, wenn keine Remote den Bluetooth-Link zu Home Assistant
braucht (Dock-Betrieb): weniger Funklast am Dock).

**Für das ganze Zuhause:** **IR-Codes** (IR-Datenbanken und eigene Codes) · **Abgleich** (Remotes synchron
halten, zwei Remotes vergleichen) · **Prüfen & Finden** (alles prüfen, finden wo eine Entität benutzt wird) ·
**Werkstatt** (Updates für alle Geräte, neue Remote oder neues Dock, Sicherung, Platinentest).

**Speichern** (oder Strg+S) schickt alles an die Remote – schläft sie, holt sie es beim nächsten Aufwachen.

---

## Bedienung in Kürze

- **Menü-Taste**: Menü öffnen / schließen. Doppelt: Display aus.
- **Steuerkreuz + OK**: im Menü bewegen, auf der Startseite steuert es das aktive Gerät.
- **Zurück**: eine Seite zurück, in Popups schließen.
- **Leiste unten auf der Startseite**: zwischen Fernseher, Streamer usw. umschalten.
- **Bluetooth koppeln**: Menü → Einstellungen → Bluetooth → Platz wählen → „Neu koppeln“,
  dann am Fernseher / Streamer nach „ESPHomeRemote“ suchen.

---

## Probleme lösen

| Problem | Lösung |
|---|---|
| **„Mit diesem Computer verbinden“ fehlt oder ist grau** | Der Browser erlaubt USB nur auf einer sicheren (https-)Seite. Home Assistant über https öffnen (z. B. Home Assistant Cloud) – oder **Installieren → Manuell herunterladen** wählen und die Datei unter [web.esphome.io](https://web.esphome.io) in Chrome oder Edge aufspielen. |
| **Kein Gerät in der USB-Liste** | Ein USB-C-**Datenkabel** und einen anderen Anschluss nehmen. |
| **Bau bricht ab mit „Secret … not defined“** | In den ESPHome-**Secrets** fehlt eine Zeile. WLAN: [Schritt 4](https://github.com/Aggro600/ESPHomeRemote/blob/master/README.de.md#4--wlan-für-esphome). Alles andere: siehe *Zeilen aus Schritt 3 fehlen* unten. |
| **Remote wird nach dem Aufspielen nicht gefunden** | Ist das WLAN **2,4 GHz**, stimmen Name und Passwort in den Secrets? Kommt die Remote nicht ins WLAN, öffnet sie nach einer Weile einen eigenen Hotspot (Passwort: `ap_password`). |
| **Tasten schalten nichts in Home Assistant** | [Schritt 6.2](https://github.com/Aggro600/ESPHomeRemote/blob/master/README.de.md#6--in-home-assistant-übernehmen): *Dem Gerät erlauben, Home-Assistant-Aktionen auszuführen*. |
| **Konfigurator zeigt „noch nicht übertragen“** | Die Remote schläft – einmal eine Taste drücken. Klappt es nie? `esphomeremote_key` in den ESPHome-Secrets muss zum Schlüssel unter *ESPHomeRemote → Konfigurieren* passen. |
| **Zeilen aus Schritt 3 fehlen** | *ESPHomeRemote → Konfigurieren* zeigt den Schlüssel wieder. Die anderen drei Zeilen darfst du selbst wählen: zwei Passwörter und für `direkt_schluessel` 32 Zeichen aus `0-9 a-f` (auf allen Remotes und Docks gleich). |

Kommst du nicht weiter? [Issue anlegen](https://github.com/Aggro600/ESPHomeRemote/issues/new/choose) – das Formular fragt alles ab, was für schnelle Hilfe nötig ist.

---

## Häufige Fragen

**Mehrere Fernbedienungen?**
Am einfachsten im Konfigurator über **Werkstatt → Neue Fernbedienung**. Von Hand: in ESPHome ein weiteres Gerät mit derselben
`esphomeremote.yaml`, oben aber `device_name`, `friendly_name` und `ha_name` ändern (z. B. `esphomeremote-2`,
`ESPHomeRemote 2`, `esphomeremote_2`). Dann den neuen Namen unter *ESPHomeRemote →* **Konfigurieren** mit Komma ergänzen.

**Seiten zeigen „nicht verfügbar“.**
Einige eingebaute Seiten (Startseite-Player, Klingel, Sleeptimer) brauchen Entitäten. Die wählst du im Konfigurator
unter *Verknüpfungen* – ohne neue Firmware.

**Akkustand (und andere Werte der Remote) zeigen „nicht verfügbar“.**
Mit Dock ist das WLAN der Remote meist aus, deshalb sind die ESPHome-Entitäten der Remote (`sensor.<remote>_akkustand`
…) nicht verfügbar – das ist so gewollt. Die Remote schickt ihre Werte stattdessen über das Dock, und die Integration
legt dafür automatisch eigene Entitäten an (nichts einzurichten):
`sensor.esphomeremote_<remote>_akkustand`, `…_akkuspannung`, `binary_sensor.esphomeremote_<remote>_ladekabel`
Diese in Dashboards und Automationen verwenden; Akkustand und -spannung haben auch eine
Langzeitstatistik und zeigen immer den zuletzt gemeldeten Wert, egal ob er über das Dock oder direkt (WLAN/Bluetooth)
kam – ein Akkustand je Remote für alles (Name ohne „(über Dock)“, Attribut `quelle`: `dock` oder `direkt`). Sie werden bei jeder Änderung aktualisiert, sonst alle 10 Minuten, und behalten den letzten Wert,
während die Remote schläft. Zeichnet dein `recorder:` nur ausgewählte Entitäten auf (`include:`), ergänze:
```yaml
recorder:
  include:
    entity_globs:
      - "*.esphomeremote_*"
```

**Kamera auf dem Fernseher** (optional):
im Konfigurator unter **Funktionen → Kamera auf dem Fernseher** – die Streamer-App blendet sie ein, auf einem oder
mehreren Fernsehern, je mit eigener Kameraliste, Größe und Ecke. Aus Automationen: `esphomeremote.camera_tv` mit
`camera:` (`camera.xyz`, `last`, `next`, `previous`, `off`), optional `size:`, `position:` und `seconds:` nur für diesen
Aufruf. Dort stellst du auch den TV-Eingang (für Popups wie „Nur wenn TV-Eingang ist nicht HDMI 3“) und den Neustart per ADB ein.

**Hinweis auf dem Fernseher** (Streamer-App 1.23 oder neuer): `esphomeremote.tv_notice` lässt oben ein kleines
Banner einfahren, das nach `seconds:` (Standard 6) wieder verschwindet. `title:` ist die fette erste Zeile, `message:`
bis zu drei Zeilen darunter, optional `icon:` (`mdi:…`), `color:` des Symbolkreises, `image:` (URL oder `camera.xyz`
für deren aktuelles Bild) und `position:` (`top-right`, `top`, `top-left`). `tv:` wählt den Fernseher über seinen
Namen aus dem Konfigurator – leer = der erste, `target` = das gewählte Kamera-Ziel, `all` = alle Fernseher mit der App.

```yaml
action: esphomeremote.tv_notice
data:
  tv: all
  title: Waschmaschine fertig
  message: Wäsche kann aufgehängt werden
  icon: mdi:washing-machine
```

**Menü auf dem Fernseher von einer Remote-Taste öffnen:** Aktion `esphomeremote.streamer_menu` mit `streamer: <Name>`
(optional `command: toggle/open/close`, `page:`, `size:`, `position:`).

<details>
<summary><b>Eigener fester API-Schlüssel statt OTA-Passwort</b> (für Fortgeschrittene)</summary>

Die Firmware schützt Updates mit `ota_pw`, weil Home Assistant den
API-Schlüssel erst beim Einbinden vergibt. Setzt du selbst einen festen Schlüssel, warnt ESPHome, das Passwort
„verschwende Flash und RAM“. Dann das hier in die YAML deines Geräts (das Secret `ota_pw` bleibt stehen – `esphomeremote.yaml` verweist noch darauf, der Wert wird nur nicht mehr benutzt):
```yaml
api:
  encryption:
    key: !secret api_key
ota:
  - id: !extend ota_esphome
    password: !remove
    encryption: {}
```

</details>

---

## Mehr Bilder

<p align="center">
  <a href="https://raw.githubusercontent.com/Aggro600/ESPHomeRemote/master/docs/bilder/fotos/remote-startseite.jpg"><img src="https://raw.githubusercontent.com/Aggro600/ESPHomeRemote/master/docs/bilder/fotos/remote-startseite.jpg" alt="Startseite" title="Startseite" width="100"></a>
  <a href="https://raw.githubusercontent.com/Aggro600/ESPHomeRemote/master/docs/bilder/fotos/remote-menue.jpg"><img src="https://raw.githubusercontent.com/Aggro600/ESPHomeRemote/master/docs/bilder/fotos/remote-menue.jpg" alt="Menü" title="Menü" width="100"></a>
  <a href="https://raw.githubusercontent.com/Aggro600/ESPHomeRemote/master/docs/bilder/fotos/remote-licht.jpg"><img src="https://raw.githubusercontent.com/Aggro600/ESPHomeRemote/master/docs/bilder/fotos/remote-licht.jpg" alt="Licht steuern" title="Licht steuern" width="100"></a>
  <a href="https://raw.githubusercontent.com/Aggro600/ESPHomeRemote/master/docs/bilder/fotos/remote-apps.jpg"><img src="https://raw.githubusercontent.com/Aggro600/ESPHomeRemote/master/docs/bilder/fotos/remote-apps.jpg" alt="Apps" title="Apps" width="100"></a>
  <a href="https://raw.githubusercontent.com/Aggro600/ESPHomeRemote/master/docs/bilder/fotos/remote-musik-player.jpg"><img src="https://raw.githubusercontent.com/Aggro600/ESPHomeRemote/master/docs/bilder/fotos/remote-musik-player.jpg" alt="Musik-Player" title="Musik-Player" width="100"></a>
  <a href="https://raw.githubusercontent.com/Aggro600/ESPHomeRemote/master/docs/bilder/fotos/remote-kamera.jpg"><img src="https://raw.githubusercontent.com/Aggro600/ESPHomeRemote/master/docs/bilder/fotos/remote-kamera.jpg" alt="Kamera" title="Kamera" width="100"></a>
  <a href="https://raw.githubusercontent.com/Aggro600/ESPHomeRemote/master/docs/bilder/fotos/remote-live-bild.jpg"><img src="https://raw.githubusercontent.com/Aggro600/ESPHomeRemote/master/docs/bilder/fotos/remote-live-bild.jpg" alt="Live-Bild" title="Live-Bild" width="100"></a>
  <br>
  <a href="https://raw.githubusercontent.com/Aggro600/ESPHomeRemote/master/docs/bilder/fotos/remote-bildmodus.jpg"><img src="https://raw.githubusercontent.com/Aggro600/ESPHomeRemote/master/docs/bilder/fotos/remote-bildmodus.jpg" alt="Bildmodus" title="Bildmodus" width="100"></a>
  <a href="https://raw.githubusercontent.com/Aggro600/ESPHomeRemote/master/docs/bilder/fotos/remote-tv-eingang.jpg"><img src="https://raw.githubusercontent.com/Aggro600/ESPHomeRemote/master/docs/bilder/fotos/remote-tv-eingang.jpg" alt="TV-Eingang" title="TV-Eingang" width="100"></a>
  <a href="https://raw.githubusercontent.com/Aggro600/ESPHomeRemote/master/docs/bilder/fotos/remote-ziffern.jpg"><img src="https://raw.githubusercontent.com/Aggro600/ESPHomeRemote/master/docs/bilder/fotos/remote-ziffern.jpg" alt="Ziffern" title="Ziffern" width="100"></a>
  <a href="https://raw.githubusercontent.com/Aggro600/ESPHomeRemote/master/docs/bilder/fotos/remote-tastatur.jpg"><img src="https://raw.githubusercontent.com/Aggro600/ESPHomeRemote/master/docs/bilder/fotos/remote-tastatur.jpg" alt="Tastatur" title="Tastatur" width="100"></a>
  <a href="https://raw.githubusercontent.com/Aggro600/ESPHomeRemote/master/docs/bilder/fotos/remote-touchpad.jpg"><img src="https://raw.githubusercontent.com/Aggro600/ESPHomeRemote/master/docs/bilder/fotos/remote-touchpad.jpg" alt="Touchpad" title="Touchpad" width="100"></a>
  <a href="https://raw.githubusercontent.com/Aggro600/ESPHomeRemote/master/docs/bilder/fotos/remote-musik.jpg"><img src="https://raw.githubusercontent.com/Aggro600/ESPHomeRemote/master/docs/bilder/fotos/remote-musik.jpg" alt="Musik" title="Musik" width="100"></a>
  <a href="https://raw.githubusercontent.com/Aggro600/ESPHomeRemote/master/docs/bilder/fotos/remote-display-aus.jpg"><img src="https://raw.githubusercontent.com/Aggro600/ESPHomeRemote/master/docs/bilder/fotos/remote-display-aus.jpg" alt="Display aus" title="Display aus" width="100"></a>
  <br><sub>Fotos der echten Fernbedienung – zum Vergrößern anklicken.</sub>
</p>

### Apps öffnen – ganz einfach

<p align="center"><img src="https://raw.githubusercontent.com/Aggro600/ESPHomeRemote/master/docs/bilder/konfig-app.png" alt="App-Assistent" width="100%"></p>

Eine Taste, die Netflix öffnet? Öffne die App einmal am Fernseher – der Assistent **erkennt sie**, schlägt den
Namen vor und legt den Befehl an. Mit einem Klick testen. Genau dort, wo du ihn brauchst: im Tasten-Editor und
in jedem Menü oder Popup.

### Immer im Blick, wie gefunkt wird

<table>
<tr>
<td width="34%" align="center"><img src="https://raw.githubusercontent.com/Aggro600/ESPHomeRemote/master/docs/bilder/geraet-schnell.png" alt="Schnelleinstellungen mit Funkweg" width="300"></td>
<td width="66%"><img src="https://raw.githubusercontent.com/Aggro600/ESPHomeRemote/master/docs/bilder/konfig-remote.png" alt="Übersicht einer Remote"></td>
</tr>
<tr>
<td valign="top"><b>Schnelleinstellungen</b> zeigen den Funkweg live: Remote → Dock → Gerät, jede Strecke blau,
wenn sie steht, rot, wenn nicht. Getrennte Schalter für Dock-Betrieb, Bluetooth und WLAN.</td>
<td valign="top"><b>Übersicht je Remote</b> – Verbindung, Akku, Firmware und Abkürzungen zu allen Seiten.</td>
</tr>
</table>

### Die Dockingstation

<table>
<tr>
<td width="50%"><img src="https://raw.githubusercontent.com/Aggro600/ESPHomeRemote/master/docs/bilder/konfig-dock.png" alt="Übersicht eines Docks"></td>
<td width="50%"><img src="https://raw.githubusercontent.com/Aggro600/ESPHomeRemote/master/docs/bilder/konfig-licht.png" alt="Dock-LED folgt dem Raumlicht"></td>
</tr>
<tr>
<td valign="top"><b>Die Zentrale</b> (ESP32-C3) – hält bis zu vier Bluetooth-Geräte verbunden, ist
<b>IR-Blaster</b> und <b>433-MHz-Sender</b> für Home Assistant und funkt alles für die Remote weiter.</td>
<td valign="top"><b>Licht, das dem Raum folgt</b> – Display, Tastenbeleuchtung und Dock-LED richten sich nach
einem Lichtsensor. Kurve ziehen; sie lernt mit, wenn du nachregelst.</td>
</tr>
</table>

### Noch mehr Highlights

<table>
<tr>
<td width="50%"><img src="https://raw.githubusercontent.com/Aggro600/ESPHomeRemote/master/docs/bilder/konfig-menue.png" alt="Menü-Editor"></td>
<td width="50%"><img src="https://raw.githubusercontent.com/Aggro600/ESPHomeRemote/master/docs/bilder/konfig-tabelle.png" alt="Tabelle aller Tasten"></td>
</tr>
<tr>
<td valign="top"><b>Menü-Editor</b> – Seiten, Unterseiten und Popups, die von selbst aufgehen (Klingel,
Sleeptimer, Bildmodus …). Eine Seite mit einem Klick an deine anderen Remotes schicken.</td>
<td valign="top"><b>Tabelle</b> – alle Aktivitäten und Folgemodi nebeneinander.</td>
</tr>
<tr>
<td><img src="https://raw.githubusercontent.com/Aggro600/ESPHomeRemote/master/docs/bilder/konfig-gesten.png" alt="Gesten"></td>
<td><img src="https://raw.githubusercontent.com/Aggro600/ESPHomeRemote/master/docs/bilder/konfig-suche.png" alt="Suche"></td>
</tr>
<tr>
<td valign="top"><b>Gesten</b> – eingebaute und eigene, erkannt egal wie du die Remote hältst.</td>
<td valign="top"><b>Suche (Strg K)</b> – findet jede Taste, Einstellung und Menüseite.</td>
</tr>
<tr>
<td align="center"><img src="https://raw.githubusercontent.com/Aggro600/ESPHomeRemote/master/docs/bilder/handy-uebersicht.png" alt="Am Handy" width="45%"> <img src="https://raw.githubusercontent.com/Aggro600/ESPHomeRemote/master/docs/bilder/handy-tasten.png" alt="Tasten am Handy" width="45%"></td>
<td><img src="https://raw.githubusercontent.com/Aggro600/ESPHomeRemote/master/docs/bilder/kreisgeste.png" alt="Eigene Geste: Kreis"></td>
</tr>
<tr>
<td valign="top"><b>Am Handy</b> – der ganze Konfigurator, gemacht für kleine Bildschirme.</td>
<td valign="top"><b>Geste anlernen</b> – dreimal ausführen, fertig.</td>
</tr>
</table>

---

## Für Entwickler

Fragen, Ideen und Fotos deiner Einrichtung: [Discussions](https://github.com/Aggro600/ESPHomeRemote/discussions). Wie das Projekt aufgebaut ist, wie es ohne Hardware läuft und wie ein Pull Request aussehen sollte: [CONTRIBUTING.md](https://github.com/Aggro600/ESPHomeRemote/blob/master/CONTRIBUTING.md) (Englisch). Fehlerberichte: bitte die Diagnose-Datei anhängen (Einstellungen → Geräte & Dienste → ESPHomeRemote → ⋮ → Diagnose herunterladen) – sie enthält Versionen und Firmware-Stand, ohne Namen und Adressen.

- `esphomeremote-firmware.yaml` wird aus der Entwickler-Fassung erzeugt (`tools/publish.py`
  im Entwickler-Setup) – Änderungen bitte dort, nicht hier. Es ist dieselbe Firmware wie auf den Remotes des
  Entwicklers: die Dock-Schicht (Dock-Betrieb, Sprache und Bilder über das Dock) über `esphomeremote-core.yaml`,
  dazu die Entwicklerwerkzeuge in `esphomeremote-dev-tools.yaml`.
- Eigene Komponenten in `components/`: Display (`ili9341_i80`), Tastenfeld (`tca8418`), Akku
  (`max17048`), Lagesensor (`lis3dh`), Bluetooth-HID (`espidf_ble_keyboard`, `atv_voice`),
  Konfigurator (`key_config`, `menu`), SD-Karte, Touch (`ft63x6`).
- `custom_components/esphomeremote`: Integration mit Panel
  (`frontend/configurator.js`), liefert die Belegung per HTTP an die Fernbedienung.

**Entwickler-Fassung (1:1 wie im Einsatz)** – zusätzlich zur einfachen Fassung oben liegt hier alles, womit die
Remotes tatsächlich gebaut werden:
- `templates/remote.yaml` (Firmware) und `templates/remote-halink.yaml` (Bluetooth-Schicht „Nur Bluetooth“,
  HA über BLE/Dock – diese Datei wird geflasht), `templates/dock-base.yaml` (Dockingstation = `dock-core.yaml` + `dock-board.yaml`),
  `remote-dev-tests.yaml` (Testwerkzeuge, abschaltbar).
- `tools/remotes.py` erzeugt daraus je Remote `remote-wz-<name>.yaml` und `remote-wz-<name>-halink.yaml`
  (Liste in `tools/remotes.json`, IP-Secret `ip_remote_wz_<name>`). Bauen/Flashen: `tools/esphome_run.mjs`.
  Für diese Remotes betreibt die Integration eine Bluetooth-Brücke unter `127.0.0.1:<Port>` (ab 16053). Die ESPHome-Einträge
  stellt sie nicht selbst um: zeigt einer woandershin, nennt ein Reparatur-Hinweis Host und Port; eintragen über
  ESPHome → Neu konfigurieren oder im Konfigurator (Firmware) mit „ESPHome-Einträge auf die Brücke stellen“ (fragt vorher).
- `components/ha_tunnel`, `components/network` (Bluetooth-Schicht), `components/dock_direct`, `dock_hid`,
  `bluetooth_connection` (Dock), `custom_components/esphomeremote/ble_link.py` (HA-Gegenstück der Bluetooth-Schicht),
  `home-assistant/packages/` (YAML-Alternative zur Integration), `docs/development/` (Architektur, Funkkonzept, Messungen).

## Lizenz

MIT, siehe [LICENSE](https://github.com/Aggro600/ESPHomeRemote/blob/master/LICENSE). Fremd-Assets: [THIRD-PARTY.md](https://github.com/Aggro600/ESPHomeRemote/blob/master/THIRD-PARTY.md).
