/* The home screen widget: the three cards' signal and speed, today's and this month's traffic. SPDX-License-Identifier: MIT */
package me.topflow.manager;

import android.app.PendingIntent;
import android.appwidget.AppWidgetManager;
import android.appwidget.AppWidgetProvider;
import android.content.ComponentName;
import android.content.Context;
import android.content.Intent;
import android.widget.RemoteViews;
import java.security.SecureRandom;
import java.text.SimpleDateFormat;
import java.util.Date;
import java.util.Locale;
import javax.crypto.Mac;
import javax.crypto.spec.SecretKeySpec;
import org.json.JSONArray;
import org.json.JSONObject;

public final class Widget extends AppWidgetProvider {
    static final String REFRESH = "me.topflow.manager.WIDGET_REFRESH";
    private static final int[] BARS = { R.id.bars0, R.id.bars1, R.id.bars2 }, SIG = { R.id.sig0, R.id.sig1, R.id.sig2 }, RATE = { R.id.rate0, R.id.rate1, R.id.rate2 };

    @Override public void onUpdate(Context c, AppWidgetManager m, int[] ids) { refresh(c); }

    @Override public void onReceive(Context c, Intent i) {
        if (REFRESH.equals(i.getAction())) refresh(c); else super.onReceive(c, i);
    }

    /** Also from the app, when it goes to the background: the widget shows what the app saw last. */
    static void poke(Context c) {
        Intent i = new Intent(c, Widget.class).setAction(REFRESH);
        c.sendBroadcast(i);
    }

    private void refresh(Context c) {
        final Context app = c.getApplicationContext();
        final PendingResult done = goAsync();
        new Thread(new Runnable() {
            @Override public void run() { try { show(app, ask(app)); } catch (Exception e) { show(app, null); } finally { done.finish(); } }
        }).start();
    }

    private static JSONObject call(Net n, String url, String method, String token, String basic) throws Exception {
        JSONObject q = new JSONObject();
        q.put("url", url); q.put("method", method); q.put("token", token == null ? "" : token); q.put("basic", basic == null ? "" : basic); q.put("timeout", 8000);
        return n.http(q);
    }

    /** linkd's /widget; when the token has run out and the password is kept, logs in again like the app does. */
    private static JSONObject ask(Context c) throws Exception {
        Vault v = new Vault(c);
        Net n = new Net(c);
        String ip = v.get("ip", false), token = v.get("token", true);
        if (ip.length() == 0) ip = "192.168.0.1";
        String key = v.get("key", true), far = v.get("far", false);
        if (key.length() == 64) {               /* as in app.js: nobody gets the token who cannot show that it is ours */
            if (!proves(n, ip, key)) { if (far.length() == 0 || !proves(n, far, key)) return null; ip = far; }
        }
        JSONObject r = call(n, "http://" + ip + ":9470/widget", "GET", token, null);
        if (r.getInt("status") == 401) {
            String pw = v.get("password", true);
            if (pw.length() == 0) return new JSONObject().put("login", true);
            JSONObject l = call(n, "http://" + ip + ":9461/auth/login", "POST", null, "admin:" + pw);
            if (l.getInt("status") != 200) return new JSONObject().put("login", true);
            token = new JSONObject(l.getString("body")).optString("access_token");
            v.put("token", token, true);
            r = call(n, "http://" + ip + ":9470/widget", "GET", token, null);
        }
        if (r.getInt("status") != 200) return null;
        return new JSONObject(r.getString("body"));
    }

    private static boolean proves(Net n, String ip, String key) throws Exception {
        byte[] r = new byte[16], k = new byte[32];
        new SecureRandom().nextBytes(r);
        for (int i = 0; i < 32; i++) k[i] = (byte) Integer.parseInt(key.substring(i * 2, i * 2 + 2), 16);
        String q = hex(r);
        JSONObject a = call(n, "http://" + ip + ":9470/remote/hello?n=" + q, "GET", null, null);
        if (a.getInt("status") != 200) return false;
        Mac m = Mac.getInstance("HmacSHA256");
        m.init(new SecretKeySpec(k, "HmacSHA256"));
        try { return hex(m.doFinal(("topflow " + q).getBytes("UTF-8"))).equals(new JSONObject(a.getString("body")).optString("proof")); } catch (org.json.JSONException e) { return false; }
    }
    private static String hex(byte[] b) {
        StringBuilder s = new StringBuilder();
        for (byte x : b) s.append(String.format(Locale.ROOT, "%02x", x & 255));
        return s.toString();
    }

    private static String gb(double b) {
        if (b >= 1073741824.0) return String.format(Locale.ROOT, "%.1f GB", b / 1073741824.0);
        return String.format(Locale.ROOT, "%.0f MB", b / 1048576.0);
    }
    private static String rate(double bytes) {
        double m = bytes * 8 / 1e6;
        return m >= 10 ? String.format(Locale.ROOT, "↓%.0f Mbps", m) : m >= 1 ? String.format(Locale.ROOT, "↓%.1f Mbps", m) : String.format(Locale.ROOT, "↓%.0f Kbps", m * 1000);
    }

    private static void show(Context c, JSONObject o) {
        RemoteViews v = new RemoteViews(c.getPackageName(), R.layout.widget);
        int flags = PendingIntent.FLAG_UPDATE_CURRENT | PendingIntent.FLAG_IMMUTABLE;
        Intent open = new Intent(c, MainActivity.class).setFlags(Intent.FLAG_ACTIVITY_NEW_TASK);
        v.setOnClickPendingIntent(R.id.head, PendingIntent.getActivity(c, 0, open, flags));
        v.setOnClickPendingIntent(R.id.body, PendingIntent.getBroadcast(c, 1, new Intent(c, Widget.class).setAction(REFRESH), flags));
        v.setOnClickPendingIntent(R.id.foot, PendingIntent.getBroadcast(c, 2, new Intent(c, Widget.class).setAction(REFRESH), flags));
        if (o == null || o.optBoolean("login")) {
            v.setTextViewText(R.id.at, "");
            v.setTextViewText(R.id.foot, o == null ? "无法连接 TopFlow，请连接设备的无线局域网或打开 Tailscale 后轻点刷新" : "请先打开 App 登录（记住密码）");
        } else {
            JSONArray a = o.optJSONArray("cards");
            for (int i = 0; i < 3; i++) {
                JSONObject k = a == null ? null : a.optJSONObject(i);
                if (k == null) continue;
                int b = k.optInt("bars");
                boolean up = k.optBoolean("up");
                StringBuilder s = new StringBuilder();
                for (int j = 0; j < 4; j++) s.append(j < b ? '▮' : '▯');
                v.setTextViewText(BARS[i], s.toString());
                v.setTextColor(BARS[i], !up ? 0xff6b7398 : b >= 3 ? 0xff63e8b4 : b == 2 ? 0xffffc65c : 0xffff7a85);
                v.setTextViewText(SIG[i], !up ? k.optInt("rsrp") == 0 ? "无服务" : "未连接" : (k.optInt("rsrp") == 0 ? "在线" : k.optInt("rsrp") + " dBm") + (k.optInt("rtt") > 0 ? " · " + k.optInt("rtt") + " ms" : ""));
                v.setTextViewText(RATE[i], up ? rate(k.optDouble("rx_rate")) : "");
            }
            String foot = "今天 " + gb(o.optDouble("today")) + " · 本月 " + gb(o.optDouble("month")) + " · " + o.optInt("online") + " 台在线";
            if (o.optInt("blocked", -1) > 0) foot += " · 已拦截 " + o.optInt("blocked");
            if (o.optString("fo").length() > 0) foot = "卡 1 异常，当前使用" + ("4G1".equals(o.optString("fo")) ? "卡 2" : "卡 3") + " · " + foot;
            v.setTextViewText(R.id.foot, foot);
            v.setTextViewText(R.id.at, new SimpleDateFormat("HH:mm", Locale.ROOT).format(new Date()) + " 更新");
        }
        AppWidgetManager.getInstance(c).updateAppWidget(new ComponentName(c, Widget.class), v);
    }
}
