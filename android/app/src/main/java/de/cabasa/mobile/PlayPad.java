package de.cabasa.mobile;

import android.content.Context;
import android.graphics.Bitmap;
import android.graphics.Canvas;
import android.graphics.Paint;
import android.graphics.Path;
import android.graphics.RectF;
import android.view.View;

// The large touch area ("hand on the chain") that also draws live curves of
// the last four seconds, so a screenshot shows what the sensors and the
// engine were doing:
//   upper band: the instrument's motion signal (signed) and raw jolt (m/s^2)
//   lower band: the instrument's two activities and the output peak
final class PlayPad extends View {
    static final int N = 120; // 30 frames per second x 4 s
    private static final int TWIST = 0, JOLT = 1, SCRAPE = 2, CLACK = 3, OUT = 4;
    private static final int[] COLORS = {0xff3fe0c5, 0xffffa94d, 0xff6ab0ff, 0xffff5c5c, 0xffe8eef2};
    private String[] names = {"Drehung", "Stoß", "Schaben", "Klack", "Ausgang"};
    private float motionScale = 12f;
    private String idleTitle = "HAND AUF DIE KETTE – Finger hier auflegen", heldTitle = "Kette gehalten";
    private final float[][] data = new float[5][N];
    private int head = 0;
    private float grip = 0, density;
    private boolean running = false;
    private final Paint fill = new Paint(Paint.ANTI_ALIAS_FLAG), line = new Paint(Paint.ANTI_ALIAS_FLAG), label = new Paint(Paint.ANTI_ALIAS_FLAG), guide = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final Path path = new Path();
    private final RectF box = new RectF(), picture = new RectF();
    private final Paint imagePaint = new Paint(Paint.ANTI_ALIAS_FLAG | Paint.FILTER_BITMAP_FLAG);
    private Bitmap image;

    PlayPad(Context context) {
        super(context);
        density = context.getResources().getDisplayMetrics().density;
        line.setStyle(Paint.Style.STROKE); line.setStrokeWidth(2 * density); line.setStrokeJoin(Paint.Join.ROUND);
        guide.setStyle(Paint.Style.STROKE); guide.setStrokeWidth(density); guide.setColor(0x40ffffff);
        label.setTextSize(12 * density); label.setColor(0xffe8eef2);
    }

    void setRunning(boolean on) { running = on; if (!on) for (float[] d : data) java.util.Arrays.fill(d, 0); invalidate(); }
    void setGrip(float g) { grip = g; invalidate(); }
    // Labels and scale of the signed motion curve for the chosen instrument.
    void setInstrument(String motion, float scale, String activityA, String activityB, String idle, String held, Bitmap picture) {
        names = new String[]{motion, "Stoß", activityA, activityB, "Ausgang"}; motionScale = scale; idleTitle = idle; heldTitle = held; image = picture;
        for (float[] d : data) java.util.Arrays.fill(d, 0); invalidate();
    }

    void push(float twist, float jolt, float scrape, float clack, float out) {
        data[TWIST][head] = twist; data[JOLT][head] = jolt; data[SCRAPE][head] = scrape; data[CLACK][head] = clack; data[OUT][head] = out;
        head = (head + 1) % N; invalidate();
    }

    private static int blend(int a, int b, float t) {
        int r = (int) (((a >> 16) & 255) * (1 - t) + ((b >> 16) & 255) * t), g = (int) (((a >> 8) & 255) * (1 - t) + ((b >> 8) & 255) * t), bl = (int) ((a & 255) * (1 - t) + (b & 255) * t);
        return 0xff000000 | (r << 16) | (g << 8) | bl;
    }

    // value -> y inside [top, bottom]; signed values are centered
    private void trace(Canvas c, int which, float top, float bottom, float scale, boolean signed, boolean sqrt) {
        path.reset(); final float w = getWidth() - 32 * density, x0 = 16 * density;
        for (int i = 0; i < N; ++i) {
            float v = data[which][(head + i) % N] / scale;
            if (sqrt) v = (float) Math.sqrt(Math.max(0, v));
            v = Math.max(signed ? -1 : 0, Math.min(1, v));
            final float y = signed ? (top + bottom) / 2 - v * (bottom - top) / 2 : bottom - v * (bottom - top);
            final float x = x0 + w * i / (N - 1);
            if (i == 0) path.moveTo(x, y); else path.lineTo(x, y);
        }
        line.setColor(COLORS[which]); c.drawPath(path, line);
    }

    @Override protected void onDraw(Canvas c) {
        final float r = 28 * density, w = getWidth(), h = getHeight();
        box.set(0, 0, w, h);
        fill.setStyle(Paint.Style.FILL);
        fill.setColor(!running ? 0xff1d2830 : grip > 0 ? blend(0xff24323e, 0xff2f7f73, .35f + .65f * grip) : 0xff24323e);
        c.drawRoundRect(box, r, r, fill);
        fill.setStyle(Paint.Style.STROKE); fill.setStrokeWidth(2 * density); fill.setColor(0xff3fa796);
        box.inset(density, density); c.drawRoundRect(box, r, r, fill);

        // The instrument itself: clearly visible while stopped, dimmed behind the curves while playing.
        if (image != null) {
            final float top = 64 * density, bottom = h - (running ? 34 : 16) * density, side = 20 * density;
            final float availW = w - 2 * side, availH = (bottom - top) * (running ? .92f : .88f);
            final float scale = Math.min(availW / image.getWidth(), availH / image.getHeight());
            final float iw = image.getWidth() * scale, ih = image.getHeight() * scale, cy = (top + bottom) / 2;
            picture.set((w - iw) / 2, cy - ih / 2, (w + iw) / 2, cy + ih / 2);
            imagePaint.setAlpha(!running ? 245 : grip > 0 ? 95 : 70);
            c.drawBitmap(image, null, picture, imagePaint);
        }

        label.setTextAlign(Paint.Align.CENTER); label.setTextSize(16 * density);
        final String title = !running ? "Erst oben auf Start tippen" : grip > 0 ? heldTitle + " · " + Math.round(100 * grip) + " %" : idleTitle;
        c.drawText(title, w / 2, 30 * density, label);
        label.setTextSize(12 * density); label.setTextAlign(Paint.Align.LEFT);
        float lx = 16 * density;
        for (int i = 0; i < 5; ++i) { label.setColor(COLORS[i]); c.drawText(names[i], lx, 52 * density, label); lx += label.measureText(names[i]) + 14 * density; }
        label.setColor(0xffe8eef2);
        if (!running) return;

        final float top1 = 64 * density, mid = top1 + (h - top1 - 34 * density) * .5f, bottom2 = h - 34 * density;
        // upper band: twist +-12 rad/s, jolt 0..20 m/s^2 with the 3 m/s^2 dead zone
        c.drawLine(16 * density, (top1 + mid) / 2, w - 16 * density, (top1 + mid) / 2, guide);
        final float dz = mid - 4 * density - (3f / 20f) * (mid - 4 * density - top1);
        c.drawLine(16 * density, dz, w - 16 * density, dz, guide);
        trace(c, JOLT, top1, mid - 4 * density, 20f, false, false);
        trace(c, TWIST, top1, mid - 4 * density, motionScale, true, false);
        // lower band: activities (square-root scale) and output peak
        c.drawLine(16 * density, mid + 4 * density, w - 16 * density, mid + 4 * density, guide);
        trace(c, SCRAPE, mid + 8 * density, bottom2, 8f, false, true);
        trace(c, CLACK, mid + 8 * density, bottom2, 8f, false, true);
        trace(c, OUT, mid + 8 * density, bottom2, 1f, false, false);
        label.setColor(0xffa9b7c2); label.setTextSize(11 * density);
        c.drawText("letzte 4 s · Linie oben = 3 m/s² Totzone", 16 * density, h - 14 * density, label);
    }
}
