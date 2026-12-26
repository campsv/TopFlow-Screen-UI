/* QR codes with ZXing (Apache-2.0). No Android classes here, so it is tested on a PC too. SPDX-License-Identifier: MIT */
package me.topflow.manager;

import com.google.zxing.BinaryBitmap;
import com.google.zxing.DecodeHintType;
import com.google.zxing.EncodeHintType;
import com.google.zxing.LuminanceSource;
import com.google.zxing.PlanarYUVLuminanceSource;
import com.google.zxing.RGBLuminanceSource;
import com.google.zxing.ReaderException;
import com.google.zxing.WriterException;
import com.google.zxing.common.GlobalHistogramBinarizer;
import com.google.zxing.common.HybridBinarizer;
import com.google.zxing.qrcode.QRCodeReader;
import com.google.zxing.qrcode.decoder.ErrorCorrectionLevel;
import com.google.zxing.qrcode.encoder.ByteMatrix;
import com.google.zxing.qrcode.encoder.Encoder;
import java.util.EnumMap;
import java.util.Map;

final class Qr {
    private static final Map<DecodeHintType, Object> HARD = new EnumMap<DecodeHintType, Object>(DecodeHintType.class);
    static { HARD.put(DecodeHintType.TRY_HARDER, Boolean.TRUE); }

    private Qr() { }

    private static String read(LuminanceSource s) {
        for (int k = 0; k < 2; k++) {
            try {
                String t = new QRCodeReader().decode(new BinaryBitmap(k == 0 ? new HybridBinarizer(s) : new GlobalHistogramBinarizer(s)), HARD).getText();
                if (t != null && t.length() > 0) return t;
            } catch (ReaderException e) {
                /* not this way */
            } catch (RuntimeException e) {
                /* a damaged code can trip the decoder */
            }
        }
        return null;
    }

    /** One camera frame (NV21). odd frames are tried inverted: some codes are light on dark. */
    static String frame(byte[] nv21, int w, int h, boolean invert) {
        int side = Math.min(w, h);
        LuminanceSource s = new PlanarYUVLuminanceSource(nv21, w, h, (w - side) / 2, (h - side) / 2, side, side, false);
        return read(invert ? s.invert() : s);
    }

    /** A picture, as ARGB pixels: whole, inverted, and smaller for photos of a big code. */
    static String picture(int[] px, int w, int h) {
        for (int f = 1; f <= 4; f *= 2) {
            int[] p = px;
            int pw = w / f, ph = h / f;
            if (pw < 60 || ph < 60) break;
            if (f > 1) p = shrink(px, w, pw, ph, f);
            LuminanceSource s = new RGBLuminanceSource(pw, ph, p);
            String t = read(s);
            if (t == null) t = read(s.invert());
            if (t != null) return t;
        }
        return null;
    }

    private static int[] shrink(int[] px, int w, int pw, int ph, int f) {
        int[] o = new int[pw * ph];
        for (int y = 0; y < ph; y++)
            for (int x = 0; x < pw; x++) {
                int r = 0, g = 0, b = 0;
                for (int j = 0; j < f; j++)
                    for (int i = 0; i < f; i++) {
                        int c = px[(y * f + j) * w + x * f + i];
                        r += c >> 16 & 255;
                        g += c >> 8 & 255;
                        b += c & 255;
                    }
                int n = f * f;
                o[y * pw + x] = 0xff000000 | r / n << 16 | g / n << 8 | b / n;
            }
        return o;
    }

    /** {size, "0110..."} */
    static Object[] make(String text) throws WriterException {
        Map<EncodeHintType, Object> h = new EnumMap<EncodeHintType, Object>(EncodeHintType.class);
        for (int i = 0; i < text.length(); i++)
            if (text.charAt(i) > 126) { h.put(EncodeHintType.CHARACTER_SET, "UTF-8"); break; }
        ByteMatrix m = Encoder.encode(text, ErrorCorrectionLevel.M, h).getMatrix();
        StringBuilder b = new StringBuilder();
        for (int y = 0; y < m.getHeight(); y++) for (int x = 0; x < m.getWidth(); x++) b.append(m.get(x, y) == 1 ? '1' : '0');
        return new Object[] { m.getWidth(), b.toString() };
    }
}
