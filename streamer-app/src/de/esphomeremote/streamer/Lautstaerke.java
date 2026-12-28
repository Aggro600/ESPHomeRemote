package de.esphomeremote.streamer;

import android.accessibilityservice.AccessibilityService;
import android.animation.ValueAnimator;
import android.content.Context;
import android.content.Intent;
import android.graphics.Canvas;
import android.graphics.Color;
import android.graphics.LinearGradient;
import android.graphics.Paint;
import android.graphics.Path;
import android.graphics.PixelFormat;
import android.graphics.RectF;
import android.graphics.Shader;
import android.graphics.Typeface;
import android.os.Bundle;
import android.os.Handler;
import android.os.Looper;
import android.util.DisplayMetrics;
import android.util.Log;
import android.view.Gravity;
import android.view.View;
import android.view.WindowManager;
import android.view.animation.AccelerateInterpolator;
import android.view.animation.DecelerateInterpolator;

// Lautstaerke-Leiste (2026-12-27, App 1.32, Nutzer: "auf dem Fernseher anzeigen, welche Lautstaerke ich gerade einstelle
// ... mit so einer Leiste, angelehnt an das 3D-Drucker-Popup"; danach "alles im Konfigurator einstellbar von a bis z,
// auch die Position").
// Stil wie die Fortschritts-Leiste im Kamera-Fenster (Camera.java #ls): dunkles Glas-Feld, feine Schrift, haarfeine
// Leiste mit 10-%-Strichen, Verlauf mit leuchtender Spitze. Nativ gezeichnet - erscheint sofort.
// Effekt wie eine Lebensleiste im Videospiel: das geaenderte Stueck leuchtet (leiser rot, lauter gruen), bleibt kurz
// stehen und laeuft dann nach. Rechts "von -> nach", Strich am Ausgangswert.
// Ein neuer Wert waehrend das Feld steht: nur der Wert gleitet, die Zeit beginnt neu.
//
// Wege:
//   am broadcast -a de.esphomeremote.streamer.LAUTSTAERKE -p de.esphomeremote.streamer --es wert 26 [--es von 20] ...
//   GET http://<streamer>:8766/lautstaerke?s=<schluessel>&wert=26&... (schnell, ~5 ms; nur mit gesetztem Schluessel
//       "settings put global esphomeremote_osd_schluessel <geheim>" - setzt die Integration). GET /version = App-Version.
// Werte (alle optional ausser wert; Zahlen auch als Text):
//   wert, von, min (0), max (100), stumm (0/1), name, einheit ("%"), ms (Anzeigedauer, 3000)
//   lage top-left|top-center|top-right|center-left|center|center-right|bottom-left|bottom-center|bottom-right
//   rx, ry (Abstand zum Rand in % des Bildschirms), breite (% der Bildschirmbreite), skala (% Groesse), deck (% Deckkraft)
//   rund (Eckenradius dp), rahmen (0/1), farbe, farbe_leiser, farbe_lauter, farbe_text (#RRGGBB)
//   effekt (0/1), stehen (ms), nachlauf (ms), vonnach (0/1), differenz (0/1: Kapsel ▲14/▼6 zwischen alt und neu, gruen/rot),
//   zaehlen (0/1: grosse Zahl zaehlt zum neuen Wert), faerben (0/1: grosse Zahl waehrend der Aenderung gruen/rot), marke (0/1), symbol (0/1), striche (0/1), titel (0/1)
//   aktion=aus, bild=1 (Test: Feld als PNG in den App-Ordner)
final class Lautstaerke {
    static final String AKTION = "de.esphomeremote.streamer.LAUTSTAERKE";
    static final int PORT = 8766;
    private static final Handler h = new Handler(Looper.getMainLooper());
    private static Feld feld;
    private static final Runnable weg = Lautstaerke::aus;
    private static Thread server;
    private static java.net.ServerSocket sock;

    // ------------------------------------------------------------------ HTTP-Empfaenger
    static void serverStart(final AccessibilityService s) {
        if (server != null) return;
        server = new Thread(() -> {
            try (java.net.ServerSocket ss = new java.net.ServerSocket(PORT, 8)) {
                sock = ss;
                while (!Thread.currentThread().isInterrupted()) {
                    try (java.net.Socket c = ss.accept()) {
                        c.setSoTimeout(1500);
                        final java.io.BufferedReader in = new java.io.BufferedReader(
                                new java.io.InputStreamReader(c.getInputStream(), java.nio.charset.StandardCharsets.UTF_8));
                        final String zeile = in.readLine();
                        int code = 404;
                        String text = "";
                        if (zeile != null && zeile.startsWith("GET /lautstaerke?")) {
                            final String q = zeile.substring(17).split(" ")[0];
                            final Intent i = new Intent(AKTION);
                            String sch = null;
                            for (String t : q.split("&")) {
                                final int g = t.indexOf('=');
                                if (g <= 0) continue;
                                final String k = t.substring(0, g), v = java.net.URLDecoder.decode(t.substring(g + 1), "UTF-8");
                                if ("s".equals(k)) sch = v; else i.putExtra(k, v);
                            }
                            final String soll = android.provider.Settings.Global.getString(s.getContentResolver(), "esphomeremote_osd_schluessel");
                            if (soll == null || soll.length() < 8 || !soll.equals(sch)) code = 403;
                            else {
                                code = 204;
                                h.post(() -> befehl(s, i));
                            }
                        } else if (zeile != null && zeile.startsWith("GET /version")) {
                            code = 200;
                            text = String.valueOf(version(s));
                        }
                        final java.io.OutputStream o = c.getOutputStream();
                        o.write(("HTTP/1.1 " + code + (code == 200 ? " OK" : code == 204 ? " No Content" : code == 403 ? " Forbidden" : " Not Found")
                                + "\r\nContent-Length: " + text.length() + "\r\nConnection: close\r\n\r\n" + text).getBytes(java.nio.charset.StandardCharsets.US_ASCII));
                        o.flush();
                    } catch (Exception ex) {
                        if (ss.isClosed()) break;
                    }
                }
            } catch (Exception ex) {
                Log.w(State.TAG, "Lautstaerke-Empfaenger: " + ex);
            }
            server = null;
        }, "Lautstaerke");
        server.setDaemon(true);
        server.start();
    }

    static void serverStopp() {
        try { if (sock != null) sock.close(); } catch (Exception ignored) { }
        sock = null;
        aus();
    }

    private static long version(Context c) {
        try { return c.getPackageManager().getPackageInfo(c.getPackageName(), 0).getLongVersionCode(); } catch (Exception e) { return 0; }
    }

    // ------------------------------------------------------------------ Werte lesen (int- oder Text-Extras)
    private static String txt(Bundle b, String k, String std) {
        final Object o = b == null ? null : b.get(k);
        return o == null ? std : String.valueOf(o).trim();
    }

    private static float zahl(Bundle b, String k, float std, float min, float max) {
        try {
            final String t = txt(b, k, null);
            if (t == null || t.isEmpty()) return std;
            return Math.max(min, Math.min(max, Float.parseFloat(t.replace(',', '.'))));
        } catch (NumberFormatException e) {
            return std;
        }
    }

    private static boolean an(Bundle b, String k, boolean std) {
        final String t = txt(b, k, null);
        if (t == null || t.isEmpty()) return std;
        return "1".equals(t) || "true".equalsIgnoreCase(t) || "on".equalsIgnoreCase(t);
    }

    private static int farbe(Bundle b, String k, int std) {
        final String t = txt(b, k, "");
        if (!t.matches("#?[0-9A-Fa-f]{6}")) return std;
        return 0xFF000000 | Integer.parseInt(t.replace("#", ""), 16);
    }

    // Stil des Felds
    static final class Stil {
        String lage = "top-center", name = "Lautsprecher", einheit = "%";
        float rx = 0, ry = 4.5f, breite = 36, skala = 100, deck = 84, rund = 15;
        boolean vertikal = false;   // 2026-12-28: senkrechte Leiste (fuellt von unten nach oben), "breite" = Laenge in % der Hoehe
        boolean rahmen = true, effekt = true, vonnach = true, differenz = true, zaehlen = true, faerben = true, marke = true, symbol = true, striche = true, titel = true;
        int farbe = 0xFF60A5FA, leiser = 0xFFF87171, lauter = 0xFF4ADE80, text = 0xFFFFFFFF;
        long stehen = 600, nachlauf = 480;

        static Stil aus(Bundle b) {
            final Stil s = new Stil();
            final String l = txt(b, "lage", s.lage);
            if (l.matches("(top|center|bottom)-(left|center|right)|center")) s.lage = l;
            s.name = txt(b, "name", s.name);
            s.vertikal = "vertikal".equals(txt(b, "ausrichtung", "horizontal"));
            s.einheit = txt(b, "einheit", s.einheit);
            s.rx = zahl(b, "rx", s.rx, 0, 45);
            s.ry = zahl(b, "ry", s.ry, 0, 45);
            s.breite = zahl(b, "breite", s.breite, 12, 95);
            s.skala = zahl(b, "skala", s.skala, 40, 250);
            s.deck = zahl(b, "deck", s.deck, 0, 100);
            s.rund = zahl(b, "rund", s.rund, 0, 40);
            s.rahmen = an(b, "rahmen", s.rahmen);
            s.effekt = an(b, "effekt", s.effekt);
            s.vonnach = an(b, "vonnach", s.vonnach);
            s.marke = an(b, "marke", s.marke);
            s.differenz = an(b, "differenz", s.differenz);
            s.zaehlen = an(b, "zaehlen", s.zaehlen);
            s.faerben = an(b, "faerben", s.faerben);
            s.symbol = an(b, "symbol", s.symbol);
            s.striche = an(b, "striche", s.striche);
            s.titel = an(b, "titel", s.titel);
            s.farbe = farbe(b, "farbe", s.farbe);
            s.leiser = farbe(b, "farbe_leiser", s.leiser);
            s.lauter = farbe(b, "farbe_lauter", s.lauter);
            s.text = farbe(b, "farbe_text", s.text);
            s.stehen = Math.round(zahl(b, "stehen", s.stehen, 0, 5000));
            s.nachlauf = Math.round(zahl(b, "nachlauf", s.nachlauf, 50, 5000));
            return s;
        }

        String schluessel() {   // was das Fenster selbst betrifft - aendert es sich, wird das Fenster neu gebaut
            return lage + "|" + rx + "|" + ry + "|" + breite + "|" + skala + "|" + vertikal;
        }
    }

    // ------------------------------------------------------------------ Anzeigen
    static void befehl(AccessibilityService s, Intent i) {
        final Bundle b = i.getExtras();
        if ("aus".equals(txt(b, "aktion", ""))) { aus(); return; }
        try {
            final float min = zahl(b, "min", 0, -1e9f, 1e9f), max = Math.max(min + 0.0001f, zahl(b, "max", 100, -1e9f, 1e9f));
            final float wert = zahl(b, "wert", min, min, max);
            final float vonRoh = zahl(b, "von", Float.NaN, -1e9f, 1e9f);
            final boolean mitVon = !Float.isNaN(vonRoh) && vonRoh >= min && vonRoh <= max;
            final Stil st = Stil.aus(b);
            zeigen(s, st, (wert - min) / (max - min), mitVon ? (vonRoh - min) / (max - min) : -1f, wert, mitVon ? vonRoh : Float.NaN,
                    an(b, "stumm", false));
            if (an(b, "bild", false)) h.postDelayed(Lautstaerke::bildSpeichern, Math.round(zahl(b, "bild_ms", 400, 0, 5000)));
            h.removeCallbacks(weg);
            h.postDelayed(weg, Math.round(zahl(b, "ms", zahl(b, "sekunden", 3, 0.3f, 60) * 1000f, 300, 60000)));
        } catch (Exception ex) {
            Log.w(State.TAG, "Lautstaerke: " + ex);
        }
    }

    private static void zeigen(AccessibilityService s, Stil st, float anteil, float von, float wert, float vonWert, boolean stumm) {
        if (feld != null && feld.getTag() == null && feld.stil.schluessel().equals(st.schluessel())) {   // steht schon
            feld.stil = st;
            feld.setzen(anteil, wert, stumm);
            return;
        }
        if (feld != null) entfernen(feld);
        final DisplayMetrics m = s.getResources().getDisplayMetrics();
        final float dp = m.density * st.skala / 100f;
        final float pad = 16 * dp;   // ringsum Platz fuer den Schatten
        final int breite = st.vertikal ? Math.round(Feld.BREITE_V * dp + 2 * pad)
                : Math.round(Math.min(m.widthPixels, m.widthPixels * st.breite / 100f + 2 * pad));
        final int hoehe = st.vertikal ? Math.round(Math.min(m.heightPixels, Math.max(Feld.KOPF_V * dp + 80 * dp, m.heightPixels * st.breite / 100f) + 2 * pad))
                : Math.round(Feld.HOEHE * dp + 2 * pad);
        final WindowManager.LayoutParams lp = new WindowManager.LayoutParams(breite, hoehe,
                WindowManager.LayoutParams.TYPE_ACCESSIBILITY_OVERLAY,
                WindowManager.LayoutParams.FLAG_NOT_FOCUSABLE | WindowManager.LayoutParams.FLAG_NOT_TOUCHABLE
                        | WindowManager.LayoutParams.FLAG_LAYOUT_IN_SCREEN | WindowManager.LayoutParams.FLAG_HARDWARE_ACCELERATED,
                PixelFormat.TRANSLUCENT);
        final String[] l = st.lage.equals("center") ? new String[]{"center", "center"} : st.lage.split("-");
        final int gv = "top".equals(l[0]) ? Gravity.TOP : "bottom".equals(l[0]) ? Gravity.BOTTOM : Gravity.CENTER_VERTICAL;
        final int gh = "left".equals(l[1]) ? Gravity.LEFT : "right".equals(l[1]) ? Gravity.RIGHT : Gravity.CENTER_HORIZONTAL;
        lp.gravity = gv | gh;
        // Abstand zum Rand (bei "Mitte" = Verschiebung aus der Mitte nach rechts/unten)
        lp.x = Math.round(m.widthPixels * st.rx / 100f - (gh == Gravity.CENTER_HORIZONTAL ? 0 : pad));
        lp.y = Math.round(m.heightPixels * st.ry / 100f - (gv == Gravity.CENTER_VERTICAL ? 0 : pad));
        if (gh != Gravity.CENTER_HORIZONTAL) lp.x = Math.max(0, lp.x);
        if (gv != Gravity.CENTER_VERTICAL) lp.y = Math.max(0, lp.y);
        lp.setTitle("ESPHomeRemote Lautstaerke");
        final Feld f = new Feld(s, st, dp, gv == Gravity.BOTTOM ? 1 : -1);
        // senkrecht am Rand: kommt seitlich herein
        f.seitlich = st.vertikal && gh != Gravity.CENTER_HORIZONTAL ? (gh == Gravity.LEFT ? -1 : 1) : 0;
        f.sofort(von < 0 ? anteil : von, Float.isNaN(vonWert) ? wert : vonWert, stumm);
        if (von >= 0 && Math.abs(von - anteil) > 0.00001f) f.setzen(anteil, wert, stumm);
        feld = f;
        f.setAlpha(0f);
        if (f.seitlich != 0) f.setTranslationX(f.seitlich * 14 * dp); else f.setTranslationY(f.richtung * 14 * dp);
        f.setScaleX(0.94f);
        f.setScaleY(0.94f);
        ((WindowManager) s.getSystemService(Context.WINDOW_SERVICE)).addView(f, lp);
        f.animate().alpha(1f).translationY(0).translationX(0).scaleX(1f).scaleY(1f).setDuration(320)
                .setInterpolator(new android.view.animation.OvershootInterpolator(1.2f)).start();
    }

    private static void bildSpeichern() {
        final Feld f = feld;
        if (f == null || f.getWidth() == 0) return;
        try {
            final android.graphics.Bitmap b = android.graphics.Bitmap.createBitmap(f.getWidth(), f.getHeight(), android.graphics.Bitmap.Config.ARGB_8888);
            final Canvas c = new Canvas(b);
            c.drawColor(0xFF505A64);
            f.draw(c);
            final java.io.File d = new java.io.File(f.getContext().getExternalFilesDir(null), "lautstaerke.png");
            try (java.io.FileOutputStream o = new java.io.FileOutputStream(d)) { b.compress(android.graphics.Bitmap.CompressFormat.PNG, 100, o); }
            Log.i(State.TAG, "Lautstaerke-Bild: " + d + " " + f.getWidth() + "x" + f.getHeight());
        } catch (Exception ex) { Log.w(State.TAG, "Lautstaerke-Bild: " + ex); }
    }

    static void aus() {
        h.removeCallbacks(weg);
        final Feld f = feld;
        if (f == null || f.getTag() != null) return;
        f.setTag("weg");
        f.animate().cancel();
        (f.seitlich != 0 ? f.animate().alpha(0f).translationX(f.seitlich * 10 * f.dp) : f.animate().alpha(0f).translationY(f.richtung * 10 * f.dp)).setDuration(380)
                .setInterpolator(new AccelerateInterpolator(1.4f)).withEndAction(() -> entfernen(f)).start();
    }

    private static void entfernen(Feld f) {
        if (feld == f) feld = null;
        try { ((WindowManager) f.getContext().getSystemService(Context.WINDOW_SERVICE)).removeView(f); } catch (Exception ignored) { }
    }

    // ------------------------------------------------------------------ Das Feld
    // Oben Symbol + Name links, "von -> nach" rechts; darunter mit Abstand die Leiste, beides senkrecht mittig.
    private static final class Feld extends View {
        static final int HOEHE = 72;   // dp (mal Skala), Glas-Feld
        static final int BREITE_V = 92, KOPF_V = 104;   // senkrecht: Breite des Felds, Hoehe des Kopfs ueber der Leiste
        int seitlich;                  // senkrecht am Rand: -1 von links, 1 von rechts herein
        Stil stil;
        final float dp;
        final int richtung;            // -1 kommt von oben, 1 von unten
        private final Paint glas = new Paint(Paint.ANTI_ALIAS_FLAG), rand = new Paint(Paint.ANTI_ALIAS_FLAG),
                name = new Paint(Paint.ANTI_ALIAS_FLAG), zahl = new Paint(Paint.ANTI_ALIAS_FLAG),
                klein = new Paint(Paint.ANTI_ALIAS_FLAG), spur = new Paint(Paint.ANTI_ALIAS_FLAG),
                strich = new Paint(Paint.ANTI_ALIAS_FLAG), fuell = new Paint(Paint.ANTI_ALIAS_FLAG),
                stueck = new Paint(Paint.ANTI_ALIAS_FLAG), marke = new Paint(Paint.ANTI_ALIAS_FLAG),
                spitze = new Paint(Paint.ANTI_ALIAS_FLAG), symbol = new Paint(Paint.ANTI_ALIAS_FLAG),
                welle = new Paint(Paint.ANTI_ALIAS_FLAG), diff = new Paint(Paint.ANTI_ALIAS_FLAG),
                einh = new Paint(Paint.ANTI_ALIAS_FLAG);   // Einheit (%) wie die Zahl: gleiche Schrift, Farbe, Leuchten (2026-12-28)
        private final RectF r = new RectF();
        private final Path p = new Path();
        private float anteil, geist, ziel, start;   // Fuellung, Ende des Stuecks, Zielwert, Ausgangswert (0..1)
        private int modus;                         // -1 leiser, +1 lauter, 0 nichts
        private float wert, startWert;
        private boolean stumm;
        private ValueAnimator animFuell, animGeist, animZahl, animTon, animKapsel, animBlitz;
        private float zahlAnz;                     // angezeigte grosse Zahl (zaehlt)
        private float ton;                         // 0..1 Einfaerbung der grossen Zahl
        private float kapsel = 1f;                 // Groesse der Kapsel beim Aufspringen
        private float blitz;                       // 0..1 Aufleuchten der Spitze
        private float welle2 = -1f;                // Lichtstreifen durch die Fuellung (0..1, -1 = keiner)
        private ValueAnimator animWelle;
        private final Paint glanz = new Paint(Paint.ANTI_ALIAS_FLAG);
        private int richtungZahl;                  // +1 lauter, -1 leiser (fuer Farbe von Kapsel/Zahl)
        private final Runnable entfaerben = () -> animTon = fahre(ton, 0f, 700, v -> ton = v);
        private final Runnable nachziehen = this::nachziehen;

        Feld(Context c, Stil st, float dp, int richtung) {
            super(c);
            this.stil = st;
            this.dp = dp;
            this.richtung = richtung;
            setLayerType(LAYER_TYPE_SOFTWARE, null);   // Leuchten (setShadowLayer) auch auf Formen
            rand.setStyle(Paint.Style.STROKE);
            rand.setStrokeWidth(Math.max(1f, dp * 0.6f));
            rand.setColor(0x24FFFFFF);
            final Typeface leicht = Typeface.create("sans-serif-light", Typeface.NORMAL);
            final Typeface mittel = Typeface.create("sans-serif-medium", Typeface.NORMAL);
            name.setTypeface(mittel);
            name.setTextSize(9.5f * dp);
            name.setLetterSpacing(0.16f);
            zahl.setTypeface(mittel);
            zahl.setTextSize(17f * dp);
            klein.setTypeface(leicht);
            klein.setTextSize(13f * dp);
            einh.setTypeface(mittel);
            einh.setTextSize(13.5f * dp);   // etwas kleiner als die Zahl, gleiche Staerke - sitzt auf derselben Grundlinie
            diff.setTypeface(mittel);
            diff.setTextSize(10.5f * dp);
            diff.setFontFeatureSettings("tnum");
            diff.setTextAlign(Paint.Align.CENTER);
            spur.setColor(0x24FFFFFF);
            strich.setColor(0x40FFFFFF);
            marke.setColor(0xB3FFFFFF);
            spitze.setColor(0xFFF0F9FF);
            welle.setStyle(Paint.Style.STROKE);
            welle.setStrokeCap(Paint.Cap.ROUND);
            welle.setStrokeWidth(1.5f * dp);
        }

        private static int alpha(int farbe, int a) { return (farbe & 0x00FFFFFF) | (Math.max(0, Math.min(255, a)) << 24); }

        private static int misch(int a, int b, float t) {
            t = Math.max(0, Math.min(1, t));
            if ((a >>> 24) != 0xFF || (b >>> 24) != 0xFF)
                return Color.argb(Math.round(Color.alpha(a) + (Color.alpha(b) - Color.alpha(a)) * t), Math.round(Color.red(a) + (Color.red(b) - Color.red(a)) * t),
                        Math.round(Color.green(a) + (Color.green(b) - Color.green(a)) * t), Math.round(Color.blue(a) + (Color.blue(b) - Color.blue(a)) * t));
            return Color.rgb(Math.round(Color.red(a) + (Color.red(b) - Color.red(a)) * t), Math.round(Color.green(a) + (Color.green(b) - Color.green(a)) * t),
                    Math.round(Color.blue(a) + (Color.blue(b) - Color.blue(a)) * t));
        }

        private static int heller(int farbe, float t) {   // Richtung Weiss mischen
            final int rr = Color.red(farbe), gg = Color.green(farbe), bb = Color.blue(farbe);
            return Color.rgb(Math.round(rr + (255 - rr) * t), Math.round(gg + (255 - gg) * t), Math.round(bb + (255 - bb) * t));
        }

        void sofort(float a, float w, boolean s) {
            anteil = geist = ziel = start = a; wert = startWert = zahlAnz = w; stumm = s; modus = 0; ton = 0; kapsel = 1f;
            invalidate();
        }

        void setzen(float a, float w, boolean s) {
            final float altWert = wert;
            wert = w; stumm = s;
            if (Math.abs(a - ziel) < 0.00001f) { invalidate(); return; }
            // Zahl, Farbe, Kapsel, Spitze (Redesign 2026-12-27)
            final int rNeu = w > startWert ? 1 : w < startWert ? -1 : 0;
            final boolean kapselNeu = richtungZahl != rNeu || Math.abs(altWert - startWert) < 0.05f;
            richtungZahl = rNeu;
            if (animZahl != null) animZahl.cancel();
            if (stil.zaehlen) animZahl = fahre(zahlAnz, w, 320, v -> zahlAnz = v); else zahlAnz = w;
            removeCallbacks(entfaerben);
            if (animTon != null) animTon.cancel();
            if (stil.faerben && rNeu != 0) {
                animTon = fahre(ton, 1f, 160, v -> ton = v);
                postDelayed(entfaerben, stil.stehen + stil.nachlauf + 250);
            } else ton = 0;
            if (kapselNeu && rNeu != 0) {
                if (animKapsel != null) animKapsel.cancel();
                animKapsel = ValueAnimator.ofFloat(0.55f, 1f);
                animKapsel.setDuration(380);
                animKapsel.setInterpolator(new android.view.animation.OvershootInterpolator(2.6f));
                animKapsel.addUpdateListener(v -> { kapsel = (float) v.getAnimatedValue(); invalidate(); });
                animKapsel.start();
            }
            if (animBlitz != null) animBlitz.cancel();
            animBlitz = fahre(1f, 0f, 520, v -> blitz = v);
            if (animWelle != null) animWelle.cancel();
            animWelle = ValueAnimator.ofFloat(0f, 1f);
            animWelle.setDuration(750);
            animWelle.setInterpolator(new android.view.animation.AccelerateDecelerateInterpolator());
            animWelle.addUpdateListener(v -> { welle2 = (float) v.getAnimatedValue(); if (welle2 >= 1f) welle2 = -1f; invalidate(); });
            animWelle.start();
            ziel = a;
            removeCallbacks(nachziehen);
            if (animFuell != null) animFuell.cancel();
            if (animGeist != null) animGeist.cancel();
            if (!stil.effekt) {   // ohne Effekt: die Fuellung gleitet einfach zum neuen Wert
                modus = 0;
                animFuell = fahre(anteil, a, 220, v -> anteil = v);
                invalidate();
                return;
            }
            if (a < anteil) {   // leiser: Fuellung springt, das verlorene Stueck bleibt stehen
                geist = modus == -1 ? Math.max(geist, anteil) : anteil;
                modus = -1;
                animFuell = fahre(anteil, a, 140, v -> anteil = v);
            } else {            // lauter: das neue Stueck leuchtet, die Fuellung waechst danach
                modus = 1;
                geist = a;
            }
            postDelayed(nachziehen, stil.stehen);
            invalidate();
        }

        private void nachziehen() {
            if (modus == -1) animGeist = fahre(geist, ziel, stil.nachlauf, v -> geist = v);
            else if (modus == 1) animFuell = fahre(anteil, ziel, stil.nachlauf, v -> anteil = v);
        }

        private interface Setzer { void setze(float v); }

        private ValueAnimator fahre(float von, float nach, long ms, Setzer s) {
            final ValueAnimator a = ValueAnimator.ofFloat(von, nach);
            a.setDuration(ms);
            a.setInterpolator(new DecelerateInterpolator(1.6f));
            a.addUpdateListener(v -> { s.setze((float) v.getAnimatedValue()); invalidate(); });
            a.start();
            return a;
        }

        private static String zahlText(float v) {
            return Math.abs(v - Math.round(v)) < 0.05f ? String.valueOf(Math.round(v)) : String.format(java.util.Locale.GERMANY, "%.1f", v);
        }

        @Override protected void onDraw(Canvas c) {
            final Stil st = stil;
            final float pad = 16 * dp, rd = st.rund * dp;
            final boolean vert = st.vertikal;
            r.set(pad, pad, getWidth() - pad, vert ? getHeight() - pad : pad + HOEHE * dp);
            final float oben = r.top, links = r.left, rechts = r.right, unten = r.bottom;
            glas.setColor(alpha(0xFF0E1016, Math.round(st.deck * 2.55f)));
            final int rfx = richtungZahl > 0 ? st.lauter : st.leiser;
            final float tn = richtungZahl != 0 ? ton : 0f;
            glas.setShadowLayer((14 + 6 * tn) * dp, 0, 4 * dp * (1 - tn),
                    misch(alpha(0xFF000000, Math.round(0x73 * Math.min(1f, st.deck / 60f))), alpha(rfx, 0x55), tn));
            c.drawRoundRect(r, rd, rd, glas);
            if (st.rahmen) {   // Rand glueht waehrend der Aenderung in Gruen/Rot
                rand.setColor(tn > 0.01f ? alpha(rfx, Math.round(0x24 + (0x90 - 0x24) * tn)) : 0x24FFFFFF);
                c.drawRoundRect(r, rd, rd, rand);
                rand.setColor(0x24FFFFFF);
            }
            final float li, re, ly;
            if (!vert) { li = links + 18 * dp; re = rechts - 18 * dp; ly = oben + 49 * dp; }
            else {   // senkrecht: dieselbe Leiste, um -90 Grad gedreht (links -> unten, rechts -> oben)
                final float y0 = oben + KOPF_V * dp, y1 = unten - 20 * dp, cy = (y0 + y1) / 2, hl = (y1 - y0) / 2;
                ly = cy; li = (links + rechts) / 2 - hl; re = (links + rechts) / 2 + hl;
            }
            if (vert) kopfV(c, st, (links + rechts) / 2, oben);
            else {
            // Kopfzeile (Mitte 26 dp unter der Oberkante)
            final float mitte = oben + 26 * dp, grund = mitte + hoehe(zahl) / 2;   // grosse Zahl genau mittig (2026-12-28)
            name.setColor(alpha(st.text, 0x8C));
            zahl.setColor(st.text);
            klein.setColor(alpha(st.text, 0x8C));
            symbol.setColor(alpha(st.text, 0xE6));
            float tx = li;
            if (st.symbol) { lautsprecher(c, li, mitte); tx += 25 * dp; }
            if (st.titel && !st.name.isEmpty()) c.drawText(st.name.toUpperCase(), tx, mitte + 3.4f * dp, name);
            float x = re;
            if (stumm) {
                x -= zahl.measureText("Stumm");
                c.drawText("Stumm", x, grund, zahl);
            } else {
                // grosse Zahl: zaehlt zum neuen Wert, waehrend der Aenderung gruen/rot eingefaerbt
                final int rf = richtungZahl > 0 ? st.lauter : st.leiser;
                zahl.setColor(misch(st.text, heller(rf, 0.15f), ton));
                zahl.setShadowLayer(9 * dp * ton + 0.01f, 0, 0, alpha(rf, Math.round(0x99 * ton)));
                // Einheit gehoert zur Zahl (Nutzer 2026-12-28: "%" war duenn und grau, wirkte nicht zugehoerig)
                if (!st.einheit.isEmpty()) {
                    einh.setColor(zahl.getColor());
                    einh.setShadowLayer(9 * dp * ton + 0.01f, 0, 0, alpha(rf, Math.round(0x99 * ton)));
                    x -= einh.measureText(st.einheit);
                    c.drawText(st.einheit, x, grund, einh);
                    x -= 1.5f * dp;
                }
                // beim Zaehlen nur ganze Zahlen (Nutzer: Komma mit Nachkommastelle flackerte kurz auf)
                x = ziffern(c, zahlText(Math.abs(wert - Math.round(wert)) < 0.05f ? Math.round(zahlAnz) : Math.round(zahlAnz * 10) / 10f), x, grund, zahl);
                final boolean geaendert = !zahlText(startWert).equals(zahlText(wert));
                if (geaendert && st.differenz) {
                    // Kapsel mit Dreieck und Differenz zwischen altem und neuem Wert ("40 [▲ 14] 54 %")
                    final float d = wert - startWert;
                    // 2026-12-28 (Nutzer): Differenz mit Einheit ("▲ 3 %") und alles auf einer Mittellinie mit den Zahlen
                    final String dt = zahlText(Math.abs(d)) + (st.einheit.isEmpty() ? "" : " " + st.einheit);
                    final float kh = 17 * dp, tri = 6 * dp, kb = 7 * dp + tri + 4 * dp + diff.measureText(dt) + 7 * dp;
                    x -= 8 * dp;
                    final float kx = x - kb, ky = mitte;
                    c.save();
                    c.scale(kapsel, kapsel, kx + kb / 2, ky);
                    final int kf = d > 0 ? st.lauter : st.leiser;
                    stueck.setColor(alpha(kf, 0x2E));
                    stueck.setShadowLayer(8 * dp, 0, 0, alpha(kf, 0x55));
                    r.set(kx, ky - kh / 2, kx + kb, ky + kh / 2);
                    c.drawRoundRect(r, kh / 2, kh / 2, stueck);
                    rand.setColor(alpha(kf, 0x80));
                    c.drawRoundRect(r, kh / 2, kh / 2, rand);
                    rand.setColor(0x24FFFFFF);
                    symbol.setColor(kf);
                    final float tx0 = kx + 7 * dp, th = tri * 0.86f;
                    p.reset();
                    if (d > 0) { p.moveTo(tx0, ky + th / 2); p.lineTo(tx0 + tri, ky + th / 2); p.lineTo(tx0 + tri / 2, ky - th / 2); }
                    else { p.moveTo(tx0, ky - th / 2); p.lineTo(tx0 + tri, ky - th / 2); p.lineTo(tx0 + tri / 2, ky + th / 2); }
                    p.close();
                    c.drawPath(p, symbol);
                    symbol.setColor(alpha(st.text, 0xE6));
                    diff.setColor(heller(kf, 0.2f));
                    diff.setShadowLayer(0.01f, 0, 0, 0);
                    diff.setTextAlign(Paint.Align.LEFT);
                    c.drawText(dt, tx0 + tri + 4 * dp, ky + hoehe(diff) / 2, diff);
                    c.restore();
                    x = kx - 8 * dp;
                } else if (geaendert) {
                    x -= klein.measureText("  →  ");
                    c.drawText("  →  ", x, mitte + hoehe(klein) / 2, klein);
                }
                if (geaendert && st.vonnach) {
                    // Ausgangswert mit Einheit, wie die grosse Zahl auf der Mittellinie
                    final float kg = mitte + hoehe(klein) / 2;
                    if (!st.einheit.isEmpty()) {
                        x -= klein.measureText(st.einheit);
                        c.drawText(st.einheit, x, kg, klein);
                        x -= 1.5f * dp;
                    }
                    ziffern(c, zahlText(startWert), x, kg, klein);
                }
            }
            }
            // Leiste (49 dp unter der Oberkante; senkrecht gedreht)
            final float lh = (vert ? 4f : 3f) * dp, br = re - li;
            if (vert) { c.save(); c.rotate(-90, (li + re) / 2, ly); }
            r.set(li, ly - lh / 2, re, ly + lh / 2);
            c.drawRoundRect(r, lh, lh, spur);
            if (st.striche) for (int i = 1; i < 10; i++) {
                final float sx = li + br * i / 10f;
                c.drawRect(sx - 0.5f * dp, ly - lh / 2, sx + 0.5f * dp, ly + lh / 2, strich);
            }
            final float a = klemm(anteil), g = klemm(geist), xa = li + br * a;
            if (modus != 0 && Math.abs(g - a) > 0.001f) {   // geaendertes Stueck
                final int f = modus == -1 ? st.leiser : st.lauter;
                stueck.setColor(f);
                stueck.setShadowLayer(7 * dp, 0, 0, alpha(f, 0xAA));
                r.set(li + br * Math.min(a, g), ly - lh / 2, li + br * Math.max(a, g), ly + lh / 2);
                c.drawRoundRect(r, lh / 2, lh / 2, stueck);
            }
            if (a > 0) {
                final int f = stumm ? 0xFFA1A1AA : st.farbe;
                fuell.setShader(new LinearGradient(li, 0, Math.max(li + 1, xa), 0, new int[]{alpha(f, 0x33), f, heller(f, 0.55f)},
                        new float[]{0f, 0.7f, 1f}, Shader.TileMode.CLAMP));
                fuell.setShadowLayer(8 * dp, 0, 0, stumm ? 0 : alpha(f, 0x99));
                r.set(li, ly - lh / 2, Math.max(li + lh, xa), ly + lh / 2);
                c.drawRoundRect(r, lh, lh, fuell);
            }
            if (welle2 >= 0 && st.effekt && !stumm) {   // Lichtstreifen laeuft durch Fuellung und geaendertes Stueck
                final float ende = li + br * Math.max(a, modus != 0 ? g : a), bw = 46 * dp;
                final float cx = li - bw + (ende - li + 2 * bw) * welle2;
                glanz.setShader(new LinearGradient(cx - bw / 2, 0, cx + bw / 2, 0, new int[]{0x00FFFFFF, 0xE6FFFFFF, 0x00FFFFFF},
                        null, Shader.TileMode.CLAMP));
                c.save();
                c.clipRect(li, ly - lh, Math.max(li, ende), ly + lh);
                r.set(li, ly - lh / 2, ende, ly + lh / 2);
                c.drawRoundRect(r, lh, lh, glanz);
                c.restore();
            }
            if (st.marke && Math.abs(start - ziel) > 0.0005f) {   // Ausgangswert
                final float sx = li + br * klemm(start);
                c.drawRect(sx - 0.75f * dp, ly - 6 * dp, sx + 0.75f * dp, ly + 6 * dp, marke);
            }
            if (!stumm) {   // leuchtende Spitze am Zielwert
                final int sf = blitz > 0.01f && richtungZahl != 0 ? misch(heller(st.farbe, 0.3f), richtungZahl > 0 ? st.lauter : st.leiser, blitz) : heller(st.farbe, 0.3f);
                spitze.setShadowLayer((6 + 8 * blitz) * dp, 0, 0, sf);
                final float sx = li + br * klemm(ziel), sh = (5.5f + 2.5f * blitz) * dp;
                r.set(sx - 1.7f * dp, ly - sh, sx + 1.7f * dp, ly + sh);
                c.drawRoundRect(r, 2 * dp, 2 * dp, spitze);
            }
            if (vert) c.restore();
        }

        private static float zellen(String t, Paint pa) {   // Breite wie ziffern() sie zeichnet
            float zw = 0, w = 0;
            for (char d = '0'; d <= '9'; d++) zw = Math.max(zw, pa.measureText(String.valueOf(d)));
            for (int i = 0; i < t.length(); i++) w += Character.isDigit(t.charAt(i)) ? zw : pa.measureText(String.valueOf(t.charAt(i)));
            return w;
        }

        // Kopf der senkrechten Leiste: Symbol, grosse Zahl, Differenz-Pille, Ausgangswert - alles mittig untereinander
        private void kopfV(Canvas c, Stil st, float cx, float oben) {
            zahl.setColor(st.text);
            klein.setColor(alpha(st.text, 0x8C));
            symbol.setColor(alpha(st.text, 0xE6));
            if (st.symbol) lautsprecher(c, cx - 10 * dp, oben + 20 * dp);
            final float zy = oben + 44 * dp + hoehe(zahl) / 2;
            if (stumm) {
                zahl.setColor(st.text);
                zahl.setShadowLayer(0.01f, 0, 0, 0);
                c.drawText("Stumm", cx - zahl.measureText("Stumm") / 2, zy, zahl);
                return;
            }
            final int rf = richtungZahl > 0 ? st.lauter : st.leiser;
            zahl.setColor(misch(st.text, heller(rf, 0.15f), ton));
            zahl.setShadowLayer(9 * dp * ton + 0.01f, 0, 0, alpha(rf, Math.round(0x99 * ton)));
            final String zt = zahlText(Math.abs(wert - Math.round(wert)) < 0.05f ? Math.round(zahlAnz) : Math.round(zahlAnz * 10) / 10f);
            final float ew = st.einheit.isEmpty() ? 0 : einh.measureText(st.einheit) + 1.5f * dp;
            float x = cx + (zellen(zt, zahl) + ew) / 2;
            if (!st.einheit.isEmpty()) {
                einh.setColor(zahl.getColor());
                einh.setShadowLayer(9 * dp * ton + 0.01f, 0, 0, alpha(rf, Math.round(0x99 * ton)));
                x -= einh.measureText(st.einheit);
                c.drawText(st.einheit, x, zy, einh);
                x -= 1.5f * dp;
            }
            ziffern(c, zt, x, zy, zahl);
            final boolean geaendert = !zahlText(startWert).equals(zahlText(wert));
            if (!geaendert) return;
            if (st.differenz) {
                final float d = wert - startWert;
                final String dt = zahlText(Math.abs(d)) + (st.einheit.isEmpty() ? "" : " " + st.einheit);
                final float kh = 17 * dp, tri = 6 * dp, kb = 7 * dp + tri + 4 * dp + diff.measureText(dt) + 7 * dp;
                final float kx = cx - kb / 2, ky = oben + 68 * dp;
                c.save();
                c.scale(kapsel, kapsel, cx, ky);
                final int kf = d > 0 ? st.lauter : st.leiser;
                stueck.setColor(alpha(kf, 0x2E));
                stueck.setShadowLayer(8 * dp, 0, 0, alpha(kf, 0x55));
                r.set(kx, ky - kh / 2, kx + kb, ky + kh / 2);
                c.drawRoundRect(r, kh / 2, kh / 2, stueck);
                rand.setColor(alpha(kf, 0x80));
                c.drawRoundRect(r, kh / 2, kh / 2, rand);
                rand.setColor(0x24FFFFFF);
                symbol.setColor(kf);
                final float tx0 = kx + 7 * dp, th = tri * 0.86f;
                p.reset();
                if (d > 0) { p.moveTo(tx0, ky + th / 2); p.lineTo(tx0 + tri, ky + th / 2); p.lineTo(tx0 + tri / 2, ky - th / 2); }
                else { p.moveTo(tx0, ky - th / 2); p.lineTo(tx0 + tri, ky - th / 2); p.lineTo(tx0 + tri / 2, ky + th / 2); }
                p.close();
                c.drawPath(p, symbol);
                symbol.setColor(alpha(st.text, 0xE6));
                diff.setColor(heller(kf, 0.2f));
                diff.setShadowLayer(0.01f, 0, 0, 0);
                diff.setTextAlign(Paint.Align.LEFT);
                c.drawText(dt, tx0 + tri + 4 * dp, ky + hoehe(diff) / 2, diff);
                c.restore();
            }
            if (st.vonnach) {   // Ausgangswert klein darunter
                final String vt = zahlText(startWert) + (st.einheit.isEmpty() ? "" : " " + st.einheit);
                final float vy = oben + 88 * dp + hoehe(klein) / 2;
                c.drawText(vt, cx - klein.measureText(vt) / 2, vy, klein);
            }
        }

        // Zahl rechtsbuendig bis x, jede Ziffer mittig in einer Zelle fester Breite - nichts wackelt
        // Hoehe der Ziffern ueber der Grundlinie - damit Texte verschiedener Groesse genau mittig auf einer Linie sitzen
        private final android.graphics.Rect zb = new android.graphics.Rect();
        private float hoehe(Paint pa) {
            pa.getTextBounds("0", 0, 1, zb);
            return -zb.top;
        }

        private static float ziffern(Canvas c, String t, float x, float y, Paint pa) {
            float zw = 0;
            for (char d = '0'; d <= '9'; d++) zw = Math.max(zw, pa.measureText(String.valueOf(d)));
            final Paint.Align alt = pa.getTextAlign();
            pa.setTextAlign(Paint.Align.CENTER);
            for (int i = t.length() - 1; i >= 0; i--) {
                final char ch = t.charAt(i);
                final float w = Character.isDigit(ch) ? zw : pa.measureText(String.valueOf(ch));
                x -= w;
                c.drawText(String.valueOf(ch), x + w / 2, y, pa);
            }
            pa.setTextAlign(alt);
            return x;
        }

        private static float klemm(float v) { return Math.max(0, Math.min(1, v)); }

        // Lautsprecher mit 3 Schallwellen (aktive je nach Lautstaerke), stumm = durchgestrichen
        private void lautsprecher(Canvas c, float x, float y) {
            final float s = dp;
            p.reset();
            p.moveTo(x, y - 3 * s);
            p.lineTo(x + 3.5f * s, y - 3 * s);
            p.lineTo(x + 8 * s, y - 7 * s);
            p.lineTo(x + 8 * s, y + 7 * s);
            p.lineTo(x + 3.5f * s, y + 3 * s);
            p.lineTo(x, y + 3 * s);
            p.close();
            c.drawPath(p, symbol);
            welle.setColor(stil.text);
            if (stumm) {
                welle.setAlpha(0xE6);
                c.drawLine(x + 11 * s, y - 4 * s, x + 18 * s, y + 4 * s, welle);
                c.drawLine(x + 18 * s, y - 4 * s, x + 11 * s, y + 4 * s, welle);
                return;
            }
            final float z = klemm(ziel);
            final int n = z <= 0.001f ? 0 : z < 0.34f ? 1 : z < 0.67f ? 2 : 3;
            for (int i = 0; i < 3; i++) {
                final float rr = (4.5f + i * 3.6f) * s;
                r.set(x + 8 * s - rr + 2.5f * s, y - rr, x + 8 * s + rr + 2.5f * s, y + rr);
                welle.setAlpha(i < n ? 0xE6 : 0x30);
                c.drawArc(r, -45, 90, false, welle);
            }
        }
    }
}
