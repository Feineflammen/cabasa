package de.cabasa.mobile;

import android.app.Activity;
import android.graphics.Color;
import android.hardware.Sensor;
import android.hardware.SensorEvent;
import android.hardware.SensorEventListener;
import android.hardware.SensorManager;
import android.media.AudioManager;
import android.os.Bundle;
import android.os.Handler;
import android.os.Looper;
import android.view.MotionEvent;
import android.view.WindowManager;
import android.widget.*;

public final class MainActivity extends Activity implements SensorEventListener {
    static { System.loadLibrary("cabasa_mobile"); }
    private static native long nativeStart();
    private static native void nativeStop(long handle);
    private static native void nativeAcceleration(long handle, float x, float y, float z);
    private static native void nativeGyro(long handle, float y);
    private static native void nativeSettings(long handle, float pressure, float sensitivity, float volume);
    private static native void nativeStrike(long handle);
    private static native int[] nativeStats(long handle);

    private SensorManager sensors;
    private Sensor linear, accel, gyro;
    private long handle = 0, lastAccelTime = 0;
    private final float[] gravity = new float[3];
    private float pressure = .3f, sensitivity = 1f, volume = .7f;
    private boolean pressed = false;
    private Button start, grip, hit;
    private TextView status, meter;
    private final Handler handler = new Handler(Looper.getMainLooper());
    private final Runnable monitor = new Runnable() { public void run() {
        if (handle != 0) {
            int[] s = nativeStats(handle);
            if (s[3] != 0) { stop(); status.setText("Audioverbindung unterbrochen (" + s[3] + "). Bitte neu starten."); }
            else meter.setText(s[0] + " Hz   |   Last: " + s[1] + " % (max " + s[5] + " %)\nAussetzer: " + s[2] + "   |   Puffer: " + s[6] + " ms   |   Pegel: " + s[4] / 10 + " %");
        }
        handler.postDelayed(this, 300);
    }};

    private int dp(float value) { return (int) (value * getResources().getDisplayMetrics().density + .5f); }
    private TextView text(String value, int size) { TextView t = new TextView(this); t.setText(value); t.setTextSize(size); t.setTextColor(Color.WHITE); return t; }
    private void slider(LinearLayout root, String label, int max, int value, java.util.function.IntConsumer change) {
        TextView name = text(label + "  " + value + " %", 14); root.addView(name);
        SeekBar s = new SeekBar(this); s.setMax(max); s.setProgress(value); root.addView(s);
        s.setOnSeekBarChangeListener(new SeekBar.OnSeekBarChangeListener() {
            public void onProgressChanged(SeekBar b, int p, boolean user) { name.setText(label + "  " + p + " %"); change.accept(p); settings(); }
            public void onStartTrackingTouch(SeekBar b) {} public void onStopTrackingTouch(SeekBar b) {}
        });
    }

    @Override public void onCreate(Bundle b) {
        super.onCreate(b);
        setVolumeControlStream(AudioManager.STREAM_MUSIC);
        getWindow().addFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON);
        sensors = (SensorManager) getSystemService(SENSOR_SERVICE);
        linear = sensors.getDefaultSensor(Sensor.TYPE_LINEAR_ACCELERATION);
        accel = sensors.getDefaultSensor(Sensor.TYPE_ACCELEROMETER);
        gyro = sensors.getDefaultSensor(Sensor.TYPE_GYROSCOPE);
        ScrollView scroll = new ScrollView(this); scroll.setBackgroundColor(0xff17212a);
        LinearLayout root = new LinearLayout(this); root.setOrientation(LinearLayout.VERTICAL); root.setPadding(dp(24), dp(24), dp(24), dp(24)); scroll.addView(root);
        scroll.setOnApplyWindowInsetsListener((v, insets) -> { v.setPadding(insets.getSystemWindowInsetLeft(), insets.getSystemWindowInsetTop(), insets.getSystemWindowInsetRight(), insets.getSystemWindowInsetBottom()); return insets; });
        root.addView(text("CABASA", 32)); root.addView(text("Leichtes Modell · v0.2", 16));
        status = text("Bereit", 15); status.setPadding(0, dp(16), 0, dp(12)); root.addView(status);
        start = new Button(this); start.setText("Audio starten"); root.addView(start);
        start.setOnClickListener(v -> { if (handle == 0) start(); else stop(); });
        slider(root, "Empfindlichkeit", 300, 100, p -> sensitivity = p / 100f);
        slider(root, "Handdruck", 100, 30, p -> pressure = p / 100f);
        slider(root, "Lautstärke", 100, 70, p -> volume = p / 100f);
        grip = new Button(this); grip.setText("KETTE FESTHALTEN"); root.addView(grip); grip.setEnabled(false);
        grip.setOnTouchListener((v, event) -> {
            switch (event.getActionMasked()) {
                case MotionEvent.ACTION_DOWN: pressed = true; settings(); v.setPressed(true); return true;
                case MotionEvent.ACTION_UP: case MotionEvent.ACTION_CANCEL:
                    pressed = false; settings(); v.setPressed(false);
                    if (event.getActionMasked() == MotionEvent.ACTION_UP) v.performClick();
                    return true;
                default: return true;
            }
        });
        hit = new Button(this); hit.setText("ANSCHLAG"); root.addView(hit); hit.setEnabled(false);
        hit.setOnClickListener(v -> { if (handle != 0) nativeStrike(handle); });
        meter = text("Audio gestoppt", 14); root.addView(meter);
        TextView info = text("So spielst du: Handy hochkant halten und um die lange Achse hin und her drehen – das ist die typische Cabasa-Bewegung. "
                + "Schütteln lässt die Kette rasseln. Mehr Handdruck klingt kürzer und dumpfer.\n\n"
                + "Alles wird lokal berechnet, keine Samples. Für die Höhen eignen sich Kopfhörer. Mit geringer Medienlautstärke beginnen.", 14);
        info.setPadding(0, dp(16), 0, 0); root.addView(info);
        setContentView(scroll); handler.post(monitor);
    }

    private void settings() { if (handle != 0) nativeSettings(handle, pressed ? Math.max(.8f, pressure) : pressure, sensitivity, volume); }

    private void start() {
        if (linear == null && accel == null) { status.setText("Kein Beschleunigungssensor verfügbar."); return; }
        handle = nativeStart();
        if (handle == 0) { status.setText("Audio konnte nicht gestartet werden."); return; }
        lastAccelTime = 0; pressed = false; settings();
        boolean ok = sensors.registerListener(this, linear != null ? linear : accel, 5000);
        if (!ok && linear != null && accel != null) { linear = null; ok = sensors.registerListener(this, accel, 5000); }
        if (!ok) { stop(); status.setText("Beschleunigungssensor konnte nicht gestartet werden."); return; }
        boolean hasGyro = gyro != null && sensors.registerListener(this, gyro, 5000);
        start.setText("Audio stoppen"); grip.setEnabled(true); hit.setEnabled(true);
        status.setText("Aktiv · " + (hasGyro ? "Drehen und Schütteln" : "nur Schütteln (kein Gyroskop)"));
    }

    private void stop() {
        sensors.unregisterListener(this); long h = handle; handle = 0; if (h != 0) nativeStop(h); pressed = false;
        start.setText("Audio starten"); grip.setEnabled(false); hit.setEnabled(false); status.setText("Audio gestoppt"); meter.setText("Audio gestoppt");
    }

    @Override protected void onPause() { super.onPause(); if (handle != 0) stop(); }
    @Override protected void onDestroy() { handler.removeCallbacks(monitor); if (handle != 0) stop(); super.onDestroy(); }

    @Override public void onSensorChanged(SensorEvent e) {
        if (handle == 0) return; float[] a = e.values;
        if (e.sensor.getType() == Sensor.TYPE_GYROSCOPE) { nativeGyro(handle, a[1]); return; }
        if (e.sensor.getType() == Sensor.TYPE_LINEAR_ACCELERATION) { nativeAcceleration(handle, a[0], a[1], a[2]); return; }
        if (e.sensor.getType() == Sensor.TYPE_ACCELEROMETER) {
            if (lastAccelTime == 0 || e.timestamp - lastAccelTime > 500000000L) { System.arraycopy(a, 0, gravity, 0, 3); lastAccelTime = e.timestamp; nativeAcceleration(handle, 0, 0, 0); return; }
            double dt = Math.max(0, (e.timestamp - lastAccelTime) * 1e-9); lastAccelTime = e.timestamp;
            float k = (float) Math.exp(-dt / .25);
            for (int i = 0; i < 3; ++i) gravity[i] = k * gravity[i] + (1 - k) * a[i];
            nativeAcceleration(handle, a[0] - gravity[0], a[1] - gravity[1], a[2] - gravity[2]);
        }
    }
    @Override public void onAccuracyChanged(Sensor sensor, int accuracy) {}
}
