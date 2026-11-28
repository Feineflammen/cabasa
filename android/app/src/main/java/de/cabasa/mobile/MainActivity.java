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
    private static native float[] nativeMeters(long handle);
    private static native void nativeGravity(long handle, float x, float y, float z);
    private static native void nativeInstrument(long handle, int id);


    private SensorManager sensors;
    private Sensor linear, accel, gyro, gravitySensor;
    private boolean gyroRunning = false;
    private int instrument = 0;
    private final Button[] choice = new Button[3];
    private TextView title;
    private static final String[] TITLES = {"CABASA", "SHAKER-EI", "REGENMACHER"};
    private static final int[] PICTURES = {R.drawable.instrument_cabasa, R.drawable.instrument_egg, R.drawable.instrument_rainstick};
    private final android.graphics.Bitmap[] pictures = new android.graphics.Bitmap[3];
    private long handle = 0, lastAccelTime = 0;
    private final float[] gravity = new float[3];
    private float hand = 0, handStrength = 1f, sensitivity = 1f, volume = .7f, twistNow = 0, twistPeak = 0, accelPeak = 0;
    private final Runnable letGo = () -> { hand = 0; settings(); showPad(); };
    private Button start, hit;
    private TextView status, meter;
    private PlayPad pad;
    private float joltFrame = 0;
    private final Handler handler = new Handler(Looper.getMainLooper());
    private final Runnable monitor = new Runnable() { public void run() {
        if (handle != 0) {
            int[] s = nativeStats(handle);
            if (s[3] != 0) { stop(); status.setText("Audioverbindung unterbrochen (" + s[3] + "). Bitte neu starten."); }
            else {
                int grip = Math.round(100 * Math.min(1f, hand * handStrength));
                String first = instrument == 0
                        ? String.format(java.util.Locale.GERMANY, "Drehung %.1f rad/s (max %.1f)  ·  Griff %d %%  ·  Stoß max %.1f m/s²", twistNow, twistPeak, grip, accelPeak)
                        : String.format(java.util.Locale.GERMANY, "Hand %d %%  ·  Stoß max %.1f m/s²  ·  Lage Y %.1f m/s²", grip, accelPeak, gravity[1]);
                meter.setText(first + String.format(java.util.Locale.GERMANY, "\nLast %d %% (max %d %%)  ·  Aussetzer %d  ·  Pegel %d %%", s[1], s[5], s[2], s[4] / 10));
            }
            twistPeak = 0; accelPeak = 0;
        }
        handler.postDelayed(this, 300);
    }};
    // 30 frames per second: feed the curves in the pad.
    private final Runnable curves = new Runnable() { public void run() {
        if (handle != 0) { float[] m = nativeMeters(handle); pad.push(m[3], joltFrame, m[0], m[1], m[2]); joltFrame = 0; }
        handler.postDelayed(this, 33);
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
        gravitySensor = sensors.getDefaultSensor(Sensor.TYPE_GRAVITY);

        LinearLayout root = new LinearLayout(this); root.setOrientation(LinearLayout.VERTICAL);
        root.setBackgroundColor(0xff17212a); root.setPadding(dp(16), dp(12), dp(16), dp(12));
        root.setOnApplyWindowInsetsListener((v, insets) -> { v.setPadding(dp(16) + insets.getSystemWindowInsetLeft(), dp(12) + insets.getSystemWindowInsetTop(), dp(16) + insets.getSystemWindowInsetRight(), dp(12) + insets.getSystemWindowInsetBottom()); return insets; });

        LinearLayout top = new LinearLayout(this); top.setOrientation(LinearLayout.HORIZONTAL); top.setGravity(Gravity.CENTER_VERTICAL);
        LinearLayout titles = new LinearLayout(this); titles.setOrientation(LinearLayout.VERTICAL);
        title = text("CABASA", 26); titles.addView(title); status = text("Bereit", 13); titles.addView(status);
        top.addView(titles, new LinearLayout.LayoutParams(0, LinearLayout.LayoutParams.WRAP_CONTENT, 1));
        Button info = new Button(this); info.setText("Info"); info.setAllCaps(false); info.setOnClickListener(v -> showInfo()); top.addView(info);
        start = new Button(this); start.setText("Start"); top.addView(start);
        start.setOnClickListener(v -> { if (handle == 0) start(); else stop(); });
        root.addView(top, wide());

        // Instrument choice.
        LinearLayout row = new LinearLayout(this); row.setOrientation(LinearLayout.HORIZONTAL);
        final String[] labels = {"Cabasa", "Shaker-Ei", "Regenmacher"};
        for (int i = 0; i < 3; ++i) {
            pictures[i] = android.graphics.BitmapFactory.decodeResource(getResources(), PICTURES[i]);
            final int id = i; choice[i] = new Button(this); choice[i].setText(labels[i]); choice[i].setAllCaps(false);
            if (pictures[i] != null) { // small picture above the name
                android.graphics.drawable.BitmapDrawable icon = new android.graphics.drawable.BitmapDrawable(getResources(), pictures[i]);
                final int ih = dp(40), iw = Math.max(1, Math.round(ih * pictures[i].getWidth() / (float) pictures[i].getHeight()));
                icon.setBounds(0, 0, iw, ih); choice[i].setCompoundDrawables(null, icon, null, null); choice[i].setCompoundDrawablePadding(dp(4));
            }
            choice[i].setOnClickListener(v -> chooseInstrument(id));
            row.addView(choice[i], new LinearLayout.LayoutParams(0, LinearLayout.LayoutParams.WRAP_CONTENT, 1));
        }
        LinearLayout.LayoutParams rowLayout = wide(); rowLayout.setMargins(0, dp(8), 0, 0);
        root.addView(row, rowLayout);

        // The hand on the instrument: takes all remaining height.
        pad = new PlayPad(this);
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

        setContentView(root); chooseInstrument(0); showPad(); handler.post(monitor); handler.post(curves);
    }

    // Fingers on the pad = hand on the instrument (chain, egg, tube). One finger holds lightly,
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

    // Short info with a link to feineflammen.de.
    private void showInfo() {
        String version = "";
        try { version = getPackageManager().getPackageInfo(getPackageName(), 0).versionName; } catch (Exception ignored) {}
        new android.app.AlertDialog.Builder(this)
                .setTitle("Shaker " + version)
                .setMessage("Cabasa, Shaker-Ei und Regenmacher – live aus den Bewegungssensoren deines Handys berechnet, ganz ohne Samples.\n\nEin Experiment von Feine Flammen.")
                .setPositiveButton("feineflammen.de", (d, w) -> {
                    try { startActivity(new android.content.Intent(android.content.Intent.ACTION_VIEW, android.net.Uri.parse("https://feineflammen.de"))); }
                    catch (android.content.ActivityNotFoundException e) { status.setText("Kein Browser gefunden: feineflammen.de"); }
                })
                .setNegativeButton("Schließen", null)
                .show();
    }

    private void chooseInstrument(int id) {
        instrument = id; title.setText(TITLES[id]);
        for (int i = 0; i < 3; ++i) { choice[i].setAlpha(i == id ? 1f : .45f); choice[i].setTypeface(null, i == id ? android.graphics.Typeface.BOLD : android.graphics.Typeface.NORMAL); }
        if (id == 0) { pad.setInstrument("Drehung", 12f, "Schaben", "Klack", "HAND AUF DIE KETTE – Finger hier auflegen", "Kette gehalten", pictures[0]); hit.setText("Anschlag"); }
        if (id == 1) { pad.setInstrument("Bewegung", 30f, "Rieseln", "Aufprall", "HAND UMS EI – Finger auflegen dämpft", "Ei umschlossen", pictures[1]); hit.setText("Antippen"); }
        if (id == 2) { pad.setInstrument("Neigung", 12f, "Rieseln", "Landen", "UMDREHEN lässt es rieseln – Finger dämpfen", "Röhre gehalten", pictures[2]); hit.setText("Klopfen"); }
        if (handle != 0) { nativeInstrument(handle, id); showStatus(); }
    }

    private void showStatus() {
        if (instrument == 1) status.setText("Läuft · Schütteln");
        else if (instrument == 2) status.setText("Läuft · Handy kippen oder umdrehen");
        else status.setText(gyroRunning ? "Läuft · Drehen und Schütteln" : gyro == null ? "Läuft · nur Schütteln (kein Gyroskop im Handy)" : "Läuft · Gyroskop verweigert, nur Schütteln");
    }

    private void showPad() { pad.setRunning(handle != 0); pad.setGrip(handle != 0 ? Math.min(1f, hand * handStrength) : 0); }

    private void settings() { if (handle != 0) nativeSettings(handle, Math.min(1f, hand * handStrength), sensitivity, volume); }

    private void start() {
        if (linear == null && accel == null) { status.setText("Kein Beschleunigungssensor verfügbar."); return; }
        handle = nativeStart();
        if (handle == 0) { status.setText("Audio konnte nicht gestartet werden."); return; }
        lastAccelTime = 0; hand = 0; settings();
        boolean ok = listen(linear != null ? linear : accel);
        if (!ok && linear != null && accel != null) { linear = null; ok = listen(accel); }
        if (!ok) { stop(); status.setText("Beschleunigungssensor konnte nicht gestartet werden."); return; }
        gyroRunning = gyro != null && listen(gyro);
        // Egg and rain stick also need the phone's attitude (gravity).
        if (linear != null) { if (gravitySensor == null || !listen(gravitySensor)) { if (accel != null) listen(accel); } }
        nativeInstrument(handle, instrument);
        start.setText("Stop"); hit.setEnabled(true);
        showStatus(); showPad();
    }

    // Some phones refuse 200 Hz for some sensors: fall back to 100 Hz, then the game rate.
    private boolean listen(Sensor sensor) {
        for (int period : new int[]{5000, 10000, SensorManager.SENSOR_DELAY_GAME})
            try { if (sensors.registerListener(this, sensor, period)) return true; } catch (SecurityException ignored) {}
        return false;
    }

    private void stop() {
        sensors.unregisterListener(this); long h = handle; handle = 0; if (h != 0) nativeStop(h); hand = 0; handler.removeCallbacks(letGo);
        start.setText("Start"); hit.setEnabled(false); status.setText("Gestoppt"); meter.setText(""); showPad();
    }

    @Override protected void onPause() { super.onPause(); if (handle != 0) stop(); }
    @Override protected void onDestroy() { handler.removeCallbacks(monitor); handler.removeCallbacks(curves); if (handle != 0) stop(); super.onDestroy(); }

    @Override public void onSensorChanged(SensorEvent e) {
        if (handle == 0) return; float[] a = e.values;
        if (e.sensor.getType() == Sensor.TYPE_GYROSCOPE) { nativeGyro(handle, a[1]); twistNow = a[1]; twistPeak = Math.max(twistPeak, Math.abs(a[1])); return; }
        if (e.sensor.getType() == Sensor.TYPE_LINEAR_ACCELERATION) { nativeAcceleration(handle, a[0], a[1], a[2]); float j = (float) Math.sqrt(a[0] * a[0] + a[1] * a[1] + a[2] * a[2]); accelPeak = Math.max(accelPeak, j); joltFrame = Math.max(joltFrame, j); return; }
        if (e.sensor.getType() == Sensor.TYPE_GRAVITY) { System.arraycopy(a, 0, gravity, 0, 3); nativeGravity(handle, a[0], a[1], a[2]); return; }
        if (e.sensor.getType() == Sensor.TYPE_ACCELEROMETER) {
            if (lastAccelTime == 0 || e.timestamp - lastAccelTime > 500000000L) { System.arraycopy(a, 0, gravity, 0, 3); lastAccelTime = e.timestamp; nativeGravity(handle, a[0], a[1], a[2]); if (linear == null) nativeAcceleration(handle, 0, 0, 0); return; }
            double dt = Math.max(0, (e.timestamp - lastAccelTime) * 1e-9); lastAccelTime = e.timestamp;
            float k = (float) Math.exp(-dt / .25);
            for (int i = 0; i < 3; ++i) gravity[i] = k * gravity[i] + (1 - k) * a[i];
            nativeGravity(handle, gravity[0], gravity[1], gravity[2]);
            if (linear != null) return; // accelerometer only used for the attitude here
            float x = a[0] - gravity[0], y = a[1] - gravity[1], z = a[2] - gravity[2];
            nativeAcceleration(handle, x, y, z); float j = (float) Math.sqrt(x * x + y * y + z * z); accelPeak = Math.max(accelPeak, j); joltFrame = Math.max(joltFrame, j);
        }
    }
    @Override public void onAccuracyChanged(Sensor sensor, int accuracy) {}
}
