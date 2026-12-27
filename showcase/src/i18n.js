// Sprache des Showcase (2026-12-09): Deutsch oder Englisch, umschaltbar ueber die Flaggen im Kopf. Gemerkt im Browser,
// sonst ?lang=de|en, sonst die Browsersprache. Die Texte stehen deutsch im Code; t() liefert die englische Fassung.
const SCHLUESSEL = "showcase_sprache";

export const SPRACHE = (() => {
  const q = new URLSearchParams(location.search).get("lang");
  if (q === "de" || q === "en") return q;
  try { const s = localStorage.getItem(SCHLUESSEL); if (s === "de" || s === "en") return s; } catch { /* egal */ }
  return (navigator.language || "de").toLowerCase().startsWith("de") ? "de" : "en";
})();

export function spracheWaehlen(s) {
  try { localStorage.setItem(SCHLUESSEL, s); } catch { /* egal */ }
  const u = new URL(location.href);
  u.searchParams.delete("lang");
  location.href = u.toString();   // neu laden: Hotspots, Tour und Display bauen ihre Texte beim Start
}

const EN = {
  // Seite
  "OpenRemote Rev6 · 3D": "OpenRemote Rev6 · 3D",
  "Interaktiver 3D-Showcase der OpenRemote Rev6 mit Dockingstation – aus den Original-CAD-Daten, mit der echten ESPHomeRemote-Oberfläche auf dem Display.":
    "Interactive 3D showcase of the OpenRemote Rev6 with docking station – built from the original CAD data, with the real ESPHomeRemote interface on the display.",
  "3D-Ansicht": "3D view",
  "ESPHomeRemote · Dockingstation · 3D": "ESPHomeRemote · Docking station · 3D",
  "Steuerung": "Controls",
  "Steuerung ein-/ausklappen": "Show/hide controls",
  "Dockingstation": "Docking station",
  "Andocken": "Dock",
  "Abdocken": "Undock",
  "IR senden": "Send IR",
  "IR-Blitz zeigen": "Show the IR flash",
  "Frei": "Free",
  "Ansicht": "View",
  "Vorne": "Front",
  "Hinten": "Back",
  "Seite": "Side",
  "Oben": "Top",
  "Dock": "Dock",
  "Explosion": "Explode",
  "Explosionsansicht": "Exploded view",
  "Auto-Rotation": "Auto-rotate",
  "Hotspots": "Hotspots",
  "Zerlegen": "Take apart",
  "Präsentation": "Presentation",
  "▶ Starten": "▶ Start",
  "■ Stoppen": "■ Stop",
  "Zurücksetzen": "Reset",
  "Farben": "Colors",
  "Standard laden": "Load default",
  "Standardfarben laden": "Load the default colors",
  "Bestellen": "Order",
  "Farbauswahl als Bestellliste anzeigen und kopieren": "Show and copy the color choice as an order list",
  "Display antippen: im Dock erscheint die Fernbedienung, nach 20 s wieder das Smart Display – wie in der Firmware.":
    "Tap the display: in the dock the remote screen appears, after 20 s the smart display again – just like the firmware.",
  "Modelle:": "Models:",
  "(GPL-3.0) · Firmware:": "(GPL-3.0) · Firmware:",
  "Maus/Touch: drehen · zoomen · verschieben  |  Tasten: D E P R A H L 1–5": "Mouse/touch: rotate · zoom · pan  |  Keys: D E P R A H L 1–5",
  "Lade Modelle …": "Loading models …",
  "Das hat nicht geklappt": "Something went wrong",
  "Schließen": "Close",
  "Bestellliste": "Order list",
  "OpenRemote Rev6 + Dock": "OpenRemote Rev6 + Dock",
  "Als Text": "As text",
  "Farbliste als Text": "Color list as text",
  "Als Text kopieren": "Copy as text",
  "✓ Kopiert": "✓ Copied",
  "Kopieren ging nicht": "Copy failed",
  "Deutsch": "Deutsch",
  "English": "English",
  // Status
  "Wird eingesetzt …": "Docking …",
  "Wird herausgenommen …": "Undocking …",
  "Im Dock · lädt": "In the dock · charging",
  "Im Dock · voll": "In the dock · full",
  "Kontakt · lädt": "Contact · charging",
  // Fehler
  "Dieser Browser kann kein WebGL. Bitte einen aktuellen Browser verwenden oder die Hardwarebeschleunigung einschalten.":
    "This browser can't do WebGL. Please use a current browser or turn on hardware acceleration.",
  "Die 3D-Modelle fehlen:": "The 3D models are missing:",
  "Sie werden mit „npm run models“ aus den Originaldateien von OpenRemote-Hardware erzeugt ": "They are built with \"npm run models\" from the original OpenRemote-Hardware files ",
  // Farben
  "Rückseite": "Back shell",
  "Frontcover": "Front cover",
  "Tasten": "Keys",
  "Material": "Material",
  "Oberfläche": "Finish",
  "Matt": "Matte",
  "Normal": "Basic",
  "Benötigte Spulen (Bambu Lab)": "Spools needed (Bambu Lab)",
  "Bambu-Lab-Filamente: PLA und PETG, normal oder matt": "Bambu Lab filaments: PLA and PETG, basic or matte",
  "Symbole": "Symbols",
  "Mikrofon-Symbol": "Microphone symbol",
  "Farbtasten": "Color keys",
  "Ein/Aus-Taste": "Power key",
  "Ein/Aus-Symbol": "Power symbol",
  "Fernbedienung": "Remote",
  "Fuzzy Skin": "Fuzzy skin",
  "PEI-Struktur": "PEI texture",
  "IR-LEDs": "IR LEDs",
  "Klar": "Clear",
  "Sichtseite mit der Struktur der strukturierten PEI-Druckplatte (mit der Sichtseite nach unten gedruckt)": "Visible side with the grain of a textured PEI build plate (printed face down)",
  "Strukturierte Oberfläche wie mit der Slicer-Option Fuzzy Skin (nur Außenwände)": "Textured surface like the slicer option fuzzy skin (outer walls only)",
  "4 Farben": "4 colors",
  "Wie gedruckt: Rot, Grün, Gelb, Blau": "As printed: red, green, yellow, blue",
  "Wie": "Like",
  "Liste einfügen": "Paste list",
  "Kopierte Bestellliste einfügen und ihre Farben am Modell zeigen": "Paste a copied order list and show its colors on the model",
  "• Rückseite:  PLA Matte Charcoal (11101), Fuzzy Skin": "• Back shell:  PLA Matte Charcoal (11101), Fuzzy Skin",
  "Den Text einer Bestellliste hier einfügen – das Modell zeigt danach genau diese Farben.": "Paste the text of an order list here – the model then shows exactly these colors.",
  "Bestellliste als Text": "Order list as text",
  "Farben übernehmen": "Apply colors",
  "Keine Farben erkannt – bitte den ganzen Text der Bestellliste einfügen.": "No colors recognized – please paste the whole text of the order list.",
  "von": "of",
  "Teilen übernommen": "parts applied",
  "nicht erkannt:": "not recognized:",
  "Gleiche Farbe wie": "Same color as",
  "Farbauswahl vom": "Color choice of",
  "Farbauswahl": "Color choice",
  "Zusammengestellt im 3D-Showcase:": "Put together in the 3D showcase:",
  "Schwarz": "Black", "Anthrazit": "Anthracite", "Grau": "Gray", "Silber": "Silver", "Weiß": "White", "Rot": "Red", "Orange": "Orange",
  "Gelb": "Yellow", "Grün": "Green", "Petrol": "Teal", "Blau": "Blue", "Marine": "Navy", "Lila": "Purple", "Pink": "Pink", "Holz": "Wood", "Gold": "Gold",
  // Hotspots
  "Display": "Display",
  "2,8-Zoll-IPS (ER-TFT028A2-4), 240 × 320 Pixel, kapazitiver Touch. Hier läuft die echte Oberfläche der ESPHomeRemote-Firmware: Startseite mit Player und Aktivitäten, im Dock das Smart Display mit Uhr, Wetter, Raumklima, Terminen und Ladestand. Antippen probiert es aus.":
    "2.8-inch IPS (ER-TFT028A2-4), 240 × 320 pixels, capacitive touch. This is the real interface of the ESPHomeRemote firmware: home page with player and activities, in the dock the smart display with clock, weather, room climate, appointments and charge level. Tap to try it.",
  "Steuerkreuz, Lautstärke, Kanal, Navigation und vier Farbtasten – jede im Konfigurator frei belegbar, je Aktivität anders. Unter den Tasten sitzen LEDs als Tastenlicht; im Dock schaltet die Firmware es ab.":
    "D-pad, volume, channel, navigation and four color keys – each freely assignable in the configurator, different per activity. LEDs under the keys light them; in the dock the firmware turns them off.",
  "IR-Sender": "IR transmitter",
  "Seitlich strahlende IR-Diode an der Stirnseite. Daneben sprechen Bluetooth (HID), WLAN und optional das Dock mit 433 MHz. „IR senden“ macht den unsichtbaren Blitz sichtbar.":
    "Side-firing IR diode at the front end. Besides that it talks Bluetooth (HID), Wi-Fi and, through the dock, optionally 433 MHz. \"Send IR\" makes the invisible flash visible.",
  "USB-C": "USB-C",
  "Laden und Flashen per Kabel. Updates kommen sonst drahtlos über WLAN aus Home Assistant.":
    "Charging and flashing by cable. Otherwise updates come wirelessly over Wi-Fi from Home Assistant.",
  "Ladekontakte": "Charging contacts",
  "Rückschale „with Pogo Pins“: zwei feste, vergoldete Kontakte im Abstand von 10 mm. Im Dock treffen sie die Federstifte, deren Bohrungen 18,5° nach vorn geneigt sind – die Remote steht dadurch 17,6° zurückgelehnt.":
    "Back shell \"with Pogo Pins\": two fixed gold-plated contacts 10 mm apart. In the dock they meet the spring pins, whose holes are tilted 18.5° forward – so the remote leans back 17.6°.",
  "IR-Blaster im Dock": "IR blaster in the dock",
  "Vier 5-mm-IR-LEDs an den Seiten und ein CC1101 für 433 MHz. Das Dock (ESP32-C3) sendet selbst, auch wenn die Remote schläft oder in einem anderen Raum liegt.":
    "Four 5 mm IR LEDs on the sides and a CC1101 for 433 MHz. The dock (ESP32-C3) sends by itself, even when the remote is asleep or in another room.",
  "Status-LED": "Status LED",
  "Grün: mit Home Assistant verbunden. Kurz aus: das Dock sendet gerade.": "Green: connected to Home Assistant. Briefly off: the dock is sending.",
  "Dock-Taste": "Dock button",
  "Kurz, doppelt und lang drücken landen als Ereignis in Home Assistant; 10 s halten startet das Dock neu.":
    "Short, double and long presses arrive as events in Home Assistant; holding for 10 s restarts the dock.",
  // Tour
  "Aus den Original-CAD-Daten: Gehäuse, Abdeckplatte, Tasten, Platine mit Display": "From the original CAD data: housing, cover plate, keys, board with display",
  "Die echte Oberfläche": "The real interface",
  "Startseite der ESPHomeRemote-Firmware: Statusleiste, Player, Menü, Aktivitäten": "Home page of the ESPHomeRemote firmware: status bar, player, menu, activities",
  "Infrarot, Bluetooth, WLAN": "Infrared, Bluetooth, Wi-Fi",
  "IR-Diode an der Stirnseite – hier sichtbar gemacht": "IR diode at the front end – made visible here",
  "Nur Teile, die es in den Originaldateien gibt": "Only parts that exist in the original files",
  "Zwei Kontakte in der Rückschale, passend zu den Pogo-Pins im Dock": "Two contacts in the back shell, matching the pogo pins in the dock",
  "17,6° zurückgelehnt, entlang der Achse der Pogo-Bohrungen": "Leaning back 17.6°, along the axis of the pogo holes",
  "Smart Display": "Smart display",
  "Im Dock: Uhr, Wetter, Raumklima, Termine und Ladestand": "In the dock: clock, weather, room climate, appointments and charge level",
  "Dock als IR-Blaster": "Dock as IR blaster",
  "Vier IR-LEDs und 433 MHz – auch wenn die Remote schläft": "Four IR LEDs and 433 MHz – even when the remote is asleep",
  "Rundum": "All around",
  "Ziehen, zoomen, Hotspots antippen – oder einfach zusehen": "Drag, zoom, tap hotspots – or just watch",
  // Display (Beispieldaten wie auf der Remote)
  "Musik": "Music", "Kino": "Cinema", "Spiele": "Games", "Menü": "Menu",
  "Teils bewölkt": "Partly cloudy",
  "Keine Termine": "No appointments",
  "Lädt": "Charging", "Voll": "Full", "Akku": "Battery",
  "Heute": "Today", "Morgen": "Tomorrow", "ganztägig": "all day", "Training": "Training", "Müllabfuhr": "Trash pickup", "Werkstatt": "Workshop",
};

export const EN_LISTE = EN;   // Liste einfuegen: deutsche und englische Namen erkennen
export const t = (de) => (SPRACHE === "en" ? (EN[de] ?? de) : de);

// Englische Tage/Monate fuer das Display
export const TAGE_EN = ["Sun", "Mon", "Tue", "Wed", "Thu", "Fri", "Sat"];
export const MONATE_EN = ["Jan", "Feb", "Mar", "Apr", "May", "Jun", "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"];
export const KTAGE_EN = ["Mon", "Tue", "Wed", "Thu", "Fri", "Sat", "Sun"];

// Feste Texte der Seite (index.html): Textknoten und title/aria-label/placeholder, dazu Titel und Beschreibung
export function seiteUebersetzen() {
  document.documentElement.lang = SPRACHE;
  document.querySelectorAll(".sprachen [data-sprache]").forEach((b) => b.setAttribute("aria-pressed", String(b.dataset.sprache === SPRACHE)));
  if (SPRACHE === "de") return;
  const w = document.createTreeWalker(document.body, NodeFilter.SHOW_TEXT);
  for (let n = w.nextNode(); n; n = w.nextNode()) {
    const roh = n.nodeValue, k = roh.trim();
    if (k && EN[k]) n.nodeValue = roh.replace(k, EN[k]);
  }
  for (const el of document.querySelectorAll("[title], [aria-label], [placeholder]")) {
    for (const a of ["title", "aria-label", "placeholder"]) { const v = el.getAttribute(a); if (v && EN[v]) el.setAttribute(a, EN[v]); }
  }
  const d = document.querySelector('meta[name="description"]');
  if (d && EN[d.content]) d.content = EN[d.content];
}
