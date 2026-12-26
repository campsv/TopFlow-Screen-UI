/* HTTP to the one device on this Wi-Fi. SPDX-License-Identifier: MIT */
package me.topflow.manager;

import android.content.Context;
import android.net.ConnectivityManager;
import android.net.LinkAddress;
import android.net.LinkProperties;
import android.net.Network;
import android.net.NetworkCapabilities;
import android.net.RouteInfo;
import android.util.Base64;
import java.io.ByteArrayOutputStream;
import java.io.IOException;
import java.io.InputStream;
import java.net.HttpRetryException;
import java.net.HttpURLConnection;
import java.net.Inet4Address;
import java.net.InetAddress;
import java.net.SocketTimeoutException;
import java.net.URL;
import org.json.JSONException;
import org.json.JSONObject;

final class Net {
    private static final int MOST = 2 << 20;
    private final ConnectivityManager cm;

    Net(Context c) { cm = (ConnectivityManager) c.getApplicationContext().getSystemService(Context.CONNECTIVITY_SERVICE); }

    /** The Wi-Fi the phone is on, also while Android prefers mobile data because this Wi-Fi has no internet. */
    private Network wifi() {
        for (Network n : cm.getAllNetworks()) {
            NetworkCapabilities c = cm.getNetworkCapabilities(n);
            if (c != null && c.hasTransport(NetworkCapabilities.TRANSPORT_WIFI) && !c.hasTransport(NetworkCapabilities.TRANSPORT_VPN)) return n;
        }
        return null;
    }

    JSONObject where() throws JSONException {
        JSONObject o = new JSONObject();
        Network n = wifi();
        LinkProperties p = n == null ? null : cm.getLinkProperties(n);
        o.put("ip", "");
        o.put("gateway", "");
        if (p == null) return o;
        for (LinkAddress a : p.getLinkAddresses()) if (a.getAddress() instanceof Inet4Address) o.put("ip", a.getAddress().getHostAddress());
        for (RouteInfo r : p.getRoutes()) {
            InetAddress g = r.getGateway();
            if (r.isDefaultRoute() && g instanceof Inet4Address && !g.isAnyLocalAddress()) o.put("gateway", g.getHostAddress());
        }
        return o;
    }

    /** Only http://a.b.c.d:9461 or :9470, and only private addresses: the token must not go anywhere else. */
    static boolean allowed(URL u) {
        String h = u.getHost();
        if (!"http".equals(u.getProtocol()) || u.getUserInfo() != null || (u.getPort() != 9461 && u.getPort() != 9470)) return false;
        String[] p = h.split("\\.", -1);
        if (p.length != 4) return false;
        int[] b = new int[4];
        for (int i = 0; i < 4; i++) {
            if (!p[i].matches("[0-9]{1,3}")) return false;
            b[i] = Integer.parseInt(p[i]);
            if (b[i] > 255) return false;
        }
        return b[0] == 10 || (b[0] == 172 && b[1] >= 16 && b[1] < 32) || (b[0] == 192 && b[1] == 168) || (b[0] == 169 && b[1] == 254) || (b[0] == 100 && b[1] >= 64 && b[1] < 128);
    }

    /** status: HTTP status, -1 no connection, -2 no answer in time. sent: the request may have arrived. */
    JSONObject http(JSONObject q) throws JSONException {
        JSONObject out = new JSONObject();
        out.put("status", -1);
        out.put("sent", false);
        out.put("body", "");
        URL u;
        try { u = new URL(q.getString("url")); } catch (IOException e) { return out; }
        if (!allowed(u)) return out;
        Network w = wifi();
        if (u.getHost().startsWith("100.")) w = null;        /* Tailscale's addresses: through the VPN, never around it */
        if (!once(w, u, q, out) && w != null && !out.getBoolean("sent")) once(null, u, q, out);   /* a VPN can forbid going around it */
        return out;
    }

    private boolean once(Network n, URL u, JSONObject q, JSONObject out) throws JSONException {
        HttpURLConnection c = null;
        try {
            c = (HttpURLConnection) (n == null ? u.openConnection(java.net.Proxy.NO_PROXY) : n.openConnection(u, java.net.Proxy.NO_PROXY));
            int t = q.optInt("timeout", 15000);
            c.setConnectTimeout(Math.min(t, u.getHost().startsWith("100.") ? 9000 : 5000));
            c.setReadTimeout(t);
            c.setInstanceFollowRedirects(false);
            c.setUseCaches(false);
            c.setRequestMethod(q.optString("method", "GET"));
            if (q.optString("token").length() > 0) c.setRequestProperty("Authorization", "Bearer " + q.getString("token"));
            if (q.optString("basic").length() > 0) c.setRequestProperty("Authorization", "Basic " + Base64.encodeToString(q.getString("basic").getBytes("UTF-8"), Base64.NO_WRAP));
            c.setRequestProperty("Connection", "close");
            String body = q.optString("body");
            if ("POST".equals(c.getRequestMethod())) {
                byte[] b = body.getBytes("UTF-8");
                c.setDoOutput(true);
                c.setRequestProperty("Content-Type", "application/json; charset=utf-8");
                c.setFixedLengthStreamingMode(b.length);      /* and no silent second try */
                c.connect();
                out.put("sent", true);
                c.getOutputStream().write(b);
                c.getOutputStream().close();
            }
            int status = c.getResponseCode();
            InputStream in = status >= 400 ? c.getErrorStream() : c.getInputStream();
            ByteArrayOutputStream o = new ByteArrayOutputStream();
            if (in != null) {
                byte[] b = new byte[16384];
                for (int r; (r = in.read(b)) > 0 && o.size() < MOST; ) o.write(b, 0, r);
                in.close();
            }
            out.put("body", o.toString("UTF-8"));
            out.put("status", status);
            return true;
        } catch (HttpRetryException e) {                      /* some versions insist on answering a 401 themselves */
            out.put("status", e.responseCode());
            return true;
        } catch (SocketTimeoutException e) {
            out.put("status", out.getBoolean("sent") ? -2 : -1);
            return false;
        } catch (IOException | RuntimeException e) {
            out.put("status", -1);
            return false;
        } finally {
            if (c != null) c.disconnect();
        }
    }
}
