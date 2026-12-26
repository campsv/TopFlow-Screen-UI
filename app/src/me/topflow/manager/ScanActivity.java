/* Camera preview that looks for a QR code. The old camera API on purpose: it is the one that works from Android 7 on
 * without another library. SPDX-License-Identifier: MIT */
package me.topflow.manager;

import android.Manifest;
import android.app.Activity;
import android.content.Intent;
import android.content.pm.PackageManager;
import android.graphics.Canvas;
import android.graphics.Color;
import android.graphics.Paint;
import android.graphics.Path;
import android.graphics.RectF;
import android.graphics.drawable.GradientDrawable;
import android.hardware.Camera;
import android.os.Bundle;
import android.os.Handler;
import android.os.HandlerThread;
import android.util.TypedValue;
import android.view.Gravity;
import android.view.Surface;
import android.view.SurfaceHolder;
import android.view.SurfaceView;
import android.view.View;
import android.view.ViewGroup;
import android.widget.FrameLayout;
import android.widget.LinearLayout;
import android.widget.TextView;
import java.io.IOException;
import java.util.List;

@SuppressWarnings("deprecation")
public final class ScanActivity extends Activity implements SurfaceHolder.Callback, Camera.PreviewCallback {
    static final int WANTS_ALBUM = RESULT_FIRST_USER;
    private Camera cam;
    private SurfaceView view;
    private TextView hint, light;
    private HandlerThread thread;
    private Handler work;
    private boolean surface, done, lit, asked;
    private int w, h, n;
    private byte[] buf;

    @Override
    protected void onCreate(Bundle b) {
        super.onCreate(b);
        FrameLayout f = new FrameLayout(this);
        view = new SurfaceView(this);
        view.getHolder().addCallback(this);
        f.addView(view, new FrameLayout.LayoutParams(-1, -1, Gravity.CENTER));
        f.addView(new Frame());
        hint = label("将二维码置于框内", 0);
        FrameLayout.LayoutParams p = new FrameLayout.LayoutParams(-1, -2, Gravity.TOP);
        p.topMargin = dp(72);
        f.addView(hint, p);
        LinearLayout row = new LinearLayout(this);
        row.setGravity(Gravity.CENTER);
        TextView close = label("取消", 1), album = label("从相册选择", 1);
        light = label("打开闪光灯", 1);
        for (TextView t : new TextView[] { close, album, light }) {
            LinearLayout.LayoutParams q = new LinearLayout.LayoutParams(0, dp(52), 1);
            q.setMargins(dp(6), 0, dp(6), 0);
            row.addView(t, q);
        }
        p = new FrameLayout.LayoutParams(-1, -2, Gravity.BOTTOM);
        p.setMargins(dp(10), 0, dp(10), dp(44));
        f.addView(row, p);
        close.setOnClickListener(new View.OnClickListener() { @Override public void onClick(View v) { finish(); } });
        album.setOnClickListener(new View.OnClickListener() { @Override public void onClick(View v) { setResult(WANTS_ALBUM); finish(); } });
        light.setOnClickListener(new View.OnClickListener() { @Override public void onClick(View v) { light(); } });
        light.setVisibility(View.GONE);
        setContentView(f);
        thread = new HandlerThread("qr");
        thread.start();
        work = new Handler(thread.getLooper());
    }

    private int dp(int v) { return Math.round(v * getResources().getDisplayMetrics().density); }

    private TextView label(String s, int button) {
        TextView t = new TextView(this);
        t.setText(s);
        t.setTextColor(Color.WHITE);
        t.setTextSize(TypedValue.COMPLEX_UNIT_SP, button == 1 ? 16 : 18);
        t.setTypeface(t.getTypeface(), android.graphics.Typeface.BOLD);
        t.setGravity(Gravity.CENTER);
        t.setPadding(dp(24), 0, dp(24), 0);
        if (button == 1) {
            GradientDrawable g = new GradientDrawable();
            g.setColor(0xcc344077);
            g.setCornerRadius(dp(18));
            t.setBackground(g);
            t.setPadding(0, 0, 0, 0);
        }
        return t;
    }

    /** darkens everything but a square */
    private final class Frame extends View {
        private final Paint dark = new Paint(), line = new Paint(Paint.ANTI_ALIAS_FLAG);
        Frame() { super(ScanActivity.this); dark.setColor(0x99000000); line.setColor(0xff63e8b4); line.setStyle(Paint.Style.STROKE); line.setStrokeWidth(dp(4)); line.setStrokeCap(Paint.Cap.ROUND); }
        @Override protected void onDraw(Canvas c) {
            float s = Math.min(getWidth(), getHeight()) * .72f, x = (getWidth() - s) / 2, y = (getHeight() - s) / 2, r = dp(28), k = s * .16f;
            Path p = new Path();
            p.setFillType(Path.FillType.EVEN_ODD);
            p.addRect(0, 0, getWidth(), getHeight(), Path.Direction.CW);
            p.addRoundRect(new RectF(x, y, x + s, y + s), r, r, Path.Direction.CW);
            c.drawPath(p, dark);
            for (int i = 0; i < 4; i++) {
                c.save();
                c.rotate(90 * i, getWidth() / 2f, getHeight() / 2f);
                Path q = new Path();
                q.moveTo(x, y + r + k);
                q.lineTo(x, y + r);
                q.arcTo(new RectF(x, y, x + 2 * r, y + 2 * r), 180, 90);
                q.lineTo(x + r + k, y);
                c.drawPath(q, line);
                c.restore();
            }
        }
    }

    @Override protected void onResume() { super.onResume(); start(); }
    @Override protected void onPause() { stop(); super.onPause(); }
    @Override protected void onDestroy() { thread.quitSafely(); super.onDestroy(); }
    @Override public void surfaceCreated(SurfaceHolder s) { surface = true; start(); }
    @Override public void surfaceDestroyed(SurfaceHolder s) { surface = false; stop(); }
    @Override public void surfaceChanged(SurfaceHolder s, int f, int a, int b) { }

    @Override
    public void onRequestPermissionsResult(int code, String[] p, int[] r) {
        if (r.length > 0 && r[0] == PackageManager.PERMISSION_GRANTED) start();
        else hint.setText("未获得相机权限，无法扫码。\n可从相册选择图片，或在系统设置中允许使用相机。");
    }

    private void start() {
        if (!surface || cam != null || done) return;
        if (checkSelfPermission(Manifest.permission.CAMERA) != PackageManager.PERMISSION_GRANTED) {
            if (!asked) { asked = true; requestPermissions(new String[] { Manifest.permission.CAMERA }, 1); }
            return;
        }
        int id = 0;
        Camera.CameraInfo info = new Camera.CameraInfo();
        try {
            for (int i = 0; i < Camera.getNumberOfCameras(); i++) {
                Camera.getCameraInfo(i, info);
                if (info.facing == Camera.CameraInfo.CAMERA_FACING_BACK) { id = i; break; }
            }
            Camera.getCameraInfo(id, info);
            cam = Camera.open(id);
            Camera.Parameters p = cam.getParameters();
            Camera.Size best = null;
            for (Camera.Size s : p.getSupportedPreviewSizes())           /* about 1280x720: enough for dense codes, quick to read */
                if (best == null || Math.abs(s.width * s.height - 921600) < Math.abs(best.width * best.height - 921600)) best = s;
            p.setPreviewSize(best.width, best.height);
            p.setPreviewFormat(android.graphics.ImageFormat.NV21);
            List<String> m = p.getSupportedFocusModes();
            if (m != null) for (String k : new String[] { Camera.Parameters.FOCUS_MODE_CONTINUOUS_PICTURE, Camera.Parameters.FOCUS_MODE_CONTINUOUS_VIDEO, Camera.Parameters.FOCUS_MODE_AUTO })
                if (m.contains(k)) { p.setFocusMode(k); break; }
            List<String> l = p.getSupportedFlashModes();
            light.setVisibility(l != null && l.contains(Camera.Parameters.FLASH_MODE_TORCH) ? View.VISIBLE : View.GONE);
            cam.setParameters(p);
            int turn = getWindowManager().getDefaultDisplay().getRotation() * 90;
            int o = info.facing == Camera.CameraInfo.CAMERA_FACING_FRONT ? (360 - (info.orientation + turn) % 360) % 360 : (info.orientation - turn + 360) % 360;
            cam.setDisplayOrientation(o);
            w = best.width;
            h = best.height;
            boolean tall = o % 180 != 0;
            View all = (View) view.getParent();                          /* fill the screen without stretching */
            float pw = tall ? h : w, ph = tall ? w : h, k = Math.max(all.getWidth() / pw, all.getHeight() / ph);
            ViewGroup.LayoutParams v = view.getLayoutParams();
            if (all.getWidth() > 0) { v.width = Math.round(pw * k); v.height = Math.round(ph * k); view.setLayoutParams(v); }
            buf = new byte[w * h * 3 / 2];
            cam.setPreviewDisplay(view.getHolder());
            cam.setPreviewCallbackWithBuffer(this);
            cam.addCallbackBuffer(buf);
            cam.startPreview();
            if (Camera.Parameters.FOCUS_MODE_AUTO.equals(cam.getParameters().getFocusMode())) refocus();
        } catch (IOException | RuntimeException e) {
            stop();
            hint.setText("相机无法打开，可能正被其他 App 使用。\n可从相册选择图片。");
        }
    }

    private void refocus() {
        view.postDelayed(new Runnable() {
            @Override public void run() {
                if (cam == null) return;
                try { cam.autoFocus(null); } catch (RuntimeException e) { /* next time */ }
                refocus();
            }
        }, 2000);
    }

    private void stop() {
        if (cam == null) return;
        cam.setPreviewCallbackWithBuffer(null);
        try { cam.stopPreview(); } catch (RuntimeException e) { /* it is going anyway */ }
        cam.release();
        cam = null;
        lit = false;
        light.setText("打开闪光灯");
    }

    private void light() {
        if (cam == null) return;
        try {
            Camera.Parameters p = cam.getParameters();
            p.setFlashMode(lit ? Camera.Parameters.FLASH_MODE_OFF : Camera.Parameters.FLASH_MODE_TORCH);
            cam.setParameters(p);
            lit = !lit;
            light.setText(lit ? "关闭闪光灯" : "打开闪光灯");
        } catch (RuntimeException e) { /* no light then */ }
    }

    @Override
    public void onPreviewFrame(final byte[] d, final Camera c) {
        if (done || d == null) return;
        final int fw = w, fh = h;
        final boolean inv = ++n % 4 == 0;
        work.post(new Runnable() {
            @Override public void run() {
                final String t = Qr.frame(d, fw, fh, inv);
                runOnUiThread(new Runnable() {
                    @Override public void run() {
                        if (done) return;
                        if (t == null) { if (cam == c) c.addCallbackBuffer(d); return; }
                        done = true;
                        setResult(RESULT_OK, new Intent().putExtra("text", t));
                        finish();
                    }
                });
            }
        });
    }
}
