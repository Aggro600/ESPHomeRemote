// OpenRemote Rev6 - 3D-Showcase. Einstieg: Szene, Modelle, Display, Andocken, Bedienung.
import * as THREE from "three";
import { szeneBauen } from "./scene.js";
import { t, SPRACHE, spracheWaehlen, seiteUebersetzen, EN_LISTE } from "./i18n.js";
import { modelleLaden, explosionSetzen, TEILE, PALETTE, STANDARD, farbeSetzen, fuzzySetzen } from "./models.js";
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

  // Farben je Teil: Palette + freie Farbe, Fuzzy Skin fuer Rueckseite, Frontcover und Dock. Gemerkt im Browser.
  const farbStand = (() => { try { return JSON.parse(localStorage.getItem("showcase_farben") || "{}"); } catch { return {}; } })();
  const merken = () => { try { localStorage.setItem("showcase_farben", JSON.stringify(farbStand)); } catch { /* egal */ } };
  const tafel = $("farbTafel");
  const tx = t;   // in der Tafel heisst das Teil t
  tafel.innerHTML = Object.entries(TEILE).map(([k, t]) => `<div class="farbteil" data-teil="${k}">
      <div class="farbkopf"><span>${tx(t.name)}</span>
        ${t.fuzzy ? `<button class="pille klein" data-fuzzy="${k}" aria-pressed="false" title="${tx("Strukturierte Oberfläche wie mit der Slicer-Option Fuzzy Skin (nur Außenwände)")}">${tx("Fuzzy Skin")}</button>` : ""}
        ${t.original ? `<button class="pille klein" data-teil="${k}" data-hex="original" aria-pressed="false" title="${tx("Wie gedruckt: Rot, Grün, Gelb, Blau")}">${tx("4 Farben")}</button>` : ""}
        ${t.wie ? `<button class="pille klein" data-teil="${k}" data-hex="${t.wie}" aria-pressed="false" title="${tx("Gleiche Farbe wie")} ${tx(TEILE[t.wie].name)}">${tx("Wie")} ${tx(TEILE[t.wie].name)}</button>` : ""}
        <input class="hexfeld" data-hexfeld="${k}" maxlength="7" spellcheck="false" autocomplete="off" placeholder="#RRGGBB" aria-label="${tx("Farbcode")} ${tx(t.name)}" title="${tx("Farbcode aus der Bestellliste eingeben, z. B. 2B4791")}">
        <label class="frei" title="${tx("Eigene Farbe – gilt für alle")} ${t.teile.length > 1 ? t.teile.length + " " + tx("Tasten") : tx("Teile")}"><input type="color" data-frei="${k}" value="${t.farbe.startsWith("#") ? t.farbe : "#101114"}"></label></div>
      <div class="farben">${PALETTE.map(([n, h]) => `<button class="farbe" data-teil="${k}" data-hex="${h}" aria-label="${tx(n)}" title="${tx(n)}" style="--f:${h}"></button>`).join("")}</div>
    </div>`).join("");
  const farbe = (k, hex) => {
    farbeSetzen(teile, k, hex);
    (farbStand[k] ||= {}).farbe = hex;
    tafel.querySelectorAll(`[data-teil="${k}"][data-hex]`).forEach((b) => b.setAttribute("aria-pressed", String(b.dataset.hex.toLowerCase() === hex.toLowerCase())));
    const feld = tafel.querySelector(`[data-hexfeld="${k}"]`);
    if (feld && document.activeElement !== feld) { feld.value = hex.startsWith("#") ? hex.toUpperCase() : ""; feld.classList.remove("falsch"); }
    if (hex.startsWith("#")) {
      tafel.querySelector(`[data-frei="${k}"]`).value = hex;
      tafel.querySelector(`.farbteil[data-teil="${k}"] .frei`).style.setProperty("--f", hex);
    }
    // Teile, die "wie" dieses Teil eingefaerbt sind (Mikrofon-Symbol wie die Symbole), folgen
    for (const [k2, t2] of Object.entries(TEILE)) if (t2.wie === k && (farbStand[k2]?.farbe || t2.farbe) === k) farbeSetzen(teile, k2, k);
  };
  const fuzzy = (k, an) => {
    fuzzySetzen(teile, k, an);
    (farbStand[k] ||= {}).fuzzy = an;
    tafel.querySelector(`[data-fuzzy="${k}"]`)?.setAttribute("aria-pressed", String(an));
  };
  tafel.addEventListener("click", (e) => {
    const b = e.target.closest("button");
    if (!b) return;
    if (b.dataset.hex) farbe(b.dataset.teil, b.dataset.hex);
    else if (b.dataset.fuzzy) fuzzy(b.dataset.fuzzy, b.getAttribute("aria-pressed") !== "true");
    merken();
  });
  tafel.addEventListener("input", (e) => { if (e.target.dataset.frei) { farbe(e.target.dataset.frei, e.target.value); merken(); } });
  // Farbcode tippen/einfuegen (2026-12-10): mit oder ohne #, 6 oder 3 Stellen - gilt sofort, sobald er vollstaendig ist
  const hexLesen = (s) => {
    const m = String(s).trim().match(/^#?([0-9a-f]{6}|[0-9a-f]{3})$/i);
    if (!m) return null;
    const h = m[1].length === 3 ? m[1].replace(/./g, "$&$&") : m[1];
    return "#" + h.toLowerCase();
  };
  tafel.addEventListener("input", (e) => {
    const k = e.target.dataset.hexfeld;
    if (!k) return;
    const roh = e.target.value.trim(), hex = hexLesen(roh);
    e.target.classList.toggle("falsch", !!roh && !hex && roh.replace("#", "").length >= 6);
    if (hex && roh.replace("#", "").length === 6) { farbe(k, hex); merken(); }
  });
  tafel.addEventListener("change", (e) => {
    const k = e.target.dataset.hexfeld;
    if (!k) return;
    const hex = hexLesen(e.target.value);
    if (hex) { farbe(k, hex); merken(); e.target.value = hex.toUpperCase(); e.target.classList.remove("falsch"); }
    else e.target.classList.toggle("falsch", !!e.target.value.trim());
  });
  tafel.addEventListener("keydown", (e) => { if (e.target.dataset.hexfeld && e.key === "Enter") e.target.blur(); });
  // Erster Besuch (nichts gemerkt): die Standardeinstellung; "wie"-Teile zuletzt, damit sie die richtige Farbe uebernehmen
  for (const k of Object.keys(TEILE).sort((a, b) => (TEILE[a].wie ? 1 : 0) - (TEILE[b].wie ? 1 : 0))) {
    const t = TEILE[k];
    farbe(k, farbStand[k]?.farbe || STANDARD[k]?.farbe || t.farbe);
    if (t.fuzzy) fuzzy(k, farbStand[k]?.fuzzy ?? !!STANDARD[k]?.fuzzy);
  }

  // Farbliste (2026-12-08, Nutzer: "wie eine kleine Bestell- oder Auftragsliste" zum Kopieren)
  const ORIGINAL_NAMEN = { remote_taste_rot: t("Rot"), remote_taste_gruen: t("Grün"), remote_taste_gelb: t("Gelb"), remote_taste_blau: t("Blau") };
  const farbName = (hex, standard = false) => {   // Palettenname, sonst naechste Palettenfarbe mit "≈" bzw. "Eigene Farbe"
    const h = hex.toLowerCase(), p = PALETTE.find(([, x]) => x.toLowerCase() === h);
    if (p) return t(p[0]);
    const rgb = (x) => [1, 3, 5].map((i) => parseInt(x.slice(i, i + 2), 16));
    const [r, g, b] = rgb(h);
    let best = null, d0 = Infinity;
    for (const [n, x] of PALETTE) { const [r2, g2, b2] = rgb(x); const d = Math.hypot(r - r2, g - g2, b - b2); if (d < d0) { d0 = d; best = n; } }
    return d0 < 28 || standard ? t(best) : t("Eigene Farbe");   // Standardfarbe eines Teils: immer der naechste Name
  };
  const tt = t;   // in eintraege() heisst das Teil t
  const GRUPPEN = [[t("Fernbedienung"), ["rueckseite", "front", "tasten", "symbole", "mikro_symbol", "farbtasten", "aus", "aus_symbol"]], [t("Dockingstation"), ["dock"]]];
  const eintraege = () => GRUPPEN.map(([g, ks]) => [g, ks.filter((k) => TEILE[k]).map((k) => {
    const t = TEILE[k], f = farbStand[k]?.farbe || t.farbe;
    let text, punkte;
    if (f === "original" && t.original) {
      punkte = Object.values(t.original);
      text = tt("4 Farben") + " (" + t.teile.map((n) => ORIGINAL_NAMEN[n] || n).join(", ") + ")";   // wie der Knopf "4 Farben"
    } else if (t.wie && f === t.wie) {
      const g2 = farbStand[t.wie]?.farbe || TEILE[t.wie].farbe;
      punkte = [g2];
      text = `${tt("Wie")} ${tt(TEILE[t.wie].name)} (${farbName(g2)})`;
    } else { punkte = [f]; text = farbName(f, f === t.farbe); }
    const hex = punkte.length === 1 ? punkte[0].toUpperCase() : "";
    return { name: tt(t.name), text, hex, punkte, fuzzy: !!(t.fuzzy && farbStand[k]?.fuzzy) };
  })]);
  const datum = () => new Date().toLocaleDateString(SPRACHE === "en" ? "en-US" : "de-DE", { day: "2-digit", month: "2-digit", year: "numeric" });
  const listeText = () => {
    const z = [`OpenRemote Rev6 + Dock – ${t("Farbauswahl")} (${datum()})`, ""];
    for (const [g, es] of eintraege()) {
      z.push(g);
      for (const e of es) z.push(`  • ${(e.name + ":").padEnd(20)} ${e.text}${e.hex ? " " + e.hex : ""}${e.fuzzy ? ", " + t("Fuzzy Skin") : ""}`);
      z.push("");
    }
    z.push(`${t("Zusammengestellt im 3D-Showcase:")} ${location.origin}${location.pathname}`);
    return z.join("\n");
  };
  const esc = (x) => String(x).replace(/[&<>"]/g, (c) => ({ "&": "&amp;", "<": "&lt;", ">": "&gt;", '"': "&quot;" })[c]);
  const liste = $("liste"), kopieren = $("listeKopieren");
  const listeZeigen = () => {
    $("listeDatum").textContent = `${t("Farbauswahl vom")} ${datum()}`;
    $("listeInhalt").innerHTML = eintraege().map(([g, es]) => `<div class="liste-gruppe">${esc(g)}</div>` + es.map((e) =>
      `<div class="liste-zeile"><span>${esc(e.name)}</span><span class="liste-wert"><span>${esc(e.text)}${e.fuzzy ? `<span class="liste-fuzzy">${t("Fuzzy Skin")}</span>` : ""}` +
      `${e.hex ? `<small>${esc(e.hex)}</small>` : ""}</span><span class="liste-punkte">${e.punkte.map((h) => `<i class="liste-punkt" style="--f:${esc(h)}"></i>`).join("")}</span></span></div>`).join("")).join("");
    const ta = $("listeText");
    ta.value = listeText();
    ta.rows = Math.min(18, ta.value.split("\n").length);
    kopieren.textContent = t("Als Text kopieren");
    if (!liste.open) liste.showModal();
  };
  $("listeKnopf").onclick = listeZeigen;
  // Standardeinstellung laden (2026-12-08): erst die Grundteile, dann die "wie"-Teile, damit sie die neue Farbe uebernehmen
  $("standardKnopf").onclick = () => {
    const reihe = Object.keys(TEILE).sort((a, b) => (TEILE[a].wie ? 1 : 0) - (TEILE[b].wie ? 1 : 0));
    for (const k of reihe) {
      const st = STANDARD[k] || {};
      farbe(k, st.farbe || TEILE[k].farbe);
      if (TEILE[k].fuzzy) fuzzy(k, !!st.fuzzy);
    }
    merken();
  };
  $("listeZu").onclick = $("listeSchliessen").onclick = () => liste.close();
  liste.addEventListener("click", (e) => { if (e.target === liste) liste.close(); });   // Klick neben die Karte
  $("listeText").addEventListener("focus", (e) => e.target.select());   // ein Klick markiert alles   // Klick neben die Karte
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
  // "• Teil: Farbname #RRGGBB, Fuzzy Skin" der Liste oben - deutsch oder englisch, egal in welcher Sprache die Seite steht
  const norm = (s) => String(s).toLowerCase().replace(/[^a-z0-9äöüß]+/g, "");
  const beide = (de) => [de, EN_LISTE[de] ?? de].map(norm);   // deutscher und englischer Text
  const listeLesen = (text) => {
    const erkannt = [], fremd = [], neu = {};
    for (const zeile of String(text).split(/\r?\n/)) {
      const m = zeile.match(/^\s*[•·*\-–]?\s*([^:]{2,40}):\s*(.+)$/);
      if (!m) continue;
      const name = norm(m[1]), wert = m[2].trim();
      const k = Object.keys(TEILE).find((x) => beide(TEILE[x].name).includes(name));
      if (!k) { if (/#?[0-9a-f]{6}\b/i.test(wert)) fremd.push(m[1].trim()); continue; }
      const T = TEILE[k], w = norm(wert), e = { fuzzy: /fuzzy\s*skin/i.test(wert) };
      const hex = (wert.match(/#?\b([0-9a-f]{6})\b/i) || [])[1];
      if (T.original && beide("4 Farben").some((x) => w.startsWith(x))) e.farbe = "original";
      else if (T.wie && beide("Wie").some((x) => beide(TEILE[T.wie].name).some((n) => w.startsWith(x + n)))) e.farbe = T.wie;
      else if (hex) e.farbe = "#" + hex.toLowerCase();
      else { const p = PALETTE.find(([n]) => beide(n).some((x) => w.startsWith(x))); if (p) e.farbe = p[1]; }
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
    for (const k of erkannt.sort((a, b) => (TEILE[a].wie ? 1 : 0) - (TEILE[b].wie ? 1 : 0))) {
      farbe(k, neu[k].farbe);
      if (TEILE[k].fuzzy) fuzzy(k, neu[k].fuzzy);
    }
    merken();
    const n = erkannt.length, alle = Object.keys(TEILE).length;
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
