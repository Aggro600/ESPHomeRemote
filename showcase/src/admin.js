// Admin-Seite (2026-12-12, Nutzer: "nur ich habe Zugriff", Filamente anhaken -> erscheinen im Showcase).
// Die Freigabe steht in showcase/public/freigabe.json im Repository. Speichern schreibt diese Datei ueber die GitHub-API
// mit dem Token des Nutzers; das loest den Showcase-Build aus (ca. 1-2 min bis live). Ohne Token mit Schreibrecht auf das
// Repository kann niemand speichern - die Seite selbst ist nur ein Formular.
import { LINIEN, FILAMENT_STAND, filamentHex, standardCodes, FREIGABE_ENTWURF } from "./models.js";

const REPO = "Aggro600/ESPHomeRemote", PFAD = "showcase/public/freigabe.json", ZWEIG = "master";
const API = `https://api.github.com/repos/${REPO}/contents/${PFAD}`;
const SPEICHER = "showcase_admin_token";
const $ = (id) => document.getElementById(id);
const esc = (x) => String(x).replace(/[&<>"]/g, (c) => ({ "&": "&amp;", "<": "&lt;", ">": "&gt;", '"': "&quot;" })[c]);

const FEST = new Set(standardCodes());
let gespeichert = new Set(), aktuell = new Set(), sha = null, token = "";
try { token = localStorage.getItem(SPEICHER) || sessionStorage.getItem(SPEICHER) || ""; } catch { /* egal */ }

const meld = (html, art = "") => { const m = $("meldung"); m.innerHTML = html; m.className = "meldung " + art; m.hidden = !html; };
const gh = (url, opt = {}) => fetch(url, { ...opt, headers: { Accept: "application/vnd.github+json", "X-GitHub-Api-Version": "2022-11-28", ...(token ? { Authorization: `Bearer ${token}` } : {}), ...(opt.headers || {}) } });
const b64 = (s) => btoa(String.fromCharCode(...new TextEncoder().encode(s)));
const unb64 = (s) => new TextDecoder().decode(Uint8Array.from(atob(s.replace(/\s/g, "")), (c) => c.charCodeAt(0)));

// ---------------------------------------------------------------- Katalog zeichnen
function zeichnen() {
  const materialien = [...new Set(LINIEN.map((l) => l.material))];
  $("katalog").innerHTML = materialien.map((m) => `<section class="material"><h2>${m}</h2>` + LINIEN.filter((l) => l.material === m).map((l) => `
    <div class="linie" data-linie="${l.id}">
      <header><h2>${esc(l.name)}</h2><span class="zahl" data-zahl="${l.id}"></span><span class="platz"></span>
        <button class="knopf" data-alle="${l.id}">Alle</button><button class="knopf" data-keine="${l.id}">Keine</button></header>
      <div class="farben">${l.farben.map(([code, name]) => `
        <label class="farbe${FEST.has(code) ? " fest" : ""}" data-code="${code}" data-text="${esc((name + " " + code + " " + l.name).toLowerCase())}" title="${FEST.has(code) ? "Wird von der Standardeinstellung benutzt – immer freigegeben" : esc(l.name + " " + name)}">
          <input type="checkbox" value="${code}"${FEST.has(code) ? " disabled" : ""}><i style="--f:${filamentHex(code)}"></i><span>${esc(name)}${FEST.has(code) ? '<em class="std">Standard</em>' : ""}</span><small>${code}</small></label>`).join("")}
      </div></div>`).join("") + "</section>").join("");
  $("fuss").textContent = `Katalog: ${LINIEN.reduce((n, l) => n + l.farben.length, 0)} Spulen aus dem Bambu-Lab-EU-Shop, Stand ${FILAMENT_STAND} (tools/bambu-filamente.py).`;
}

function auffrischen() {
  for (const el of document.querySelectorAll(".farbe")) {
    const c = el.dataset.code, an = aktuell.has(c) || FEST.has(c);
    el.querySelector("input").checked = an;
    el.classList.toggle("geaendert", !FEST.has(c) && aktuell.has(c) !== gespeichert.has(c));
  }
  for (const l of LINIEN) {
    const n = l.farben.filter(([c]) => aktuell.has(c) || FEST.has(c)).length;
    $("katalog").querySelector(`[data-zahl="${l.id}"]`).textContent = `${n} von ${l.farben.length} freigegeben`;
  }
  const alle = new Set([...aktuell, ...FEST]);
  const diff = [...aktuell].filter((c) => !gespeichert.has(c)).length + [...gespeichert].filter((c) => !aktuell.has(c)).length;
  $("zahl").textContent = `${alle.size} Spulen freigegeben${diff ? ` · ${diff} ungespeicherte Änderung${diff > 1 ? "en" : ""}` : ""}`;
  $("speichern").disabled = !diff || !token;
  $("speichern").title = token ? "" : "Zum Speichern erst mit einem GitHub-Token anmelden";
  try { localStorage.setItem(FREIGABE_ENTWURF, JSON.stringify([...alle])); } catch { /* egal */ }   // fuer die Vorschau
}

// ---------------------------------------------------------------- Laden
async function laden() {
  let daten = null;
  if (token) {
    const r = await gh(`${API}?ref=${ZWEIG}`, { cache: "no-store" });
    if (r.ok) { const j = await r.json(); sha = j.sha; daten = JSON.parse(unb64(j.content)); }
    else if (r.status === 404) { sha = null; daten = { codes: [] }; }
  }
  if (!daten) {
    const r = await fetch(`./freigabe.json?t=${Date.now()}`, { cache: "no-store" });
    daten = r.ok ? await r.json() : { codes: [] };
  }
  gespeichert = new Set(daten.codes || []);
  aktuell = new Set(gespeichert);
  auffrischen();
}

// ---------------------------------------------------------------- Anmelden mit Token
async function anmelden() {
  if (!token) { $("wer").textContent = "nicht angemeldet – Ansehen geht, Speichern nicht"; $("abmelden").hidden = true; return; }
  const r = await gh("https://api.github.com/user");
  if (!r.ok) { $("wer").textContent = ""; meld("Token ungültig oder abgelaufen.", "fehler"); token = ""; return; }
  const u = await r.json();
  const repo = await gh(`https://api.github.com/repos/${REPO}`);
  const darf = repo.ok && (await repo.json()).permissions?.push;
  $("wer").textContent = `angemeldet als ${u.login}${darf === false ? " (ohne Schreibrecht!)" : ""}`;
  $("abmelden").hidden = false;
  $("token").value = "";
}

$("anmelden").onclick = async () => {
  const t = $("token").value.trim();
  if (!t) return;
  token = t;
  try {
    localStorage.removeItem(SPEICHER); sessionStorage.removeItem(SPEICHER);
    ($("merken").checked ? localStorage : sessionStorage).setItem(SPEICHER, t);
  } catch { /* egal */ }
  meld("");
  await anmelden();
  if (token) await laden();
};
$("abmelden").onclick = () => {
  token = ""; sha = null;
  try { localStorage.removeItem(SPEICHER); sessionStorage.removeItem(SPEICHER); } catch { /* egal */ }
  anmelden(); auffrischen();
};

// ---------------------------------------------------------------- Bedienung
$("katalog").addEventListener("change", (e) => {
  const c = e.target.value;
  if (!c || FEST.has(c)) return;
  e.target.checked ? aktuell.add(c) : aktuell.delete(c);
  auffrischen();
});
$("katalog").addEventListener("click", (e) => {
  const b = e.target.closest("button");
  if (!b) return;
  const l = LINIEN.find((x) => x.id === (b.dataset.alle || b.dataset.keine));
  for (const [c] of l.farben) if (!FEST.has(c)) b.dataset.alle ? aktuell.add(c) : aktuell.delete(c);
  auffrischen();
});
$("suche").addEventListener("input", (e) => {
  const q = e.target.value.trim().toLowerCase();
  for (const el of document.querySelectorAll(".farbe")) el.classList.toggle("versteckt", !!q && !el.dataset.text.includes(q));
  for (const l of document.querySelectorAll(".linie")) l.classList.toggle("versteckt", !!q && !l.querySelector(".farbe:not(.versteckt)"));
});
$("zuruecksetzen").onclick = () => { aktuell = new Set(gespeichert); auffrischen(); meld(""); };

$("speichern").onclick = async () => {
  const knopf = $("speichern");
  knopf.disabled = true; knopf.textContent = "Speichere …";
  // Reihenfolge wie im Katalog, damit die Datei gut lesbar bleibt
  const codes = LINIEN.flatMap((l) => l.farben.map(([c]) => c)).filter((c) => aktuell.has(c));
  const inhalt = JSON.stringify({ hinweis: "Welche Bambu-Spulen der Showcase anbietet. Bearbeiten ueber admin.html.", geaendert: new Date().toISOString().slice(0, 10), codes }, null, 1) + "\n";
  try {
    const r = await gh(API, { method: "PUT", body: JSON.stringify({ message: `Showcase: Filament-Freigabe (${codes.length} Spulen)`, content: b64(inhalt), branch: ZWEIG, ...(sha ? { sha } : {}) }) });
    const j = await r.json();
    if (!r.ok) throw new Error(r.status === 409 ? "Die Datei wurde inzwischen woanders geändert – Seite neu laden." : r.status === 403 || r.status === 404 ? "Das Token darf in diesem Repository nicht schreiben (Contents: Read and write nötig)." : j.message || r.status);
    sha = j.content.sha;
    gespeichert = new Set(aktuell);
    meld(`✓ Gespeichert. Der Showcase wird jetzt neu gebaut und ist in 1–2 Minuten live. <a href="https://github.com/${REPO}/actions/workflows/showcase.yml" target="_blank" rel="noopener">Build ansehen</a>`, "ok");
  } catch (e) {
    meld("Speichern fehlgeschlagen: " + esc(e.message), "fehler");
  }
  knopf.textContent = "Speichern & veröffentlichen";
  auffrischen();
};
window.addEventListener("beforeunload", (e) => { if (!$("speichern").disabled) { e.preventDefault(); e.returnValue = ""; } });

zeichnen();
(async () => { await anmelden(); await laden(); })();
