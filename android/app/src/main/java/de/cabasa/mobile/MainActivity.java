package de.cabasa.mobile;

import android.app.Activity;
import android.graphics.Color;
import android.graphics.drawable.GradientDrawable;
import android.hardware.Sensor;
import android.hardware.SensorEvent;
import android.hardware.SensorEventListener;
import android.hardware.SensorManager;
import android.media.AudioManager;
import android.os.Bundle;
import android.os.Handler;
import android.os.Looper;
import android.view.Gravity;
import android.view.HapticFeedbackConstants;
import android.view.MotionEvent;
import android.view.View;
import android.view.WindowManager;
import android.widget.*;

// Play it like a real cabasa: one hand holds the phone upright and twists it
// around its long axis (the handle), the fingers of the other hand rest on the
// large pad (the hand on the bead chain). More fingers / more skin = firmer grip.
public final class MainActivity extends Activity implements SensorEventListener {
    static { System.loadLibrary("cabasa_mobile"); }
    private static native long nativeStart();
    private static native void nativeStop(long handle);
    private static native void nativeAcceleration(long handle, float x, float y, float z);
    private static native void nativeGyro(long handle, float y);
    private static native void nativeSettings(long handle, float pressure, float sensitivity, float volume);
    private static native void nativeStrike(long handle, float velocity);
    private static native int[] nativeStats(long handle);

    private static final int PAD_IDLE = 0xff24323e, PAD_TOUCH = 0xff3fa796, PAD_OFF = 0xff1d2830;

    private SensorManager sensors;
    private Sensor linear, accel, gyro;
    private long handle = 0, lastAccelTime = 0;
    private final float[] gravity = new float[3];
    private float hand = 0, handStrength = 1f, sensitivity = 1f, volume = .7f, twistNow = 0, twistPeak = 0, accelPeak = 0;
    private final Runnable letGo = () -> { hand = 0; settings(); showPad(); };
    private Button start, hit;
    private TextView status, meter, pad;
    private GradientDrawable padShape;
    private final Handler handler = new Handler(Looper.getMainLooper());
    private final Runnable monitor = new Runnable() { public void run() {
        if (handle != 0) {
            int[] s = nativeStats(handle);
            if (s[3] != 0) { stop(); status.setText("Audioverbindung unterbrochen (" + s[3] + "). Bitte neu starten."); }
            else meter.setText(String.format(java.util.Locale.GERMANY, "Drehung %.1f rad/s (max %.1f)  ·  Griff %d %%  ·  Stoß max %.1f m/s²\nLast %d %% (max %d %%)  ·  Aussetzer %d  ·  Pegel %d %%",
                    twistNow, twistPeak, Math.round(100 * Math.min(1f, hand * handStrength)), accelPeak, s[1], s[5], s[2], s[4] / 10));
            twistPeak = 0; accelPeak = 0;
        }
        handler.postDelayed(this, 300);
    }};

    private int dp(float value) { return (int) (value * getResources().getDisplayMetrics().density + .5f); }
    private TextView text(String value, int size) { TextView t = new TextView(this); t.setText(value); t.setTextSize(size); t.setTextColor(Color.WHITE); return t; }
    private LinearLayout.LayoutParams wide() { return new LinearLayout.LayoutParams(LinearLayout.LayoutParams.MATCH_PARENT, LinearLayout.LayoutParams.WRAP_CONTENT); }

    private void slider(LinearLayout root, String label, int max, int value, java.util.function.IntConsumer change) {
        LinearLayout row = new LinearLayout(this); row.setOrientation(LinearLayout.HORIZONTAL); row.setGravity(Gravity.CENTER_VERTICAL);
        TextView name = text(label + " " + value + " %", 13); name.setMinWidth(dp(130)); row.addView(name);
        SeekBar s = new SeekBar(this); s.setMax(max); s.setProgress(value);
        row.addView(s, new LinearLayout.LayoutParams(0, LinearLayout.LayoutParams.WRAP_CONTENT, 1));
        s.setOnSeekBarChangeListener(new SeekBar.OnSeekBarChangeListener() {
            public void onProgressChanged(SeekBar b, int p, boolean user) { name.setText(label + " " + p + " %"); change.accept(p); settings(); }
            public void onStartTrackingTouch(SeekBar b) {} public void onStopTrackingTouch(SeekBar b) {}
        });
        root.addView(row, wide());
    }

    @Override public void onCreate(Bundle b) {
        super.onCreate(b);
        setVolumeControlStream(AudioManager.STREAM_MUSIC);
        getWindow().addFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON);
        sensors = (SensorManager) getSystemService(SENSOR_SERVICE);
        linear = sensors.getDefaultSensor(Sensor.TYPE_LINEAR_ACCELERATION);
        accel = sensors.getDefaultSensor(Sensor.TYPE_ACCELEROMETER);
        gyro = sensors.getDefaultSensor(Sensor.TYPE_GYROSCOPE);

        LinearLayout root = new LinearLayout(this); root.setOrientation(LinearLayout.VERTICAL);
        root.setBackgroundColor(0xff17212a); root.setPadding(dp(16), dp(12), dp(16), dp(12));
        root.setOnApplyWindowInsetsListener((v, insets) -> { v.setPadding(dp(16) + insets.getSystemWindowInsetLeft(), dp(12) + insets.getSystemWindowInsetTop(), dp(16) + insets.getSystemWindowInsetRight(), dp(12) + insets.getSystemWindowInsetBottom()); return insets; });

        LinearLayout top = new LinearLayout(this); top.setOrientation(LinearLayout.HORIZONTAL); top.setGravity(Gravity.CENTER_VERTICAL);
        LinearLayout titles = new LinearLayout(this); titles.setOrientation(LinearLayout.VERTICAL);
        titles.addView(text("CABASA", 26)); status = text("Bereit", 13); titles.addView(status);
        top.addView(titles, new LinearLayout.LayoutParams(0, LinearLayout.LayoutParams.WRAP_CONTENT, 1));
        start = new Button(this); start.setText("Start"); top.addView(start);
        start.setOnClickListener(v -> { if (handle == 0) start(); else stop(); });
        root.addView(top, wide());

        // The hand on the chain: takes all remaining height.
        pad = text("", 18); pad.setGravity(Gravity.CENTER); pad.setPadding(dp(24), dp(24), dp(24), dp(24));
        padShape = new GradientDrawable(); padShape.setCornerRadius(dp(28)); padShape.setColor(PAD_OFF); padShape.setStroke(dp(2), PAD_TOUCH);
        pad.setBackground(padShape);
        LinearLayout.LayoutParams padLayout = new LinearLayout.LayoutParams(LinearLayout.LayoutParams.MATCH_PARENT, 0, 1);
        padLayout.setMargins(0, dp(12), 0, dp(12));
        root.addView(pad, padLayout);
        pad.setOnTouchListener((v, e) -> { onPadTouch(v, e); return true; });

        hit = new Button(this); hit.setText("Anschlag"); hit.setEnabled(false);
        hit.setOnClickListener(v -> { if (handle != 0) nativeStrike(handle, .7f); });
        root.addView(hit, wide());
        slider(root, "Griffkraft", 200, 100, p -> handStrength = p / 100f);
        slider(root, "Empfindlichkeit", 300, 100, p -> sensitivity = p / 100f);
        slider(root, "Lautstärke", 100, 70, p -> volume = p / 100f);
        meter = text("", 12); meter.setTextColor(0xffa9b7c2); root.addView(meter, wide());

        setContentView(root); showPad(); handler.post(monitor);
    }

    // Fingers on the pad = hand on the chain. One finger holds lightly,
    // every further finger and a larger contact area press harder.
    private void onPadTouch(View v, MotionEvent e) {
        if (handle == 0) return;
        final int action = e.getActionMasked();
        final boolean released = action == MotionEvent.ACTION_UP || action == MotionEvent.ACTION_CANCEL;
        int fingers = e.getPointerCount();
        if (action == MotionEvent.ACTION_POINTER_UP) fingers -= 1;
        float widest = 0;
        for (int i = 0; i < e.getPointerCount(); ++i) {
            if (action == MotionEvent.ACTION_POINTER_UP && i == e.getActionIndex()) continue;
            widest = Math.max(widest, e.getTouchMajor(i) / getResources().getDisplayMetrics().density);
        }
        final float before = hand;
        if (action == MotionEvent.ACTION_UP) v.performClick();
        if (released || fingers <= 0) {
            // Fingers slip briefly while the phone is twisted: keep the grip for 150 ms.
            handler.removeCallbacks(letGo); handler.postDelayed(letGo, 150); return;
        }
        handler.removeCallbacks(letGo);
        hand = Math.min(1f, .4f + .18f * (fingers - 1) + .35f * Math.max(0f, Math.min(1f, (widest - 30f) / 60f)));
        if (action == MotionEvent.ACTION_DOWN && before == 0) v.performHapticFeedback(HapticFeedbackConstants.VIRTUAL_KEY);
        if (hand != before) { settings(); showPad(); }
    }

    private void showPad() {
        if (handle == 0) { padShape.setColor(PAD_OFF); pad.setText("HAND AUF DIE KETTE\n\nErst oben auf Start tippen."); return; }
        padShape.setColor(hand > 0 ? blend(PAD_IDLE, PAD_TOUCH, .35f + .65f * hand) : PAD_IDLE);
        pad.setText(hand > 0 ? "Kette gehalten · " + Math.round(100 * Math.min(1f, hand * handStrength)) + " %\n\nJetzt das Handy um die lange Achse hin und her drehen."
                : "HAND AUF DIE KETTE\n\nFinger hier auflegen und das Handy um die lange Achse hin und her drehen.\n\nMehr Finger = fester greifen.");
    }

    private static int blend(int a, int b, float t) {
        int r = (int) (((a >> 16) & 255) * (1 - t) + ((b >> 16) & 255) * t), g = (int) (((a >> 8) & 255) * (1 - t) + ((b >> 8) & 255) * t), bl = (int) ((a & 255) * (1 - t) + (b & 255) * t);
        return 0xff000000 | (r << 16) | (g << 8) | bl;
    }

    private void settings() { if (handle != 0) nativeSettings(handle, Math.min(1f, hand * handStrength), sensitivity, volume); }

    private void start() {
        if (linear == null && accel == null) { status.setText("Kein Beschleunigungssensor verfügbar."); return; }
        handle = nativeStart();
        if (handle == 0) { status.setText("Audio konnte nicht gestartet werden."); return; }
        lastAccelTime = 0; hand = 0; settings();
        boolean ok = sensors.registerListener(this, linear != null ? linear : accel, 5000);
        if (!ok && linear != null && accel != null) { linear = null; ok = sensors.registerListener(this, accel, 5000); }
        if (!ok) { stop(); status.setText("Beschleunigungssensor konnte nicht gestartet werden."); return; }
        boolean hasGyro = gyro != null && sensors.registerListener(this, gyro, 5000);
        start.setText("Stop"); hit.setEnabled(true);
        status.setText(hasGyro ? "Läuft · Drehen und Schütteln" : "Läuft · nur Schütteln (kein Gyroskop)");
        showPad();
    }

    private void stop() {
        sensors.unregisterListener(this); long h = handle; handle = 0; if (h != 0) nativeStop(h); hand = 0; handler.removeCallbacks(letGo);
        start.setText("Start"); hit.setEnabled(false); status.setText("Gestoppt"); meter.setText(""); showPad();
    }

    @Override protected void onPause() { super.onPause(); if (handle != 0) stop(); }
    @Override protected void onDestroy() { handler.removeCallbacks(monitor); if (handle != 0) stop(); super.onDestroy(); }

    @Override public void onSensorChanged(SensorEvent e) {
        if (handle == 0) return; float[] a = e.values;
        if (e.sensor.getType() == Sensor.TYPE_GYROSCOPE) { nativeGyro(handle, a[1]); twistNow = a[1]; twistPeak = Math.max(twistPeak, Math.abs(a[1])); return; }
        if (e.sensor.getType() == Sensor.TYPE_LINEAR_ACCELERATION) { nativeAcceleration(handle, a[0], a[1], a[2]); accelPeak = Math.max(accelPeak, (float) Math.sqrt(a[0] * a[0] + a[1] * a[1] + a[2] * a[2])); return; }
        if (e.sensor.getType() == Sensor.TYPE_ACCELEROMETER) {
            if (lastAccelTime == 0 || e.timestamp - lastAccelTime > 500000000L) { System.arraycopy(a, 0, gravity, 0, 3); lastAccelTime = e.timestamp; nativeAcceleration(handle, 0, 0, 0); return; }
            double dt = Math.max(0, (e.timestamp - lastAccelTime) * 1e-9); lastAccelTime = e.timestamp;
            float k = (float) Math.exp(-dt / .25);
            for (int i = 0; i < 3; ++i) gravity[i] = k * gravity[i] + (1 - k) * a[i];
            float x = a[0] - gravity[0], y = a[1] - gravity[1], z = a[2] - gravity[2];
            nativeAcceleration(handle, x, y, z); accelPeak = Math.max(accelPeak, (float) Math.sqrt(x * x + y * y + z * z));
        }
    }
    @Override public void onAccuracyChanged(Sensor sensor, int accuracy) {}
}
