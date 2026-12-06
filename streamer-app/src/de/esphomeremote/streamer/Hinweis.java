package de.esphomeremote.streamer;

import android.accessibilityservice.AccessibilityService;
import android.content.Context;
import android.content.Intent;
import android.graphics.Color;
import android.graphics.PixelFormat;
import android.os.Handler;
import android.os.Looper;
import android.util.Base64;
import android.util.DisplayMetrics;
import android.util.Log;
import android.view.Gravity;
import android.view.View;
import android.view.WindowManager;
import android.view.animation.AccelerateInterpolator;
import android.view.animation.DecelerateInterpolator;
import android.webkit.JavascriptInterface;
import android.webkit.WebChromeClient;
import android.webkit.WebSettings;
import android.webkit.WebView;
import android.widget.FrameLayout;

import org.json.JSONObject;

import java.nio.charset.StandardCharsets;

// Hinweis-Banner (2026-12-06, App 1.23, Nutzer: "Hinweis-Banner ... gleitet oben herein, Symbol und Farbe").
// Ein kleines Fenster oben (rechts, mittig oder links) ueber allem, nimmt nie Fokus/Beruehrung. Inhalt als Webseite
// (Material-Design-Symbole wie im Menue). Erst wenn die Seite fertig gezeichnet ist (App.bereit(hoehe)), gleitet die Karte
// von oben herein; nach "sekunden" gleitet sie wieder hinaus. Ein neuer Hinweis ersetzt den alten.
//   am broadcast -a de.esphomeremote.streamer.HINWEIS -p de.esphomeremote.streamer --es daten <Base64-JSON>
//      JSON: {titel, text, icon (mdi-Name), farbe (#RRGGBB), sekunden, bild (URL), lage (rechts|mitte|links), basis}
//   ... --es aktion aus
final class Hinweis {
    static final String AKTION = "de.esphomeremote.streamer.HINWEIS";
    private static final Handler h = new Handler(Looper.getMainLooper());
    private static FrameLayout fenster;
    private static View karte;
    private static WebView web;
    private static final Runnable weg = Hinweis::aus;

    static void befehl(AccessibilityService s, Intent i) {
        if ("aus".equals(i.getStringExtra("aktion"))) { aus(); return; }
        try {
            final String d = i.getStringExtra("daten");
            if (d == null) return;
            zeigen(s, new JSONObject(new String(Base64.decode(d, Base64.DEFAULT), StandardCharsets.UTF_8)));
        } catch (Exception ex) {
            Log.w(State.TAG, "Hinweis: " + ex);
        }
    }

    private static void zeigen(AccessibilityService s, JSONObject j) {
        aus();
        final DisplayMetrics m = s.getResources().getDisplayMetrics();
        final float dp = m.density;
        final int breite = Math.round(Math.min(m.widthPixels * 0.36f, 520 * dp));
        final int rand = Math.round(m.widthPixels * 0.025f);
        final int hoeheMax = Math.round(160 * dp);
        WindowManager.LayoutParams p = new WindowManager.LayoutParams(breite, hoeheMax + rand,
                WindowManager.LayoutParams.TYPE_ACCESSIBILITY_OVERLAY,
                WindowManager.LayoutParams.FLAG_NOT_FOCUSABLE | WindowManager.LayoutParams.FLAG_NOT_TOUCHABLE
                        | WindowManager.LayoutParams.FLAG_LAYOUT_IN_SCREEN | WindowManager.LayoutParams.FLAG_HARDWARE_ACCELERATED,
                PixelFormat.TRANSLUCENT);
        final String lage = j.optString("lage", "rechts");
        p.gravity = Gravity.TOP | ("links".equals(lage) ? Gravity.LEFT : "mitte".equals(lage) ? Gravity.CENTER_HORIZONTAL : Gravity.RIGHT);
        p.x = "mitte".equals(lage) ? 0 : rand;
        p.y = 0;
        p.setTitle("ESPHomeRemote Hinweis");
        final FrameLayout f = new FrameLayout(s);
        final FrameLayout k = new FrameLayout(s);
        final WebView w = new WebView(s);
        w.setBackgroundColor(Color.TRANSPARENT);
        WebSettings ws = w.getSettings();
        ws.setJavaScriptEnabled(true);
        ws.setMixedContentMode(WebSettings.MIXED_CONTENT_ALWAYS_ALLOW);
        ws.setUseWideViewPort(false);
        ws.setLoadWithOverviewMode(false);
        w.setWebChromeClient(new WebChromeClient());
        w.setFocusable(false);
        final int sek = Math.max(2, Math.min(120, j.optInt("sekunden", 6)));
        w.addJavascriptInterface(new Object() {
            @JavascriptInterface public void bereit(final int hoehePx) {
                h.post(() -> einfahren(f, k, Math.round(Math.min(hoeheMax, Math.max(40 * dp, hoehePx * dp))), rand, sek));
            }
        }, "App");
        k.addView(w, new FrameLayout.LayoutParams(FrameLayout.LayoutParams.MATCH_PARENT, FrameLayout.LayoutParams.MATCH_PARENT));
        FrameLayout.LayoutParams kl = new FrameLayout.LayoutParams(FrameLayout.LayoutParams.MATCH_PARENT, hoeheMax);
        kl.topMargin = rand;
        f.addView(k, kl);
        k.setTranslationY(-(hoeheMax + rand) * 1.2f);   // noch oben ausserhalb, bis die Seite fertig ist
        fenster = f;
        karte = k;
        web = w;
        ((WindowManager) s.getSystemService(Context.WINDOW_SERVICE)).addView(f, p);
        final String basis = j.optString("basis", "");
        w.loadDataWithBaseURL(basis.isEmpty() ? "about:blank" : basis, seite(j), "text/html", "utf-8", null);
        h.postDelayed(() -> { if (karte == k && k.getTranslationY() < 0 && k.getAnimation() == null) einfahren(f, k, hoeheMax / 2, rand, sek); }, 2500);   // Notnagel
    }

    private static void einfahren(FrameLayout f, View k, int hoehe, int rand, int sek) {
        if (karte != k || k.getTag() != null) return;
        k.setTag("da");
        k.getLayoutParams().height = hoehe;
        k.requestLayout();
        WindowManager.LayoutParams p = (WindowManager.LayoutParams) f.getLayoutParams();
        p.height = hoehe + rand + Math.round(12 * k.getResources().getDisplayMetrics().density);
        try { ((WindowManager) f.getContext().getSystemService(Context.WINDOW_SERVICE)).updateViewLayout(f, p); } catch (Exception ignored) { }
        k.setTranslationY(-(hoehe + rand) * 1.2f);
        k.animate().translationY(0).setDuration(650).setInterpolator(new DecelerateInterpolator(2.2f)).start();
        h.removeCallbacks(weg);
        h.postDelayed(weg, sek * 1000L);
    }

    static void aus() {
        h.removeCallbacks(weg);
        final FrameLayout f = fenster;
        final View k = karte;
        final WebView w = web;
        fenster = null;
        karte = null;
        web = null;
        if (f == null) return;
        final Runnable ende = () -> {
            try { ((WindowManager) f.getContext().getSystemService(Context.WINDOW_SERVICE)).removeView(f); } catch (Exception ignored) { }
            try { if (w != null) w.destroy(); } catch (Exception ignored) { }
        };
        if (k == null || k.getTag() == null) { ende.run(); return; }
        k.animate().cancel();
        k.animate().translationY(-(k.getHeight() + k.getTop()) * 1.2f).setDuration(450)
                .setInterpolator(new AccelerateInterpolator(1.6f)).withEndAction(ende).start();
    }

    private static String seite(JSONObject j) {
        final String farbe = j.optString("farbe", "#3B82F6").matches("#[0-9A-Fa-f]{6}") ? j.optString("farbe", "#3B82F6") : "#3B82F6";
        final String icon = j.optString("icon", "bell").replaceAll("^mdi:", "").replaceAll("[^a-z0-9-]", "");
        final String bild = j.optString("bild", "");
        return "<!doctype html><html><head><meta charset=utf-8>"
                + "<link rel=stylesheet href='https://cdn.jsdelivr.net/npm/@mdi/font@7.4.47/css/materialdesignicons.min.css'><style>"
                + "html,body{margin:0;background:transparent;font-family:Roboto,'Segoe UI',Arial,sans-serif;overflow:hidden}"
                + "#k{display:flex;align-items:center;gap:14px;padding:14px 16px;border-radius:18px;background:rgba(28,28,30,.96);"
                + "border:1.2px solid rgba(255,255,255,.5);box-sizing:border-box;min-height:64px}"
                + "#i{flex:none;width:44px;height:44px;border-radius:50%;display:flex;align-items:center;justify-content:center;"
                + "background:" + farbe + ";color:#fff;font-size:26px;box-shadow:0 0 14px " + farbe + "88}"
                + "#x{flex:1;min-width:0}#t{color:#fff;font-size:17px;font-weight:600;white-space:nowrap;overflow:hidden;text-overflow:ellipsis}"
                + "#m{color:#b3b3b8;font-size:14px;margin-top:3px;display:-webkit-box;-webkit-line-clamp:3;-webkit-box-orient:vertical;overflow:hidden}"
                + "#m:empty{display:none}#b{flex:none;width:96px;height:54px;border-radius:8px;object-fit:cover;background:#000}"
                + "</style></head><body><div id=k><div id=i><span class='mdi mdi-" + icon + "'></span></div>"
                + "<div id=x><div id=t></div><div id=m></div></div>" + (bild.isEmpty() ? "" : "<img id=b>") + "</div><script>"
                + "const J=" + j.toString() + ";document.getElementById('t').textContent=J.titel||'';document.getElementById('m').textContent=J.text||'';"
                + "const b=document.getElementById('b');"
                + "function fertig(){if(window._f)return;window._f=1;App.bereit(Math.ceil(document.getElementById('k').getBoundingClientRect().height))}"
                + "const warte=[document.fonts.ready];if(b)warte.push(new Promise(ok=>{b.onload=b.onerror=ok;b.src=J.bild}));"
                + "Promise.all(warte).then(()=>requestAnimationFrame(fertig));setTimeout(fertig,1800);"
                + "</script></body></html>";
    }
}
