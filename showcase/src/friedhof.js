// Bild fuer die README (2026-12-11): die OpenRemote hat die Harmony begraben. Nachts auf dem Friedhof, Nebel,
// Mondlicht; die Remote lehnt an ihrer Schaufel neben dem frischen Grab, eine Grabkerze brennt.
// Nur zum Rendern (tools/friedhof-render.mjs), nicht Teil des Showcase.
import * as THREE from "three";
import { EffectComposer } from "three/addons/postprocessing/EffectComposer.js";
import { RenderPass } from "three/addons/postprocessing/RenderPass.js";
import { UnrealBloomPass } from "three/addons/postprocessing/UnrealBloomPass.js";
import { OutputPass } from "three/addons/postprocessing/OutputPass.js";
import { ShaderPass } from "three/addons/postprocessing/ShaderPass.js";
import { VignetteShader } from "three/addons/shaders/VignetteShader.js";
import { BokehPass } from "three/addons/postprocessing/BokehPass.js";
import { RoomEnvironment } from "three/addons/environments/RoomEnvironment.js";
import { modelleLaden, farbeSetzen, fuzzySetzen, STANDARD, TEILE } from "./models.js";

const P = new URLSearchParams(location.search);
const W = +(P.get("w") || 2400), H = +(P.get("h") || 1000);

// ---------------------------------------------------------------- Zufall (fest, damit jedes Bild gleich wird)
let saat = 7;
const zufall = () => ((saat = (saat * 16807) % 2147483647) / 2147483647);
const zw = (a, b) => a + (b - a) * zufall();

// ---------------------------------------------------------------- Renderer und Szene
const renderer = new THREE.WebGLRenderer({ antialias: true, preserveDrawingBuffer: true });
renderer.setPixelRatio(1);
renderer.setSize(W, H);
renderer.outputColorSpace = THREE.SRGBColorSpace;
renderer.toneMapping = THREE.ACESFilmicToneMapping;
renderer.toneMappingExposure = 1.2;
renderer.shadowMap.enabled = true;
renderer.shadowMap.type = THREE.PCFSoftShadowMap;
document.body.appendChild(renderer.domElement);

const scene = new THREE.Scene();
const NEBEL = new THREE.Color(0x1e2648);
scene.fog = new THREE.FogExp2(NEBEL, 0.85);
const pmrem = new THREE.PMREMGenerator(renderer);
scene.environment = pmrem.fromScene(new RoomEnvironment(), 0.04).texture;
scene.environmentIntensity = 0.05;

const camera = new THREE.PerspectiveCamera(25, W / H, 0.01, 40);
const PN = (k, d) => (P.get(k) !== null ? +P.get(k) : d);
camera.position.set(PN("cx", 0.03), PN("cy", 0.085), PN("cz", 0.6));
camera.lookAt(0.05, PN("ly", 0.1), -0.05);

// ---------------------------------------------------------------- Canvas-Hilfen
function leinwand(w, h, malen) {
  const c = document.createElement("canvas");
  c.width = w; c.height = h;
  malen(c.getContext("2d"), w, h);
  return c;
}
function textur(c, wdh = 1, farbe = true) {
  const t = new THREE.CanvasTexture(c);
  if (farbe) t.colorSpace = THREE.SRGBColorSpace;
  t.wrapS = t.wrapT = THREE.RepeatWrapping;
  t.repeat.set(wdh, wdh);
  t.anisotropy = 8;
  return t;
}
function rauschen(g, w, h, n, groesse, farben) {
  for (let i = 0; i < n; i++) {
    g.fillStyle = farben[Math.floor(zufall() * farben.length)];
    const r = zw(groesse[0], groesse[1]);
    g.beginPath(); g.arc(zufall() * w, zufall() * h, r, 0, 7); g.fill();
  }
}

// ---------------------------------------------------------------- Himmel, Mond, Sterne
{
  const himmel = new THREE.Mesh(new THREE.SphereGeometry(30, 64, 32), new THREE.ShaderMaterial({
    side: THREE.BackSide, depthWrite: false, fog: false,
    uniforms: { mond: { value: new THREE.Vector3(-0.3, 0.17, -1).normalize() } },
    vertexShader: "varying vec3 v; void main(){ v = normalize(position); gl_Position = projectionMatrix*modelViewMatrix*vec4(position,1.); }",
    fragmentShader: `varying vec3 v; uniform vec3 mond;
      float hs(vec2 p){ return fract(sin(dot(p, vec2(127.1,311.7)))*43758.5453); }
      float rn(vec2 p){ vec2 i=floor(p), f=fract(p); f=f*f*(3.-2.*f);
        return mix(mix(hs(i),hs(i+vec2(1,0)),f.x), mix(hs(i+vec2(0,1)),hs(i+vec2(1,1)),f.x), f.y); }
      float fbm(vec2 p){ float a=.5, s=0.; for(int i=0;i<6;i++){ s+=a*rn(p); p=p*2.03+vec2(1.7,9.2); a*=.5; } return s; }
      void main(){
        float h = clamp(v.y*2.2, 0., 1.);
        vec3 c = mix(vec3(0.016,0.024,0.08), vec3(0.003,0.004,0.016), h);
        float m = max(dot(v, mond), 0.);
        c += vec3(0.30,0.38,0.70)*pow(m, 60.)*0.9 + vec3(0.10,0.14,0.32)*pow(m, 8.)*0.3;
        // Sterne
        vec3 g = floor(v*420.); float st = hs(g.xy + g.z*7.13);
        c += vec3(0.75,0.8,1.0) * step(0.9975, st) * (0.4 + 0.6*hs(g.yz)) * smoothstep(0.05, 0.3, v.y);
        // Wolken: Schicht ueber dem Horizont, Raender zum Mond hin silbern
        vec2 q = v.xz / (v.y + 0.12) * 0.9;
        float n = fbm(q*1.6 + vec2(3.1, 1.3));
        float d = smoothstep(0.48, 0.78, n) * smoothstep(0.0, 0.10, v.y) * (1. - smoothstep(0.55, 0.9, v.y));
        float rand = smoothstep(0.48, 0.6, n) - smoothstep(0.6, 0.78, n);
        d *= 1. - smoothstep(0.955, 0.99, m) * 0.9;   // Luecke um den Mond
        vec3 wolke = vec3(0.016,0.021,0.045) + vec3(0.5,0.6,1.0)*(pow(m, 60.)*0.3 + pow(m, 10.)*0.05);
        c = mix(c, wolke, d*0.92);
        c += vec3(0.7,0.8,1.0) * rand * pow(m, 30.) * 0.7;
        gl_FragColor = vec4(c, 1.);
      }`,
  }));
  scene.add(himmel);
  // Mond: heller Kreis mit Hof (als Sprite, leuchtet im Bloom)
  const mondTex = textur(leinwand(512, 512, (g) => {
    const r = g.createRadialGradient(256, 256, 0, 256, 256, 256);
    r.addColorStop(0, "rgba(255,250,232,1)"); r.addColorStop(0.17, "rgba(250,246,226,1)"); r.addColorStop(0.19, "rgba(190,205,255,0.35)");
    r.addColorStop(0.45, "rgba(120,140,220,0.08)"); r.addColorStop(1, "rgba(0,0,0,0)");
    g.fillStyle = r; g.fillRect(0, 0, 512, 512);
    g.save(); g.beginPath(); g.arc(256, 256, 43, 0, 7); g.clip();   // Mare und Krater
    for (let i = 0; i < 260; i++) { g.globalAlpha = zw(0.03, 0.09); g.fillStyle = zufall() < 0.5 ? "#7d8399" : "#a2a6b8"; g.beginPath(); g.arc(zw(212, 300), zw(212, 300), zw(1, 9), 0, 7); g.fill(); }
    g.globalAlpha = 0.16; g.fillStyle = "#7a8096";
    for (const [x, y, s] of [[232, 240, 16], [270, 258, 12], [248, 280, 9], [284, 232, 7], [262, 226, 6]]) { g.beginPath(); g.arc(x, y, s, 0, 7); g.fill(); }
    g.restore();
  }));
  const mond = new THREE.Sprite(new THREE.SpriteMaterial({ map: mondTex, fog: false, depthWrite: false, toneMapped: false, color: 0xffffff }));
  mond.position.copy(new THREE.Vector3(-0.3, 0.17, -1).normalize().multiplyScalar(25));
  mond.scale.setScalar(8);
  mond.material.color.setRGB(PN("mondhell", 1.4), PN("mondhell", 1.4) * 0.97, PN("mondhell", 1.4) * 0.9);   // heller als die Wolken (HDR, vor dem Tonemapping)
  scene.add(mond);
}

// ---------------------------------------------------------------- Licht
scene.add(new THREE.HemisphereLight(0x4a5a98, 0x0a0c10, 0.4));
const mondlicht = new THREE.DirectionalLight(0xb4c4ff, 3.0);   // von hinten links: Kanten und lange Schatten
mondlicht.position.set(-0.9, 0.55, -1.6);
mondlicht.castShadow = true;
mondlicht.shadow.mapSize.set(4096, 4096);
Object.assign(mondlicht.shadow.camera, { left: -0.6, right: 0.6, top: 0.6, bottom: -0.6, near: 0.1, far: 5 });
mondlicht.shadow.bias = -0.0003;
mondlicht.shadow.normalBias = 0.0015;
mondlicht.shadow.radius = 5;
scene.add(mondlicht);
const fuell = new THREE.DirectionalLight(0x6f7fc0, 0.45);   // schwaches Licht von vorn, damit die Front nicht schwarz ist
fuell.position.set(0.6, 0.35, 1.2);
scene.add(fuell);

// ---------------------------------------------------------------- Boden mit Gras
const bodenTex = textur(leinwand(1024, 1024, (g, w, h) => {
  g.fillStyle = "#1a2418"; g.fillRect(0, 0, w, h);
  rauschen(g, w, h, 9000, [1, 4], ["#22301f", "#141c13", "#2a3826", "#1d2a1b", "#2b2a20"]);
  rauschen(g, w, h, 600, [3, 9], ["rgba(40,34,26,0.5)", "rgba(16,20,14,0.6)"]);
}), 6);
const bodenRau = textur(leinwand(512, 512, (g, w, h) => { g.fillStyle = "#e8e8e8"; g.fillRect(0, 0, w, h); rauschen(g, w, h, 5000, [1, 3], ["#ffffff", "#b0b0b0"]); }), 6, false);
const bodenGeo = new THREE.PlaneGeometry(14, 14, 220, 220);
bodenGeo.rotateX(-Math.PI / 2);
{
  const p = bodenGeo.attributes.position;
  for (let i = 0; i < p.count; i++) {
    const x = p.getX(i), z = p.getZ(i), d = Math.hypot(x, z);
    p.setY(i, (Math.sin(x * 1.7) * Math.cos(z * 1.3) * 0.04 + Math.sin(x * 5.1 + z * 3.7) * 0.008) * Math.min(1, d / 0.8) + Math.max(0, d - 3.2) * (0.05 + 0.035 * Math.sin(x * 0.9 + 1.3) + 0.02 * Math.sin(x * 2.3)));
  }
  bodenGeo.computeVertexNormals();
}
const boden = new THREE.Mesh(bodenGeo, new THREE.MeshStandardMaterial({ map: bodenTex, roughnessMap: bodenRau, roughness: 1, metalness: 0 }));
boden.receiveShadow = true;
scene.add(boden);
const hoehe = () => 0;   // vorn ist der Boden flach (siehe Faktor oben)

// Grashalme: schmale, gebogene Dreiecke als InstancedMesh
{
  const halm = new THREE.BufferGeometry();
  const v = [], idx = [];
  const seg = 4;
  for (let i = 0; i <= seg; i++) {
    const t = i / seg, b = 0.0009 * (1 - t * 0.9);
    v.push(-b, t, t * t * 0.25, b, t, t * t * 0.25);
  }
  for (let i = 0; i < seg; i++) { const a = i * 2; idx.push(a, a + 1, a + 2, a + 1, a + 3, a + 2); }
  halm.setAttribute("position", new THREE.Float32BufferAttribute(v, 3));
  halm.setIndex(idx);
  halm.computeVertexNormals();
  const mat = new THREE.MeshStandardMaterial({ color: 0x5f7a52, side: THREE.DoubleSide, emissive: 0x0a120e, roughness: 0.38, metalness: 0 });   // Tau: Glanzlichter im Mond
  const n = 60000;
  const gras = new THREE.InstancedMesh(halm, mat, n);
  const m = new THREE.Matrix4(), q = new THREE.Quaternion(), s = new THREE.Vector3(), pos = new THREE.Vector3(), farbe = new THREE.Color();
  let k = 0;
  for (let i = 0; i < n * 3 && k < n; i++) {
    const x = zw(-1.3, 1.3), z = zw(-1.6, 0.55);
    if (Math.abs(x - 0.0) < 0.075 && z > -0.2 && z < 0.16) continue;   // auf dem Grab waechst noch nichts
    const r = Math.hypot(x * 0.9, z + 0.05);
    if (r > 1.6 * zufall() + 0.2) continue;
    pos.set(x, 0, z);
    q.setFromEuler(new THREE.Euler(zw(-0.25, 0.25), zw(0, 6.28), zw(-0.25, 0.25)));
    const hh = zw(0.006, 0.02) * (r < 0.3 ? 0.9 : 1.3);
    s.set(1, hh, hh);
    m.compose(pos, q, s);
    gras.setMatrixAt(k, m);
    gras.setColorAt(k, farbe.setHSL(zw(0.22, 0.32), zw(0.2, 0.4), zw(0.16, 0.3)));
    k++;
  }
  gras.count = k;
  gras.castShadow = false;
  gras.receiveShadow = true;
  scene.add(gras);
}


// Bodennebel: weiche, flache Schwaden knapp ueber dem Gras
{
  const tex = textur(leinwand(512, 256, (g, w, h) => {
    for (let i = 0; i < 60; i++) {
      const r = zw(30, 70), x = zw(r + 10, w - r - 10), y = zw(h * 0.35, h * 0.65);
      const q = g.createRadialGradient(x, y, 0, x, y, r);
      q.addColorStop(0, "rgba(175,192,240,0.07)"); q.addColorStop(1, "rgba(175,192,240,0)");
      g.fillStyle = q; g.fillRect(0, 0, w, h);
    }
  }), 1);
  tex.wrapS = tex.wrapT = THREE.ClampToEdgeWrapping;
  for (const [x, y, z, b] of [[-0.45, 0.0, -0.45, 1.0], [0.5, 0.004, -0.55, 1.0], [0.45, 0.004, -0.8, 1.3], [-0.6, 0.01, -0.85, 1.4], [-0.15, 0.006, -1.05, 1.8], [0.2, 0.02, -1.35, 2.2]]) {
    const m = new THREE.Mesh(new THREE.PlaneGeometry(b, b * 0.22), new THREE.MeshBasicMaterial({ map: tex, transparent: true, depthWrite: false, opacity: 0.85, fog: true }));
    m.position.set(x, y + 0.02, z);
    scene.add(m);
  }
}

// ---------------------------------------------------------------- Das Grab: Erdhuegel, Grabstein, Kerze
const erdeTex = textur(leinwand(1024, 1024, (g, w, h) => {
  g.fillStyle = "#3e2e21"; g.fillRect(0, 0, w, h);
  rauschen(g, w, h, 14000, [1, 4], ["#523d2b", "#2a1f16", "#47352625", "#35281c", "#5e4631"]);
  rauschen(g, w, h, 900, [3, 8], ["rgba(70,52,36,0.6)", "rgba(15,11,8,0.6)"]);
}), 2);
const erdeMat = new THREE.MeshStandardMaterial({ map: erdeTex, roughness: 1, bumpMap: erdeTex, bumpScale: 1.2 });
{
  // Huegel: gestauchte Kugel mit unebener Oberflaeche
  const geo = new THREE.SphereGeometry(1, 96, 48, 0, Math.PI * 2, 0, Math.PI / 2);
  const p = geo.attributes.position;
  for (let i = 0; i < p.count; i++) {
    const x = p.getX(i), y = p.getY(i), z = p.getZ(i);
    const st = 1 + 0.07 * Math.sin(x * 23 + z * 17) * Math.cos(z * 19) + 0.04 * Math.sin(x * 61 + z * 47);
    p.setXYZ(i, x * 0.072 * st, y * 0.034 * st, z * 0.15 * st);
  }
  geo.computeVertexNormals();
  const huegel = new THREE.Mesh(geo, erdeMat);
  huegel.position.set(0.0, -0.004, -0.02);
  huegel.castShadow = huegel.receiveShadow = true;
  scene.add(huegel);
  // Erdklumpen drumherum
  const klumpen = new THREE.IcosahedronGeometry(1, 1);
  for (let i = 0; i < 70; i++) {
    const k = new THREE.Mesh(klumpen, erdeMat);
    const a = zw(0, 6.28), r = zw(0.95, 1.5);
    k.position.set(Math.cos(a) * 0.075 * r, 0.001, -0.02 + Math.sin(a) * 0.15 * r);
    k.scale.set(zw(0.002, 0.006), zw(0.0015, 0.004), zw(0.002, 0.006));
    k.rotation.set(zw(0, 3), zw(0, 3), zw(0, 3));
    k.castShadow = k.receiveShadow = true;
    scene.add(k);
  }
}

// Grabstein: oben gerundet, Kanten gebrochen, Inschrift eingraviert (Farbe + Relief aus derselben Leinwand)
function steinLeinwand(inschrift) {
  const w = 1024, h = 1408;
  const farbe = leinwand(w, h, (g) => {
    g.fillStyle = "#77787c"; g.fillRect(0, 0, w, h);
    rauschen(g, w, h, 60000, [0.6, 1.8], ["#6c6d71", "#808186", "#5f6064", "#8a8b8f", "#6f7173"]);
    rauschen(g, w, h, 90, [10, 40], ["rgba(60,70,52,0.07)", "rgba(40,44,38,0.08)", "rgba(120,120,110,0.05)"]);   // Flechten, Flecken
    // Moos unten
    const m = g.createLinearGradient(0, h, 0, h * 0.72);
    m.addColorStop(0, "rgba(40,58,30,0.75)"); m.addColorStop(1, "rgba(40,58,30,0)");
    g.fillStyle = m; g.fillRect(0, h * 0.7, w, h * 0.3);
    if (inschrift) inschrift(g, w, h, "rgba(28,28,32,0.92)");
  });
  const relief = leinwand(w, h, (g) => {
    g.fillStyle = "#ffffff"; g.fillRect(0, 0, w, h);
    rauschen(g, w, h, 20000, [1, 3], ["#f0f0f0", "#e2e2e2", "#ffffff"]);
    if (inschrift) inschrift(g, w, h, "#000000");
  });
  return { farbe, relief };
}
function grabstein(breite, hoeheS, tiefe, inschrift, bogen = true) {
  const s = new THREE.Shape();
  const b = breite / 2, r = bogen ? b : 0.004;
  s.moveTo(-b, 0); s.lineTo(b, 0); s.lineTo(b, hoeheS - r);
  if (bogen) s.absarc(0, hoeheS - r, b, 0, Math.PI, false);
  else { s.quadraticCurveTo(b, hoeheS, b - r, hoeheS); s.lineTo(-b + r, hoeheS); s.quadraticCurveTo(-b, hoeheS, -b, hoeheS - r); }
  s.lineTo(-b, 0);
  const geo = new THREE.ExtrudeGeometry(s, { depth: tiefe, bevelEnabled: true, bevelThickness: 0.0025, bevelSize: 0.0025, bevelSegments: 4, curveSegments: 48 });
  geo.translate(0, 0, -tiefe / 2);
  // UV der Vorderseite: x/y auf 0..1 der Steinflaeche
  const p = geo.attributes.position, uv = geo.attributes.uv;
  for (let i = 0; i < p.count; i++) uv.setXY(i, (p.getX(i) + b) / breite, p.getY(i) / hoeheS);
  const { farbe, relief } = steinLeinwand(inschrift);
  const mat = new THREE.MeshStandardMaterial({ map: textur(farbe), bumpMap: textur(relief, 1, false), bumpScale: 3.5, roughness: 0.92, metalness: 0 });
  const m = new THREE.Mesh(geo, mat);
  m.castShadow = m.receiveShadow = true;
  return m;
}
// Grabkerze: rotes Glas, Flamme, warmes Licht
{
  const kerze = new THREE.Group();
  const glas = new THREE.Mesh(new THREE.CylinderGeometry(0.0095, 0.0085, 0.03, 32, 1, true),
    new THREE.MeshPhysicalMaterial({ color: 0xb01818, roughness: 0.25, transmission: 0, transparent: true, opacity: 0.72, emissive: 0xff3a10, emissiveIntensity: 0.55, side: THREE.DoubleSide }));
  glas.position.y = 0.015;
  const deckel = new THREE.Mesh(new THREE.TorusGeometry(0.0091, 0.0012, 8, 32), new THREE.MeshStandardMaterial({ color: 0xc9a44a, metalness: 0.9, roughness: 0.35 }));
  deckel.rotation.x = Math.PI / 2; deckel.position.y = 0.0302;
  const flamme = new THREE.Mesh(new THREE.SphereGeometry(0.0028, 16, 12), new THREE.MeshBasicMaterial({ color: 0xffd27a, toneMapped: false }));
  flamme.scale.set(1, 2.3, 1); flamme.position.y = 0.025;
  // warmer Hof um die Flamme (leuchtet im Bloom)
  const hof = new THREE.Sprite(new THREE.SpriteMaterial({ map: textur(leinwand(256, 256, (g) => {
    const r = g.createRadialGradient(128, 128, 0, 128, 128, 128);
    r.addColorStop(0, "rgba(255,190,110,0.9)"); r.addColorStop(0.2, "rgba(255,130,50,0.35)"); r.addColorStop(1, "rgba(255,90,20,0)");
    g.fillStyle = r; g.fillRect(0, 0, 256, 256);
  })), blending: THREE.AdditiveBlending, depthWrite: false, toneMapped: false, transparent: true, opacity: 0.7 }));
  hof.scale.setScalar(0.07); hof.position.y = 0.026;
  kerze.add(glas, deckel, flamme, hof);
  kerze.position.set(-0.048, 0.0, -0.13);
  scene.add(kerze);
  const licht = new THREE.PointLight(0xff8a3a, PN("kerze", 0.11), 0.9, 1.5);
  licht.position.set(-0.048, 0.03, -0.13);
  licht.castShadow = true;
  licht.shadow.mapSize.set(1024, 1024);
  licht.shadow.bias = -0.002;
  scene.add(licht);
}

// ---------------------------------------------------------------- Irrlichter: feine schwebende Lichtpunkte
{
  const fleck = textur(leinwand(64, 64, (g) => {
    const r = g.createRadialGradient(32, 32, 0, 32, 32, 32);
    r.addColorStop(0, "rgba(255,255,255,1)"); r.addColorStop(0.25, "rgba(255,255,255,0.5)"); r.addColorStop(1, "rgba(255,255,255,0)");
    g.fillStyle = r; g.fillRect(0, 0, 64, 64);
  }));
  const wolke = (n, farbe, mitte, streu, groesse) => {
    const pos = [];
    for (let i = 0; i < n; i++) pos.push(mitte[0] + zw(-streu[0], streu[0]), mitte[1] + zw(0, streu[1]) ** 1.4 / streu[1] ** 0.4, mitte[2] + zw(-streu[2], streu[2]));
    const geo = new THREE.BufferGeometry();
    geo.setAttribute("position", new THREE.Float32BufferAttribute(pos, 3));
    scene.add(new THREE.Points(geo, new THREE.PointsMaterial({ map: fleck, color: farbe, size: groesse, sizeAttenuation: true, transparent: true,
      depthWrite: false, blending: THREE.AdditiveBlending, toneMapped: false, fog: false, opacity: 0.9 })));
  };
  wolke(PN("irr", 60), 0x9fc0ff, [0.0, 0.005, -0.55], [0.6, 0.14, 0.3], 0.004);   // hinter dem Grab
  wolke(18, 0xffa860, [-0.045, 0.02, -0.12], [0.05, 0.07, 0.04], 0.0022);   // Funken ueber der Kerze
}

// ---------------------------------------------------------------- Hintergrund: alte Steine, Kreuze, kahler Baum
{
  const reihe = [
    [-0.55, -0.9, 0.12, 0.16, true, 0.1], [-0.25, -1.25, 0.1, 0.13, false, -0.08], [0.3, -1.05, 0.11, 0.15, true, 0.15],
    [0.6, -0.75, 0.1, 0.12, false, -0.2], [-0.9, -1.5, 0.13, 0.17, true, 0.05], [0.95, -1.6, 0.12, 0.15, true, 0.2], [0.05, -2.0, 0.1, 0.14, true, -0.1],
  ];
  for (const [x, z, b, h, bogen, kipp] of reihe) {
    const s = grabstein(b, h, 0.02, null, bogen);
    s.position.set(x, -0.01, z);
    s.rotation.set(zw(-0.12, 0.05), zw(-0.4, 0.4), kipp);
    scene.add(s);
  }
  // Holzkreuze
  const holz = new THREE.MeshStandardMaterial({ color: 0x3a2c20, roughness: 0.95 });
  for (const [x, z, r] of [[-0.42, -0.55, 0.12], [0.48, -1.35, -0.15], [-0.7, -2.2, 0.05]]) {
    const k = new THREE.Group();
    const a = new THREE.Mesh(new THREE.BoxGeometry(0.008, 0.15, 0.008), holz); a.position.y = 0.075;
    const q = new THREE.Mesh(new THREE.BoxGeometry(0.07, 0.008, 0.008), holz); q.position.y = 0.11;
    k.add(a, q); k.position.set(x, 0, z); k.rotation.set(0, zw(-0.5, 0.5), r);
    k.traverse((o) => { o.castShadow = true; });
    scene.add(k);
  }
  // Kahler Baum: rekursive Aeste
  const rinde = new THREE.MeshStandardMaterial({ color: 0x15130f, roughness: 1 });
  const ast = (start, richtung, laenge, dicke, tiefe) => {
    const ende = start.clone().add(richtung.clone().multiplyScalar(laenge));
    const geo = new THREE.CylinderGeometry(dicke * 0.62, dicke, laenge, 7);
    const m = new THREE.Mesh(geo, rinde);
    m.position.copy(start).lerp(ende, 0.5);
    m.quaternion.setFromUnitVectors(new THREE.Vector3(0, 1, 0), richtung.clone().normalize());
    m.castShadow = true;
    scene.add(m);
    if (tiefe <= 0) return;
    const n = tiefe > 5 ? 2 : 3;
    for (let i = 0; i < n; i++) {
      const d = richtung.clone().add(new THREE.Vector3(zw(-1.1, 1.1), zw(-0.05, 0.45), zw(-0.7, 0.7))).normalize();
      ast(ende, d, laenge * zw(0.62, 0.8), dicke * 0.62, tiefe - 1);
    }
  };
  ast(new THREE.Vector3(0.5, -0.02, -1.25), new THREE.Vector3(-0.25, 1, 0.1).normalize(), 0.16, 0.014, 8);
}

// ---------------------------------------------------------------- Schaufel
function schaufel() {
  // Masse: Blatt 0..0.065 (Spitze unten bei 0), Tuelle bis 0.08, Stiel bis 0.235, D-Griff darueber
  const g = new THREE.Group();
  const holzTex = textur(leinwand(64, 512, (c, w, h) => { c.fillStyle = "#9a7048"; c.fillRect(0, 0, w, h); for (let i = 0; i < 40; i++) { c.strokeStyle = i % 2 ? "rgba(70,45,24,0.45)" : "rgba(190,150,100,0.3)"; c.lineWidth = zw(1, 3); c.beginPath(); const x = zw(0, w); c.moveTo(x, 0); c.bezierCurveTo(x + zw(-6, 6), h / 3, x + zw(-6, 6), h * 2 / 3, x + zw(-4, 4), h); c.stroke(); } }));
  const holz = new THREE.MeshStandardMaterial({ map: holzTex, roughness: 0.62 });
  const stiel = new THREE.Mesh(new THREE.CylinderGeometry(0.0034, 0.0038, 0.16, 20), holz);
  stiel.position.y = 0.075 + 0.08;
  const griff = new THREE.Mesh(new THREE.TorusGeometry(0.011, 0.0025, 12, 28, Math.PI), holz);
  griff.position.y = 0.235;
  const quer = new THREE.Mesh(new THREE.CylinderGeometry(0.0026, 0.0026, 0.022, 12), holz);
  quer.rotation.z = Math.PI / 2; quer.position.y = 0.235 + 0.011;
  const s = new THREE.Shape();
  s.moveTo(-0.022, 0.06); s.lineTo(0.022, 0.06); s.lineTo(0.023, 0.016); s.quadraticCurveTo(0.014, -0.002, 0, -0.004); s.quadraticCurveTo(-0.014, -0.002, -0.023, 0.016); s.lineTo(-0.022, 0.06);
  const bgeo = new THREE.ExtrudeGeometry(s, { depth: 0.0012, bevelEnabled: true, bevelThickness: 0.0004, bevelSize: 0.0004, bevelSegments: 2, curveSegments: 24 });
  const bp = bgeo.attributes.position, buv = bgeo.attributes.uv;
  for (let i = 0; i < bp.count; i++) { bp.setZ(i, bp.getZ(i) - 0.0006 + (bp.getX(i) / 0.023) ** 2 * 0.005); buv.setXY(i, (bp.getX(i) + 0.023) / 0.046, (bp.getY(i) + 0.004) / 0.064); }
  bgeo.computeVertexNormals();
  const stahl = new THREE.MeshStandardMaterial({ metalness: 0.8, roughness: 0.42,
    map: textur(leinwand(256, 256, (c, w, h) => { c.fillStyle = "#9aa0a8"; c.fillRect(0, 0, w, h); rauschen(c, w, h, 3000, [1, 3], ["#7d8085", "#b0b5bb", "#6a5a48"]); const r = c.createLinearGradient(0, h, 0, h * 0.3); r.addColorStop(0, "rgba(70,52,36,0.97)"); r.addColorStop(1, "rgba(70,52,36,0)"); c.fillStyle = r; c.fillRect(0, 0, w, h); })) });
  const blatt = new THREE.Mesh(bgeo, stahl);
  const tuelle = new THREE.Mesh(new THREE.CylinderGeometry(0.0044, 0.0065, 0.022, 16), stahl);
  tuelle.position.y = 0.069;
  quer.position.y = 0.236; quer.scale.set(1.25, 1.3, 1.25);
  g.add(stiel, quer, blatt, tuelle);
  for (let i = 0; i < 10; i++) {   // Erde auf dem Blatt
    const k = new THREE.Mesh(new THREE.IcosahedronGeometry(1, 1), erdeMat);
    k.position.set(zw(-0.015, 0.015), zw(0.006, 0.03), 0.0045);
    k.scale.set(zw(0.002, 0.005), zw(0.002, 0.004), zw(0.0015, 0.003));
    g.add(k);
  }
  g.traverse((o) => { if (o.isMesh) { o.castShadow = true; o.receiveShadow = true; } });
  return g;
}

// ---------------------------------------------------------------- Display der Remote: Nacht, Kerze, Uhrzeit
function displayTextur() {
  const S = 3, B = 240, Hh = 320;
  const c = leinwand(B * S, Hh * S, (g) => {
    g.scale(S, S);
    g.fillStyle = "#07080c"; g.fillRect(0, 0, B, Hh);
    g.fillStyle = "#8B94A3"; g.font = "12px Audiowide"; g.textAlign = "center";
    g.fillText("00:00", B / 2, 30);
    // Kerze
    const x = B / 2, y = 205;
    g.fillStyle = "#e9e2cf"; g.fillRect(x - 16, y - 60, 32, 92);
    g.fillStyle = "#d9d1bb"; g.fillRect(x + 6, y - 60, 10, 92);
    g.fillStyle = "#2a2a2a"; g.fillRect(x - 1, y - 72, 2, 12);
    const fl = g.createRadialGradient(x, y - 86, 2, x, y - 86, 46);
    fl.addColorStop(0, "rgba(255,214,120,0.55)"); fl.addColorStop(1, "rgba(255,160,60,0)");
    g.fillStyle = fl; g.beginPath(); g.arc(x, y - 86, 46, 0, 7); g.fill();
    g.fillStyle = "#ffcf6a"; g.beginPath(); g.ellipse(x, y - 84, 7, 16, 0, 0, 7); g.fill();
    g.fillStyle = "#fff4d0"; g.beginPath(); g.ellipse(x, y - 80, 3, 7, 0, 0, 7); g.fill();
    g.fillStyle = "#F1F3F5"; g.font = "15px Audiowide";
    g.fillText("R.I.P.", B / 2, 280);
    g.fillStyle = "#8B94A3"; g.font = "10px Audiowide";
    g.fillText("Harmony", B / 2, 298);
  });
  const t = new THREE.CanvasTexture(c);
  t.colorSpace = THREE.SRGBColorSpace;
  return t;
}

function hauptstein() {
  const stein = grabstein(0.11, 0.15, 0.022, (g, w, h, f) => {
    g.fillStyle = f; g.textAlign = "center"; g.textBaseline = "middle";
    // Kreuz
    g.fillRect(w / 2 - 9, 150, 18, 150); g.fillRect(w / 2 - 50, 195, 100, 18);
    g.letterSpacing = "18px"; g.font = "600 150px 'Open Sans'"; g.fillText("HARMONY", w / 2, 540);
    g.letterSpacing = "6px"; g.font = "300 88px 'Open Sans'"; g.fillText("† 2021", w / 2, 730);
    g.letterSpacing = "14px"; g.font = "300 70px 'Open Sans'"; g.fillText("R.I.P.", w / 2, 910);
  });
  stein.position.set(0.0, -0.003, -0.185);
  stein.rotation.set(-0.06, 0.04, 0.025);
  scene.add(stein);
  // Sockel
  const sockel = new THREE.Mesh(new THREE.BoxGeometry(0.13, 0.012, 0.04), stein.material.clone());
  sockel.material.map = sockel.material.map.clone(); sockel.material.map.repeat.set(0.3, 0.05);
  sockel.position.set(0, 0.002, -0.185);
  sockel.castShadow = sockel.receiveShadow = true;
  scene.add(sockel);
}

// ---------------------------------------------------------------- Laden und Anordnen
async function los() {
  const basis = "./";
  const faces = [new FontFace("Audiowide", "url(./fonts/Audiowide-Regular.ttf)")];
  for (const f of faces) { await f.load(); document.fonts.add(f); }
  await document.fonts.load("600 100px 'Open Sans'"); await document.fonts.load("300 100px 'Open Sans'");
  hauptstein();
  const display = { textur: displayTextur() };
  const { remote, teile } = await modelleLaden(basis, display);
  for (const [k, v] of Object.entries(STANDARD)) {
    if (!TEILE[k]) continue;
    if (v.farbe && v.farbe !== "original" && !TEILE[k].wie) farbeSetzen(teile, k, v.farbe);
    if (TEILE[k].fuzzy) fuzzySetzen(teile, k, !!v.fuzzy);
  }
  remote.traverse((o) => { if (o.isMesh && o.material?.name !== "platine_glas") o.castShadow = true; });
  // Im Mondlicht erzeugen glaenzende Tasten grelle Lichtpunkte, die im Bloom ausfransen: fuers Bild etwas matter
  remote.traverse((o) => { const m = o.material; if (o.isMesh && m?.isMeshPhysicalMaterial && /tast/.test(m.name)) { m.clearcoat = Math.min(m.clearcoat, 0.15); m.roughness = Math.max(m.roughness, 0.55); } });

  // Schaufel steckt rechts neben dem Grab in der Erde, die Remote lehnt sich mit der Oberkante an den Stiel -
  // nach getaner Arbeit
  const box = new THREE.Box3().setFromObject(remote);
  const groesse = box.getSize(new THREE.Vector3());
  window.__box = [box.min.toArray(), box.max.toArray()];
  remote.position.set(-(box.min.x + box.max.x) / 2, -box.min.y, -(box.min.z + box.max.z) / 2);
  const halter = new THREE.Group();
  halter.add(remote);
  const SX = +(P.get("sx") || 0.085), RX = +(P.get("rx") || 0.148);
  const sch = schaufel();
  sch.position.set(SX, -0.012, 0.0);
  sch.rotation.set(0.0, -0.5, -0.1);
  scene.add(sch);
  halter.position.set(RX, 0.0, 0.012);
  halter.rotation.set(-0.02, -0.38, +(P.get("rz") || 0.14));
  scene.add(halter);
  // Kantenlicht von hinten rechts fuer Remote und Schaufel
  const kante = new THREE.DirectionalLight(0x9fb4ff, PN("kante", 2.6));
  kante.position.set(0.9, 0.5, -1.0);
  kante.target.position.set(0.1, 0.05, 0);
  scene.add(kante, kante.target);
  // Lichtkegel von vorn oben: hebt Grab, Schaufel und Remote aus der Nacht heraus
  const spot = new THREE.SpotLight(0xc4d0ff, PN("spot", 1.8), 3, 0.30, 0.85, 1.2);
  spot.position.set(-0.3, 0.8, 0.6);
  spot.target.position.set(0.06, 0.06, -0.08);
  spot.castShadow = true;
  spot.shadow.mapSize.set(2048, 2048);
  spot.shadow.bias = -0.0004; spot.shadow.radius = 6;
  scene.add(spot, spot.target);

  // Das Display wirft kaltes Licht auf Schaufel und Erde
  scene.updateMatrixWorld(true);
  const dpos = teile.remote_display_bild.getWorldPosition(new THREE.Vector3());
  const dnorm = new THREE.Vector3(0, 0, 1).transformDirection(teile.remote_display_bild.matrixWorld);
  const dlicht = new THREE.PointLight(0xcfe0ff, PN("dl", 0), 0.4, 1.5);
  dlicht.position.copy(dpos).addScaledVector(dnorm, 0.015);
  scene.add(dlicht);

  // Bloom fuer Display, Kerze und Mond
  const composer = new EffectComposer(renderer);
  composer.setPixelRatio(1);
  composer.setSize(W, H);
  composer.addPass(new RenderPass(scene, camera));
  const ziel = new THREE.Vector3(0.06, 0.07, -0.09);
  const bokeh = new BokehPass(scene, camera, { focus: camera.position.distanceTo(ziel), aperture: PN("ap", 0), maxblur: PN("mb", 0.0022) });
  if (PN("ap", 0) > 0) composer.addPass(bokeh);
  composer.addPass(new UnrealBloomPass(new THREE.Vector2(W, H), PN("bloom", 0.8), PN("br", 0.3), PN("bs", 1.0)));
  // Lichtstrahlen vom Mond durch die Wolken (radiale Verwischung der hellen Stellen um den Mond)
  const mondPos = new THREE.Vector3(-0.3, 0.17, -1).normalize().multiplyScalar(25).add(camera.position).project(camera);
  composer.addPass(new ShaderPass({
    uniforms: { tDiffuse: { value: null }, sonne: { value: new THREE.Vector2((mondPos.x + 1) / 2, (mondPos.y + 1) / 2) }, staerke: { value: PN("rays", 0.35) }, seite: { value: W / H } },
    vertexShader: "varying vec2 vUv; void main(){ vUv = uv; gl_Position = projectionMatrix*modelViewMatrix*vec4(position,1.); }",
    fragmentShader: `uniform sampler2D tDiffuse; uniform vec2 sonne; uniform float staerke, seite; varying vec2 vUv;
      void main(){
        vec3 c = texture2D(tDiffuse, vUv).rgb;
        vec2 d = (vUv - sonne) / 96.; vec2 uv = vUv; float zerfall = 1.; vec3 summe = vec3(0.);
        for (int i = 0; i < 96; i++) {
          uv -= d;
          vec3 s = texture2D(tDiffuse, uv).rgb;
          vec2 a = (uv - sonne) * vec2(seite, 1.);
          float nah = 1. - smoothstep(0.02, 0.3, length(a));
          summe += max(dot(s, vec3(0.3, 0.5, 0.2)) - 0.5, 0.) * zerfall * nah;
          zerfall *= 0.982;
        }
        gl_FragColor = vec4(c + summe / 96. * staerke * vec3(0.55, 0.68, 1.0), 1.);
      }`,
  }));
  composer.addPass(new OutputPass());
  // Farbgebung wie im Kino: kuehle Schatten, warme Lichter, etwas Kontrast und Korn
  composer.addPass(new ShaderPass({
    uniforms: { tDiffuse: { value: null }, korn: { value: PN("korn", 0.025) } },
    vertexShader: "varying vec2 vUv; void main(){ vUv = uv; gl_Position = projectionMatrix*modelViewMatrix*vec4(position,1.); }",
    fragmentShader: `uniform sampler2D tDiffuse; uniform float korn; varying vec2 vUv;
      float hs(vec2 p){ return fract(sin(dot(p, vec2(12.9898,78.233)))*43758.5453); }
      void main(){
        vec3 c = texture2D(tDiffuse, vUv).rgb;
        float l = dot(c, vec3(0.2126, 0.7152, 0.0722));
        c += mix(vec3(-0.01, 0.012, 0.035), vec3(0.03, 0.008, -0.02), smoothstep(0.15, 0.7, l));
        c = mix(vec3(l), c, 1.12);
        c = c * c * (3. - 2. * c) * 0.35 + c * 0.65;   // sanfte S-Kurve
        c += (hs(vUv * 1731.) - 0.5) * korn;
        gl_FragColor = vec4(clamp(c, 0., 1.), 1.);
      }`,
  }));
  const vig = new ShaderPass(VignetteShader); vig.uniforms.offset.value = PN("vo", 1.05); vig.uniforms.darkness.value = PN("vd", 1.2); composer.addPass(vig);
  composer.render();
  window.__fertig = true;
  window.__neu = () => composer.render();
  window.__s = { scene, camera, halter, sch, renderer, THREE };
}
los().catch((e) => { document.title = "FEHLER " + e.message; console.error(e); window.__fehler = String(e.stack || e); });
