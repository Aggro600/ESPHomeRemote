<p align="center"><b>🇬🇧 English</b> · 🇩🇪 <a href="https://github.com/Aggro600/ESPHomeRemote/blob/master/docs/anleitung.md">Deutsch</a></p>

# ESPHomeRemote – Guide

Everything beyond the [quick start](https://github.com/Aggro600/ESPHomeRemote/blob/master/README.md#quick-start). Back to the [home page](https://github.com/Aggro600/ESPHomeRemote/blob/master/README.md).

**Contents:** [First setup in brief](#first-setup-in-brief) · [Docking station](#docking-station-optional) · [Hardware test](#hardware-test-optional) · [Streamer app](#streamer-app-optional) ·
[On the TV](#on-the-tv-menu-cameras-soundbar) · [Showtime](#showtime-youtube-on-the-remote) · [Updates](#updates) ·
[Configurator](#the-configurator) · [Operation](#operation-in-brief) · [Troubleshooting](#troubleshooting) · [FAQ](#faq) ·
[More pictures](#more-pictures) · [For developers](#for-developers)

---

## First setup in brief

Flashing the remote and dock for the first time – just the important steps. In detail: [quick start](https://github.com/Aggro600/ESPHomeRemote/blob/master/README.md#quick-start).

**You need:** Home Assistant **OS or Supervised** with the **ESPHome Device Builder** add-on and the **Marketplace** (built in since 2026.11, before that **HACS**) (Container or Core: [see below](#home-assistant-container-or-core)) · a **USB-C data cable** · a PC with **Chrome or Edge** · a **2.4 GHz Wi-Fi**.

**A · Prepare once**
1. **ESPHome:** *Settings → Add-ons → Add-on Store → ESPHome Device Builder* → **Install** → **Start**.
2. **Integration:** search **ESPHomeRemote** in *Settings → **Marketplace*** (up to 2026.10: **HACS**) → **Download** → **restart** Home Assistant.
3. **Add it:** *Settings → Devices & services → + Add integration → ESPHomeRemote* → **Submit** twice.
   Keep the box **"Add missing lines to the ESPHome secrets"** ticked – the keys are generated for you.
4. **Wi-Fi:** in the ESPHome add-on, **Secrets** (top right) → add `wifi_ssid` and `wifi_password` → **Save**.

**B · Remote and dock** (sidebar **Remote → Firmware**)
1. **+ New remote** → name → **Create and build firmware** (about 10 minutes the first time).
2. **Continue to flashing** → plug the remote into the PC via USB → **Connect & flash** → pick the port (usually "USB JTAG/serial debug unit").
   Or plug the remote into the Home Assistant server → **Flash via the server**.
3. *Settings → Devices & services*: **Add** the new device. Then on the device **Configure** →
   turn on **"Allow the device to perform Home Assistant actions"** – otherwise the keys do nothing.
4. **Dock (optional):** **+ New dock** → name and chip → flash via USB → add it like the remote.
5. **Go:** on the remote *Menu → Settings → Bluetooth → Pair new* and pick **ESPHomeRemote** on the TV;
   assign keys in the configurator under **Keys** → **Save**.

**Pitfalls:** no device in the USB list → other cable (data cable!) and other port · no USB button → open Home Assistant via **https** ·
remote does not join Wi-Fi → 2.4 GHz? name and password in the secrets? · picture looks like a negative → **hold Red + Blue for 5 s**.

### Home Assistant Container or Core
Without a Supervisor there is no ESPHome add-on, so the configurator cannot build by itself. Steps A2–A3 are the same;
you build with your own ESPHome (**2026.11 or newer**) using the `esphome` folder of your HA configuration (the configurator puts the device files and `secrets.yaml` there):
```
docker run -d --name esphome --restart unless-stopped --net=host -e TZ=Europe/Berlin \
  -v /PATH/TO/HA-CONFIG/esphome:/config ghcr.io/esphome/esphome:stable
```
1. Add `wifi_ssid` and `wifi_password` to `secrets.yaml` if missing.
2. Create **+ New remote** in the configurator (creates the file), then open `http://<server>:6052` →
   device → **⋮ → Install → Manual download** (*Factory*) → flash the file in Chrome/Edge on **[web.esphome.io](https://web.esphome.io)**.
3. Continue with B3. Later updates from the ESPHome dashboard: *Install → Wirelessly*.

## Docking station (optional)
In the configurator: **Workshop → New dock** creates the device file and flashes it over USB – the chip is detected
automatically. The dock uses the same secrets as the remote.
Want an IR LED on a cable (e.g. into a cabinet) or more IR power? See [Dock: external and extra IR LEDs](dock-ir-led.md).

## Hardware test (optional)
Built a board yourself or want to check one after soldering? In the configurator: **Workshop → Hardware test →
Create remote test / Create dock test**, then **Flash via USB** and **Adopt in Home Assistant**. The test checks every
part on its own (remote: I2C chips, memory, battery and charging, microphone pads, SD card, display, backlight, touch,
motion sensor, all 24 keys, IR send/receive, Wi-Fi; dock: 433 MHz chip line by line, status LEDs, IR LED, keys,
charging contacts, memory, Wi-Fi) and tells you live what to do. Afterwards flash the normal firmware again.

## Streamer app (optional)

For the TV menu, camera on the TV, soundbar via HDMI-CEC, title, cover art and the keyboard popup from an Android TV
streamer: enable developer options and USB debugging on the streamer, add the **Android Debug Bridge** integration
with its IP in Home Assistant, then in the configurator *Wiedergabe (playback) → Streamer anlegen (add streamer)* →
**Einrichten (set up)**. The app ships with the integration; updating and uninstalling work the same way. On the TV,
"ESPHomeRemote Streamer" shows whether everything is running. Each streamer card then has **Menu on the TV** (key,
size, position, display time, **Edit menu**) and **Soundbar / AV receiver via HDMI**. Details: [streamer-app/README.md](https://github.com/Aggro600/ESPHomeRemote/blob/master/streamer-app/README.md).

## On the TV: menu, cameras, soundbar

With the **ESPHomeRemote Streamer** app (ships with the integration, installed from the configurator over ADB) an
Android TV streamer – Google TV Streamer, MagentaTV Stick or any other Android TV device – becomes part of your setup:

- **TV menu** – build a menu with the same editor as for the remote (pages, tiles, lights, scenes, covers, cameras,
  volume, door openers with a yes/no prompt) and open it on the TV with a key of the streamer's remote or from Home
  Assistant (`esphomeremote.streamer_menu`). Size from 30 % to full screen, nine positions, display time adjustable.
- **Camera on the TV** – picture-in-picture over whatever is playing, on several TVs, with size, corner and display
  time – fixed in the configurator or per call (`esphomeremote.camera_tv` with `size`, `position`, `seconds`).
- **Notices on the TV** – a small banner slides in at the top, e.g. "Washing machine done", with icon, color and
  an optional picture or camera snapshot (`esphomeremote.tv_notice`, Streamer app 1.23+).
- **Soundbar via HDMI-CEC** – turn the soundbar or AV receiver on the TV's HDMI-ARC on and off through the streamer,
  no infrared needed (`switch.…_soundbar`, `esphomeremote.streamer_cec`).
- **Now playing** – title, cover, position and the on-screen keyboard of every app with a media session.

## Showtime: YouTube on the remote

Browse your YouTube lists on the remote's display – **Recommended, Subscriptions, Up next (related to what is playing
in SmartTube right now), Continue watching, Watch later, History, Liked and your playlists** – with thumbnails, title, channel and length. Tap a video (or
press OK) and it plays in **SmartTube** on your streamer, full screen; the streamer wakes up and switches the TV on
via HDMI-CEC.

- **Sign in like on a TV** – configurator page *Showtime → Sign in with YouTube*. A code appears; open
  `google.com/device` on your phone, enter the code and confirm with your Google account (ideally the same one as in
  SmartTube). Your password is only entered at Google – Home Assistant stores an access token, no password, no
  cookies. *Sign out* removes it.
- **On the remote** – add the special page *Showtime (YouTube)* to a menu or give a key the function *Show
  Showtime*. Up/down picks a video and pages, left/right switches the list, OK/tap plays or opens a playlist, Back
  leaves a playlist. Swipe left/right for lists, up/down for pages.
- **Action menu** – long-press OK (or long-tap a video): *Play*, **Play next (end)** (appends it to SmartTube's
  playback queue with a short notice, SmartTube 32.80+ – SmartTube only allows adding at the end), *Similar videos*,
  *Open channel*, *Watch later* (add/remove) and *Like*.
- **Configurator page *Showtime*** – lists on/off and their order, which list opens first (last one, a fixed one or
  *Up next* while a video is playing), what the remote shows after starting a video (stay, *Now playing*, home), hide
  Shorts, hide watched videos, a test field. Started videos show a red progress bar; *Continue watching* resumes
  roughly where you stopped.
- **Automations** – `esphomeremote.showtime` plays any video ID or YouTube link (`video`, optional `streamer`,
  `queue: true` = play next).
- Needs a streamer with ADB (see *Streamer app*) and SmartTube installed.

## Updates

- **Configurator:** Home Assistant announces new versions like any integration from the Marketplace (*Settings → Updates*),
  with the list of what's new. Install, restart Home Assistant – done.
- **Remotes and docks:** afterwards the configurator shows "Neue Version …" (new version) under *Firmware* –
  **Alle aktualisieren** (update all) builds and flashes them (touch sleeping remotes briefly).
- **Installed before 2026.11.5.4?** Flash each remote **once via USB cable** (*Firmware* page of the remote → **USB**,
  Chrome or Edge): the faster wake-up needs a new bootloader, which can't be updated over Wi-Fi. Wi-Fi updates keep
  working without it – the remote just wakes about 0.5 s slower. New installations already have it.
- The firmware comes from the `stabil` branch (latest release).
- What's new: [CHANGELOG.md](https://github.com/Aggro600/ESPHomeRemote/blob/master/CHANGELOG.md).


## The configurator

In the sidebar, **"Fernbedienung"** (remote) – on phone and PC. On the left are your remotes and docks; open one
to see its pages:

**Per remote**

| Page | What you do there |
|---|---|
| **Übersicht** (overview) | Status, connection (dock, Wi-Fi, Bluetooth), firmware and shortcuts to every page. |
| **Tasten** (keys) | Every key per activity: short / double / long. Bluetooth, Home Assistant, infrared, 433 MHz, remote functions, the **app assistant**. Activities, follow-up modes, table view, popup when you tap the running activity again. |
| **Startseite** (home screen) | A home screen per activity with entries and widgets – or adjust the built-in one. What tapping the cover opens. Send it to other remotes. |
| **Smart Display** | What the remote shows in the dock: parts and order, music view (spectrum, title, cover), control bar, on/off times. |
| **Menü** (menu) | Pages, sub-pages and popups (doorbell, timer, picture mode …) on a grid with preview. Send pages to other remotes. |
| **Gesten** (gestures) | Shake, tilt and custom gestures; touchpad macros. |
| **Bluetooth / Infrarot** (infrared) | Pair slots, input mode per device, IR route (remote, dock, other IR blasters). |
| **Verknüpfungen** (links) | Which Home Assistant devices the remote uses: "now playing" player, TV, multiroom, speaker for the assistant, streamer, timers. |
| **Akku** (battery) | History, consumption per state, charges, why it didn't sleep. |
| **Firmware** | Version, update over Wi-Fi or USB. |
| **Einstellungen** (settings) | All remote settings, applied immediately; radio overview "Welcher Funk wofür?" (which radio for what). |

**Per dock:** Übersicht · Bluetooth (devices at the dock) · Infrarot (IR devices) · Firmware · Einstellungen (LED,
colours, scan speed – including "Aus – keine Suche" (off – no scan) when no remote needs the Bluetooth link to
Home Assistant (dock mode): less radio load on the dock).

**For the whole home:** **IR-Codes** (IR databases and your own codes) · **Abgleich** (keep remotes in sync,
compare two remotes) · **Prüfen & Finden** (check everything, find where an entity is used) · **Werkstatt**
(workshop: updates for all devices, new remote or dock, backup, board test).

**Speichern** (save, or Ctrl+S) sends everything to the remote – if it's asleep, it picks it up the next time it
wakes up.

---

## Operation in brief

- **Menu key**: open / close the menu. Double press: display off.
- **D-pad + OK**: move around in the menu; on the home screen it controls the active device.
- **Back**: one page back, closes popups.
- **Bar at the bottom of the home screen**: switch between TV, streamer etc.
- **Pair Bluetooth**: Menu → Einstellungen (settings) → Bluetooth → pick a slot → "Neu koppeln" (pair new),
  then search for "ESPHomeRemote" on the TV / streamer.

---

## Troubleshooting

| Problem | Solution |
|---|---|
| **"Plug into this computer" is missing or greyed out** | The browser only allows USB from a secure (https) page. Open Home Assistant via https (e.g. Home Assistant Cloud) – or choose **Install → Manual download**, then flash the file at [web.esphome.io](https://web.esphome.io) in Chrome or Edge. |
| **No device in the USB list** | Use a USB-C **data** cable and a different port. |
| **Build fails with "Secret … not defined"** | A line is missing in the ESPHome **Secrets**. Wi-Fi: [step 4](https://github.com/Aggro600/ESPHomeRemote/blob/master/README.md#4--wi-fi-for-esphome). Everything else: *ESPHomeRemote → Configure* shows the key; see *Lost the setup lines* below. |
| **Remote isn't discovered after flashing** | Is the Wi-Fi **2.4 GHz**, and are name and password in the secrets correct? If the remote can't connect, it opens its own hotspot after a while (password: `ap_password`). |
| **Keys don't switch anything in Home Assistant** | [Step 6.2](https://github.com/Aggro600/ESPHomeRemote/blob/master/README.md#6--adopt-it-in-home-assistant): *Allow the device to perform Home Assistant actions*. |
| **Configurator says "noch nicht übertragen" (not yet transferred)** | The remote is asleep – press a key once. Never works? `esphomeremote_key` in the ESPHome secrets must match the key under *ESPHomeRemote → Configure*. |
| **Lost the setup lines** | *ESPHomeRemote → Configure* shows the key again. For the other three lines you can choose your own values: two passwords, and 32 characters from `0-9 a-f` for `direkt_schluessel` (the same on all remotes and docks). |

Still stuck? [Open an issue](https://github.com/Aggro600/ESPHomeRemote/issues/new/choose) – the form asks for everything needed to help quickly.

---

## FAQ

**Several remotes?**
Easiest: in the configurator **Workshop → New remote**. By hand: another device in ESPHome with the same
`esphomeremote.yaml`, but change `device_name`, `friendly_name` and `ha_name` at the top (e.g. `esphomeremote-2`,
`ESPHomeRemote 2`, `esphomeremote_2`). Then add the new name under *ESPHomeRemote →* **Configure**, separated by a comma.

**Pages show "nicht verfügbar" (unavailable).**
Some built-in pages (home screen player, doorbell, sleep timer) need entities. Choose them in the configurator
under *Verknüpfungen* (links) – no firmware change needed.

**Battery level (and other remote sensors) show "unavailable".**
With the dock, the remote's Wi-Fi is usually off, so the ESPHome entities of the remote (`sensor.<remote>_battery_level`,
on older or German installations `sensor.<remote>_akkustand` …) are unavailable – that is expected. The remote sends its values through the dock instead, and the integration
creates its own entities for them automatically (nothing to set up):
`sensor.esphomeremote_<remote>_akkustand`, `…_akkuspannung`, `binary_sensor.esphomeremote_<remote>_ladekabel`
Use these in dashboards and automations; battery level and voltage also have long-term
statistics and always show the latest reported value, whether it came through the dock or directly (Wi-Fi/Bluetooth)
– one battery level per remote for everything (name without "(über Dock)", attribute `quelle`: `dock` or `direkt`). They update when a value changes, otherwise every 10 minutes, and keep the last value while the remote
sleeps. If your `recorder:` only records listed entities (`include:`), add them:
```yaml
recorder:
  include:
    entity_globs:
      - "*.esphomeremote_*"
```

**Camera on the TV** (optional):
in the configurator under **Funktionen → Kamera auf dem Fernseher** (camera on the TV) – shown by the streamer app as
an overlay, on one or several TVs, each with its own camera list, size and corner. From automations:
`esphomeremote.camera_tv` with `camera:` (`camera.xyz`, `last`, `next`, `previous`, `off`) and optionally `size:`,
`position:` and `seconds:` for that one call. That is also where you set up the TV input (for popups like "only if
TV input is not HDMI 3") and restarts via ADB.

**Notice on the TV** (Streamer app 1.23 or newer): `esphomeremote.tv_notice` slides a small banner in at the top of
the TV and out again after `seconds:` (default 6). `title:` is the bold first line, `message:` up to three lines below,
optional `icon:` (`mdi:…`), `color:` of the icon circle, `image:` (a URL or `camera.xyz` for its current snapshot) and
`position:` (`top-right`, `top`, `top-left`). `tv:` picks the TV by its name from the configurator – empty = the first,
`target` = the selected camera target, `all` = every TV with the app.

```yaml
action: esphomeremote.tv_notice
data:
  tv: all
  title: Washing machine done
  message: Time to hang up the laundry
  icon: mdi:washing-machine
```

**Open the TV menu from a remote key:** assign the action `esphomeremote.streamer_menu` with `streamer: <name>`
(optional `command: toggle/open/close`, `page:`, `size:`, `position:`).

<details>
<summary><b>Own fixed API key instead of the OTA password</b> (advanced)</summary>

The firmware protects updates with `ota_pw`, because Home Assistant
hands out the API key only when the device is added. If you set a fixed key yourself, ESPHome warns that the password
"wastes flash and RAM". Then add this to your device YAML (keep the `ota_pw` secret – `esphomeremote.yaml` still references it, the value is just no longer used):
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

## More pictures

<p align="center">
  <a href="https://raw.githubusercontent.com/Aggro600/ESPHomeRemote/master/docs/bilder/fotos/remote-startseite.jpg"><img src="https://raw.githubusercontent.com/Aggro600/ESPHomeRemote/master/docs/bilder/fotos/remote-startseite.jpg" alt="Home screen" title="Home screen" width="100"></a>
  <a href="https://raw.githubusercontent.com/Aggro600/ESPHomeRemote/master/docs/bilder/fotos/remote-menue.jpg"><img src="https://raw.githubusercontent.com/Aggro600/ESPHomeRemote/master/docs/bilder/fotos/remote-menue.jpg" alt="Menu" title="Menu" width="100"></a>
  <a href="https://raw.githubusercontent.com/Aggro600/ESPHomeRemote/master/docs/bilder/fotos/remote-licht.jpg"><img src="https://raw.githubusercontent.com/Aggro600/ESPHomeRemote/master/docs/bilder/fotos/remote-licht.jpg" alt="Light control" title="Light control" width="100"></a>
  <a href="https://raw.githubusercontent.com/Aggro600/ESPHomeRemote/master/docs/bilder/fotos/remote-apps.jpg"><img src="https://raw.githubusercontent.com/Aggro600/ESPHomeRemote/master/docs/bilder/fotos/remote-apps.jpg" alt="Apps" title="Apps" width="100"></a>
  <a href="https://raw.githubusercontent.com/Aggro600/ESPHomeRemote/master/docs/bilder/fotos/remote-musik-player.jpg"><img src="https://raw.githubusercontent.com/Aggro600/ESPHomeRemote/master/docs/bilder/fotos/remote-musik-player.jpg" alt="Music player" title="Music player" width="100"></a>
  <a href="https://raw.githubusercontent.com/Aggro600/ESPHomeRemote/master/docs/bilder/fotos/remote-kamera.jpg"><img src="https://raw.githubusercontent.com/Aggro600/ESPHomeRemote/master/docs/bilder/fotos/remote-kamera.jpg" alt="Camera" title="Camera" width="100"></a>
  <a href="https://raw.githubusercontent.com/Aggro600/ESPHomeRemote/master/docs/bilder/fotos/remote-live-bild.jpg"><img src="https://raw.githubusercontent.com/Aggro600/ESPHomeRemote/master/docs/bilder/fotos/remote-live-bild.jpg" alt="Live camera view" title="Live camera view" width="100"></a>
  <br>
  <a href="https://raw.githubusercontent.com/Aggro600/ESPHomeRemote/master/docs/bilder/fotos/remote-bildmodus.jpg"><img src="https://raw.githubusercontent.com/Aggro600/ESPHomeRemote/master/docs/bilder/fotos/remote-bildmodus.jpg" alt="Picture mode" title="Picture mode" width="100"></a>
  <a href="https://raw.githubusercontent.com/Aggro600/ESPHomeRemote/master/docs/bilder/fotos/remote-tv-eingang.jpg"><img src="https://raw.githubusercontent.com/Aggro600/ESPHomeRemote/master/docs/bilder/fotos/remote-tv-eingang.jpg" alt="TV input" title="TV input" width="100"></a>
  <a href="https://raw.githubusercontent.com/Aggro600/ESPHomeRemote/master/docs/bilder/fotos/remote-ziffern.jpg"><img src="https://raw.githubusercontent.com/Aggro600/ESPHomeRemote/master/docs/bilder/fotos/remote-ziffern.jpg" alt="Number pad" title="Number pad" width="100"></a>
  <a href="https://raw.githubusercontent.com/Aggro600/ESPHomeRemote/master/docs/bilder/fotos/remote-tastatur.jpg"><img src="https://raw.githubusercontent.com/Aggro600/ESPHomeRemote/master/docs/bilder/fotos/remote-tastatur.jpg" alt="Keyboard" title="Keyboard" width="100"></a>
  <a href="https://raw.githubusercontent.com/Aggro600/ESPHomeRemote/master/docs/bilder/fotos/remote-touchpad.jpg"><img src="https://raw.githubusercontent.com/Aggro600/ESPHomeRemote/master/docs/bilder/fotos/remote-touchpad.jpg" alt="Touchpad" title="Touchpad" width="100"></a>
  <a href="https://raw.githubusercontent.com/Aggro600/ESPHomeRemote/master/docs/bilder/fotos/remote-musik.jpg"><img src="https://raw.githubusercontent.com/Aggro600/ESPHomeRemote/master/docs/bilder/fotos/remote-musik.jpg" alt="Music" title="Music" width="100"></a>
  <a href="https://raw.githubusercontent.com/Aggro600/ESPHomeRemote/master/docs/bilder/fotos/remote-display-aus.jpg"><img src="https://raw.githubusercontent.com/Aggro600/ESPHomeRemote/master/docs/bilder/fotos/remote-display-aus.jpg" alt="Display off" title="Display off" width="100"></a>
  <br><sub>Photos of the real remote – click to enlarge.</sub>
</p>

### Opening apps, made easy

<p align="center"><img src="https://raw.githubusercontent.com/Aggro600/ESPHomeRemote/master/docs/bilder/konfig-app.png" alt="App assistant" width="100%"></p>

Want a key that opens Netflix? Open the app on your TV once – the assistant **recognises it**, suggests the
name and creates the command. Test it with one click. Works right where you need it: in the key editor and in
every menu or popup.

### Always know how it connects

<table>
<tr>
<td width="34%" align="center"><img src="https://raw.githubusercontent.com/Aggro600/ESPHomeRemote/master/docs/bilder/geraet-schnell.png" alt="Quick settings with radio path" width="300"></td>
<td width="66%"><img src="https://raw.githubusercontent.com/Aggro600/ESPHomeRemote/master/docs/bilder/konfig-remote.png" alt="Remote overview"></td>
</tr>
<tr>
<td valign="top"><b>Quick settings</b> show the live radio path: remote → dock → device, each link blue when
it works, red when it doesn't. Separate switches for dock mode, Bluetooth and Wi-Fi.</td>
<td valign="top"><b>Per-remote overview</b> – connection, battery, firmware and shortcuts to every page.</td>
</tr>
</table>

### The docking station

<table>
<tr>
<td width="50%"><img src="https://raw.githubusercontent.com/Aggro600/ESPHomeRemote/master/docs/bilder/konfig-dock.png" alt="Dock overview"></td>
<td width="50%"><img src="https://raw.githubusercontent.com/Aggro600/ESPHomeRemote/master/docs/bilder/konfig-licht.png" alt="Dock LED following the room light"></td>
</tr>
<tr>
<td valign="top"><b>The hub</b> (ESP32-C3) – keeps up to four Bluetooth devices connected, is an <b>IR blaster</b>
and <b>433 MHz</b> transmitter for Home Assistant, and relays everything for the remote by radio.</td>
<td valign="top"><b>Lights that follow the room</b> – display, key backlight and dock LED adjust to a light
sensor. Drag the curve; it learns while you adjust.</td>
</tr>
</table>

### More highlights

<table>
<tr>
<td width="50%"><img src="https://raw.githubusercontent.com/Aggro600/ESPHomeRemote/master/docs/bilder/konfig-menue.png" alt="Menu editor"></td>
<td width="50%"><img src="https://raw.githubusercontent.com/Aggro600/ESPHomeRemote/master/docs/bilder/konfig-tabelle.png" alt="Table of all keys"></td>
</tr>
<tr>
<td valign="top"><b>Menu editor</b> – pages, sub-pages and popups that open by themselves (doorbell, sleep
timer, picture mode …). Send a page to your other remotes with one click.</td>
<td valign="top"><b>Table view</b> – all activities and follow-up modes side by side.</td>
</tr>
<tr>
<td><img src="https://raw.githubusercontent.com/Aggro600/ESPHomeRemote/master/docs/bilder/konfig-gesten.png" alt="Gestures"></td>
<td><img src="https://raw.githubusercontent.com/Aggro600/ESPHomeRemote/master/docs/bilder/konfig-suche.png" alt="Search"></td>
</tr>
<tr>
<td valign="top"><b>Gestures</b> – built-in and your own, recognised however you hold the remote.</td>
<td valign="top"><b>Search (Ctrl+K)</b> – finds every key, setting and menu page.</td>
</tr>
<tr>
<td align="center"><img src="https://raw.githubusercontent.com/Aggro600/ESPHomeRemote/master/docs/bilder/handy-uebersicht.png" alt="On the phone" width="45%"> <img src="https://raw.githubusercontent.com/Aggro600/ESPHomeRemote/master/docs/bilder/handy-tasten.png" alt="Keys on the phone" width="45%"></td>
<td><img src="https://raw.githubusercontent.com/Aggro600/ESPHomeRemote/master/docs/bilder/kreisgeste.png" alt="Custom gesture: circle"></td>
</tr>
<tr>
<td valign="top"><b>On your phone</b> – the full configurator, made for small screens.</td>
<td valign="top"><b>Teach a gesture</b> – perform it three times, done.</td>
</tr>
</table>

---

## For developers

Questions, ideas and photos of your setup: [Discussions](https://github.com/Aggro600/ESPHomeRemote/discussions). How the project is put together, how to run it without hardware and what a pull request should look like: [CONTRIBUTING.md](https://github.com/Aggro600/ESPHomeRemote/blob/master/CONTRIBUTING.md). Bug reports: please attach the diagnostics file (Settings → Devices & services → ESPHomeRemote → ⋮ → Download diagnostics) – it contains versions and firmware state, with names and addresses removed.

- `esphomeremote-firmware.yaml` is generated from the developer version (`tools/publish.py` in the
  developer setup) – please make changes there, not here. It is the same firmware the developer's remotes run:
  the dock layer (dock mode, voice and pictures via the dock) on top of `esphomeremote-core.yaml`, plus the
  developer tools in `esphomeremote-dev-tools.yaml`.
- Custom components in `components/`: display (`ili9341_i80`), keypad (`tca8418`), battery gauge
  (`max17048`), motion sensor (`lis3dh`), Bluetooth HID (`espidf_ble_keyboard`, `atv_voice`),
  configurator (`key_config`, `menu`), SD card, touch (`ft63x6`).
- `custom_components/esphomeremote`: integration with panel (`frontend/configurator.js`), delivers the
  assignment to the remote over HTTP.
- Code comments and the developer notes in `docs/development/` are in German.

**Developer version (1:1 as in use)** – in addition to the simple version above, this repository contains
everything the remotes are actually built with:
- `templates/remote.yaml` (firmware) and `templates/remote-halink.yaml` (Bluetooth layer "Bluetooth only",
  HA via BLE/dock – this file is flashed), `templates/dock-base.yaml` (docking station = `dock-core.yaml` + `dock-board.yaml`),
  `remote-dev-tests.yaml` (test tools, can be turned off).
- `tools/remotes.py` generates `remote-wz-<name>.yaml` and `remote-wz-<name>-halink.yaml` per remote
  (list in `tools/remotes.json`, IP secret `ip_remote_wz_<name>`). Build/flash: `tools/esphome_run.mjs`.
  For these remotes the integration runs a Bluetooth bridge at `127.0.0.1:<port>` (from 16053). It does not change
  ESPHome's config entries itself: if an entry points elsewhere, a repair issue names host and port; set them via
  ESPHome → Reconfigure, or with "Point ESPHome entries to the bridge" in the configurator (Firmware, asks first).
- `components/ha_tunnel`, `components/network` (Bluetooth layer), `components/dock_direct`, `dock_hid`,
  `bluetooth_connection` (dock), `custom_components/esphomeremote/ble_link.py` (HA counterpart of the
  Bluetooth layer), `home-assistant/packages/` (YAML alternative to the integration), `docs/development/` (architecture, radio
  concept, measurements).

## License

MIT, see [LICENSE](https://github.com/Aggro600/ESPHomeRemote/blob/master/LICENSE). Third-party assets: [THIRD-PARTY.md](https://github.com/Aggro600/ESPHomeRemote/blob/master/THIRD-PARTY.md).
