// Laedt die aus den Originaldateien erzeugten Modelle (tools/build-models.mjs) und richtet Materialien,
// Display, Explosionsansicht und Ankerpunkte ein. Alle Masse in den Kommentaren in Millimetern.
import * as THREE from "three";
import { GLTFLoader } from "three/addons/loaders/GLTFLoader.js";
import { MeshoptDecoder } from "three/addons/libs/meshopt_decoder.module.js";
import { LINIEN, FILAMENT_STAND } from "./filamente.js";

const MM = 0.001;
// Stand der Modelldateien: bei jedem Neubau (tools/build-models.mjs) aendern, sonst zeigen Browser bis zu 10 min die alten
const MODELL_STAND = "2026-12-08c";

// Oberflaechen. Die Teile sind 3D-gedruckt; die Farben folgen den Bildern im Hardware-Repository
// (Gehaeuse schwarz, Abdeckplatte grau, Tasten schwarz mit weissen Symbolen, Dock schwarz). Seit 2026-10-22 ist auch die
// Abdeckplatte schwarz (alles schwarz, Farbtasten farbig, Symbole weiss - wie die gedruckten Remotes). Remote und Dock sind
// umfaerbbar (FARBEN_REMOTE, FARBEN_DOCK).
const MATERIAL = {
  gehaeuse: { color: 0x0b0c0e, roughness: 0.62, clearcoat: 0.15, clearcoatRoughness: 0.6 },
  abdeckung: { color: 0x17181b, roughness: 0.66, metalness: 0.05 },
  tasten: { color: 0x101114, roughness: 0.5, clearcoat: 0.25, clearcoatRoughness: 0.45 },
  tasten_symbole: { color: 0xf2f4f7, roughness: 0.4, emissive: 0xf2f4f7, emissiveIntensity: 0.35 },
  taste_mikro: { color: 0x101114, roughness: 0.5, clearcoat: 0.25, clearcoatRoughness: 0.45 },
  taste_rot: { color: 0xb3120f, roughness: 0.4, clearcoat: 0.6, clearcoatRoughness: 0.3 },
  taste_gruen: { color: 0x0f8a2e, roughness: 0.4, clearcoat: 0.6, clearcoatRoughness: 0.3 },
  taste_gelb: { color: 0xe8b80c, roughness: 0.4, clearcoat: 0.6, clearcoatRoughness: 0.3 },
  taste_blau: { color: 0x0f4fd6, roughness: 0.4, clearcoat: 0.6, clearcoatRoughness: 0.3 },
  platine_platine: { color: 0x0a0b0d, roughness: 0.42, clearcoat: 0.5, clearcoatRoughness: 0.25 },
  platine_bauteil: { color: 0x1c1d20, roughness: 0.5 },
  platine_metall: { color: 0xc6c8cc, roughness: 0.25, metalness: 1 },
  platine_display: { color: 0x050607, roughness: 0.2 },
  platine_glas: { color: 0x05070a, roughness: 0.03, transparent: true, opacity: 0.16, depthWrite: false, clearcoat: 1, clearcoatRoughness: 0.02 },
  platine_led: { color: 0xe8e6da, roughness: 0.3, emissive: 0x6aa8ff, emissiveIntensity: 0 },
  platine_ir: { color: 0x3a3548, roughness: 0.15, transmission: 0, emissive: 0x9b5cff, emissiveIntensity: 0 },
  dock: { color: 0x101114, roughness: 0.45, metalness: 0.1, clearcoat: 0.6, clearcoatRoughness: 0.3 },
  dock_boden: { color: 0x101114, roughness: 0.5, metalness: 0.1, clearcoat: 0.4, clearcoatRoughness: 0.35 },   // gedruckt wie die Schale (2026-12-08)
  dock_taste: { color: 0x101114, roughness: 0.45, metalness: 0.1, clearcoat: 0.6, clearcoatRoughness: 0.3 },   // gedruckt wie das Dock (2026-12-08)
  dock_platine_platine: { color: 0x0a0b0d, roughness: 0.42, clearcoat: 0.5, clearcoatRoughness: 0.25 },
  dock_platine_bauteil: { color: 0x1c1d20, roughness: 0.5 },
  dock_platine_metall: { color: 0xc6c8cc, roughness: 0.25, metalness: 1 },
  dock_platine_led: { color: 0x9ae6b4, roughness: 0.3, emissive: 0x22c55e, emissiveIntensity: 0 },
  dock_platine_ir: { color: 0xd9dbe0, roughness: 0.1, metalness: 0.9, emissive: 0x9b5cff, emissiveIntensity: 0 },
};
// Bambu-Lab-Filamente (2026-12-11, Nutzer: nur Farben, die es im Bambu-Shop zu kaufen gibt; PLA und PETG, keine
// technischen Filamente, kein TPU). Daten: src/filamente.js (tools/bambu-filamente.py). Ein Teil bekommt eine Spule
// = 5-stelliger Bambu-Farbcode; daraus folgen Farbe und Oberflaeche (matt, glaenzend, Seide, Metall, durchscheinend).
export { LINIEN, FILAMENT_STAND };
export const FILAMENT = {};   // Code -> { code, name, hex, deckkraft, linie }
for (const l of LINIEN) for (const [code, name, hex, deckkraft = 1] of l.farben) FILAMENT[code] = { code, name, hex, deckkraft, linie: l };
// Freigabe (2026-12-12, Nutzer: im Admin-Menue anhaken, welche Spulen angeboten werden): public/freigabe.json, von
// admin.html ins Repository geschrieben. ?vorschau=1 zeigt stattdessen den ungespeicherten Entwurf der Admin-Seite.
// Spulen der Standardeinstellung sind immer dabei. Ohne Datei: PLA und PETG, jeweils Basic und Matte.
export const FREIGABE_ENTWURF = "showcase_freigabe_entwurf";
export async function freigabeLaden(basis) {
  let codes = null;
  if (new URLSearchParams(location.search).get("vorschau") === "1") {
    try { codes = JSON.parse(localStorage.getItem(FREIGABE_ENTWURF) || "null"); } catch { /* egal */ }
  }
  if (!codes) {
    try {
      const r = await fetch(`${basis}freigabe.json?t=${Date.now()}`, { cache: "no-store" });
      if (r.ok) codes = (await r.json()).codes;
    } catch { /* egal */ }
  }
  if (!Array.isArray(codes)) codes = LINIEN.filter((l) => ["pla-basic-filament", "pla-matte", "petg-basic", "petg-matte"].includes(l.id)).flatMap((l) => l.farben.map((f) => f[0]));
  const frei = new Set([...codes, ...standardCodes()]);
  return LINIEN.map((l) => ({ ...l, farben: l.farben.filter((f) => frei.has(f[0])) })).filter((l) => l.farben.length);
}
// Spulen, die die Standardeinstellung braucht (bleiben immer freigegeben)
export function standardCodes() {
  const c = new Set();
  for (const [k, t] of Object.entries(TEILE)) {
    for (const w of [STANDARD[k]?.farbe, t.farbe]) if (FILAMENT[w]) c.add(w);
    if (t.original) Object.values(t.original).forEach((x) => c.add(x));
  }
  return [...c];
}
// Oberflaeche je Filamentlinie (Werte fuer MeshPhysicalMaterial)
const OBERFLAECHE = {
  basic: { roughness: 0.42, metalness: 0, clearcoat: 0.3, clearcoatRoughness: 0.4 },
  glanz: { roughness: 0.28, metalness: 0, clearcoat: 0.7, clearcoatRoughness: 0.15 },
  matt: { roughness: 0.8, metalness: 0, clearcoat: 0, clearcoatRoughness: 0.6, specularIntensity: 0.5 },   // matt = kaum Glanzlicht, sonst wirkt Schwarz grau
  silk: { roughness: 0.2, metalness: 0.5, clearcoat: 0.8, clearcoatRoughness: 0.12 },
  metall: { roughness: 0.36, metalness: 0.8, clearcoat: 0.2, clearcoatRoughness: 0.4 },
  glitzer: { roughness: 0.5, metalness: 0.3, clearcoat: 0.45, clearcoatRoughness: 0.25 },
  durchscheinend: { roughness: 0.22, metalness: 0, clearcoat: 0.5, clearcoatRoughness: 0.2, transmission: 0.8, thickness: 0.0015 },
};
// Anzeigefarbe einer Spule: reines Schwarz wirkt am Bildschirm wie ein Loch, gedrucktes Schwarz ist nie ganz schwarz;
// "Clear" (Deckkraft 0) als fast farbloses Glas
export function filamentHex(code) {
  const f = FILAMENT[code];
  if (!f) return null;
  if (f.deckkraft === 0) return "#eef2f5";
  const n = parseInt(f.hex.slice(1), 16);
  return Math.max(n >> 16, (n >> 8) & 255, n & 255) < 16 ? "#101114" : f.hex;   // wie die bisherige Standardfarbe
}

// Einfaerbbare Teile (Tafel "Farben", main.js): Name, Teile, Standard-Spule, Fuzzy Skin moeglich
export const TEILE = {
  rueckseite: { name: "Rückseite", teile: ["remote_gehaeuse"], farbe: "30105", fuzzy: true },
  front: { name: "Frontcover", teile: ["remote_abdeckung"], farbe: "30105", fuzzy: true, pei: true },
  // PEI-Struktur (2026-12-27, Nutzer): Frontcover und Tasten liegen mit der Sichtseite auf der strukturierten PEI-Platte.
  // Bei den Tasten gilt der Schalter fuer alle Tasten samt Symbolen und Farbtasten (pei_teile).
  tasten: { name: "Tasten", teile: ["remote_tasten", "remote_taste_mikro"], farbe: "30105", pei: true,
    pei_teile: ["remote_tasten", "remote_taste_mikro", "remote_tasten_symbole", "remote_taste_mikro_symbol", "remote_taste_rot", "remote_taste_gruen", "remote_taste_gelb", "remote_taste_blau", "remote_taste_aus", "remote_taste_aus_symbol"] },
  symbole: { name: "Symbole", teile: ["remote_tasten_symbole"], farbe: "30106" },
  // Symbol der Mikrofon-Taste (2026-12-08, Nutzer: nur das Symbol, nicht die Taste): wie die Symbole oder eigene Farbe
  mikro_symbol: { name: "Mikrofon-Symbol", teile: ["remote_taste_mikro_symbol"], farbe: "symbole", wie: "symbole" },
  // Vier Farbtasten (2026-11-06): einheitlich in einer Farbe oder wie gedruckt in Rot/Gruen/Gelb/Blau ("original")
  farbtasten: { name: "Farbtasten", teile: ["remote_taste_rot", "remote_taste_gruen", "remote_taste_gelb", "remote_taste_blau"], farbe: "original",
    original: { remote_taste_rot: "30201", remote_taste_gruen: "30502", remote_taste_gelb: "30404", remote_taste_blau: "30604" } },
  aus: { name: "Ein/Aus-Taste", teile: ["remote_taste_aus"], farbe: "30201" },
  aus_symbol: { name: "Ein/Aus-Symbol", teile: ["remote_taste_aus_symbol"], farbe: "symbole", wie: "symbole" },   // wie die Symbole oder eigene Farbe (2026-12-08)
  dock: { name: "Dock", teile: ["dock_schale", "dock_boden", "dock_taste"], farbe: "30105", fuzzy: true },   // Boden und Dock-Taste in Dockfarbe (2026-12-08)
};
const PEI_TEILE = new Set(Object.values(TEILE).filter((t) => t.pei).flatMap((t) => t.pei_teile || t.teile));

// Standardeinstellung (Knopf "Standard laden"): Spule und Fuzzy Skin je Teil. Seit 2026-12-12 alles PETG (Nutzer),
// Frontcover ohne Fuzzy Skin; sonst wie seine Farbliste vom 08.12. (schwarz, Symbole weiss, Mikrofon/Ein-Aus rot).
export const STANDARD = {
  rueckseite: { farbe: "30105", fuzzy: true },   // PETG Basic Black (2026-12-27 statt Matte, Nutzer)
  front: { farbe: "30105", pei: true },   // ohne Fuzzy Skin (Nutzer 2026-12-12), PEI-Struktur (2026-12-27)
  tasten: { farbe: "30105", pei: true },        // PETG Basic Black, PEI-Struktur
  symbole: { farbe: "30106" },                   // PETG Basic White
  mikro_symbol: { farbe: "30201" },              // PETG Basic Red
  farbtasten: { farbe: "original" },
  aus: { farbe: "30201" },
  aus_symbol: { farbe: "symbole" },
  dock: { farbe: "30105", fuzzy: true },
};

// Fuzzy Skin als Oberflaechenstruktur: nur wo das Modell es erlaubt (Attribut _fuzzy aus tools/build-models.mjs:
// Aussenwaende, nicht in Loechern, an der USB-Buchse und in der Aufnahme des Docks). Feine Hoecker entlang der
// Druckschichten (0,2 mm), etwas matter.
const FUZZY_GLSL = `
float fzHash(vec3 p) { p = fract(p * 0.3183099 + 0.1); p *= 17.0; return fract(p.x * p.y * p.z * (p.x + p.y + p.z)); }
float fzNoise(vec3 x) {
  vec3 i = floor(x), f = fract(x); f = f * f * (3.0 - 2.0 * f);
  return mix(mix(mix(fzHash(i), fzHash(i + vec3(1,0,0)), f.x), mix(fzHash(i + vec3(0,1,0)), fzHash(i + vec3(1,1,0)), f.x), f.y),
             mix(mix(fzHash(i + vec3(0,0,1)), fzHash(i + vec3(1,0,1)), f.x), mix(fzHash(i + vec3(0,1,1)), fzHash(i + vec3(1,1,1)), f.x), f.y), f.z);
}
float fzH(vec3 a) { return fzNoise(a * 1.3) * 0.7 + fzNoise(a * 2.7 + 11.0) * 0.3; }
vec3 fzNormal(vec3 surf_pos, vec3 surf_norm, vec2 dHdxy, float faceDirection) {
  vec3 vSigmaX = dFdx(surf_pos), vSigmaY = dFdy(surf_pos), vN = surf_norm;
  vec3 R1 = cross(vSigmaY, vN), R2 = cross(vN, vSigmaX);
  float fDet = dot(vSigmaX, R1) * faceDirection;
  vec3 vGrad = sign(fDet) * (dHdxy.x * R1 + dHdxy.y * R2);
  return normalize(abs(fDet) * surf_norm - vGrad);
}`;

// PEI-Struktur: feine, gleichmaessige Koernung der strukturierten PEI-Platte auf der Sichtseite (Flaechen, deren
// Normale nach vorn zeigt, +Z der Remote). Koernchen ~0,15 mm, deutlich matter; aus der Ferne nur noch matter.
// Ein Shader fuer beides: Fuzzy Skin (Attribut _fuzzy, falls vorhanden) und PEI (pei = true).
function oberflaecheEinbauen(m, mesh, achse, pei) {
  // ?maske=1: Bereiche mit Fuzzy Skin rot, PEI-Flaechen gruen zeigen (Pruefansicht)
  const maske = new URLSearchParams(location.search).get("maske") === "1" ? 1 : 0;
  const hatFuzzy = !!mesh.geometry.attributes._fuzzy;
  const u = { uFuzzy: { value: 0 }, uPei: { value: 0 }, uAchse: { value: new THREE.Vector3(...achse) }, uSkala: { value: mesh.scale.clone() }, uMaske: { value: maske } };
  if (hatFuzzy) m.userData.fuzzy = u.uFuzzy;
  if (pei) m.userData.pei = u.uPei;
  m.onBeforeCompile = (sh) => {
    Object.assign(sh.uniforms, u);
    sh.vertexShader = sh.vertexShader
      .replace("#include <common>", "#include <common>\n" + (hatFuzzy ? "attribute float _fuzzy;" : "") + " varying float vFuzzy; varying vec3 vObj; varying vec3 vObjN; uniform vec3 uSkala;")
      .replace("#include <begin_vertex>", "#include <begin_vertex>\nvFuzzy = " + (hatFuzzy ? "_fuzzy" : "0.0") + "; vObj = position * uSkala; vObjN = normal;");
    sh.fragmentShader = sh.fragmentShader
      .replace("#include <common>", "#include <common>\nvarying float vFuzzy; varying vec3 vObj; varying vec3 vObjN; uniform float uFuzzy; uniform float uPei; uniform vec3 uAchse; uniform float uMaske; uniform vec3 uSkala; uniform mat3 normalMatrix;" + FUZZY_GLSL)
      .replace("#include <color_fragment>", `#include <color_fragment>
      float vPei = uPei * smoothstep(0.92, 0.98, normalize(vObjN).z);
      diffuseColor.rgb = mix(diffuseColor.rgb, vec3(0.9, 0.05, 0.05), uMaske * vFuzzy * uFuzzy);
      diffuseColor.rgb = mix(diffuseColor.rgb, vec3(0.05, 0.8, 0.1), uMaske * vPei);`)
      .replace("#include <roughnessmap_fragment>", `#include <roughnessmap_fragment>
      roughnessFactor = min(1.0, roughnessFactor + 0.3 * uFuzzy * vFuzzy);
      roughnessFactor = mix(roughnessFactor, max(roughnessFactor, 0.72), vPei);`)
      .replace("#include <lights_physical_fragment>", `#include <lights_physical_fragment>
      #ifdef USE_CLEARCOAT
      material.clearcoat *= 1.0 - 0.85 * vPei;
      #endif`)
      .replace("#include <normal_fragment_maps>", `#include <normal_fragment_maps>
      if (uFuzzy > 0.0 && vFuzzy > 0.01) {
        vec3 q = vObj * 1000.0;                       // Millimeter
        // Hoecker im Abstand von rund 0,8 mm (wie die Zitterpunkte des Slicers), quer zur Druckrichtung gestreckt.
        // Neigung direkt aus dem Rauschen (Differenzen), in Kamerarichtung gedreht: normalMatrix * Skala
        vec3 a = q - uAchse * dot(q, uAchse) * 0.5;
        const float e = 0.12;
        vec3 g = vec3(fzH(a + vec3(e, 0, 0)) - fzH(a - vec3(e, 0, 0)), fzH(a + vec3(0, e, 0)) - fzH(a - vec3(0, e, 0)),
                      fzH(a + vec3(0, 0, e)) - fzH(a - vec3(0, 0, e))) / (2.0 * e);
        vec3 gv = normalMatrix * (g * uSkala);
        gv = normalize(gv + 1e-6) * length(g);
        float pix = length(fwidth(q));                // mm je Bildpunkt: weit weg ausblenden statt flimmern
        float k = uFuzzy * vFuzzy * clamp(1.5 - pix * 1.5, 0.0, 1.0) * 0.45;
        normal = normalize(normal - k * (gv - normal * dot(gv, normal)));
      }
      if (vPei > 0.01) {
        // Koernung in der Flaeche (x/y): ~0,15 mm grosse Huegelchen, zwei Groessen gemischt
        vec3 q = vObj * 1000.0 * 6.5;
        const float e = 0.15;
        vec2 g = vec2(fzH(q + vec3(e, 0, 0)) - fzH(q - vec3(e, 0, 0)), fzH(q + vec3(0, e, 0)) - fzH(q - vec3(0, e, 0))) / (2.0 * e);
        vec3 gv = normalMatrix * (vec3(g, 0.0) * uSkala);
        gv = normalize(gv + 1e-6) * length(g);
        float pix = length(fwidth(q));                // Koernchen je Bildpunkt: weit weg ausblenden
        float k = vPei * clamp(1.2 - pix * 0.35, 0.0, 1.0) * 0.5;
        normal = normalize(normal - k * (gv - normal * dot(gv, normal)));
      }`);
  };
  m.customProgramCacheKey = () => "oberflaeche" + (hatFuzzy ? "F" : "") + (pei ? "P" : "");
}

// Explosionsansicht: Versatz je Teil (mm) im eigenen Koordinatensystem.
// Remote: X Breite, Y Laenge, Z Dicke (vorn +).  Dock: X Breite, Y Hoehe, Z Tiefe (vorn +).
const EXPLOSION = {
  remote_gehaeuse: [0, 0, -34], remote_platine_platine: [0, 0, -8], remote_platine_bauteil: [0, 0, -8],
  remote_platine_metall: [0, 0, -8], remote_platine_led: [0, 0, -8], remote_platine_ir: [0, 0, -8],
  remote_platine_display: [0, 0, 10], remote_platine_glas: [0, 0, 16], remote_abdeckung: [0, 0, 26], remote_tasten: [0, 0, 10], remote_taste_aus: [0, 0, 10],
  remote_tasten_symbole: [0, 0, 10], remote_taste_aus_symbol: [0, 0, 10], remote_taste_mikro: [0, 0, 10], remote_taste_mikro_symbol: [0, 0, 10],
  remote_taste_rot: [0, 0, 10], remote_taste_gruen: [0, 0, 10], remote_taste_gelb: [0, 0, 10], remote_taste_blau: [0, 0, 10],
  dock_schale: [0, 62, 0], dock_platine_platine: [0, 22, 0], dock_platine_bauteil: [0, 22, 0], dock_platine_metall: [0, 22, 0],
  dock_platine_led: [0, 22, 0], dock_platine_ir: [0, 22, 0], dock_boden: [0, -6, 0], dock_taste: [0, 34, -22],
};

// Displayflaeche aus dem STEP-Modell ("dark_grey_lcd_viewing_area"): 43,2 x 57,6 mm, Mitte (0 | 39,36), Vorderseite z 4,03
export const DISPLAY = { b: 43.2, h: 57.6, x: 0, y: 39.36, z: 4.07 };

export async function modelleLaden(basis, display, fortschritt) {
  const loader = new GLTFLoader().setMeshoptDecoder(MeshoptDecoder);
  const laden = (name) => new Promise((ok, fehler) => loader.load(`${basis}models/${name}.glb?v=${MODELL_STAND}`, ok,
    (e) => e.total && fortschritt?.(name, e.loaded / e.total),
    (e) => fehler(Object.assign(new Error(`models/${name}.glb konnte nicht geladen werden`), { datei: `models/${name}.glb`, ursache: e }))));
  const [r, d] = await Promise.all([laden("remote"), laden("dock")]);

  const teile = {};
  const vorbereiten = (wurzel) => {
    wurzel.traverse((o) => {
      if (!o.isMesh) return;
      const name = o.name;
      const vorlage = MATERIAL[o.material.name] || {};
      const m = new THREE.MeshPhysicalMaterial({ ...vorlage, color: new THREE.Color(vorlage.color ?? o.material.color) });
      if (vorlage.emissive !== undefined) m.emissive = new THREE.Color(vorlage.emissive);
      if (vorlage.sheenColor !== undefined) m.sheenColor = new THREE.Color(vorlage.sheenColor);
      m.name = o.material.name;
      o.material = m;
      o.castShadow = !/platine/.test(name);
      if (m.transparent) o.renderOrder = 2;
      o.receiveShadow = true;
      o.userData.ruhe = o.position.clone();
      o.userData.explosion = new THREE.Vector3(...(EXPLOSION[name] || [0, 0, 0])).multiplyScalar(MM);
      const pei = PEI_TEILE.has(name);
      if (o.geometry.attributes._fuzzy || pei) oberflaecheEinbauen(m, o, name.startsWith("dock") ? [0, 1, 0] : [0, 0, 1], pei);
      teile[name] = o;
    });
  };
  vorbereiten(r.scene);
  vorbereiten(d.scene);

  // Remote-Gruppe: Ursprung = Modellursprung; das Display liegt als eigene Flaeche ueber dem Panel
  const remote = new THREE.Group();
  remote.name = "remote";
  remote.add(...[...r.scene.children]);
  const flaeche = new THREE.Mesh(new THREE.PlaneGeometry(DISPLAY.b * MM, DISPLAY.h * MM),
    new THREE.MeshBasicMaterial({ map: display.textur, toneMapped: false }));
  flaeche.position.set(DISPLAY.x * MM, DISPLAY.y * MM, DISPLAY.z * MM);
  flaeche.name = "remote_display_bild";
  // Darueber liegt das Touch-Glas aus dem STEP-Modell (remote_platine_glas, durchsichtig)
  flaeche.userData.ruhe = flaeche.position.clone();
  flaeche.userData.explosion = teile.remote_platine_display.userData.explosion.clone();   // bewegt sich mit dem Display
  remote.add(flaeche);
  teile.remote_display_bild = flaeche;

  const dock = new THREE.Group();
  dock.name = "dock";
  dock.add(...[...d.scene.children]);

  return { remote, dock, teile, flaeche };
}

// e = 0 (zusammengebaut) .. 1 (auseinander)
export function explosionSetzen(teile, e) {
  for (const o of Object.values(teile)) {
    if (!o.userData.ruhe) continue;
    o.position.copy(o.userData.ruhe).addScaledVector(o.userData.explosion, e);
  }
}

// wert: Bambu-Farbcode, "original" (Farbtasten wie gedruckt), Name eines Teils (Teile mit "wie") oder #RRGGBB
export function farbeSetzen(teile, teil, wert) {
  const t = TEILE[teil];
  // "wie" (Mikrofon-Symbol wie die Symbole): Farbe und Oberflaeche des Teils t.wie uebernehmen
  const quelle = t.wie && wert === t.wie ? teile[TEILE[t.wie].teile[0]]?.material : null;
  for (const n of t.teile) {
    const m = teile[n]?.material;
    if (!m) continue;
    m.userData.basis ||= { roughness: m.roughness, metalness: m.metalness, clearcoat: m.clearcoat, clearcoatRoughness: m.clearcoatRoughness, transmission: 0, thickness: 0, specularIntensity: 1 };
    const code = wert === "original" && t.original ? t.original[n] : wert;
    const vorher = m.transmission > 0;
    if (quelle) {
      m.color.copy(quelle.color);
      for (const k of Object.keys(m.userData.basis)) m[k] = quelle[k];
    } else {
      const f = FILAMENT[code];
      m.color.set(f ? filamentHex(code) : code);
      Object.assign(m, m.userData.basis, f ? OBERFLAECHE[f.linie.oberflaeche] : {});
    }
    if (vorher !== m.transmission > 0) m.needsUpdate = true;
    // Symbole leuchten leicht in ihrer eigenen Farbe (vorher fest weiss: farbige Symbole wirkten blass, 2026-12-08)
    if (m.name === "tasten_symbole") m.emissive.copy(m.color);
  }
}

// IR-LEDs (2026-12-27, Nutzer): klar (Standard) oder schwarz (IR-Filter-Gehaeuse), in Remote und Dock
export const IR_LED = {
  klar: { name: "Klar", color: 0xf2f5f8, roughness: 0.05, metalness: 0, transmission: 0.92, thickness: 0.004, ior: 1.5, clearcoat: 1, clearcoatRoughness: 0.03 },
  schwarz: { name: "Schwarz", color: 0x141217, roughness: 0.12, metalness: 0, transmission: 0, thickness: 0, ior: 1.5, clearcoat: 1, clearcoatRoughness: 0.05 },
};
export const IR_LED_STANDARD = "klar";
export function irLedSetzen(teile, art) {
  const { name, color, ...rest } = IR_LED[art] || IR_LED[IR_LED_STANDARD];
  for (const n of ["remote_platine_ir", "dock_platine_ir"]) {
    const m = teile[n]?.material;
    if (!m) continue;
    const vorher = m.transmission > 0;
    m.color.set(color);
    Object.assign(m, rest);
    if (vorher !== m.transmission > 0) m.needsUpdate = true;
  }
}

export function peiSetzen(teile, teil, an) {
  for (const n of TEILE[teil].pei_teile || TEILE[teil].teile) { const p = teile[n]?.material.userData.pei; if (p) p.value = an ? 1 : 0; }
}

export function fuzzySetzen(teile, teil, an) {
  for (const n of TEILE[teil].teile) { const f = teile[n]?.material.userData.fuzzy; if (f) f.value = an ? 1 : 0; }
}
