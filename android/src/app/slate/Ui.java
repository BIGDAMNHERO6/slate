package app.slate;

import android.content.Context;
import android.content.res.Configuration;
import android.graphics.Canvas;
import android.graphics.Color;
import android.graphics.Paint;
import android.graphics.RectF;
import android.graphics.Typeface;
import android.graphics.drawable.Drawable;
import android.graphics.drawable.GradientDrawable;
import android.util.TypedValue;
import android.view.Gravity;
import android.view.View;
import android.widget.ImageView;
import android.widget.LinearLayout;
import android.widget.TextView;

import java.util.Locale;

/** Shared look: colors, fonts, text helpers and small custom widgets. */
final class Ui {
    // Colours are written as their dark-mode values; c() turns them into the light ones when light mode is on.
    // The drawing surface (PadView) always stays dark and uses fixed colours.
    static int BG, SURFACE, CARD, CARD_BORDER, PANEL, SEG_BG, SEG_SEL, LINE, TEXT, TEXT2, TEXT3, ACCENT, GREEN, AMBER, RED;
    static boolean light;

    static {
        setLight(false);
    }

    /** Appearance: "system" follows Android's dark theme setting. */
    static boolean wantsLight(Context ctx, String appearance) {
        if ("light".equals(appearance)) return true;
        if ("dark".equals(appearance)) return false;
        int night = ctx.getResources().getConfiguration().uiMode & Configuration.UI_MODE_NIGHT_MASK;
        return night == Configuration.UI_MODE_NIGHT_NO;
    }

    static void setLight(boolean on) {
        light = on;
        BG = c(0xFF0B0B0D); SURFACE = c(0xFF131316); CARD = c(0xFF141417); CARD_BORDER = c(0xFF26262C);
        PANEL = c(0xFF121215); SEG_BG = c(0xFF17171B); SEG_SEL = c(0xFF2E2E36); LINE = c(0xFF24242A);
        TEXT = c(0xFFE6E6EA); TEXT2 = c(0xFFA3A3AC); TEXT3 = c(0xFF9A9AA3); ACCENT = c(0xFF4C9BFF);
        GREEN = c(0xFF3FCF8E); AMBER = c(0xFFF2B14C); RED = c(0xFFF2765C);
    }

    /** The app icon: a rounded tile with the Tabler "writing" glyph, dark or light with the app. */
    static View appTile(Context ctx, int sizeDp) {
        android.widget.FrameLayout f = new android.widget.FrameLayout(ctx);
        int px = dp(ctx, sizeDp);
        GradientDrawable g = new GradientDrawable();
        g.setColor(c(0xFF131317));
        g.setCornerRadius(px * 28f / 128f);
        g.setStroke(Math.max(1, px * 2 / 128), c(0xFF131318));
        f.setBackground(g);
        ImageView iv = new ImageView(ctx);
        iv.setImageDrawable(icon(ctx, "writing", c(0xFF4C9BFF)));
        int glyph = px * 72 / 128;
        f.addView(iv, new android.widget.FrameLayout.LayoutParams(glyph, glyph, Gravity.CENTER));
        f.setLayoutParams(new LinearLayout.LayoutParams(px, px));
        return f;
    }

    static int overlay() { return light ? 0x5214141C : 0xB8050507; }

    static int c(int dark) {
        if (!light) return dark;
        int a = dark & 0xFF000000, m;
        switch (dark & 0xFFFFFF) {
            case 0x0B0B0D: m = 0xF4F4F6; break;  // screen
            case 0x101013: m = 0xFFFFFF; break;
            case 0x121215: m = 0xF5F5F7; break;
            case 0x131316: m = 0xF4F4F6; break;
            case 0x141417: m = 0xFFFFFF; break;  // cards
            case 0x17171B: m = 0xE6E6EB; break;  // segmented track
            case 0x17171C: m = 0xFFFFFF; break;  // dialogs
            case 0x1A1A1F: m = 0xFFFFFF; break;  // fields
            case 0x24242A: m = 0xE1E1E6; break;
            case 0x26262C: m = 0xDEDEE3; break;
            case 0x2A2113: m = 0xFBEFD9; break;
            case 0x2C2C33: m = 0xD6D6DC; break;
            case 0x2E2E36: m = 0xFFFFFF; break;  // selected segment
            case 0x34343C: m = 0xC2C2CA; break;
            case 0x3FCF8E: m = 0x16915A; break;
            case 0x4C9BFF: m = 0x1F6FE0; break;  // accent
            case 0x6E6E78: m = 0x8E8E98; break;
            case 0x8A8A93: m = 0x6A6A74; break;
            case 0x9A9AA3: m = 0x62626C; break;
            case 0xA3A3AC: m = 0x55555F; break;
            case 0xC9C9D1: m = 0x3A3A42; break;
            case 0xD4D4DB: m = 0x2E2E35; break;
            case 0xE6E6EA: m = 0x18181B; break;  // text
            case 0xF2765C: m = 0xC4402A; break;
            case 0xF2B14C: m = 0x9A5B00; break;
            case 0xFFFFFE: m = 0x18181B; break;  // text on selected items
            case 0x0B0B0E: m = 0xFFFFFF; break;  // text on the accent button
            case 0x131317: m = 0xFFFFFF; break;  // app tile
            case 0x131318: m = 0xD6D6DC; break;  // app tile outline (invisible in dark)
            default: return dark;
        }
        return a | m;
    }

    static Typeface regular = Typeface.DEFAULT, medium = Typeface.DEFAULT_BOLD;
    private static String fontKey = "";

    private Ui() {}

    // ------------------------------------------------------------ locale + fonts

    static Context wrapLocale(Context base, String tag) {
        if (tag == null || tag.length() == 0) return base;
        Locale l = Locale.forLanguageTag(tag);
        Locale.setDefault(l);
        Configuration c = new Configuration(base.getResources().getConfiguration());
        c.setLocale(l);
        return base.createConfigurationContext(c);
    }

    static String effectiveLang(Context c) {
        Locale l = c.getResources().getConfiguration().locale;
        return l.getLanguage();
    }

    static void loadFonts(Context c) {
        String lang = effectiveLang(c);
        String fam = "Roboto";
        if (lang.equals("ja")) fam = "NotoSansJP";
        else if (lang.equals("zh")) fam = "NotoSansSC";
        else if (lang.equals("ko")) fam = "NotoSansKR";
        if (fam.equals(fontKey)) return;
        try {
            regular = Typeface.createFromAsset(c.getAssets(), "fonts/" + fam + "-Regular.ttf");
            medium = Typeface.createFromAsset(c.getAssets(), "fonts/" + fam + "-Medium.ttf");
            fontKey = fam;
        } catch (Exception e) {
            regular = Typeface.DEFAULT;
            medium = Typeface.DEFAULT_BOLD;
        }
    }

    // ------------------------------------------------------------ strings

    /** Replaces {key} placeholders. Args: key, value, key, value... */
    static String f(String t, Object... kv) {
        for (int i = 0; i + 1 < kv.length; i += 2) t = t.replace("{" + kv[i] + "}", String.valueOf(kv[i + 1]));
        return t;
    }

    /** ICU-lite: "{n, plural, one {...} few {...} many {...} other {...}}", with # replaced by n. */
    static String plural(Context c, String t, int n) {
        int a = t.indexOf("{n, plural,");
        if (a < 0) return f(t, "n", n);
        int depth = 0, end = -1;
        for (int i = a; i < t.length(); i++) {
            char ch = t.charAt(i);
            if (ch == '{') depth++;
            else if (ch == '}' && --depth == 0) { end = i; break; }
        }
        if (end < 0) return t;
        String body = t.substring(a + 11, end);
        String lang = effectiveLang(c);
        String cat = "other";
        int m10 = n % 10, m100 = n % 100;
        if (lang.startsWith("ru")) {
            if (m10 == 1 && m100 != 11) cat = "one";
            else if (m10 >= 2 && m10 <= 4 && (m100 < 12 || m100 > 14)) cat = "few";
            else cat = "many";
        } else if (lang.startsWith("fr") || lang.startsWith("pt")) {
            if (n == 0 || n == 1) cat = "one";
        } else if (!(lang.startsWith("ja") || lang.startsWith("zh") || lang.startsWith("ko"))) {
            if (n == 1) cat = "one";
        }
        String pick = null, other = null;
        int i = 0;
        while (i < body.length()) {
            while (i < body.length() && body.charAt(i) == ' ') i++;
            int k = body.indexOf('{', i);
            if (k < 0) break;
            String key = body.substring(i, k).trim();
            int d = 0, e = k;
            for (; e < body.length(); e++) {
                if (body.charAt(e) == '{') d++;
                else if (body.charAt(e) == '}' && --d == 0) break;
            }
            String val = body.substring(k + 1, Math.min(e, body.length()));
            if (key.equals(cat)) pick = val;
            if (key.equals("other")) other = val;
            i = e + 1;
        }
        if (pick == null) pick = other == null ? "" : other;
        return t.substring(0, a) + pick.replace("#", String.valueOf(n)) + t.substring(end + 1);
    }

    static String keyLabel(Context c, int mods, String key) {
        StringBuilder b = new StringBuilder();
        if ((mods & 1) != 0) b.append(c.getString(R.string.key_ctrl)).append('+');
        if ((mods & 2) != 0) b.append(c.getString(R.string.key_shift)).append('+');
        if ((mods & 4) != 0) b.append(c.getString(R.string.key_alt)).append('+');
        b.append(key);
        return b.toString();
    }

    // ------------------------------------------------------------ views

    static int dp(Context c, float v) {
        return Math.round(TypedValue.applyDimension(TypedValue.COMPLEX_UNIT_DIP, v, c.getResources().getDisplayMetrics()));
    }

    static TextView text(Context c, CharSequence s, float sp, int color, boolean bold) {
        TextView t = new TextView(c);
        t.setText(s);
        t.setTextSize(TypedValue.COMPLEX_UNIT_SP, sp);
        t.setTextColor(color);
        t.setTypeface(bold ? medium : regular);
        t.setIncludeFontPadding(true);
        return t;
    }

    static TextView label(Context c, int strId) {
        TextView t = text(c, c.getString(strId).toUpperCase(Locale.getDefault()), 11, TEXT3, true);
        t.setLetterSpacing(0.08f);
        return t;
    }

    static GradientDrawable box(int fill, int stroke, float radiusDp, Context c) {
        GradientDrawable g = new GradientDrawable();
        g.setColor(fill);
        g.setCornerRadius(dp(c, radiusDp));
        if (stroke != 0) g.setStroke(Math.max(1, dp(c, 1)), stroke);
        return g;
    }

    static Drawable icon(Context c, String id, int color) {
        int res = c.getResources().getIdentifier("ic_" + id, "drawable", c.getPackageName());
        if (res == 0) return null;
        Drawable d = c.getDrawable(res).mutate();
        d.setTint(color);
        return d;
    }

    static ImageView iconView(Context c, String id, int color, int sizeDp) {
        ImageView v = new ImageView(c);
        v.setImageDrawable(icon(c, id, color));
        v.setLayoutParams(new LinearLayout.LayoutParams(dp(c, sizeDp), dp(c, sizeDp)));
        return v;
    }

    static LinearLayout.LayoutParams lp(int w, int h) { return new LinearLayout.LayoutParams(w, h); }

    static LinearLayout.LayoutParams lp(int w, int h, float weight) { return new LinearLayout.LayoutParams(w, h, weight); }

    static LinearLayout col(Context c) {
        LinearLayout l = new LinearLayout(c);
        l.setOrientation(LinearLayout.VERTICAL);
        return l;
    }

    static LinearLayout row(Context c) {
        LinearLayout l = new LinearLayout(c);
        l.setOrientation(LinearLayout.HORIZONTAL);
        l.setGravity(Gravity.CENTER_VERTICAL);
        return l;
    }

    static View space(Context c, int hDp) {
        View v = new View(c);
        v.setLayoutParams(new LinearLayout.LayoutParams(1, dp(c, hDp)));
        return v;
    }

    static TextView button(Context c, String s, boolean primary) {
        TextView b = text(c, s, 14, primary ? BG : TEXT, true);
        b.setGravity(Gravity.CENTER);
        b.setPadding(dp(c, 18), 0, dp(c, 18), 0);
        b.setMinHeight(dp(c, 44));
        b.setMinimumHeight(dp(c, 44));
        b.setBackground(primary ? box(ACCENT, 0, 10, c) : box(0, c(0xFF34343C), 10, c));
        b.setClickable(true);
        b.setFocusable(true);
        return b;
    }

    // ------------------------------------------------------------ segmented control

    interface OnPick { void picked(int index); }

    static LinearLayout segmented(final Context c, String[] labels, int selected, final OnPick cb) {
        final LinearLayout l = row(c);
        l.setBackground(box(SEG_BG, 0, 12, c));
        int p = dp(c, 4);
        l.setPadding(p, p, p, p);
        for (int i = 0; i < labels.length; i++) {
            final int idx = i;
            final TextView t = text(c, labels[i], 14, TEXT2, false);
            t.setGravity(Gravity.CENTER);
            t.setMaxLines(2);
            LinearLayout.LayoutParams q = lp(0, dp(c, 40), 1);
            if (i > 0) q.leftMargin = p;
            t.setLayoutParams(q);
            t.setClickable(true);
            t.setOnClickListener(new View.OnClickListener() {
                public void onClick(View v) {
                    selectSeg(c, l, idx);
                    cb.picked(idx);
                }
            });
            l.addView(t);
        }
        selectSeg(c, l, selected);
        return l;
    }

    private static void selectSeg(Context c, LinearLayout l, int sel) {
        for (int i = 0; i < l.getChildCount(); i++) {
            TextView t = (TextView) l.getChildAt(i);
            boolean on = i == sel;
            t.setTextColor(on ? c(0xFFFFFFFE) : TEXT2);
            t.setBackground(on ? box(SEG_SEL, 0, 9, c) : null);
            t.setSelected(on);
        }
    }

    // ------------------------------------------------------------ switch

    static final class Toggle extends View {
        boolean on;
        private final Paint p = new Paint(Paint.ANTI_ALIAS_FLAG);
        private final RectF r = new RectF();

        Toggle(Context c, boolean on) {
            super(c);
            this.on = on;
            setClickable(true);
            setFocusable(true);
            setLayoutParams(new LinearLayout.LayoutParams(dp(c, 52), dp(c, 44)));
        }

        void set(boolean v) {
            on = v;
            invalidate();
        }

        @Override
        protected void onDraw(Canvas cv) {
            float d = getResources().getDisplayMetrics().density;
            float w = 40 * d, h = 24 * d;
            float x = (getWidth() - w) / 2f, y = (getHeight() - h) / 2f;
            r.set(x, y, x + w, y + h);
            p.setColor(on ? ACCENT : c(0xFF34343C));
            cv.drawRoundRect(r, h / 2, h / 2, p);
            p.setColor(Color.WHITE);
            float kr = 9 * d;
            float kx = on ? x + w - 3 * d - kr : x + 3 * d + kr;
            cv.drawCircle(kx, y + h / 2, kr, p);
        }

        @Override
        public CharSequence getAccessibilityClassName() { return android.widget.Switch.class.getName(); }

        @Override
        public void onInitializeAccessibilityNodeInfo(android.view.accessibility.AccessibilityNodeInfo info) {
            super.onInitializeAccessibilityNodeInfo(info);
            info.setCheckable(true);
            info.setChecked(on);
        }
    }
}
