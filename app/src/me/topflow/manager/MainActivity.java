/* TopFlow manager: the window. The pages are in assets/www and can only talk to this class. SPDX-License-Identifier: MIT */
package me.topflow.manager;

import android.annotation.SuppressLint;
import android.app.Activity;
import android.content.ActivityNotFoundException;
import android.content.ClipData;
import android.content.Intent;
import android.graphics.Bitmap;
import android.graphics.BitmapFactory;
import android.graphics.Color;
import android.net.Uri;
import android.os.Build;
import android.os.Bundle;
import android.view.View;
import android.view.WindowManager;
import android.webkit.JavascriptInterface;
import android.webkit.ValueCallback;
import android.webkit.WebResourceRequest;
import android.webkit.WebResourceResponse;
import android.webkit.WebSettings;
import android.webkit.WebView;
import android.webkit.WebViewClient;
import android.widget.Toast;
import java.io.ByteArrayInputStream;
import java.io.IOException;
import java.io.InputStream;
import java.util.Collections;
import java.util.concurrent.ExecutorService;
import java.util.concurrent.Executors;
import org.json.JSONException;
import org.json.JSONObject;

public final class MainActivity extends Activity {
    private static final String HOME = "https://topflow.invalid/";      /* never asked for on the network: see shouldInterceptRequest */
    private static final int SCAN = 1, ALBUM = 2;
    private final ExecutorService pool = Executors.newFixedThreadPool(4);
    private WebView web;
    private Net net;
    private Vault vault;
    private volatile boolean ready;
    private volatile String text = "", from = "";        /* shared to the app before the page was there */

    @SuppressLint({"SetJavaScriptEnabled", "AddJavascriptInterface"})
    @Override
    protected void onCreate(Bundle b) {
        super.onCreate(b);
        net = new Net(this);
        vault = new Vault(this);
        web = new WebView(this);
        web.setBackgroundColor(Color.parseColor("#151a38"));
        web.setOverScrollMode(View.OVER_SCROLL_NEVER);
        web.setVerticalScrollBarEnabled(false);
        WebSettings s = web.getSettings();
        s.setJavaScriptEnabled(true);
        s.setAllowFileAccess(false);
        s.setAllowContentAccess(false);
        s.setDomStorageEnabled(false);
        s.setCacheMode(WebSettings.LOAD_NO_CACHE);
        s.setTextZoom(Math.min(125, s.getTextZoom()));
        web.setLongClickable(true);
        web.setWebViewClient(new Client());
        web.addJavascriptInterface(new Bridge(), "Host");
        setContentView(web);
        web.loadUrl(HOME + "index.html");
        if (b == null) shared(getIntent());
    }

    @Override protected void onNewIntent(Intent i) { super.onNewIntent(i); shared(i); }
    @Override protected void onResume() { super.onResume(); web.onResume(); js("hostShown(true)"); }
    @Override protected void onPause() { js("hostShown(false)"); web.onPause(); Widget.poke(this); super.onPause(); }
    @Override protected void onDestroy() { pool.shutdownNow(); web.destroy(); super.onDestroy(); }

    @Override
    public void onBackPressed() {
        web.evaluateJavascript("window.hostBack?hostBack():false", new ValueCallback<String>() {
            @Override public void onReceiveValue(String v) { if (!"true".equals(v)) moveTaskToBack(true); }
        });
    }

    /** Pages come out of the app. Everything else gets an empty answer, also when a page asks for it. */
    private final class Client extends WebViewClient {
        @Override
        public WebResourceResponse shouldInterceptRequest(WebView v, WebResourceRequest r) {
            String u = r.getUrl().toString();
            if (u.startsWith(HOME)) {
                String n = u.substring(HOME.length());
                String type = n.endsWith(".html") ? "text/html" : n.endsWith(".css") ? "text/css" : n.endsWith(".js") ? "application/javascript" : null;
                if (type != null && n.matches("[a-z]+\\.[a-z]+")) {
                    try { return new WebResourceResponse(type, "utf-8", getAssets().open("www/" + n)); } catch (IOException e) { /* not there */ }
                }
            }
            return new WebResourceResponse("text/plain", "utf-8", 404, "Not Found", Collections.<String, String>emptyMap(), new ByteArrayInputStream(new byte[0]));
        }
        public boolean shouldOverrideUrlLoading(WebView v, WebResourceRequest r) { return true; }     /* API 24; the jar here is 23 */
        @SuppressWarnings("deprecation") @Override public boolean shouldOverrideUrlLoading(WebView v, String u) { return true; }
    }

    private void js(final String s) {
        runOnUiThread(new Runnable() { @Override public void run() { if (ready) web.evaluateJavascript(s, null); } });
    }

    private void reply(int id, JSONObject o) { js("hostReply(" + id + "," + JSONObject.quote(o.toString()).replace("\u2028", "\\u2028").replace("\u2029", "\\u2029") + ")"); }

    private void text(final String t, final String f) {
        runOnUiThread(new Runnable() {
            @Override public void run() {
                if (ready) js("hostText(" + JSONObject.quote(t) + "," + JSONObject.quote(f) + ")");
                else { text = t; from = f; }
            }
        });
    }

    public final class Bridge {
        @JavascriptInterface
        public void call(final int id, final String name, final String args) {
            ready = true;
            pool.execute(new Runnable() {
                @Override public void run() {
                    JSONObject out = new JSONObject();
                    try { out = answer(name, new JSONObject(args)); } catch (JSONException e) { /* an empty answer */ }
                    reply(id, out);
                }
            });
        }
    }

    private JSONObject answer(String name, JSONObject q) throws JSONException {
        JSONObject o = new JSONObject();
        switch (name) {
            case "http": return net.http(q);
            case "net": return net.where();
            case "save": vault.put(q.getString("k"), q.getString("v"), q.optBoolean("secret")); break;
            case "load": o.put("v", vault.get(q.getString("k"), q.optBoolean("secret"))); break;
            case "qr":
                try { Object[] m = Qr.make(q.getString("text")); o.put("size", m[0]); o.put("bits", m[1]); } catch (Exception e) { o.put("size", 0); o.put("bits", ""); }
                break;
            case "start":
                o = net.where();
                o.put("version", BuildInfo.VERSION);
                o.put("ip", vault.get("ip", false));
                o.put("token", vault.get("token", true));
                o.put("theme", vault.get("theme", false));
                o.put("text", text);
                o.put("from", from);
                text = from = "";
                break;
            default: ui(name, q);
        }
        return o;
    }

    private void ui(final String name, final JSONObject q) {
        runOnUiThread(new Runnable() {
            @Override public void run() {
                switch (name) {
                    case "scan": startActivityForResult(new Intent(MainActivity.this, ScanActivity.class), SCAN); break;
                    case "album": album(); break;
                    case "awake":
                        if (q.optBoolean("on")) getWindow().addFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON);
                        else getWindow().clearFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON);
                        break;
                    case "color": color(q); break;
                    case "openapp": {          /* 测速软件：装了就打开，没装去下载页 */
                        boolean cn = "taier".equals(q.optString("app"));
                        String pkg = cn ? "com.cnspeedtest.globalspeed" : "org.zwanoo.android.speedtest";
                        Intent i = getPackageManager().getLaunchIntentForPackage(pkg);
                        String[] to = cn ? new String[]{"market://details?id=" + pkg, "https://app.mi.com/details?id=" + pkg} : new String[]{"https://www.speedtest.net/"};
                        for (int k = -1; k < to.length; k++) {
                            if (k >= 0) i = new Intent(Intent.ACTION_VIEW, Uri.parse(to[k]));
                            if (i != null) try { startActivity(i); break; } catch (ActivityNotFoundException e) { if (k == to.length - 1) say("手机无法打开下载页"); }
                        }
                        break;
                    }
                    case "share": {            /* 网络数据导出的表格，交给别的应用 */
                        Intent i = new Intent(Intent.ACTION_SEND);
                        i.setType("text/plain");
                        i.putExtra(Intent.EXTRA_SUBJECT, q.optString("name"));
                        i.putExtra(Intent.EXTRA_TITLE, q.optString("name"));
                        i.putExtra(Intent.EXTRA_TEXT, q.optString("text"));
                        try { startActivity(Intent.createChooser(i, "导出 " + q.optString("name"))); } catch (ActivityNotFoundException e) { say("手机没有可接收的应用"); }
                        break;
                    }
                    case "web":
                        String u = q.optString("url");
                        if (u.matches("http://[0-9.]{7,15}/") || u.matches("https://login\\.tailscale\\.com/a/[0-9A-Za-z]+")) try { startActivity(new Intent(Intent.ACTION_VIEW, Uri.parse(u))); } catch (ActivityNotFoundException e) { say("手机未安装浏览器"); }
                        break;
                    default:
                }
            }
        });
    }

    private void color(JSONObject q) {
        try {
            int page = Color.parseColor(q.optString("page"));
            boolean dark = q.optBoolean("dark", true);
            getWindow().setStatusBarColor(Color.parseColor(q.optString("top")));
            int f = !q.optBoolean("topdark", true) ? View.SYSTEM_UI_FLAG_LIGHT_STATUS_BAR : 0;
            if (Build.VERSION.SDK_INT >= 26) {       /* dark buttons on a light bar came with 26 */
                getWindow().setNavigationBarColor(Color.parseColor(q.optString("bar")));
                if (!dark) f |= 0x10;                 /* SYSTEM_UI_FLAG_LIGHT_NAVIGATION_BAR */
            }
            getWindow().getDecorView().setSystemUiVisibility(f);
            web.setBackgroundColor(page);
        } catch (IllegalArgumentException e) { /* keep the colours */ }
    }

    private void say(String t) { Toast.makeText(this, t, Toast.LENGTH_LONG).show(); }

    void album() {
        Intent i = new Intent(Intent.ACTION_GET_CONTENT).addCategory(Intent.CATEGORY_OPENABLE).setType("image/*");
        try { startActivityForResult(i, ALBUM); } catch (ActivityNotFoundException e) { say("这部手机没有可以选图片的 APP"); }
    }

    @Override
    protected void onActivityResult(int what, int ok, Intent i) {
        super.onActivityResult(what, ok, i);
        if (ok == ScanActivity.WANTS_ALBUM) { album(); return; }
        if (ok != RESULT_OK || i == null) return;
        if (what == SCAN) text(i.getStringExtra("text"), "camera");
        else if (what == ALBUM && i.getData() != null) picture(i.getData());
    }

    private void shared(Intent i) {
        if (i == null || !Intent.ACTION_SEND.equals(i.getAction())) return;
        Uri u = null;
        ClipData c = i.getClipData();
        if (i.getParcelableExtra(Intent.EXTRA_STREAM) instanceof Uri) u = i.getParcelableExtra(Intent.EXTRA_STREAM);
        else if (c != null && c.getItemCount() > 0) u = c.getItemAt(0).getUri();
        if (u != null && "content".equals(u.getScheme())) picture(u);
        else if (i.getStringExtra(Intent.EXTRA_TEXT) != null) text(i.getStringExtra(Intent.EXTRA_TEXT), "share");
    }

    private void picture(final Uri u) {
        pool.execute(new Runnable() {
            @Override public void run() {
                String t = null;
                try {
                    BitmapFactory.Options o = new BitmapFactory.Options();
                    o.inJustDecodeBounds = true;
                    InputStream in = getContentResolver().openInputStream(u);
                    BitmapFactory.decodeStream(in, null, o);
                    if (in != null) in.close();
                    o.inJustDecodeBounds = false;
                    o.inSampleSize = 1;
                    while (o.outWidth / o.inSampleSize > 2600 || o.outHeight / o.inSampleSize > 2600) o.inSampleSize *= 2;
                    in = getContentResolver().openInputStream(u);
                    Bitmap b = BitmapFactory.decodeStream(in, null, o);
                    if (in != null) in.close();
                    if (b != null) {
                        int w = b.getWidth(), h = b.getHeight();
                        int[] px = new int[w * h];
                        b.getPixels(px, 0, w, 0, 0, w, h);
                        b.recycle();
                        for (int k = 0; k < px.length; k++) if (px[k] >>> 24 < 128) px[k] = 0xffffffff;     /* see-through means paper */
                        t = Qr.picture(px, w, h);
                    }
                } catch (IOException | RuntimeException | OutOfMemoryError e) { /* not a picture we can read */ }
                text(t == null ? "" : t, "album");
            }
        });
    }
}
