/* The parts of the app without a screen, on a PC: reading QR codes and talking to the device.   JvmTest PICTURES PORT */
package me.topflow.manager;
import java.awt.image.BufferedImage;
import java.io.File;
import java.lang.reflect.Field;
import java.lang.reflect.Method;
import java.net.URL;
import java.util.Arrays;
import javax.imageio.ImageIO;
import org.json.JSONObject;
public class JvmTest {
    static int bad;
    static void ok(String n, boolean c, Object x) { if (!c) bad++; System.out.println((c ? "通过 " : "失败 ") + n + (c ? "" : " " + x)); }
    public static void main(String[] a) throws Exception {
        File[] fs = new File(a[0]).listFiles();
        Arrays.sort(fs);
        for (File f : fs) {
            if (!f.getName().endsWith(".png")) continue;
            BufferedImage b = ImageIO.read(f);
            int w = b.getWidth(), h = b.getHeight();
            int[] px = b.getRGB(0, 0, w, h, null, 0, w);
            String want = f.getName().startsWith("none") ? null : "LPA:1$rsp.example.com$ABCD-1234-EFGH-5678", t;
            long t0 = System.nanoTime();
            if (f.getName().contains("cam")) {
                byte[] y = new byte[w * h * 3 / 2];
                for (int i = 0; i < w * h; i++) y[i] = (byte) (px[i] & 255);
                t = Qr.frame(y, w, h, false);
                if (t == null) t = Qr.frame(y, w, h, true);
            } else t = Qr.picture(px, w, h);
            ok("二维码 " + f.getName() + " " + w + "x" + h + " " + (System.nanoTime() - t0) / 1000000 + "ms", want == null ? t == null : want.equals(t), t);
        }
        Object[] m = Qr.make("WIFI:T:WPA;S:客厅;P:a\\;b;;");
        int n = (Integer) m[0], k = 8;
        int[] px = new int[(n + 8) * k * (n + 8) * k];
        Arrays.fill(px, -1);
        for (int y = 0; y < n * k; y++) for (int x = 0; x < n * k; x++) if (((String) m[1]).charAt(y / k * n + x / k) == '1') px[(y + 4 * k) * (n + 8) * k + x + 4 * k] = 0xff000000;
        ok("自己画的 WiFi 二维码读得回来", "WIFI:T:WPA;S:客厅;P:a\\;b;;".equals(Qr.picture(px, (n + 8) * k, (n + 8) * k)), Qr.picture(px, (n + 8) * k, (n + 8) * k));
        for (String u : new String[] { "http://192.168.0.1:9461/x", "http://10.1.2.3:9470/", "http://172.31.0.1:9461/", "http://100.64.0.1:9461/" }) ok("允许 " + u, Net.allowed(new URL(u)), "");
        for (String u : new String[] { "https://192.168.0.1:9461/", "http://8.8.8.8:9461/", "http://192.168.0.1/", "http://192.168.0.1:22/", "http://192.168.0.1.evil.com:9461/", "http://evil.com:9461/", "http://a@192.168.0.1:9461/", "http://172.32.0.1:9461/", "http://192.168.0.999:9461/", "http://3232235521:9461/" }) ok("拒绝 " + u, !Net.allowed(new URL(u)), "");
        Field uf = Class.forName("sun.misc.Unsafe").getDeclaredField("theUnsafe");
        uf.setAccessible(true);
        Net net = (Net) ((sun.misc.Unsafe) uf.get(null)).allocateInstance(Net.class);
        Method once = Net.class.getDeclaredMethod("once", android.net.Network.class, URL.class, JSONObject.class, JSONObject.class);
        once.setAccessible(true);
        String b = "http://127.0.0.1:" + a[1];
        String[][] q = { { "GET", "/ok", "200", "" }, { "POST", "/echo", "200", "{\"a\":\"中文 $1\"}" }, { "POST", "/401", "401", "{}" }, { "GET", "/401", "401", "" }, { "GET", "/302", "302", "" }, { "POST", "/slow", "-2", "{}" }, { "GET", "/cut", "-1", "" } };
        for (String[] r : q) {
            JSONObject in = new JSONObject().put("method", r[0]).put("body", r[3]).put("token", "tok").put("timeout", 1500), out = new JSONObject().put("status", -1).put("sent", false).put("body", "");
            once.invoke(net, null, new URL(b + r[1]), in, out);
            ok(r[0] + " " + r[1], out.getInt("status") == Integer.parseInt(r[2]) && (!r[1].equals("/echo") || out.getString("body").equals("Bearer tok|" + r[3])), out);
        }
        JSONObject out = new JSONObject().put("status", -1).put("sent", false).put("body", "");
        once.invoke(net, null, new URL("http://127.0.0.1:1/x"), new JSONObject().put("method", "POST").put("body", "{}"), out);
        ok("连不上时知道没发出去", out.getInt("status") == -1 && !out.getBoolean("sent"), out);
        System.out.println("失败 " + bad);
        System.exit(bad);
    }
}
