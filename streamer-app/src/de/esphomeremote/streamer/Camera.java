package de.esphomeremote.streamer;

import android.accessibilityservice.AccessibilityService;
import android.animation.ValueAnimator;
import android.content.Context;
import android.content.Intent;
import android.content.pm.PackageManager;
import android.graphics.Canvas;
import android.graphics.Color;
import android.graphics.ColorFilter;
import android.graphics.Paint;
import android.graphics.PixelFormat;
import android.graphics.Rect;
import android.graphics.drawable.Drawable;
import android.graphics.drawable.GradientDrawable;
import android.os.Handler;
import android.os.Looper;
import android.provider.Settings;
import android.util.DisplayMetrics;
import android.util.Log;
import android.view.GestureDetector;
import android.view.Gravity;
import android.view.MotionEvent;
import android.view.ScaleGestureDetector;
import android.view.VelocityTracker;
import android.view.View;
import android.view.ViewConfiguration;
import android.view.animation.DecelerateInterpolator;
import android.view.WindowManager;
import android.webkit.WebChromeClient;
import android.webkit.WebSettings;
import android.webkit.WebView;
import android.widget.FrameLayout;
import android.widget.TextView;

import org.json.JSONObject;

import java.io.OutputStream;
import java.net.HttpURLConnection;
import java.net.URL;
import java.nio.charset.StandardCharsets;

// Kamera als Overlay ueber allem (2026-11-01). Nutzer: "nur als Overlay, keine App, die sich oeffnet - das laufende
// Video (YouTube ...) soll nicht pausieren", verschiedene Groessen und (fast) Vollbild.
//
// Das Fenster gehoert dem Bedienungshilfe-Dienst (TYPE_ACCESSIBILITY_OVERLAY - braucht kein "Ueber anderen Apps
// anzeigen") und nimmt nie Fokus oder Beruehrung: die App im Vordergrund merkt nichts davon, das Video ist stumm.
// Darin eine kleine Webseite: WebRTC ueber Home Assistant (tvkamera.py), sonst HLS, sonst Standbilder.
//
// Gesteuert per ADB (Home Assistant, funktionen.py):
//   am broadcast -a de.esphomeremote.streamer.CAMERA -p de.esphomeremote.streamer --es aktion zeigen
//      --es kamera camera.x --es name 'Haustuer' --es basis http://<ha>/api/esphomeremote/tvkamera/<geheim>
//      --es groesse Klein|Mittel|Groß|'Fast Vollbild' --es position top-right|top-left|bottom-right|bottom-left|center
//      --ei sekunden 0   (0 = bleibt, bis "aus")
//      --ez schliessen true   (X auf Touch-Geraeten, Konfigurator "X zum Schliessen"; 1.20)
//      --es titel_lage top-right|top-center|top-left|bottom-left|bottom-center|bottom-right   (Lage des Namens; 1.24)
//   Fortschritts-Leiste (1.25): keine eigenen Extras - die Seite fragt <basis>/leiste?kamera=... (tv_camera.py)
//   ... --es aktion aus
//
// Tablets (1.20, 2026-11-20, Nutzer: "beim Pop-up auf dem Tablet ... schliessen mit einem X oben rechts im Fenster"):
// mit Touchscreen nimmt das Fenster Beruehrungen an (nur innerhalb, FLAG_NOT_TOUCH_MODAL - daneben bedient man die App
// wie gewohnt) und zeigt oben rechts ein X. Antippen schliesst das Overlay und meldet es an den Webhook der Integration
// ({"kamera": {"aktion": "zu"}}), damit der Kamera-Sensor in HA auf "aus" geht. Fernseher (ohne Touch) wie bisher.
//
// Schoener (2026-12-06, Nutzer: "mach alles"):
//   - Fenster gleitet von rechts herein/hinaus (res/anim/kamera_*, Stil KameraFenster)
//   - sofort das letzte Standbild statt "Verbinde ...", das Live-Bild blendet weich darueber
//   - Kamerawechsel im selben Fenster: neue Kamera blendet ueber die alte (wechsel() auf der Seite)
//   - Groesse/Ecke aendern: das Fenster gleitet/waechst dorthin (gleiten(); Lage daher absolut, oben links gezaehlt)
//   - Klingel (--ez klingel true): Rahmen pulsiert blau wie die Akzentfarbe der Remote, Glocke im Titel
//   - Touch: nach rechts wischen schliesst (wie das X)
//
// Gesten wie Bild-im-Bild (2026-12-21, 1.31, Nutzer: "wie das kleine YouTube-Fenster, nur auf unsere Groesse" -
// "die eierlegende Wollmilchsau"): auf Touch-Geraeten
//   - mit einem Finger verschieben, beim Loslassen rastet es in der naechsten Ecke ein
//   - mit zwei Fingern groesser/kleiner ziehen (16:9, frei zwischen ~18 % Breite und fast Vollbild)
//   - doppelt tippen: fast Vollbild und zurueck
//   - ueber den Rand hinaus schieben oder schnell zur Seite wischen schliesst (wie das X)
// Die neue Lage meldet die App an HA ({"kamera": {"aktion": "lage", position, groesse, breite}}); mit "Lage merken"
// (Konfigurator, Standard an) erscheint das naechste Popup dort. --ef breite (Anteil der Bildschirmbreite) setzt
// eine frei gezogene Groesse; ein Kamerawechsel im offenen Fenster behaelt die Lage, die man selbst gewaehlt hat.
final class Camera {
    private static final int BLAU = 0xFF3B82F6;   // Akzent der Remote (esphomeremote-accent.h)
    private static WindowManager.LayoutParams lp;
    private static GradientDrawable rahmenBg;
    private static ValueAnimator lageAnim, puls;
    static final String AKTION = "de.esphomeremote.streamer.CAMERA";
    private static final Handler h = new Handler(Looper.getMainLooper());
    private static FrameLayout rahmen;
    private static WebView web;
    private static String kamera = "", basis = "";
    private static boolean mitX;
    private static String haLage = "";                 // groesse|position|breite der letzten Anweisung von HA
    private static WindowManager.LayoutParams vorVoll;  // Lage vor dem Doppeltippen (zurueck aus fast Vollbild)
    private static final Runnable schliessen = Camera::aus;
    private static final int X_ID = 0x7E5C0001;

    static void befehl(AccessibilityService s, Intent i) {
        final String a = i.getStringExtra("aktion");
        if ("aus".equals(a)) {
            aus();
            return;
        }
        if (!"zeigen".equals(a)) return;
        final String k = nz(i.getStringExtra("kamera")), b = nz(i.getStringExtra("basis"));
        if (!k.startsWith("camera.") || !b.startsWith("http")) return;
        try {
            zeigen(s, k, nz(i.getStringExtra("name")), b, nz(i.getStringExtra("groesse")), nz(i.getStringExtra("position")),
                    i.getFloatExtra("breite", 0f), i.getBooleanExtra("schliessen", true) && touch(s), i.getBooleanExtra("klingel", false),
                    titelLage(nz(i.getStringExtra("titel_lage"))));
        } catch (Exception ex) {
            Log.w(State.TAG, "Kamera: " + ex);
        }
        h.removeCallbacks(schliessen);
        final int sek = i.getIntExtra("sekunden", 0);
        if (sek > 0) h.postDelayed(schliessen, sek * 1000L);
    }

    private static String nz(String s) { return s == null ? "" : s.trim(); }

    private static boolean touch(Context c) {
        return c.getPackageManager().hasSystemFeature(PackageManager.FEATURE_TOUCHSCREEN);
    }

    // X oben rechts (nur mit Touchscreen). 1.21: X selbst gezeichnet statt Schriftzeichen - "\u2715" sass je nach
    // Schrift/Font-Padding nicht mittig im Kreis (Nutzer 2026-11-20: "Das X ist nicht richtig im Kreis mittig").
    private static void schliessKnopf(Context s, FrameLayout ziel, float dp) {
        View x = new View(s);
        final float strich = 2.2f * dp, rand = Math.max(1, Math.round(1.2f * dp));
        x.setBackground(new Drawable() {
            final Paint f = new Paint(Paint.ANTI_ALIAS_FLAG), r = new Paint(Paint.ANTI_ALIAS_FLAG), l = new Paint(Paint.ANTI_ALIAS_FLAG);
            {
                f.setColor(0xB0000000);
                r.setColor(0x80FFFFFF); r.setStyle(Paint.Style.STROKE); r.setStrokeWidth(rand);
                l.setColor(Color.WHITE); l.setStyle(Paint.Style.STROKE); l.setStrokeWidth(strich); l.setStrokeCap(Paint.Cap.ROUND);
            }
            @Override public void draw(Canvas c) {
                Rect b = getBounds();
                float cx = b.exactCenterX(), cy = b.exactCenterY(), rad = Math.min(b.width(), b.height()) / 2f;
                c.drawCircle(cx, cy, rad, f);
                c.drawCircle(cx, cy, rad - rand / 2f, r);
                float a = rad * 0.36f;   // halbe Kantenlaenge des X
                c.drawLine(cx - a, cy - a, cx + a, cy + a, l);
                c.drawLine(cx - a, cy + a, cx + a, cy - a, l);
            }
            @Override public void setAlpha(int a) { }
            @Override public void setColorFilter(ColorFilter cf) { }
            @Override public int getOpacity() { return PixelFormat.TRANSLUCENT; }
        });
        x.setContentDescription("Schließen");
        x.setId(X_ID);
        final int gr = Math.round(40 * dp);
        FrameLayout.LayoutParams lp = new FrameLayout.LayoutParams(gr, gr, Gravity.TOP | Gravity.END);
        lp.topMargin = lp.rightMargin = Math.round(6 * dp);
        x.setOnClickListener((View v) -> {
            aus();
            zuMelden(s);
        });
        ziel.addView(x, lp);
    }

    private static void zuMelden(Context c) {
        try { melden(c, new JSONObject().put("aktion", "zu")); } catch (Exception ignored) { }
    }

    // Meldung an den Webhook der Integration ({"kamera": {...}}), im Hintergrund
    private static void melden(Context c, JSONObject kam) {
        final String url = Settings.Global.getString(c.getContentResolver(), "esphomeremote_webhook");
        if (url == null || url.isEmpty()) return;
        new Thread(() -> senden(url, kam), "kamera-meldung").start();
    }

    private static void senden(String url, JSONObject kam) {
        HttpURLConnection k = null;
        try {
            byte[] d = new JSONObject().put("kamera", kam).toString().getBytes(StandardCharsets.UTF_8);
            k = (HttpURLConnection) new URL(url).openConnection();
            k.setConnectTimeout(3000);
            k.setReadTimeout(3000);
            k.setDoOutput(true);
            k.setRequestMethod("POST");
            k.setRequestProperty("Content-Type", "application/json");
            k.setFixedLengthStreamingMode(d.length);
            try (OutputStream o = k.getOutputStream()) { o.write(d); }
            k.getResponseCode();
        } catch (Exception ex) {
            Log.w(State.TAG, "Kamera-Meldung nicht gesendet: " + ex);
        } finally {
            if (k != null) k.disconnect();
        }
    }

    private static WindowManager.LayoutParams lage(Context c, String groesse, String position, float breite, boolean x) {
        DisplayMetrics m = c.getResources().getDisplayMetrics();
        final int W = m.widthPixels, H = m.heightPixels, rand = Math.round(W * 0.025f);
        int w, hh;
        if (groesse.startsWith("Fast")) {   // fast Vollbild: schmaler Rand rundum
            w = W - 2 * rand;
            hh = H - 2 * rand;
        } else {
            final float f = breite >= 0.1f && breite <= 1f ? breite   // frei gezogene Groesse (1.31)
                    : groesse.equals("Klein") ? 0.24f : groesse.startsWith("Gro") ? 0.5f : 0.34f;
            w = Math.min(W - 2 * rand, Math.round(W * f));
            hh = Math.min(H - 2 * rand, Math.round(w * 9f / 16f));
        }
        WindowManager.LayoutParams p = new WindowManager.LayoutParams(w, hh,
                WindowManager.LayoutParams.TYPE_ACCESSIBILITY_OVERLAY,
                WindowManager.LayoutParams.FLAG_NOT_FOCUSABLE
                        | (x ? WindowManager.LayoutParams.FLAG_NOT_TOUCH_MODAL : WindowManager.LayoutParams.FLAG_NOT_TOUCHABLE)
                        | WindowManager.LayoutParams.FLAG_LAYOUT_IN_SCREEN | WindowManager.LayoutParams.FLAG_HARDWARE_ACCELERATED
                        | (x ? WindowManager.LayoutParams.FLAG_LAYOUT_NO_LIMITS : 0),   // zum Wegwischen ueber den Rand
                PixelFormat.TRANSLUCENT);
        // Lage absolut von oben links (2026-12-06): so kann gleiten() zwischen allen Ecken/Groessen ueberblenden
        int px, py;
        switch (groesse.startsWith("Fast") ? "center" : position) {
            case "top-left": px = rand; py = rand; break;
            case "bottom-left": px = rand; py = H - hh - rand; break;
            case "bottom-right": px = W - w - rand; py = H - hh - rand; break;
            case "center": px = (W - w) / 2; py = (H - hh) / 2; break;
            default: px = W - w - rand; py = rand;
        }
        p.gravity = Gravity.TOP | Gravity.LEFT;
        p.x = px;
        p.y = py;
        p.setTitle("ESPHomeRemote Kamera");
        // Herein-/Hinausgleiten von rechts wie bei Apple TV (2026-12-05). Das System animiert das ganze Fenster
        // (fluessig, ohne Neu-Layout pro Bild); die Dauer folgt der Animations-Skalierung des Geraets.
        final int anim = c.getResources().getIdentifier("KameraFenster", "style", c.getPackageName());
        if (anim != 0) p.windowAnimations = anim;
        return p;
    }

    // Lage des Namens im Bild (2026-12-07, Nutzer: einstellbar, Standard oben rechts)
    private static String titelLage(String l) {
        switch (l) {
            case "top-left": case "top-center": case "bottom-left": case "bottom-center": case "bottom-right": return l;
            default: return "top-right";
        }
    }

    private static void zeigen(AccessibilityService s, String k, String name, String b, String groesse, String position, float breite,
                               boolean x, boolean klingel, String tlage) throws Exception {
        WindowManager wm = (WindowManager) s.getSystemService(Context.WINDOW_SERVICE);
        WindowManager.LayoutParams p = lage(s, groesse, position, breite, x);
        final String neuHa = groesse + "|" + position + "|" + breite;
        final boolean gleicheLage = neuHa.equals(haLage);
        haLage = neuHa;
        if (rahmen != null && b.equals(basis) && x == mitX) {
            // Fenster offen: andere Kamera blendet auf der Seite ueber die alte, Groesse/Ecke gleiten dorthin
            if (k.equals(kamera)) web.evaluateJavascript("titel(" + JSONObject.quote(name) + ")", null);
            else web.evaluateJavascript("wechsel(" + JSONObject.quote(k) + "," + JSONObject.quote(name) + ")", null);
            kamera = k;
            web.evaluateJavascript("klingel(" + klingel + ")", null);
            web.evaluateJavascript("lage(" + JSONObject.quote(tlage) + ")", null);
            klingelRahmen(klingel);
            // Lage nur aendern, wenn HA eine andere vorgibt - sonst bleibt das Fenster, wo man es hingeschoben hat
            if (!gleicheLage) gleiten(wm, p, 700);
            return;
        }
        aus();
        kamera = k;
        basis = b;
        vorVoll = null;
        rahmen = x ? new Griff(s) : new FrameLayout(s);
        // Runde Karte wie im HA-Theme (Nutzer 2026-11-01: "Ecken schoen rund, moderner, der duenne weisse Rahmen
        // gefaellt mir"). Das Bild liegt mit Abstand innerhalb, nur leicht gerundet - so schneidet die grosse Rundung
        // nichts vom Kamerabild ab (vorher fehlte unten rechts ein Teil des Kamera-Namens).
        final float dp = s.getResources().getDisplayMetrics().density;
        GradientDrawable bg = new GradientDrawable();
        bg.setColor(0xFF1C1C1E);
        bg.setCornerRadius(18 * dp);
        bg.setStroke(Math.max(1, Math.round(1.2f * dp)), 0x80FFFFFF);
        rahmen.setBackground(bg);
        rahmenBg = bg;
        final int pad = Math.round(6 * dp);
        rahmen.setPadding(pad, pad, pad, pad);
        FrameLayout innen = new FrameLayout(s);
        GradientDrawable ib = new GradientDrawable();
        ib.setColor(Color.BLACK);
        ib.setCornerRadius(6 * dp);
        innen.setBackground(ib);
        innen.setClipToOutline(true);
        web = new WebView(s);
        web.setBackgroundColor(Color.BLACK);
        WebSettings ws = web.getSettings();
        ws.setJavaScriptEnabled(true);
        ws.setMediaPlaybackRequiresUserGesture(false);
        ws.setMixedContentMode(WebSettings.MIXED_CONTENT_ALWAYS_ALLOW);
        ws.setDomStorageEnabled(true);
        // Seite genau so breit wie das Fenster (2026-11-01: mit viewport=device-width war sie bildschirmbreit und das
        // Bild in kleinen Fenstern beschnitten - "je groesser das Fenster, desto weniger abgeschnitten")
        ws.setUseWideViewPort(false);
        ws.setLoadWithOverviewMode(false);
        web.setWebChromeClient(new WebChromeClient());
        web.setFocusable(false);
        innen.addView(web, new FrameLayout.LayoutParams(FrameLayout.LayoutParams.MATCH_PARENT, FrameLayout.LayoutParams.MATCH_PARENT));
        rahmen.addView(innen, new FrameLayout.LayoutParams(FrameLayout.LayoutParams.MATCH_PARENT, FrameLayout.LayoutParams.MATCH_PARENT));
        mitX = x;
        if (x) schliessKnopf(s, rahmen, dp);
        lp = p;
        wm.addView(rahmen, p);
        klingelRahmen(klingel);
        // Basis = HA: Anfragen der Seite gehen an denselben Ursprung (kein CORS noetig)
        final int i = b.indexOf("/api/");
        web.loadDataWithBaseURL(i > 0 ? b.substring(0, i + 1) : b, seite(k, name, b, klingel, tlage, x), "text/html", "utf-8", null);
        Log.i(State.TAG, "Kamera " + k + " (" + groesse + ", " + position + ")");
    }

    // Fenster gleitet/waechst zur neuen Lage (Groesse oder Ecke geaendert) statt zu springen
    private static void gleiten(WindowManager wm, WindowManager.LayoutParams ziel, long ms) {
        if (lageAnim != null) lageAnim.cancel();
        final WindowManager.LayoutParams a = lp;
        if (a == null || rahmen == null) return;
        final int x0 = a.x, y0 = a.y, w0 = a.width, h0 = a.height;
        if (x0 == ziel.x && y0 == ziel.y && w0 == ziel.width && h0 == ziel.height) return;
        final View r = rahmen;
        final ValueAnimator va = ValueAnimator.ofFloat(0f, 1f);
        va.setDuration(ms);
        va.setInterpolator(new DecelerateInterpolator(2f));
        va.addUpdateListener(v -> {
            if (rahmen != r) { v.cancel(); return; }
            final float f = (float) v.getAnimatedValue();
            a.x = Math.round(x0 + (ziel.x - x0) * f);
            a.y = Math.round(y0 + (ziel.y - y0) * f);
            a.width = Math.round(w0 + (ziel.width - w0) * f);
            a.height = Math.round(h0 + (ziel.height - h0) * f);
            try { wm.updateViewLayout(r, a); } catch (Exception ignored) { }
        });
        lageAnim = va;
        va.start();
    }

    // Klingel: Rahmen in Blau, die ersten Sekunden pulsierend; sonst duenn weiss wie bisher
    private static void klingelRahmen(boolean an) {
        if (puls != null) { puls.cancel(); puls = null; }
        final GradientDrawable bg = rahmenBg;
        if (bg == null || rahmen == null) return;
        final float dp = rahmen.getResources().getDisplayMetrics().density;
        if (!an) {
            bg.setStroke(Math.max(1, Math.round(1.2f * dp)), 0x80FFFFFF);
            return;
        }
        final int breit = Math.max(2, Math.round(3f * dp));
        final ValueAnimator va = ValueAnimator.ofFloat(0f, 1f);
        va.setDuration(900);
        va.setRepeatMode(ValueAnimator.REVERSE);
        va.setRepeatCount(9);   // ~9 s pulsieren, dann bleibt er kraeftig blau
        va.addUpdateListener(v -> {
            final float f = (float) v.getAnimatedValue();
            final int alpha = Math.round(0x55 + (0xFF - 0x55) * f);
            bg.setStroke(Math.round(breit * (0.7f + 0.6f * f)), (alpha << 24) | (BLAU & 0xFFFFFF));
        });
        va.addListener(new android.animation.AnimatorListenerAdapter() {
            @Override public void onAnimationEnd(android.animation.Animator an2) { bg.setStroke(breit, BLAU); }
        });
        puls = va;
        va.start();
    }

    // Touch-Geraete (1.31): verschieben, mit zwei Fingern skalieren, doppelt tippen = fast Vollbild, ueber den Rand
    // schieben/wischen = schliessen. Beim Loslassen rastet das Fenster in der naechsten Ecke ein; die Lage geht an HA.
    private static final class Griff extends FrameLayout {
        private final int slop;
        private final ScaleGestureDetector sg;
        private final GestureDetector gd;
        private float x0, y0, skala;
        private int lx0, ly0, w0;
        private boolean zieht, skaliert, aufX;
        private VelocityTracker vt;

        Griff(Context c) {
            super(c);
            slop = ViewConfiguration.get(c).getScaledTouchSlop();
            sg = new ScaleGestureDetector(c, new ScaleGestureDetector.SimpleOnScaleGestureListener() {
                @Override public boolean onScaleBegin(ScaleGestureDetector d) {
                    if (lp == null || rahmen != Griff.this) return false;
                    if (lageAnim != null) lageAnim.cancel();
                    skaliert = true;
                    zieht = false;
                    skala = 1f;
                    w0 = lp.width;
                    return true;
                }
                @Override public boolean onScale(ScaleGestureDetector d) {
                    if (lp == null || rahmen != Griff.this) return false;
                    skala *= d.getScaleFactor();
                    final DisplayMetrics m = getResources().getDisplayMetrics();
                    final int W = m.widthPixels, H = m.heightPixels, rand = Math.round(W * 0.025f);
                    final int w = Math.max(Math.round(W * 0.18f), Math.min(W - 2 * rand, Math.round(w0 * skala)));
                    final int hh = Math.min(H - 2 * rand, Math.round(w * 9f / 16f));
                    // um die Mitte zwischen den Fingern wachsen
                    final float fx = d.getFocusX() / Math.max(1, lp.width), fy = d.getFocusY() / Math.max(1, lp.height);
                    final int ax = lp.x + Math.round(lp.width * fx), ay = lp.y + Math.round(lp.height * fy);
                    lp.width = w;
                    lp.height = hh;
                    lp.x = Math.max(rand - w / 2, Math.min(W - rand - w / 2, ax - Math.round(w * fx)));
                    lp.y = Math.max(0, Math.min(H - hh, ay - Math.round(hh * fy)));
                    setzen();
                    return true;
                }
            });
            sg.setQuickScaleEnabled(false);
            gd = new GestureDetector(c, new GestureDetector.SimpleOnGestureListener() {
                @Override public boolean onDown(MotionEvent e) { return true; }
                @Override public boolean onDoubleTap(MotionEvent e) {
                    vollUmschalten();
                    return true;
                }
            });
        }

        private void setzen() {
            try { ((WindowManager) getContext().getSystemService(Context.WINDOW_SERVICE)).updateViewLayout(this, lp); }
            catch (Exception ignored) { }
        }

        // Beruehrung auf dem X bleibt beim X, alles andere sind Gesten am Fenster (die Seite darin braucht keine)
        private boolean aufDemX(MotionEvent e) {
            final View x = findViewById(X_ID);
            if (x == null) return false;
            final Rect r = new Rect();
            x.getHitRect(r);
            r.inset(-Math.round(6 * getResources().getDisplayMetrics().density), -Math.round(6 * getResources().getDisplayMetrics().density));
            return r.contains(Math.round(e.getX()), Math.round(e.getY()));
        }

        @Override public boolean onInterceptTouchEvent(MotionEvent e) {
            if (e.getActionMasked() == MotionEvent.ACTION_DOWN) {
                aufX = aufDemX(e);
                if (aufX) return false;
                anfang(e);
                return true;
            }
            return !aufX;
        }

        private void anfang(MotionEvent e) {
            x0 = e.getRawX();
            y0 = e.getRawY();
            lx0 = lp != null ? lp.x : 0;
            ly0 = lp != null ? lp.y : 0;
            zieht = false;
            skaliert = false;
            if (vt != null) vt.recycle();
            vt = VelocityTracker.obtain();
            vt.addMovement(e);
        }

        @Override public boolean onTouchEvent(MotionEvent e) {
            if (aufX) return false;
            sg.onTouchEvent(e);
            gd.onTouchEvent(e);
            switch (e.getActionMasked()) {
                case MotionEvent.ACTION_DOWN:
                    anfang(e);
                    return true;
                case MotionEvent.ACTION_MOVE:
                    if (vt != null) vt.addMovement(e);
                    if (skaliert || e.getPointerCount() > 1 || lp == null || rahmen != this) return true;
                    final float dx = e.getRawX() - x0, dy = e.getRawY() - y0;
                    if (!zieht && Math.hypot(dx, dy) > slop) {
                        zieht = true;
                        if (lageAnim != null) lageAnim.cancel();
                    }
                    if (zieht) {
                        final int H = getResources().getDisplayMetrics().heightPixels;
                        lp.x = lx0 + Math.round(dx);
                        lp.y = Math.max(0, Math.min(H - lp.height, ly0 + Math.round(dy)));
                        setzen();
                    }
                    return true;
                case MotionEvent.ACTION_UP:
                case MotionEvent.ACTION_CANCEL:
                    if (rahmen == this && lp != null && (zieht || skaliert)) {
                        float v = 0;
                        if (vt != null) { vt.addMovement(e); vt.computeCurrentVelocity(1000); v = vt.getXVelocity(); }
                        final int W = getResources().getDisplayMetrics().widthPixels;
                        final boolean rechtsRaus = lp.x + lp.width * 0.6f > W || (v > 1800 && lp.x + lp.width > W * 0.92f);
                        final boolean linksRaus = lp.x < -lp.width * 0.4f || (v < -1800 && lp.x < W * 0.08f);
                        if (zieht && e.getActionMasked() == MotionEvent.ACTION_UP && (rechtsRaus || linksRaus)) {
                            final Context c = getContext();
                            aus();
                            zuMelden(c);
                        } else {
                            einrasten();
                        }
                    }
                    zieht = false;
                    skaliert = false;
                    if (vt != null) { vt.recycle(); vt = null; }
                    return true;
                default:
                    return true;
            }
        }

        // in die naechste Ecke gleiten; fast so breit wie der Bildschirm = fast Vollbild
        private void einrasten() {
            if (lp == null) return;
            final DisplayMetrics m = getResources().getDisplayMetrics();
            final int W = m.widthPixels;
            final boolean voll = lp.width >= W * 0.85f;
            final float breite = lp.width / (float) W;
            final String pos = (lp.y + lp.height / 2 < m.heightPixels / 2 ? "top-" : "bottom-")
                    + (lp.x + lp.width / 2 < W / 2 ? "left" : "right");
            final String gr = voll ? "Fast Vollbild" : breite < 0.29f ? "Klein" : breite < 0.42f ? "Mittel" : "Groß";
            nachLage(getContext(), gr, pos, voll ? 0f : breite);
        }

        private void vollUmschalten() {
            if (lp == null || rahmen != this) return;
            final int W = getResources().getDisplayMetrics().widthPixels;
            if (lp.width >= W * 0.85f) {   // zurueck in die Lage davor
                final WindowManager.LayoutParams v = vorVoll;
                vorVoll = null;
                if (v != null) {
                    final float breite = v.width / (float) W;
                    final String pos = (v.y + v.height / 2 < getResources().getDisplayMetrics().heightPixels / 2 ? "top-" : "bottom-")
                            + (v.x + v.width / 2 < W / 2 ? "left" : "right");
                    nachLage(getContext(), breite < 0.29f ? "Klein" : breite < 0.42f ? "Mittel" : "Groß", pos, breite);
                } else {
                    nachLage(getContext(), "Mittel", "top-right", 0f);
                }
            } else {
                vorVoll = new WindowManager.LayoutParams();
                vorVoll.copyFrom(lp);
                nachLage(getContext(), "Fast Vollbild", "center", 0f);
            }
        }
    }

    // Fenster in die Lage gleiten lassen und sie an HA melden (gemerkt, wenn "Lage merken" an ist)
    private static void nachLage(Context c, String groesse, String position, float breite) {
        if (lp == null || rahmen == null) return;
        breite = Math.round(breite * 1000) / 1000f;   // so, wie HA sie zurueckschickt
        final WindowManager.LayoutParams z = lage(c, groesse, position, breite, mitX);
        gleiten((WindowManager) c.getSystemService(Context.WINDOW_SERVICE), z, 280);
        // haLage bleibt die letzte Anweisung von HA: erst eine andere Vorgabe (Groesse/Ecke-Dienst) bewegt das Fenster
        try {
            final JSONObject j = new JSONObject().put("aktion", "lage").put("position", position).put("groesse", groesse);
            if (breite > 0) j.put("breite", (double) breite);
            melden(c, j);
        } catch (Exception ignored) { }
    }

    static void aus() {
        h.removeCallbacks(schliessen);
        if (lageAnim != null) { lageAnim.cancel(); lageAnim = null; }
        if (puls != null) { puls.cancel(); puls = null; }
        if (rahmen == null) return;
        final FrameLayout r = rahmen;
        final WebView w = web;
        rahmen = null;
        web = null;
        kamera = "";
        lp = null;
        rahmenBg = null;
        try { w.evaluateJavascript("schluss()", null); } catch (Exception ignored) { }
        h.postDelayed(() -> {
            try {
                ((WindowManager) r.getContext().getSystemService(Context.WINDOW_SERVICE)).removeView(r);
            } catch (Exception ignored) { }
            try { w.destroy(); } catch (Exception ignored) { }
        }, 150);
    }

    // Webseite im Overlay: WebRTC (Angebot an HA, Antwort + Kandidaten zurueck), sonst HLS, sonst Standbilder.
    // Jede Kamera ist eine Ebene (.e): zuerst das letzte Standbild (sofort da), das Live-Video blendet darueber.
    // wechsel() legt die neue Kamera als Ebene obenauf und blendet sie ueber die alte, die danach geschlossen wird.
    private static String seite(String k, String name, String b, boolean klingel, String tlage, boolean x) {
        return "<!doctype html><html><head><style>"
                + "@font-face{font-family:A;src:url(/local/fonts/Audiowide-Regular.ttf)}"
                + "html,body{margin:0;height:100%;background:#000;overflow:hidden;font-family:A,sans-serif}"
                + ".e{position:fixed;inset:0;background:#000;opacity:0;transition:opacity .5s ease}.e.da{opacity:1}"
                + ".e video,.e img{position:absolute;left:0;top:0;width:100%;height:100%;object-fit:contain}"
                + ".e video{opacity:0;transition:opacity .6s ease}.e video.da{opacity:1}"
                + "#t{position:fixed;z-index:5;left:0;right:0;top:0;padding:6px 10px;color:#fff;font-size:15px;"
                + "background:linear-gradient(#000a,#0000);font-weight:600;display:flex;align-items:center;gap:8px}#t.leer{display:none}"
                // Lage des Namens: oben/unten x links/Mitte/rechts; oben rechts mit X (Touch) Platz fuer das X lassen
                + "#t.bottom{top:auto;bottom:0;background:linear-gradient(#0000,#000a)}#t.center{justify-content:center}"
                + "#t.right{justify-content:flex-end}#t.right #g{order:2}body.mitx #t.top.right{padding-right:56px}"
                + "#g{display:none;flex:none;width:26px;height:26px;border-radius:50%;background:#3B82F6;align-items:center;"
                + "justify-content:center;animation:puls 1.5s ease-out 6}body.klingel #g{display:flex}"
                + "#g svg{width:17px;height:17px;fill:#fff;transform-origin:50% 12%;animation:wackel 1.5s ease-in-out 6}"
                + "@keyframes puls{0%{box-shadow:0 0 0 0 rgba(59,130,246,.75)}70%,100%{box-shadow:0 0 0 11px rgba(59,130,246,0)}}"
                + "@keyframes wackel{0%,55%,100%{transform:rotate(0)}8%{transform:rotate(18deg)}18%{transform:rotate(-15deg)}"
                + "28%{transform:rotate(10deg)}38%{transform:rotate(-6deg)}47%{transform:rotate(3deg)}}"
                // 2026-12-28 (2.0, Nutzer: "angelehnt an das neue Lautstaerke-Popup aufpeppen, rechts 'Uhr' hinter die Uhrzeit"):
                // Glas-Feld mit Farbton je Zustand (blau laeuft, bernstein pausiert, gruen fertig), Druckersymbol im Ring,
                // Prozent als farbige Pille, dickere Leiste mit Lichtlauf und pulsierender Spitze, Einblenden mit leichtem Federn
                + "#ls{--c:#60A5FA;--c2:#BAE6FD;--cb:#60A5FA2E;--cr:#60A5FA80;--gl:#3B82F640;"
                + "position:fixed;z-index:6;left:18px;right:18px;bottom:16px;padding:11px 15px 13px;color:#fff;"
                + "font:300 11px/1.2 system-ui,-apple-system,Roboto,sans-serif;font-variant-numeric:tabular-nums;letter-spacing:.02em;"
                + "background:rgba(12,14,20,.6);-webkit-backdrop-filter:blur(16px) saturate(1.6);backdrop-filter:blur(16px) saturate(1.6);"
                + "border:1px solid var(--cr);border-radius:16px;box-shadow:0 8px 28px #0008,0 0 22px var(--gl),inset 0 1px 0 #ffffff14;"
                + "display:none;transition:border-color .6s,box-shadow .6s}"
                + "#ls.da{display:block;animation:lsein .5s cubic-bezier(.34,1.56,.64,1)}#ls.top{bottom:auto;top:16px}"
                + "#ls.pause{--c:#FBBF24;--c2:#FDE68A;--cb:#FBBF242E;--cr:#FBBF2480;--gl:#F59E0B40}"
                + "#ls.fertig{--c:#4ADE80;--c2:#BBF7D0;--cb:#4ADE802E;--cr:#4ADE8080;--gl:#22C55E40}"
                + "@keyframes lsein{from{opacity:0;transform:translateY(10px) scale(.95)}to{opacity:1;transform:none}}"
                + "#lt{display:flex;justify-content:space-between;align-items:center;gap:12px;margin-bottom:11px;white-space:nowrap}"
                + "#lt1,#lt2{display:flex;align-items:center}"
                + "#lt b{font-weight:600;font-size:15px;letter-spacing:.01em}"
                + "#lt i{font-style:normal;font-weight:500;font-size:9px;letter-spacing:.16em;text-transform:uppercase;opacity:.55;margin-left:7px}"
                + "#lt2 i{margin:0 7px 0 0}#lt u{text-decoration:none;font-weight:300;font-size:11px;opacity:.6;margin-left:4px}"
                + "#ly{flex:none;width:24px;height:24px;margin-right:9px;border-radius:50%;display:flex;align-items:center;justify-content:center;"
                + "background:var(--cb);border:1px solid var(--cr);box-shadow:0 0 10px var(--gl)}#ly svg{width:14px;height:14px;fill:var(--c)}"
                + "#lp{display:inline-flex;align-items:center;gap:4px;margin-left:11px;padding:2px 8px 2px 8px;border-radius:999px;"
                + "font:600 11px/1.3 system-ui,Roboto,sans-serif;font-variant-numeric:tabular-nums;color:var(--c);background:var(--cb);"
                + "border:1px solid var(--cr);text-shadow:0 0 8px var(--gl)}#lp svg{width:11px;height:11px;fill:var(--c)}"
                + "#ls.fertig #lp{animation:lspop .6s cubic-bezier(.34,1.8,.64,1)}"
                + "@keyframes lspop{0%{transform:scale(.6)}100%{transform:none}}"
                + "#lb{position:relative;height:3px;border-radius:3px;background:#ffffff1f;"
                + "background-image:repeating-linear-gradient(90deg,#0000 0 calc(10% - 1px),#ffffff38 calc(10% - 1px) 10%)}"
                + "#lf{position:relative;overflow:hidden;height:100%;width:0;border-radius:3px;"
                + "background:linear-gradient(90deg,var(--cb),var(--c) 70%,var(--c2));box-shadow:0 0 10px var(--c);transition:width 1s linear}"
                + "#lf:after{content:'';position:absolute;top:0;bottom:0;left:0;width:45%;"
                + "background:linear-gradient(90deg,#fff0,#ffffffb3,#fff0);animation:lswelle 3.2s ease-in-out infinite}"
                + "@keyframes lswelle{0%{transform:translateX(-110%)}60%,100%{transform:translateX(240%)}}"
                + "#lk{position:absolute;top:50%;left:0;width:3px;height:11px;margin:-5.5px 0 0 -1.5px;border-radius:2px;background:var(--c2);"
                + "box-shadow:0 0 6px 1px var(--c),0 0 16px 4px var(--gl);transition:left 1s linear;animation:lspuls 2s ease-in-out infinite}"
                + "@keyframes lspuls{50%{box-shadow:0 0 9px 2px var(--c),0 0 24px 7px var(--gl)}}"
                + "#ls.fertig #lk{display:none}#ls.pause #lf:after{display:none}#ls.pause #lk{animation:none}"
                // Zusatzwert (2026-12-08, 1.29+, z. B. Druckbetttemperatur): mit feinem Trennstrich hinter Restzeit/Fertig
                + "#lt .lw{display:flex;align-items:center;margin-left:13px;padding-left:13px;border-left:1px solid #ffffff2e}#lt .lw i{margin:0 7px 0 0}"
                + "#lt .lw b{font-size:13px;font-weight:500}"
                + "body.lsu #t.bottom{bottom:78px}body.lso #t.top{top:78px}"
                // Kleines Fenster (2026-12-08, 1.28): Name und Leiste "fixed" wie das Bild; enger, ohne Beschriftungen
                + "@media(max-width:520px){#ls{left:8px;right:8px;bottom:8px;padding:6px 9px 8px;border-radius:11px;font-size:10px}"
                + "#ls.top{top:8px}#lt{margin-bottom:6px;gap:8px}#lt b{font-size:11px}#lt i{display:none}#lt u{font-size:9px;margin-left:2px}"
                + "#ly{width:16px;height:16px;margin-right:6px}#ly svg{width:10px;height:10px}#lp{margin-left:7px;padding:0 5px;font-size:9px}"
                + "#lp svg{width:8px;height:8px}#lb{height:2px}#lk{height:8px;margin-top:-4px}"
                + "#lt .lw{margin-left:8px;padding-left:8px}#lt .lw b{font-size:10px}#lt .lw i{display:inline;margin-right:4px}"
                + "body.lsu #t.bottom{bottom:48px}body.lso #t.top{top:48px}}"
                + "#m{position:absolute;z-index:4;inset:0;display:flex;align-items:center;justify-content:center;color:#aaa;font-size:14px;pointer-events:none}"
                + "</style></head><body><div id=m>Verbinde …</div><div id=t><span id=g><svg viewBox='0 0 24 24'><path d='"
                + "M21,19V20H3V19L5,17V11C5,7.9 7.03,5.17 10,4.29C10,4.19 10,4.1 10,4A2,2 0 0,1 12,2A2,2 0 0,1 14,4C14,4.1 14,4.19 "
                + "14,4.29C16.97,5.17 19,7.9 19,11V17L21,19M14,21A2,2 0 0,1 12,23A2,2 0 0,1 10,21'/></svg></span><span id=n></span></div>"
                + "<div id=ls><div id=lt><span id=lt1></span><span id=lt2></span></div><div id=lb><div id=lf></div><div id=lk></div></div></div><script>"
                + "function lage(l){const [v,h]=l.split('-');t.className=(t.classList.contains('leer')?'leer ':'')+v+' '+h}"
                + "const B=" + JSONObject.quote(b) + ";let N=" + JSONObject.quote(name) + ",KL=" + klingel + ";const alle=[];"
                + "const m=document.getElementById('m'),t=document.getElementById('t'),n=document.getElementById('n');"
                + "function zeige(){n.textContent=N;t.classList.toggle('leer',!N&&!KL);document.body.classList.toggle('klingel',KL)}"   // nur der Name, keine Uhr (Nutzer 2026-11-01)
                + "function titel(x){N=x;zeige()}function klingel(x){KL=!!x;zeige()}zeige();"
                + "document.body.classList.toggle('mitx'," + x + ");lage(" + JSONObject.quote(tlage) + ");"
                + "function bildUrl(K){return B+'/bild?kamera='+encodeURIComponent(K)+'&t='+Date.now()}"
                + "function abmelden(o){if(o.sid)fetch(B+'/schluss',{method:'POST',headers:{'Content-Type':'application/json'},body:JSON.stringify({kamera:o.K,sitzung:o.sid})});o.sid=''}"
                + "function stopp(o){o.aus=true;try{o.pc&&o.pc.close()}catch(e){}o.pc=null;abmelden(o);try{o.v.pause();o.v.srcObject=null;o.v.removeAttribute('src')}catch(e){}}"
                + "function weg(o){stopp(o);o.d.remove();const i=alle.indexOf(o);if(i>=0)alle.splice(i,1)}"
                + "function schluss(){alle.slice().forEach(stopp)}"
                // Ebene sichtbar: einblenden, aeltere Ebenen danach schliessen
                + "function sichtbar(o){if(o.aus||o.d.classList.contains('da'))return;o.d.classList.add('da');m.textContent='';"
                + "const i=alle.indexOf(o);alle.slice(0,i).forEach(a=>{if(!a.fort){a.fort=true;setTimeout(()=>weg(a),650)}})}"
                + "function live(o){if(o.aus)return;o.v.classList.add('da');sichtbar(o);setTimeout(()=>{if(!o.aus)o.im.hidden=true},800)}"
                + "function laeuft(o,ms){return new Promise((ok,nein)=>{if(o.v.readyState>=2)return ok();const z=setTimeout(()=>nein('zeit'),ms);"
                + "o.v.addEventListener('playing',()=>{clearTimeout(z);ok()},{once:true})})}"
                + "async function webrtc(o){const pc=o.pc=new RTCPeerConnection();pc.addTransceiver('video',{direction:'recvonly'});"
                + "pc.addTransceiver('audio',{direction:'recvonly'});pc.ontrack=e=>{if(!o.v.srcObject)o.v.srcObject=e.streams[0]||new MediaStream([e.track])};"
                + "await pc.setLocalDescription(await pc.createOffer());"
                + "await new Promise(ok=>{if(pc.iceGatheringState==='complete')return ok();const z=setTimeout(ok,1500);"
                + "pc.addEventListener('icegatheringstatechange',()=>{if(pc.iceGatheringState==='complete'){clearTimeout(z);ok()}})});"
                + "if(o.aus)throw 'aus';const r=await(await fetch(B+'/offer',{method:'POST',headers:{'Content-Type':'application/json'},"
                + "body:JSON.stringify({kamera:o.K,sdp:pc.localDescription.sdp})})).json();if(r.fehler)throw r.fehler;o.sid=r.sitzung||'';"
                + "if(o.aus){abmelden(o);throw 'aus'}"
                + "await pc.setRemoteDescription({type:'answer',sdp:r.sdp});for(const c of r.kandidaten||[]){try{await pc.addIceCandidate(c)}catch(e){}}"
                + "await laeuft(o,8000)}"
                + "async function hls(o){try{o.pc&&o.pc.close()}catch(e){}o.pc=null;abmelden(o);o.v.srcObject=null;"
                + "const r=await(await fetch(B+'/hls?kamera='+encodeURIComponent(o.K))).json();"
                + "if(!r.url)throw r.fehler||'hls';if(o.aus)throw 'aus';o.v.src=r.url;o.v.play().catch(()=>{});await laeuft(o,12000)}"
                + "function bilder(o){o.v.hidden=true;const lade=()=>{if(o.aus)return;const x=new Image();"
                + "x.onload=()=>{if(o.aus)return;o.im.hidden=false;o.im.src=x.src;sichtbar(o);setTimeout(lade,1200)};"
                + "x.onerror=()=>setTimeout(lade,3000);x.src=bildUrl(o.K)};lade()}"
                + "function start(K){const d=document.createElement('div');d.className='e';d.innerHTML='<img><video autoplay muted playsinline></video>';"
                + "document.body.insertBefore(d,m);const o={K,d,im:d.querySelector('img'),v:d.querySelector('video'),pc:null,sid:'',aus:false};alle.push(o);"
                + "const s=new Image();s.onload=()=>{if(o.aus||o.v.classList.contains('da'))return;o.im.src=s.src;sichtbar(o)};s.src=bildUrl(K);"   // sofort ein Bild
                + "(async()=>{try{await webrtc(o);live(o);return}catch(e){console.log('webrtc',e)}if(o.aus)return;"
                + "try{await hls(o);live(o);return}catch(e){console.log('hls',e)}if(o.aus)return;bilder(o)})()}"
                // Kamerawechsel: noch nicht sichtbare Ebenen verwerfen, neue Ebene obenauf
                // Leiste: alle 30 s von HA, dazwischen zaehlt die Seite selbst weiter
                + "let AK=" + JSONObject.quote(k) + ",L=null,LT=0;"
                + "function lHol(){const K=AK;fetch(B+'/leiste?kamera='+encodeURIComponent(K)).then(r=>r.json())"
                + ".then(j=>{if(K!==AK)return;L=j&&j.lage?j:null;LT=Date.now();lZeig()}).catch(()=>{})}"
                + "function esc(x){return String(x).replace(/[&<>\"']/g,c=>'&#'+c.charCodeAt(0)+';')}"
                + "function dz(s){s=Math.max(0,Math.round(s));const h=Math.floor(s/3600),mi=Math.floor(s%3600/60),se=s%60,z=x=>String(x).padStart(2,'0');"
                + "return h?h+':'+z(mi)+':'+z(se):mi+':'+z(se)}"
                + "const SD='<span id=ly><svg viewBox=\\'0 0 24 24\\'><path d=\\'M7,2H17V8H19V13H16.5L13,17H11L7.5,13H5V8H7V2M10,22H2V20H10A1,1 0 0,0 11,19V18H13V19A3,3 0 0,1 10,22Z\\'/></svg></span>';"
                + "const HK='<svg viewBox=\\'0 0 24 24\\'><path d=\\'M9,16.17L4.83,12L3.41,13.41L9,19L21,7L19.59,5.59L9,16.17Z\\'/></svg>';"
                + "let H1='',H2='';function lZeig(){const e=document.getElementById('ls');document.body.classList.remove('lsu','lso');"
                + "if(!L){e.className='';return}const r=Math.max(0,L.rest-(L.laeuft&&!L.pause?(Date.now()-LT)/1000:0));"
                + "let a=r<=0?1:L.dauer>0?1-r/L.dauer:L.anteil;a=Math.max(0,Math.min(1,a));"
                + "const W=L.wert&&(L.wert.wann==='immer'||r<=0)?'<span class=lw><i>'+esc(L.wert.name)+'</i><b>'+esc(L.wert.text)+'</b></span>':'';"
                + "const h1=SD+(r>0?'<b>'+dz(r)+'</b><i>'+(L.pause?'pausiert':'verbleibend')+'</i>':'<b>Fertig</b>')+W;"
                + "const h2='<i>'+(r>0?'fertig um':'um')+'</i><b>'+esc(L.ende)+'<u>Uhr</u></b><em id=lp>'+(r<=0?HK:'')+Math.round(a*100)+' %</em>';"
                + "if(h1!==H1)document.getElementById('lt1').innerHTML=H1=h1;if(h2!==H2)document.getElementById('lt2').innerHTML=H2=h2;"
                + "document.getElementById('lf').style.width=(a*100)+'%';document.getElementById('lk').style.left=(a*100)+'%';"
                + "const o=L.lage==='top';e.className='da'+(o?' top':'')+(r<=0?' fertig':L.pause?' pause':'');document.body.classList.add(o?'lso':'lsu')}"
                + "lHol();setInterval(lZeig,1000);setInterval(lHol,30000);"
                + "function wechsel(K,x){N=x;zeige();AK=K;L=null;lZeig();lHol();alle.filter(a=>!a.d.classList.contains('da')).forEach(weg);"
                + "if(alle.some(a=>a.K===K&&!a.fort))return;start(K)}"
                + "start(" + JSONObject.quote(k) + ");"
                + "</script></body></html>";
    }
}
