// OpenRemote Rev6 - 3D-Showcase. Einstieg: Szene, Modelle, Display, Andocken, Bedienung.
import * as THREE from "three";
import { szeneBauen } from "./scene.js";
import { t, SPRACHE, spracheWaehlen, seiteUebersetzen, EN_LISTE } from "./i18n.js";
import { modelleLaden, explosionSetzen, TEILE, STANDARD, FILAMENT, filamentHex, farbeSetzen, fuzzySetzen, peiSetzen, irLedSetzen, IR_LED, IR_LED_STANDARD, freigabeLaden } from "./models.js";
import { Display, schriftenLaden } from "./display.js";
import { Docking } from "./docking.js";
import { Kamera } from "./camera.js";
import { Hotspots } from "./hotspots.js";
import { Tour } from "./tour.js";

const BASIS = import.meta.env.BASE_URL;
const $ = (id) => document.getElementById(id);

function fehler(text) {
  $("laden").classList.add("weg");
  $("fehlerText").innerHTML = text;
  $("fehler").hidden = false;
}

function webglDa() {
  try { const c = document.createElement("canvas"); return !!(c.getContext("webgl2") || c.getContext("webgl")); } catch { return false; }
}

async function start() {
  seiteUebersetzen();
  document.querySelectorAll(".sprachen [data-sprache]").forEach((b) => { b.onclick = () => { if (b.dataset.sprache !== SPRACHE) spracheWaehlen(b.dataset.sprache); }; });
  if (!webglDa()) return fehler(t("Dieser Browser kann kein WebGL. Bitte einen aktuellen Browser verwenden oder die Hardwarebeschleunigung einschalten."));
  const { renderer, scene, camera, controls } = szeneBauen($("buehne"));

  if (!(await schriftenLaden(BASIS))) console.warn("Display-Schriften fehlen (fonts/Audiowide-Regular.ttf, fonts/mdi-subset.ttf) - Ersatzschrift");
  const display = new Display();

  let modelle;
  try {
    const anteile = {};
    modelle = await modelleLaden(BASIS, display, (name, a) => {
      anteile[name] = a;
      $("ladenBalken").style.width = `${Math.round(((anteile.remote || 0) + (anteile.dock || 0)) * 50)}%`;
    });
  } catch (e) {
    console.error(e);
    return fehler(`${t("Die 3D-Modelle fehlen:")} <code>${e.datei || "models/*.glb"}</code>.\n` +
      t("Sie werden mit „npm run models“ aus den Originaldateien von OpenRemote-Hardware erzeugt ") +
      "(CAD/BuyDisplay LCD/STL, CAD/Dock/STL, CAD/PCB Imports/OpenRemote Rev6 PCB.step, PCB/Dock Rev6/Dock Rev6 PCB Assembly.step).");
  }
  const { remote, dock, teile, flaeche } = modelle;
  scene.add(dock, remote);

  const docking = new Docking({ remote, dock, teile, display, szene: scene });
  const kamera = new Kamera(camera, controls, () => szeneMitte());
  const hotspots = new Hotspots($("hotspots"), camera, teile, (h) => karteZeigen(h));
  let explosion = 0, explosionZiel = 0;

  function szeneMitte() {
    const b = new THREE.Box3().setFromObject(dock).union(new THREE.Box3().setFromObject(remote));
    return b.getCenter(new THREE.Vector3());
  }

  // ---------------------------------------------------------------- Bedienung
  const dockKnopf = $("dockKnopf");
  const andocken = (an) => { an ? docking.andocken() : docking.abdocken(); };
  dockKnopf.onclick = () => { tour.stopp(); docking.umschalten(); };
  $("irKnopf").onclick = () => docking.irSenden();
  document.querySelectorAll("[data-preset]").forEach((b) => (b.onclick = () => { tour.stopp(); kamera.preset(b.dataset.preset); presetMarkieren(b.dataset.preset); }));
  const presetMarkieren = (p) => document.querySelectorAll("[data-preset]").forEach((b) => b.classList.toggle("aktiv", b.dataset.preset === p));
  controls.addEventListener("start", () => { presetMarkieren(null); tour.stopp(); });

  const explosionRegler = $("explosion");
  explosionRegler.oninput = () => { explosionZiel = explosionRegler.value / 100; $("zerlegen").setAttribute("aria-pressed", String(explosionZiel > 0.5)); };
  const zerlegen = (an) => {
    explosionZiel = an ? 1 : 0;
    $("zerlegen").setAttribute("aria-pressed", String(an));
  };
  $("zerlegen").onclick = () => zerlegen(explosionZiel < 0.5);

  const schalter = (id, fn) => { const b = $(id); b.onclick = () => { const an = b.getAttribute("aria-pressed") !== "true"; b.setAttribute("aria-pressed", String(an)); fn(an); }; };
  schalter("drehen", (an) => (controls.autoRotate = an));
  schalter("punkte", (an) => $("hotspots").classList.toggle("aus", !an));

  // Farben je Teil (2026-12-11): nur Bambu-Lab-Filamente (PLA/PETG) - erst Material, dann Linie (Basic, Matte, Silk+ ...),
  // dann eine Farbe, die es in dieser Linie im Shop gibt. Fuzzy Skin fuer Rueckseite, Frontcover und Dock. Gemerkt im Browser.
  const SPEICHER = "showcase_filamente";
  const farbStand = (() => { try { return JSON.parse(localStorage.getItem(SPEICHER) || "{}"); } catch { return {}; } })();
  const merken = () => { try { localStorage.setItem(SPEICHER, JSON.stringify(farbStand)); } catch { /* egal */ } };
  const tafel = $("farbTafel");
  const tx = t;   // in der Tafel heisst das Teil t
  const esc = (x) => String(x).replace(/[&<>"]/g, (c) => ({ "&": "&amp;", "<": "&lt;", ">": "&gt;", '"': "&quot;" })[c]);
  const LINIEN = await freigabeLaden(BASIS);   // nur freigegebene Spulen (Admin-Seite)
  const FREI = new Set(LINIEN.flatMap((l) => l.farben.map((f) => f[0])));
  const MATERIALIEN = [...new Set(LINIEN.map((l) => l.material))];
  const linieVon = (id) => LINIEN.find((l) => l.id === id) || LINIEN[0];
  const kurz = (l) => { const n = l.name.replace(/^(PLA|PETG)\s*/, ""); return n === "Basic" ? tx("Normal") : n === "Matte" ? tx("Matt") : n; };
  const spule = (code) => { const f = FILAMENT[code]; return f ? `${f.linie.name} ${f.name}` : ""; };
  const ansicht = {};   // je Teil: gerade gezeigte Linie (auch wenn "4 Farben" oder "Wie ..." gewaehlt ist)
  tafel.innerHTML = Object.entries(TEILE).map(([k, t]) => `<div class="farbteil" data-teil="${k}">
      <div class="farbkopf"><span>${tx(t.name)}</span>
        ${t.fuzzy ? `<button class="pille klein" data-fuzzy="${k}" aria-pressed="false" title="${tx("Strukturierte Oberfläche wie mit der Slicer-Option Fuzzy Skin (nur Außenwände)")}">${tx("Fuzzy Skin")}</button>` : ""}
        ${t.pei ? `<button class="pille klein" data-pei="${k}" aria-pressed="false" title="${tx("Sichtseite mit der Struktur der strukturierten PEI-Druckplatte (mit der Sichtseite nach unten gedruckt)")}">${tx("PEI-Struktur")}</button>` : ""}
        ${t.original ? `<button class="pille klein" data-teil="${k}" data-wert="original" aria-pressed="false" title="${tx("Wie gedruckt: Rot, Grün, Gelb, Blau")}">${tx("4 Farben")}</button>` : ""}
        ${t.wie ? `<button class="pille klein" data-teil="${k}" data-wert="${t.wie}" aria-pressed="false" title="${tx("Gleiche Farbe wie")} ${tx(TEILE[t.wie].name)}">${tx("Wie")} ${tx(TEILE[t.wie].name)}</button>` : ""}</div>
      <div class="filawahl">
        <div class="segment" role="group" aria-label="${tx("Material")}">${MATERIALIEN.map((m) => `<button data-material="${m}" data-fteil="${k}" aria-pressed="false">${m}</button>`).join("")}</div>
        <div class="segment" role="group" data-linien="${k}" aria-label="${tx("Oberfläche")}"></div>
      </div>
      <div class="farben" data-farben="${k}"></div>
      <div class="filaname" data-filaname="${k}"></div>
    </div>`).join("") +
    // IR-LEDs (2026-12-27): kein Filament, nur klar oder schwarz
    `<div class="farbteil" data-teil="ir_led"><div class="farbkopf"><span>${tx("IR-LEDs")}</span>
      <div class="segment" role="group" aria-label="${tx("IR-LEDs")}">${Object.entries(IR_LED).map(([a, v]) => `<button data-irled="${a}" aria-pressed="false">${tx(v.name)}</button>`).join("")}</div></div></div>`;
  const wertVon = (k) => farbStand[k]?.farbe || STANDARD[k]?.farbe || TEILE[k].farbe;
  // Auswahl eines Teils zeichnen: Material-Knoepfe, Linien der Auswahlliste, Farbpunkte der Linie
  const zeichnen = (k) => {
    const l = linieVon(ansicht[k]), wert = wertVon(k);
    const box = tafel.querySelector(`.farbteil[data-teil="${k}"]`);
    box.querySelectorAll("[data-material]").forEach((b) => b.setAttribute("aria-pressed", String(b.dataset.material === l.material)));
    box.querySelector("[data-linien]").innerHTML = LINIEN.filter((x) => x.material === l.material).map((x) =>
      `<button data-linie="${x.id}" data-fteil="${k}" aria-pressed="${x.id === l.id}" title="${esc(x.name)}">${esc(kurz(x))}</button>`).join("");
    box.querySelector("[data-farben]").innerHTML = l.farben.map(([code, name]) =>
      `<button class="farbe ${l.oberflaeche}" data-teil="${k}" data-wert="${code}" aria-pressed="${code === wert}" aria-label="${esc(name)}" title="${esc(name)} (${code})" style="--f:${filamentHex(code)}"></button>`).join("");
    box.querySelectorAll(".farbkopf [data-wert]").forEach((b) => b.setAttribute("aria-pressed", String(b.dataset.wert === wert)));
    const f = FILAMENT[wert];
    box.querySelector("[data-filaname]").textContent = f ? `${f.linie.name} · ${f.name} (${f.code})`
      : wert === "original" ? `${tx("4 Farben")}: ${Object.values(TEILE[k].original).map((c) => FILAMENT[c]?.name).join(", ")} (${FILAMENT[Object.values(TEILE[k].original)[0]]?.linie.name})`
      : TEILE[k].wie && wert === TEILE[k].wie ? `${tx("Wie")} ${tx(TEILE[TEILE[k].wie].name)}` : "";
  };
  const farbe = (k, wert) => {
    farbeSetzen(teile, k, wert);
    (farbStand[k] ||= {}).farbe = wert;
    if (FILAMENT[wert]) ansicht[k] = FILAMENT[wert].linie.id;
    ansicht[k] ||= (FILAMENT[TEILE[k].farbe] || FILAMENT[STANDARD[k]?.farbe] || { linie: LINIEN[0] }).linie.id;
    zeichnen(k);
    // Teile, die "wie" dieses Teil eingefaerbt sind (Mikrofon-Symbol wie die Symbole), folgen
    for (const [k2, t2] of Object.entries(TEILE)) if (t2.wie === k && wertVon(k2) === k) farbeSetzen(teile, k2, k);
  };
  const fuzzy = (k, an) => {
    fuzzySetzen(teile, k, an);
    (farbStand[k] ||= {}).fuzzy = an;
    tafel.querySelector(`[data-fuzzy="${k}"]`)?.setAttribute("aria-pressed", String(an));
  };
  const irLed = (art) => {
    if (!IR_LED[art]) art = IR_LED_STANDARD;
    irLedSetzen(teile, art);
    farbStand.ir_led = art;
    tafel.querySelectorAll("[data-irled]").forEach((b) => b.setAttribute("aria-pressed", String(b.dataset.irled === art)));
  };
  const peiS = (k, an) => {
    peiSetzen(teile, k, an);
    (farbStand[k] ||= {}).pei = an;
    tafel.querySelector(`[data-pei="${k}"]`)?.setAttribute("aria-pressed", String(an));
  };
  tafel.addEventListener("click", (e) => {
    const b = e.target.closest("button");
    if (!b) return;
    if (b.dataset.wert) { farbe(b.dataset.teil, b.dataset.wert); merken(); }
    else if (b.dataset.fuzzy) { fuzzy(b.dataset.fuzzy, b.getAttribute("aria-pressed") !== "true"); merken(); }
    else if (b.dataset.irled) { irLed(b.dataset.irled); merken(); }
    else if (b.dataset.pei) { peiS(b.dataset.pei, b.getAttribute("aria-pressed") !== "true"); merken(); }
    else if (b.dataset.linie) { ansicht[b.dataset.fteil] = b.dataset.linie; zeichnen(b.dataset.fteil); }
    else if (b.dataset.material) {   // anderes Material: dessen erste Linie zeigen (die Farbe bleibt, bis eine neue gewaehlt ist)
      const k = b.dataset.fteil;
      if (linieVon(ansicht[k]).material !== b.dataset.material) { ansicht[k] = LINIEN.find((l) => l.material === b.dataset.material).id; zeichnen(k); }
    }
  });
  // Gemerkte Auswahl aus einer aelteren Fassung (Hex-Farben) gilt nicht mehr: dann die Standardeinstellung
  for (const k of Object.keys(farbStand)) {
    const w = farbStand[k]?.farbe;
    if (k === "ir_led") continue;
    if (!TEILE[k] || (w && !FREI.has(w) && w !== "original" && w !== TEILE[k].wie)) delete farbStand[k];
  }
  // Erster Besuch (nichts gemerkt): die Standardeinstellung; "wie"-Teile zuletzt, damit sie die richtige Farbe uebernehmen
  const reihe = Object.keys(TEILE).sort((a, b) => (TEILE[a].wie ? 1 : 0) - (TEILE[b].wie ? 1 : 0));
  for (const k of reihe) {
    farbe(k, wertVon(k));
    if (TEILE[k].fuzzy) fuzzy(k, farbStand[k]?.fuzzy ?? !!STANDARD[k]?.fuzzy);
    if (TEILE[k].pei) peiS(k, farbStand[k]?.pei ?? !!STANDARD[k]?.pei);
  }
  irLed(farbStand.ir_led);

  // Bestellliste (2026-12-08, Nutzer: "wie eine kleine Bestell- oder Auftragsliste" zum Kopieren); seit 2026-12-11 mit
  // Bambu-Spulen (Linie, Farbname, Farbcode) und einer Zusammenfassung, welche Spulen gebraucht werden
  const tt = t;   // in eintraege() heisst das Teil t
  const GRUPPEN = [[t("Fernbedienung"), ["rueckseite", "front", "tasten", "symbole", "mikro_symbol", "farbtasten", "aus", "aus_symbol"]], [t("Dockingstation"), ["dock"]]];
  const eintraege = () => GRUPPEN.map(([g, ks]) => [g, ks.filter((k) => TEILE[k]).map((k) => {
    const t = TEILE[k], f = wertVon(k);
    let text, codes;
    if (f === "original" && t.original) {
      codes = Object.values(t.original);
      text = tt("4 Farben") + " (" + codes.map(spule).join(", ") + ")";   // wie der Knopf "4 Farben"
    } else if (t.wie && f === t.wie) {
      codes = [wertVon(t.wie)];
      text = `${tt("Wie")} ${tt(TEILE[t.wie].name)} (${spule(codes[0])})`;
    } else { codes = [f]; text = spule(f); }
    const code = codes.length === 1 && !(t.wie && f === t.wie) ? codes[0] : "";
    return { name: tt(t.name), text, code, codes, fuzzy: !!(t.fuzzy && farbStand[k]?.fuzzy), pei: !!(t.pei && farbStand[k]?.pei) };
  })]).map(([g, es], i) => [g, i === 0 ? [...es, { name: tt("IR-LEDs"), text: tt(IR_LED[farbStand.ir_led || IR_LED_STANDARD].name), code: "", codes: [] }] : es]);
  const spulen = () => [...new Set(eintraege().flatMap(([, es]) => es.flatMap((e) => e.codes)))].filter((c) => FILAMENT[c]);
  const datum = () => new Date().toLocaleDateString(SPRACHE === "en" ? "en-US" : "de-DE", { day: "2-digit", month: "2-digit", year: "numeric" });
  const listeText = () => {
    const z = [`OpenRemote Rev6 + Dock – ${t("Farbauswahl")} (${datum()})`, ""];
    for (const [g, es] of eintraege()) {
      z.push(g);
      for (const e of es) z.push(`  • ${(e.name + ":").padEnd(20)} ${e.text}${e.code ? ` (${e.code})` : ""}${e.fuzzy ? ", " + t("Fuzzy Skin") : ""}${e.pei ? ", " + t("PEI-Struktur") : ""}`);
      z.push("");
    }
    z.push(t("Benötigte Spulen (Bambu Lab)"));
    for (const c of spulen()) z.push(`  – ${spule(c)} (${c})`);
    z.push("");
    z.push(`${t("Zusammengestellt im 3D-Showcase:")} ${location.origin}${location.pathname}`);
    return z.join("\n");
  };
  const liste = $("liste"), kopieren = $("listeKopieren");
  const punkt = (c) => `<i class="liste-punkt" style="--f:${esc(filamentHex(c) || "#000")}"></i>`;
  const listeZeigen = () => {
    $("listeDatum").textContent = `${t("Farbauswahl vom")} ${datum()}`;
    $("listeInhalt").innerHTML = eintraege().map(([g, es]) => `<div class="liste-gruppe">${esc(g)}</div>` + es.map((e) =>
      `<div class="liste-zeile"><span>${esc(e.name)}</span><span class="liste-wert"><span>${esc(e.text)}${e.fuzzy ? `<span class="liste-fuzzy">${t("Fuzzy Skin")}</span>` : ""}${e.pei ? `<span class="liste-fuzzy">${t("PEI-Struktur")}</span>` : ""}` +
      `${e.code ? `<small>${esc(e.code)}</small>` : ""}</span><span class="liste-punkte">${e.codes.map(punkt).join("")}</span></span></div>`).join("")).join("") +
      `<div class="liste-gruppe">${t("Benötigte Spulen (Bambu Lab)")}</div>` + spulen().map((c) =>
      `<div class="liste-zeile"><span>${esc(FILAMENT[c].linie.name)}</span><span class="liste-wert"><span>${esc(FILAMENT[c].name)}<small>${c}</small></span><span class="liste-punkte">${punkt(c)}</span></span></div>`).join("");
    const ta = $("listeText");
    ta.value = listeText();
    ta.rows = Math.min(18, ta.value.split("\n").length);
    kopieren.textContent = t("Als Text kopieren");
    if (!liste.open) liste.showModal();
  };
  $("listeKnopf").onclick = listeZeigen;
  // Standardeinstellung laden (2026-12-08): erst die Grundteile, dann die "wie"-Teile, damit sie die neue Farbe uebernehmen
  $("standardKnopf").onclick = () => {
    for (const k of reihe) {
      const st = STANDARD[k] || {};
      farbe(k, st.farbe || TEILE[k].farbe);
      if (TEILE[k].fuzzy) fuzzy(k, !!st.fuzzy);
      if (TEILE[k].pei) peiS(k, !!st.pei);
    }
    irLed(IR_LED_STANDARD);
    merken();
  };
  $("listeZu").onclick = $("listeSchliessen").onclick = () => liste.close();
  liste.addEventListener("click", (e) => { if (e.target === liste) liste.close(); });   // Klick neben die Karte
  $("listeText").addEventListener("focus", (e) => e.target.select());   // ein Klick markiert alles
  kopieren.onclick = async () => {
    const t = listeText();
    let ok = false;
    try { await navigator.clipboard.writeText(t); ok = true; } catch { /* aeltere Browser / ohne HTTPS */ }
    if (!ok) {
      const ta = Object.assign(document.createElement("textarea"), { value: t });
      ta.style.cssText = "position:fixed;opacity:0";
      liste.append(ta); ta.select();
      try { ok = document.execCommand("copy"); } catch { ok = false; }
      ta.remove();
    }
    kopieren.textContent = ok ? t("✓ Kopiert") : t("Kopieren ging nicht");
    setTimeout(() => { kopieren.textContent = t("Als Text kopieren"); }, 2200);
  };

  // Bestellliste einfuegen (2026-12-10, Nutzer: "Text einfuegen und du stellst genau diese Farbe ein"): liest die Zeilen
  // "• Teil: PLA Matte Charcoal (11101), Fuzzy Skin" der Liste oben - deutsch oder englisch. Massgeblich ist der
  // Bambu-Farbcode; aeltere Listen mit #RRGGBB werden erkannt, wenn der Wert genau einer Spule entspricht.
  const norm = (s) => String(s).toLowerCase().replace(/[^a-z0-9äöüß]+/g, "");
  const beide = (de) => [de, EN_LISTE[de] ?? de].map(norm);   // deutscher und englischer Text
  const listeLesen = (text) => {
    const erkannt = [], fremd = [], neu = {};
    for (const zeile of String(text).split(/\r?\n/)) {
      const m = zeile.match(/^\s*[•·*\-–]?\s*([^:]{2,40}):\s*(.+)$/);
      if (!m) continue;
      const name = norm(m[1]), wert = m[2].trim();
      if (beide("IR-LEDs").includes(name)) {   // klar / schwarz
        const art = Object.keys(IR_LED).find((a) => beide(IR_LED[a].name).some((x) => norm(wert).startsWith(x)));
        if (art) { neu.ir_led = art; erkannt.push("ir_led"); } else fremd.push(m[1].trim());
        continue;
      }
      const k = Object.keys(TEILE).find((x) => beide(TEILE[x].name).includes(name));
      if (!k) { if (/\b\d{5}\b|#[0-9a-f]{6}\b/i.test(wert)) fremd.push(m[1].trim()); continue; }
      const T = TEILE[k], w = norm(wert), e = { fuzzy: /fuzzy\s*skin/i.test(wert), pei: /\bpei\b/i.test(wert) };
      const codes = (wert.match(/\b\d{5}\b/g) || []).filter((c) => FREI.has(c));
      const hex = (wert.match(/#([0-9a-f]{6})\b/i) || [])[1];
      if (T.original && beide("4 Farben").some((x) => w.startsWith(x))) e.farbe = "original";
      else if (T.wie && beide("Wie").some((x) => beide(TEILE[T.wie].name).some((n) => w.startsWith(x + n)))) e.farbe = T.wie;
      else if (codes.length) e.farbe = codes[codes.length - 1];
      else if (hex) e.farbe = [...FREI].find((c) => FILAMENT[c].hex === "#" + hex.toLowerCase());
      if (!e.farbe) { fremd.push(m[1].trim()); continue; }
      neu[k] = e;
      erkannt.push(k);
    }
    return { neu, erkannt, fremd };
  };
  const einf = $("einfuegen"), meldung = $("einfuegenMeldung");
  const meld = (text, art) => { meldung.textContent = text; meldung.className = "einfuegen-meldung " + (art || ""); meldung.hidden = false; };
  $("einfuegenKnopf").onclick = async () => {
    meldung.hidden = true;
    const ta = $("einfuegenText");
    try { const c = await navigator.clipboard.readText(); if (c && /[•:]/.test(c) && listeLesen(c).erkannt.length) ta.value = c; } catch { /* ohne Freigabe: selbst einfuegen */ }
    einf.showModal();
    ta.focus();
  };
  $("einfuegenUebernehmen").onclick = () => {
    const { neu, erkannt, fremd } = listeLesen($("einfuegenText").value);
    if (!erkannt.length) return meld(t("Keine Farben erkannt – bitte den ganzen Text der Bestellliste einfügen."), "warn");
    // erst die Grundteile, dann die "wie"-Teile (folgen der neuen Farbe)
    if (neu.ir_led) irLed(neu.ir_led);
    for (const k of erkannt.filter((x) => TEILE[x]).sort((a, b) => (TEILE[a].wie ? 1 : 0) - (TEILE[b].wie ? 1 : 0))) {
      farbe(k, neu[k].farbe);
      if (TEILE[k].fuzzy) fuzzy(k, neu[k].fuzzy);
      if (TEILE[k].pei) peiS(k, neu[k].pei);
    }
    merken();
    const n = erkannt.length, alle = Object.keys(TEILE).length + 1;
    meld(`✓ ${n} ${t("von")} ${alle} ${t("Teilen übernommen")}${fremd.length ? ` · ${t("nicht erkannt:")} ${fremd.join(", ")}` : ""}`, fremd.length || n < alle ? "warn" : "ok");
    if (!fremd.length) setTimeout(() => einf.close(), 900);
  };
  $("einfuegenZu").onclick = $("einfuegenAbbrechen").onclick = () => einf.close();
  einf.addEventListener("click", (e) => { if (e.target === einf) einf.close(); });

  function zuruecksetzen() {
    tour.stopp();
    andocken(false);
    zerlegen(false);
    controls.autoRotate = false;
    $("drehen").setAttribute("aria-pressed", "false");
    kamera.preset("start");
    presetMarkieren(null);
    karteSchliessen();
  }
  $("resetKnopf").onclick = zuruecksetzen;

  // Info-Karte der Hotspots
  function karteZeigen(h) {
    tour.stopp();
    $("karteTitel").textContent = h.titel;
    $("karteText").textContent = h.text;
    $("karte").hidden = false;
    kamera.fokus(h.weltPunkt(), h.weltNormale(), h.abstand);
    presetMarkieren(null);
  }
  function karteSchliessen() { $("karte").hidden = true; }
  $("karteZu").onclick = karteSchliessen;

  // Tipp aufs Display (ohne Ziehen)
  const ray = new THREE.Raycaster(), zeiger = new THREE.Vector2();
  let runter = null;
  renderer.domElement.addEventListener("pointerdown", (e) => (runter = [e.clientX, e.clientY]));
  renderer.domElement.addEventListener("pointerup", (e) => {
    if (!runter || Math.hypot(e.clientX - runter[0], e.clientY - runter[1]) > 5) return;
    const r = renderer.domElement.getBoundingClientRect();
    zeiger.set(((e.clientX - r.left) / r.width) * 2 - 1, -((e.clientY - r.top) / r.height) * 2 + 1);
    ray.setFromCamera(zeiger, camera);
    const treffer = ray.intersectObjects([remote, dock], true).find((t) => !t.object.material.transparent);   // Touch-Glas durchlassen
    if (treffer?.object === flaeche) docking.displayBeruehrt();
  });

  // Tastatur
  window.addEventListener("keydown", (e) => {
    if (document.querySelector("dialog[open]")) return;   // Farbliste offen: keine Kurztasten dahinter
    if (e.target.closest("input, textarea") || e.metaKey || e.ctrlKey || e.altKey) return;
    const k = e.key.toUpperCase();
    const ziel = document.querySelector(`[data-taste="${k}"]`);
    if (ziel) { ziel.click(); e.preventDefault(); }
    if (k === "ESCAPE") { karteSchliessen(); tour.stopp(); }
  });

  // Tafel auf schmalen Bildschirmen einklappen (startet eingeklappt: nur Andocken/IR sichtbar)
  const tafelZu = (zu) => { $("tafel").classList.toggle("zu", zu); $("griff").setAttribute("aria-expanded", String(!zu)); };
  $("griff").onclick = () => tafelZu(!$("tafel").classList.contains("zu"));
  if (matchMedia("(max-width: 760px)").matches) tafelZu(true);

  // Praesentation
  const tour = new Tour({
    kamera, docking, zerlegen, untertitel: $("untertitel"), knopf: $("tourKnopf"),
    vorStart: () => { karteSchliessen(); presetMarkieren(null); },
  });
  $("tourKnopf").onclick = () => tour.umschalten();

  // ---------------------------------------------------------------- Statusanzeige
  const status = $("status");
  let statusSig = "";
  function statusZeigen() {
    const z = display.zustand;
    const text = t(docking.unterwegs ? (docking.ziel ? "Wird eingesetzt …" : "Wird herausgenommen …")
      : docking.imDock ? (z.laedt ? "Im Dock · lädt" : "Im Dock · voll") : docking.kabel ? "Kontakt · lädt" : "Frei");
    const sig = `${text}|${Math.round(z.akku)}|${docking.ziel}`;
    if (sig === statusSig) return;
    statusSig = sig;
    $("statusText").textContent = text;
    $("akkuText").textContent = `${Math.round(z.akku)} %`;
    $("akkuBalken").style.width = `${z.akku}%`;
    status.classList.toggle("laedt", z.laedt);
    status.classList.toggle("dock", docking.imDock && !z.laedt);
    dockKnopf.textContent = t(docking.ziel ? "Abdocken" : "Andocken");
  }

  // ---------------------------------------------------------------- Bildschleife
  const uhr = new THREE.Clock();
  let mittel = 16, langsam = 0, ratio = renderer.getPixelRatio();
  kamera.preset("start", true);
  function bild() {
    const dt = Math.min(uhr.getDelta(), 0.05);
    docking.takt(dt);
    display.takt(dt);
    if (explosion !== explosionZiel) {
      const s = dt / 1.1;
      explosion = explosionZiel > explosion ? Math.min(explosionZiel, explosion + s) : Math.max(explosionZiel, explosion - s);
      const e = explosion < 0.5 ? 4 * explosion ** 3 : 1 - (-2 * explosion + 2) ** 3 / 2;
      explosionSetzen(teile, e);
      explosionRegler.value = Math.round(explosion * 100);
      $("explosionWert").textContent = `${Math.round(explosion * 100)} %`;
    }
    tour.takt(dt);
    kamera.takt(dt);
    controls.update(dt);
    renderer.render(scene, camera);
    hotspots.takt();
    statusZeigen();
    // Leistung: bei dauerhaft langsamen Bildern die Aufloesung senken
    mittel = mittel * 0.95 + dt * 1000 * 0.05;
    if (mittel > 24 && ratio > 1) { if (++langsam > 90) { ratio = Math.max(1, ratio - 0.25); renderer.setPixelRatio(ratio); langsam = 0; } }
    else langsam = 0;
  }
  renderer.setAnimationLoop(bild);
  window.__showcase = { docking, display, kamera, tour, zerlegen, hotspots, renderer, teile };   // fuer Tests

  $("laden").classList.add("weg");
  const q = new URLSearchParams(location.search);   // ?tour=1 startet direkt die Praesentation
  if (q.get("tour") === "1") tour.start();
}

start().catch((e) => { console.error(e); fehler(`Unerwarteter Fehler: ${e.message}`); });
