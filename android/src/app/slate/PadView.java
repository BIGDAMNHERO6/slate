package app.slate;

import android.content.Context;
import android.graphics.Canvas;
import android.graphics.Paint;
import android.graphics.RadialGradient;
import android.graphics.RectF;
import android.graphics.Shader;
import android.graphics.drawable.Drawable;
import android.os.SystemClock;
import android.view.InputDevice;
import android.view.MotionEvent;
import android.view.View;

import java.util.ArrayList;
import java.util.List;

/** The drawing surface: dark dot grid, button pill, status corner, gesture rings, and all input capture. */
final class PadView extends View {
    interface Host {
        Net net();
        Prefs prefs();
        void openSettings();
        void setDimmed(boolean dim);
    }

    private static final int TOOL_FINGER = 1, TOOL_STYLUS = 2, TOOL_ERASER = 4, TOOL_PALM = 5;
    private static final int BUTTON_STYLUS_PRIMARY = 0x20;
    private static final int FLAG_CANCELED = 0x20;

    private final Host host;
    private final Paint p = new Paint(Paint.ANTI_ALIAS_FLAG);
    private float k = 1;
    private final RectF active = new RectF(), pill = new RectF(), settingsHit = new RectF();
    private final List<RectF> segs = new ArrayList<>();
    private final List<Net.Button> visibleSlots = new ArrayList<>();
    private int pressedSeg = -1;
    private long pressedUntil;

    // idle dimming
    private long lastInput = SystemClock.uptimeMillis();
    private boolean dimmed, swallowUntilUp;
    private final Runnable idleCheck = new Runnable() {
        public void run() {
            int min = host.prefs().idleMinutes;
            if (!dimmed && min > 0 && SystemClock.uptimeMillis() - lastInput > min * 60000L
                    && host.net().state == Net.State.CONNECTED) {
                dimmed = true;
                TLog.add("Dimmed the screen after " + min + " min without input");
                host.setDimmed(true);
                invalidate();
            }
            postDelayed(this, 5000);
        }
    };

    // pen state
    private boolean penInRange, penContact;
    private long lastPenEvent, lastPenContact;
    private int capture = -2;            // -2 none, -1 settings, >=0 segment index
    private boolean captureByFinger;
    private int lastFlags, lastX, lastY, lastPressure, lastTiltX = 127, lastTiltY = 127;
    private boolean hasStylusDevice, penSeen;

    // touch-mode drawing (finger as pen)
    private int drawFingerId = -1;

    // gestures
    private boolean gestureActive;
    private final int[] gIds = new int[2], gX = new int[2], gY = new int[2];
    private final float[][] ringNow = new float[2][4];   // x, y, diameter, press
    private float[][] ringFade;
    private long fadeStart;

    // toast
    private String toast;
    private long toastUntil;

    private final Runnable keepalive = new Runnable() {
        public void run() {
            boolean again = false;
            Net net = host.net();
            if (penInRange && !penContact && drawFingerId == -1 && SystemClock.uptimeMillis() - lastPenEvent > 400) {
                sendPenOut();   // hover stopped reporting without an exit event
            }
            if (penInRange && !gestureActive) {
                net.sendPen(lastFlags, lastX, lastY, lastPressure, lastTiltX, lastTiltY);
                again = true;
            }
            if (gestureActive) {
                net.sendTouch(gIds, gX, gY, 2);
                again = true;
            }
            if (again) postDelayed(this, 40);
        }
    };

    PadView(Context c, Host h) {
        super(c);
        host = h;
        setFocusable(true);
        setFocusableInTouchMode(true);
        detectStylus();
    }

    private void detectStylus() {
        for (int id : InputDevice.getDeviceIds()) {
            InputDevice d = InputDevice.getDevice(id);
            if (d != null && d.supportsSource(InputDevice.SOURCE_STYLUS)) hasStylusDevice = true;
        }
    }

    @Override
    protected void onAttachedToWindow() {
        super.onAttachedToWindow();
        removeCallbacks(idleCheck);
        postDelayed(idleCheck, 5000);
        // Deliver input at the hardware rate instead of once per frame (Android 11+).
        try {
            View.class.getMethod("requestUnbufferedDispatch", int.class)
                    .invoke(this, InputDevice.SOURCE_STYLUS | InputDevice.SOURCE_TOUCHSCREEN);
        } catch (Exception e) { /* older Android: per-event fallback below */ }
    }

    private void unbuffered(MotionEvent e) {
        if (android.os.Build.VERSION.SDK_INT >= 30) {
            try {
                View.class.getMethod("requestUnbufferedDispatch", MotionEvent.class).invoke(this, e);
            } catch (Exception ex) { /* ignore */ }
        }
    }

    void showToast(String s) {
        toast = s;
        toastUntil = SystemClock.uptimeMillis() + 3500;
        invalidate();
        postDelayed(new Runnable() { public void run() { invalidate(); } }, 3600);
    }

    // ================================================================ layout

    private void layoutGeom() {
        Prefs pr = host.prefs();
        Net net = host.net();
        float W = getWidth(), H = getHeight();
        k = Math.min(W / 1000f, H / 600f);
        visibleSlots.clear();
        for (Net.Button b : net.buttons) if (b.enabled && b.icon != null && b.icon.length() > 0) visibleSlots.add(b);
        int n = visibleSlots.size();
        String edge = pr.edge;
        float L = 64 * k, R = 64 * k, T = 78 * k, B = 40 * k;
        if (n > 0 && edge.equals("left")) L = 92 * k;
        if (n > 0 && edge.equals("right")) R = 92 * k;
        float aw0 = W - L - R, ah0 = H - T - B;
        float ratio = net.monW / (float) net.monH;
        float aw = Math.min(aw0, ah0 * ratio), ah = aw / ratio;
        float ax = L + (aw0 - aw) / 2, ay = T + (ah0 - ah) / 2;
        active.set(ax, ay, ax + aw, ay + ah);

        segs.clear();
        float segLong = 60 * k, segShort = 44 * k;
        if (n > 0) {
            if (edge.equals("top")) {
                float w = segLong * n;
                pill.set(W / 2 - w / 2, 18 * k, W / 2 + w / 2, 18 * k + segShort);
                for (int i = 0; i < n; i++) segs.add(new RectF(pill.left + i * segLong, pill.top, pill.left + (i + 1) * segLong, pill.bottom));
            } else {
                float h = segLong * n;
                float x = edge.equals("left") ? 22 * k : W - 22 * k - segShort;
                pill.set(x, H / 2 - h / 2, x + segShort, H / 2 + h / 2);
                for (int i = 0; i < n; i++) segs.add(new RectF(pill.left, pill.top + i * segLong, pill.right, pill.top + (i + 1) * segLong));
            }
        } else {
            pill.setEmpty();
        }
        settingsHit.set(W - 18 * k - 44 * k, 18 * k, W - 18 * k, 62 * k);
    }

    // ================================================================ drawing

    @Override
    protected void onDraw(Canvas c) {
        layoutGeom();
        Net net = host.net();
        Prefs pr = host.prefs();
        c.drawColor(0xFF131316);
        p.setShader(null);
        p.setStyle(Paint.Style.FILL);

        // status corner (top-left)
        float sy = 40 * k;
        float x = 22 * k;
        int a = (int) (0.55f * 255);
        boolean reconnecting = net.state == Net.State.RECONNECTING;
        p.setColor(reconnecting ? 0xFFF2B14C : 0xFF3FCF8E);
        p.setAlpha(reconnecting ? 230 : a);
        c.drawCircle(x + 3.5f * k, sy, 3.5f * k, p);
        x += 14 * k;
        p.setTypeface(Ui.medium);
        p.setTextSize(10 * k);
        p.setColor(0xFFB5B5BD);
        p.setAlpha(reconnecting ? 230 : a);
        p.setLetterSpacing(0.06f);
        if (reconnecting) {
            p.setColor(0xFFF2B14C);
            c.drawText(getContext().getString(R.string.surf_status_reconnecting), x, sy + 3.5f * k, p);
        } else {
            String st = getContext().getString(net.viaUsb ? R.string.surf_status_usb : R.string.surf_status_wifi);
            c.drawText(st, x, sy + 3.5f * k, p);
            x += p.measureText(st) + 8 * k;
            MainActivity act = (MainActivity) getContext();
            if (act.battery >= 0) {
                p.setAlpha(80);
                c.drawRect(x, sy - 5 * k, x + 1 * k, sy + 5 * k, p);
                x += 8 * k;
                String ic = act.charging ? "battery_charging"
                        : act.battery <= 10 ? "battery0" : act.battery <= 35 ? "battery1" : act.battery <= 60 ? "battery2" : act.battery <= 85 ? "battery3" : "battery4";
                int col = (act.battery <= 15 && !act.charging) ? 0xFFF2765C : 0xFFB5B5BD;
                drawIcon(c, ic, x, sy - 8 * k, 16 * k, col, a);
                x += 19 * k;
                p.setColor(0xFFB5B5BD);
                p.setAlpha(a);
                p.setLetterSpacing(0.04f);
                c.drawText(Ui.f(getContext().getString(R.string.surf_battery), "n", act.battery), x, sy + 3.5f * k, p);
            }
        }
        p.setLetterSpacing(0);

        // settings (top-right)
        drawIcon(c, "settings", settingsHit.centerX() - 9 * k, settingsHit.centerY() - 9 * k, 18 * k, 0xFF5E5E67, 255);

        // button pill
        if (!segs.isEmpty()) {
            p.setColor(0xFF18181C);
            float r = Math.min(pill.width(), pill.height()) / 2;
            c.drawRoundRect(pill, r, r, p);
            p.setStyle(Paint.Style.STROKE);
            p.setStrokeWidth(Math.max(1, k));
            p.setColor(0xFF222227);
            c.drawRoundRect(pill, r, r, p);
            p.setStyle(Paint.Style.FILL);
            long now = SystemClock.uptimeMillis();
            boolean vertical = !host.prefs().edge.equals("top");
            for (int i = 0; i < segs.size(); i++) {
                RectF s = segs.get(i);
                boolean pressed = i == pressedSeg && (now < pressedUntil || capture == i);
                if (pressed) {
                    c.save();
                    android.graphics.Path clip = new android.graphics.Path();
                    clip.addRoundRect(pill, r, r, android.graphics.Path.Direction.CW);
                    c.clipPath(clip);
                    p.setColor(0xFF26262E);
                    c.drawRect(s, p);
                    c.restore();
                }
                if (i > 0) {
                    p.setColor(0xFF26262C);
                    if (vertical) c.drawRect(s.left, s.top, s.right, s.top + Math.max(1, k), p);
                    else c.drawRect(s.left, s.top, s.left + Math.max(1, k), s.bottom, p);
                }
                drawIcon(c, visibleSlots.get(i).icon, s.centerX() - 9 * k, s.centerY() - 9 * k, 18 * k, pressed ? 0xFFE6E6EA : 0xFF7C7C86, 255);
            }
            if (now < pressedUntil) postInvalidateDelayed(pressedUntil - now + 10);
        }

        // dot grid, tiles fit exactly so no dot is ever cut at an edge
        int cols = Math.max(1, Math.round(active.width() / (26 * k)));
        int rows = Math.max(1, Math.round(active.height() / (26 * k)));
        float tw = active.width() / cols, th = active.height() / rows;
        p.setColor(0xFF3A3A42);
        float dr = 1.15f * k;
        for (int i = 0; i < cols; i++)
            for (int j = 0; j < rows; j++)
                c.drawCircle(active.left + tw * (i + 0.5f), active.top + th * (j + 0.5f), dr, p);

        // corner marks
        p.setStyle(Paint.Style.STROKE);
        p.setStrokeWidth(1.5f * k);
        p.setColor(0xFF4A4A53);
        float o = 6 * k, m = 14 * k;
        corner(c, active.left - o, active.top - o, m, m);
        corner(c, active.right + o, active.top - o, -m, m);
        corner(c, active.left - o, active.bottom + o, m, -m);
        corner(c, active.right + o, active.bottom + o, -m, -m);
        p.setStyle(Paint.Style.FILL);

        // monitor label, barely visible
        p.setTypeface(Ui.regular);
        p.setTextSize(10 * k);
        p.setColor(0xFFE6E6EA);
        p.setAlpha(46);
        p.setLetterSpacing(0.06f);
        p.setTextAlign(Paint.Align.CENTER);
        String lab = net.monIndex == 0
                ? Ui.f(getContext().getString(R.string.surf_area), "ratio", ratio(net.monW, net.monH))
                : Ui.f(getContext().getString(R.string.surf_monitor), "n", net.monIndex, "ratio", ratio(net.monW, net.monH));
        c.drawText(lab, getWidth() / 2f, getHeight() - 12 * k, p);
        p.setTextAlign(Paint.Align.LEFT);
        p.setLetterSpacing(0);

        // gesture rings
        if (pr.rings) {
            if (gestureActive) {
                for (float[] r : ringNow) drawRing(c, r, 1f);
            } else if (ringFade != null) {
                float t = (SystemClock.uptimeMillis() - fadeStart) / 260f;
                if (t < 1) {
                    for (float[] r : ringFade) drawRing(c, r, 1 - t);
                    postInvalidateOnAnimation();
                } else {
                    ringFade = null;
                }
            }
        }

        if (dimmed) c.drawColor(0xE6000000);

        // toast
        if (toast != null && SystemClock.uptimeMillis() < toastUntil) {
            p.setTypeface(Ui.regular);
            p.setTextSize(13 * k);
            float tw2 = p.measureText(toast);
            float bw = tw2 + 36 * k, bh = 36 * k;
            float bx = (getWidth() - bw) / 2, by = active.top + 16 * k;
            p.setColor(0xF01C1C21);
            c.drawRoundRect(new RectF(bx, by, bx + bw, by + bh), bh / 2, bh / 2, p);
            p.setColor(0xFFE6E6EA);
            c.drawText(toast, bx + 18 * k, by + bh / 2 + 4.5f * k, p);
        }
    }

    private void corner(Canvas c, float x, float y, float dx, float dy) {
        c.drawLine(x, y, x + dx, y, p);
        c.drawLine(x, y, x, y + dy, p);
    }

    private void drawIcon(Canvas c, String id, float x, float y, float size, int color, int alpha) {
        Drawable d = Ui.icon(getContext(), id, color);
        if (d == null) return;
        d.setAlpha(alpha);
        d.setBounds(Math.round(x), Math.round(y), Math.round(x + size), Math.round(y + size));
        d.draw(c);
    }

    private void drawRing(Canvas c, float[] r, float fade) {
        float cx = r[0], cy = r[1], d = r[2], press = r[3];
        float strength = 0.3f;
        float aa = strength * (0.45f + 0.55f * press) * fade;
        float g = Math.min(1, aa * 1.4f);
        float rad = d / 2;
        float glow = (10 + 14 * press) * k;
        float outer = rad + glow;
        p.setShader(new RadialGradient(cx, cy, outer,
                new int[] {0x004C9BFF, argb(g * 0.35f * 0.6f, 0x4C9BFF), argb(g * 0.55f, 0x4C9BFF), 0x004C9BFF},
                new float[] {Math.max(0, (rad - (8 + 8 * press) * k) / outer), Math.max(0.01f, (rad - 1) / outer), rad / outer, 1f},
                Shader.TileMode.CLAMP));
        c.drawCircle(cx, cy, outer, p);
        p.setShader(null);
        p.setColor(argb(aa * 0.12f, 0x4C9BFF));
        c.drawCircle(cx, cy, rad, p);
        p.setStyle(Paint.Style.STROKE);
        p.setStrokeWidth(1.5f * k);
        p.setColor(argb(Math.min(1, aa * 1.6f), 0x78B4FF));
        c.drawCircle(cx, cy, rad, p);
        p.setStyle(Paint.Style.FILL);
    }

    private static int argb(float a, int rgb) {
        int al = Math.max(0, Math.min(255, Math.round(a * 255)));
        return (al << 24) | (rgb & 0xFFFFFF);
    }

    static String ratio(int w, int h) {
        int[][] common = {{16, 9}, {16, 10}, {21, 9}, {32, 9}, {4, 3}, {3, 2}, {5, 4}, {1, 1}, {9, 16}, {10, 16}};
        float r = w / (float) h;
        for (int[] c : common) if (Math.abs(r - c[0] / (float) c[1]) / r < 0.012f) return c[0] + ":" + c[1];
        int g = gcd(w, h);
        if (w / g <= 32 && h / g <= 32) return (w / g) + ":" + (h / g);
        // an odd shape (a custom area): 1.52:1 or 1:1.52
        return r >= 1 ? String.format(java.util.Locale.ROOT, "%.2f:1", r) : String.format(java.util.Locale.ROOT, "1:%.2f", 1 / r);
    }

    private static int gcd(int a, int b) { return b == 0 ? Math.max(1, a) : gcd(b, a % b); }

    // ================================================================ input

    private boolean penCapable() {
        String mode = host.prefs().mode;
        if (mode.equals("pen")) return true;
        if (mode.equals("touch")) return false;
        return hasStylusDevice || penSeen;
    }

    private boolean penNear() {
        return (penInRange && drawFingerId == -1) || SystemClock.uptimeMillis() - lastPenEvent < 500;
    }

    private static boolean isPen(int tool) { return tool == TOOL_STYLUS || tool == TOOL_ERASER; }

    /**
     * The pen was seen. Only the pen touching the screen stops a two-finger gesture: a pen held in the
     * same hand often hovers near the screen while you zoom or rotate, and that must not interrupt it.
     */
    private void notePen(boolean touching) {
        lastPenEvent = SystemClock.uptimeMillis();
        if (touching) lastPenContact = lastPenEvent;
        if (!penSeen) {
            penSeen = true;
            Prefs pr = host.prefs();
            if (pr.mode.equals("auto") && !pr.toastPenShown) {
                pr.toastPenShown = true;
                pr.save();
                showToast(getContext().getString(R.string.surf_toast_penfound));
            }
        }
        if (touching && gestureActive) endGesture();
    }

    /** Pen on the screen now or a moment ago: gestures wait (palm and fingers are ignored while drawing). */
    private boolean penTouching() {
        return penContact || SystemClock.uptimeMillis() - lastPenContact < 300;
    }

    /** Any input wakes a dimmed screen; a touch that wakes it is not drawn. */
    private boolean wake(MotionEvent e, boolean touch) {
        lastInput = SystemClock.uptimeMillis();
        if (dimmed) {
            dimmed = false;
            host.setDimmed(false);
            invalidate();
            if (touch) swallowUntilUp = true;
            TLog.add("Woke from dimmed screen");
        }
        if (swallowUntilUp) {
            int a = e.getActionMasked();
            if (a == MotionEvent.ACTION_UP || a == MotionEvent.ACTION_CANCEL) swallowUntilUp = false;
            return true;
        }
        return false;
    }

    @Override
    protected void onDetachedFromWindow() {
        removeCallbacks(idleCheck);
        super.onDetachedFromWindow();
    }

    @Override
    public boolean onHoverEvent(MotionEvent e) {
        if (!isPen(e.getToolType(0))) return super.onHoverEvent(e);
        if (wake(e, false)) return true;
        layoutIfNeeded();
        notePen(false);
        int act = e.getActionMasked();
        if (gestureActive) {
            // Hovering pen during a gesture: keep it out of range on the PC (Windows ignores touch while a pen is near).
            if (penInRange) sendPenOut();
            return true;
        }
        if (act == MotionEvent.ACTION_HOVER_EXIT) {
            sendPenOut();
            return true;
        }
        for (int h = 0; h < e.getHistorySize(); h++) {
            hover(e.getHistoricalX(0, h), e.getHistoricalY(0, h), e, h);
        }
        hover(e.getX(), e.getY(), e, -1);
        return true;
    }

    private void hover(float x, float y, MotionEvent e, int h) {
        if (!active.contains(x, y)) {
            if (penInRange) sendPenOut();
            return;
        }
        sendPen(x, y, false, 0f, e, h);
    }

    private void layoutIfNeeded() {
        if (active.isEmpty()) layoutGeom();
    }

    @Override
    public boolean onTouchEvent(MotionEvent e) {
        layoutIfNeeded();
        int act = e.getActionMasked();
        if (wake(e, true)) return true;
        if (act == MotionEvent.ACTION_DOWN) unbuffered(e);

        int penIdx = -1;
        for (int i = 0; i < e.getPointerCount(); i++) if (isPen(e.getToolType(i))) { penIdx = i; break; }
        if (penIdx >= 0) handlePen(e, penIdx, act);
        handleFingers(e, act);
        return true;
    }

    private void handlePen(MotionEvent e, int idx, int act) {
        notePen(true);
        boolean isActionPointer = act == MotionEvent.ACTION_DOWN || act == MotionEvent.ACTION_UP
                || ((act == MotionEvent.ACTION_POINTER_DOWN || act == MotionEvent.ACTION_POINTER_UP) && e.getActionIndex() == idx);
        float x = e.getX(idx), y = e.getY(idx);
        if (isActionPointer && (act == MotionEvent.ACTION_DOWN || act == MotionEvent.ACTION_POINTER_DOWN)) {
            int hit = hitButton(x, y);
            if (hit != -2) {
                capture = hit;
                captureByFinger = false;
                pressedSeg = hit;
                if (penInRange) sendPenOut();
                invalidate();
                return;
            }
            capture = -2;
            sendPen(x, y, true, e.getPressure(idx), e, -1);
            penContact = true;
            return;
        }
        if (act == MotionEvent.ACTION_MOVE) {
            if (capture != -2 && !captureByFinger) return;
            if (!penContact) return;
            for (int h = 0; h < e.getHistorySize(); h++)
                sendPen(e.getHistoricalX(idx, h), e.getHistoricalY(idx, h), true, e.getHistoricalPressure(idx, h), e, h);
            sendPen(x, y, true, e.getPressure(idx), e, -1);
            return;
        }
        if ((isActionPointer && (act == MotionEvent.ACTION_UP || act == MotionEvent.ACTION_POINTER_UP)) || act == MotionEvent.ACTION_CANCEL) {
            if (capture != -2 && !captureByFinger) {
                if (act != MotionEvent.ACTION_CANCEL && hitButton(x, y) == capture) trigger(capture);
                capture = -2;
                invalidate();
                return;
            }
            if (penContact) {
                penContact = false;
                if (act == MotionEvent.ACTION_CANCEL) sendPenOut();
                else sendPen(x, y, false, 0, e, -1);
            }
        }
    }

    /** -2 nothing, -1 settings, >=0 button segment. */
    private int hitButton(float x, float y) {
        float pad = 6 * k;
        if (x >= settingsHit.left - pad && x <= settingsHit.right + pad && y >= settingsHit.top - pad && y <= settingsHit.bottom + pad) return -1;
        for (int i = 0; i < segs.size(); i++) {
            RectF s = segs.get(i);
            if (x >= s.left && x <= s.right && y >= s.top - pad && y <= s.bottom + pad) return i;
        }
        return -2;
    }

    private void trigger(int hit) {
        if (hit == -1) {
            host.openSettings();
            return;
        }
        if (hit < 0 || hit >= visibleSlots.size()) return;
        Net.Button b = visibleSlots.get(hit);
        host.net().sendButton(b.index);
        pressedSeg = hit;
        pressedUntil = SystemClock.uptimeMillis() + 140;
        invalidate();
    }

    private void handleFingers(MotionEvent e, int act) {
        Prefs pr = host.prefs();
        boolean touchMode = !penCapable();
        if (touchMode && !pr.mode.equals("touch") && !pr.toastTouchShown && act == MotionEvent.ACTION_DOWN && isFinger(e, 0)) {
            pr.toastTouchShown = true;
            pr.save();
            showToast(getContext().getString(R.string.surf_toast_touchmode));
        }
        boolean canceled = act == MotionEvent.ACTION_CANCEL
                || ((act == MotionEvent.ACTION_POINTER_UP || act == MotionEvent.ACTION_UP) && (e.getFlags() & FLAG_CANCELED) != 0);

        // Collect fingers that are still down (and are not palms).
        int upIdx = (act == MotionEvent.ACTION_UP || act == MotionEvent.ACTION_POINTER_UP) ? e.getActionIndex() : -1;
        List<Integer> fingers = new ArrayList<>();
        boolean palm = false;
        for (int i = 0; i < e.getPointerCount(); i++) {
            int t = e.getToolType(i);
            if (isPen(t)) continue;
            if (t == TOOL_PALM || e.getTouchMajor(i) > Math.min(getWidth(), getHeight()) * 0.2f) { palm = true; continue; }
            if (i == upIdx || act == MotionEvent.ACTION_CANCEL) continue;
            fingers.add(i);
        }

        // Single-finger taps on settings and shortcut buttons work whenever the pen is away.
        if (act == MotionEvent.ACTION_DOWN && fingers.size() == 1 && !penNear()) {
            int i0 = fingers.get(0);
            int hit = hitButton(e.getX(i0), e.getY(i0));
            if (hit != -2) {
                capture = hit;
                captureByFinger = true;
                pressedSeg = hit;
                invalidate();
                return;
            }
        }
        if (capture != -2 && captureByFinger) {
            if (act == MotionEvent.ACTION_UP) {
                if (!canceled && hitButton(e.getX(0), e.getY(0)) == capture) trigger(capture);
                capture = -2;
                invalidate();
            } else if (fingers.size() > 1 || act == MotionEvent.ACTION_CANCEL) {
                capture = -2;
                invalidate();
            } else {
                return;
            }
        }

        // Touch mode: one finger draws like a pen without pressure.
        if (touchMode && !penNear()) {
            if (fingers.size() == 1 && !gestureActive && !palm) {
                int i0 = fingers.get(0);
                int id = e.getPointerId(i0);
                if (drawFingerId == -1 && (act == MotionEvent.ACTION_DOWN)) drawFingerId = id;
                if (drawFingerId == id) {
                    for (int h = 0; h < e.getHistorySize(); h++)
                        sendPen(e.getHistoricalX(i0, h), e.getHistoricalY(i0, h), true, 1f, null, h);
                    sendPen(e.getX(i0), e.getY(i0), true, 1f, null, -1);
                    penContact = true;
                    return;
                }
            }
            if (drawFingerId != -1 && (fingers.size() != 1 || canceled)) {
                drawFingerId = -1;
                penContact = false;
                sendPenOut();
            }
        }

        // Two-finger gestures, only while the pen is away.
        // Gestures start unless the pen is drawing; once started they last until the fingers lift.
        boolean allowed = pr.gestures && !canceled && (gestureActive || !penTouching());
        if (allowed && fingers.size() == 2) {
            if (!gestureActive && penInRange) sendPenOut();
            gestureActive = true;
            for (int j = 0; j < 2; j++) {
                int i = fingers.get(j);
                float fx = e.getX(i), fy = e.getY(i);
                gIds[j] = e.getPointerId(i) & 0xFF;
                gX[j] = Proto.clamp16((fx - active.left) / active.width());
                gY[j] = Proto.clamp16((fy - active.top) / active.height());
                float major = e.getTouchMajor(i) / k;
                float press = clamp01((major - 30f) / 50f);
                float base = 66 * k;
                float d = major > 0 ? Math.max(base * 0.8f, Math.min(base * 1.7f, e.getTouchMajor(i) * 1.6f)) : base * (1 + 0.35f * press);
                ringNow[j][0] = fx;
                ringNow[j][1] = fy;
                ringNow[j][2] = d;
                ringNow[j][3] = press;
            }
            host.net().sendTouch(gIds, gX, gY, 2);
            startKeepalive();
            invalidate();
        } else if (gestureActive) {
            endGesture();
        }
    }

    private boolean isFinger(MotionEvent e, int i) {
        int t = e.getToolType(i);
        return t == TOOL_FINGER || t == 0;
    }

    private void endGesture() {
        gestureActive = false;
        host.net().sendTouch(gIds, gX, gY, 0);
        ringFade = new float[][] {ringNow[0].clone(), ringNow[1].clone()};
        fadeStart = SystemClock.uptimeMillis();
        invalidate();
    }

    private static float clamp01(float v) { return v < 0 ? 0 : (v > 1 ? 1 : v); }

    private void sendPen(float x, float y, boolean contact, float pressure, MotionEvent e, int h) {
        float nx = (x - active.left) / active.width(), ny = (y - active.top) / active.height();
        int flags = Proto.F_RANGE | (contact ? Proto.F_CONTACT : 0);
        int tiltX = 127, tiltY = 127;
        if (e != null) {
            int idx = 0;
            for (int i = 0; i < e.getPointerCount(); i++) if (isPen(e.getToolType(i))) { idx = i; break; }
            if (e.getToolType(idx) == TOOL_ERASER) flags |= Proto.F_ERASER;
            // What the side button does is decided per app on the PC.
            if ((e.getButtonState() & BUTTON_STYLUS_PRIMARY) != 0) flags |= Proto.F_BARREL;
            InputDevice dev = e.getDevice();
            if (dev != null && dev.getMotionRange(MotionEvent.AXIS_TILT) != null) {
                float tilt = h >= 0 ? e.getHistoricalAxisValue(MotionEvent.AXIS_TILT, idx, h) : e.getAxisValue(MotionEvent.AXIS_TILT, idx);
                float ori = h >= 0 ? e.getHistoricalAxisValue(MotionEvent.AXIS_ORIENTATION, idx, h) : e.getAxisValue(MotionEvent.AXIS_ORIENTATION, idx);
                double st = Math.sin(tilt);
                tiltX = (int) Math.round(Math.toDegrees(Math.asin(st * Math.sin(ori))));
                tiltY = (int) Math.round(Math.toDegrees(Math.asin(-st * Math.cos(ori))));
            }
        }
        lastFlags = flags;
        lastX = Proto.clamp16(nx);
        lastY = Proto.clamp16(ny);
        lastPressure = contact ? Proto.clamp16(clamp01(pressure)) : 0;
        lastTiltX = tiltX;
        lastTiltY = tiltY;
        penInRange = true;
        host.net().sendPen(flags, lastX, lastY, lastPressure, tiltX, tiltY);
        startKeepalive();
    }

    private void sendPenOut() {
        penInRange = false;
        penContact = false;
        lastFlags = 0;
        host.net().sendPen(0, lastX, lastY, 0, 127, 127);
    }

    private void startKeepalive() {
        removeCallbacks(keepalive);
        postDelayed(keepalive, 40);
    }

    /** Called when the connection drops or the surface is hidden. */
    void releaseAll() {
        if (penInRange) sendPenOut();
        if (gestureActive) endGesture();
        drawFingerId = -1;
        capture = -2;
    }
}
