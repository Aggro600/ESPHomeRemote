#!/usr/bin/env python3
"""Erzeugt src/filamente.js: alle einfarbigen PLA- und PETG-Filamente, die im Bambu-Lab-EU-Shop verkauft werden.

Quelle der Farben (Name und Code) ist die jeweilige Produktseite im Shop. Den Farbwert liefert die offizielle Farbtabelle
aus Bambu Studio (filaments_color_codes.json, Schluessel = 5-stelliger Farbcode, steht auch im Shop hinter dem Namen).
Katalog: PLA und PETG (keine CF/GF, kein TPU, keine Verlaufs- und Mehrfarb-Spulen). Welche Spulen der Showcase
anbietet, legt public/freigabe.json fest (Admin-Seite admin.html).

Aufruf: python3 tools/bambu-filamente.py [Ordner mit bereits geladenen Seiten p-<produkt>.html]
Der Shop drosselt schnelle Abrufe (HTTP 429), deshalb Pausen zwischen den Seiten.
"""
import json, os, re, sys, time, urllib.request

SHOP = "https://eu.store.bambulab.com/products/"
CODES = "https://raw.githubusercontent.com/bambulab/BambuStudio/master/resources/profiles/BBL/filament/filaments_color_codes.json"
UA = "Mozilla/5.0 (X11; Linux x86_64) AppleWebKit/537.36 Chrome/120 Safari/537.36"

# (Produktseite, Linie, Material, Oberflaeche) - Reihenfolge = Reihenfolge in der Auswahl
LINIEN = [   # Katalog fuer die Admin-Seite (admin.html); was davon im Showcase erscheint, steht in public/freigabe.json
    ("pla-basic-filament", "PLA Basic", "PLA", "basic"),
    ("pla-matte", "PLA Matte", "PLA", "matt"),
    ("pla-silk-upgrade", "PLA Silk+", "PLA", "silk"),
    ("pla-tough-upgrade", "PLA Tough+", "PLA", "basic"),
    ("pla-translucent", "PLA Translucent", "PLA", "durchscheinend"),
    ("pla-metal", "PLA Metal", "PLA", "metall"),
    ("pla-sparkle", "PLA Sparkle", "PLA", "glitzer"),
    ("pla-galaxy", "PLA Galaxy", "PLA", "glitzer"),
    ("pla-marble", "PLA Marble", "PLA", "matt"),
    ("pla-wood", "PLA Wood", "PLA", "matt"),
    ("pla-glow", "PLA Glow", "PLA", "basic"),
    ("pla-pure", "PLA Pure", "PLA", "basic"),
    ("pla-palette", "PLA Palette", "PLA", "basic"),
    ("petg-basic", "PETG Basic", "PETG", "glanz"),
    ("petg-hf", "PETG HF", "PETG", "glanz"),
    ("petg-matte", "PETG Matte", "PETG", "matt"),
    ("petg-translucent", "PETG Translucent", "PETG", "durchscheinend"),
]


def holen(url):
    req = urllib.request.Request(url, headers={"User-Agent": UA})
    with urllib.request.urlopen(req, timeout=60) as r:
        return r.geturl(), r.read().decode("utf-8", "replace")


def shopFarben(html):
    s = html.replace('\\"', '"')
    m = re.search(r'"productPropertyList":\[\{"propertyKey":"Color".*?"productPropertyValueList":(\[.*?\])\}', s)
    if not m:
        return None
    return [(re.sub(r"\s*\(\d+\)\s*$", "", v).strip(), c) for v, c in re.findall(r'"value":"([^"]+?)\s*\((\d{5})\)"', m.group(1))]


def main():
    ordner = sys.argv[1] if len(sys.argv) > 1 else None
    tabelle = {}
    for x in json.loads(urllib.request.urlopen(CODES, timeout=60).read())["data"]:
        tabelle.setdefault(x["fila_color_code"], x)
    linien, gesehen = [], set()
    for slug, name, material, oberflaeche in LINIEN:
        datei = ordner and os.path.join(ordner, f"p-{slug}.html")
        if datei and os.path.exists(datei):
            url, html = SHOP + slug, open(datei, encoding="utf-8").read()
        else:
            time.sleep(10)
            url, html = holen(SHOP + slug)
        farben = shopFarben(html) if url.rstrip("/").endswith(slug) else None   # Weiterleitung = Produkt gibt es nicht (mehr)
        if not farben:
            print(f"  {name}: nicht im Shop", file=sys.stderr)
            continue
        liste = []
        for fname, code in farben:
            e = tabelle.get(code)
            if not e or len(e["fila_color"]) != 1:
                print(f"  {name}: {fname} ({code}) ohne einzelnen Farbwert - ausgelassen", file=sys.stderr)
                continue
            if code in gesehen:
                continue
            gesehen.add(code)
            hexa = e["fila_color"][0].lstrip("#")
            hx, alpha = "#" + hexa[:6].lower(), int(hexa[6:8] or "ff", 16) / 255
            liste.append([code, fname, hx] + ([round(alpha, 2)] if alpha < 1 else []))
        print(f"  {name}: {len(liste)} Farben", file=sys.stderr)
        linien.append({"id": slug, "name": name, "material": material, "oberflaeche": oberflaeche, "farben": liste})
    stand = time.strftime("%Y-%m-%d")
    js = ("// Erzeugt von tools/bambu-filamente.py am " + stand + " - nicht von Hand aendern.\n"
          "// Einfarbige PLA- und PETG-Filamente aus dem Bambu-Lab-EU-Shop; Farbe je Spule: [Code, Name, Hex, Deckkraft?]\n"
          f"export const FILAMENT_STAND = \"{stand}\";\n"
          "export const LINIEN = " + json.dumps(linien, ensure_ascii=False, indent=1) + ";\n")
    ziel = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "src", "filamente.js")
    open(ziel, "w", encoding="utf-8").write(js)
    print(f"{ziel}: {sum(len(l['farben']) for l in linien)} Farben in {len(linien)} Linien", file=sys.stderr)


main()
