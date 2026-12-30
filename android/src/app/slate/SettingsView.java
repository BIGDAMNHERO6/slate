package app.slate;

import android.content.Context;
import android.os.Build;
import android.text.Editable;
import android.text.InputFilter;
import android.text.TextWatcher;
import android.view.Gravity;
import android.view.View;
import android.view.ViewGroup;
import android.widget.EditText;
import android.widget.FrameLayout;
import android.widget.ImageView;
import android.widget.LinearLayout;
import android.widget.ScrollView;
import android.widget.SeekBar;
import android.widget.TextView;

import java.util.ArrayList;
import java.util.List;
import java.util.Locale;
import java.util.Map;

/** Settings screen plus its pop-ups (shortcut editor, language list, confirmations, licenses). */
final class SettingsView extends FrameLayout {
    static final String[] LOCALES = {"en", "es", "pt-BR", "fr", "ja", "zh-CN", "ko", "ru", "de", "it"};

    private final MainActivity act;
    private final Prefs pr;
    private final TextView statusLine;
    private final LinearLayout pairedList;
    private final TextView langValue;
    private FrameLayout overlay;

    SettingsView(MainActivity a) {
        super(a);
        act = a;
        pr = a.prefs();
        final Context c = a;
        setBackgroundColor(Ui.BG);
        setClickable(true);

        LinearLayout root = Ui.col(c);
        int pad = Ui.dp(c, 32);
        root.setPadding(pad, Ui.dp(c, 18), pad, Ui.dp(c, 14));
        addView(root, new LayoutParams(-1, -1));

        // header
        LinearLayout head = Ui.row(c);
        ImageView back = new ImageView(c);
        back.setImageDrawable(Ui.icon(c, "back", Ui.c(0xFFD4D4DB)));
        int bp = Ui.dp(c, 12);
        back.setPadding(bp, bp, bp, bp);
        back.setBackground(Ui.box(0, Ui.c(0xFF2C2C33), 10, c));
        back.setContentDescription(c.getString(R.string.set_back_a11y));
        back.setClickable(true);
        back.setOnClickListener(new OnClickListener() { public void onClick(View v) { act.closeSettings(); } });
        head.addView(back, Ui.lp(Ui.dp(c, 44), Ui.dp(c, 44)));
        TextView title = Ui.text(c, c.getString(R.string.set_title), 22, Ui.TEXT, true);
        title.setPadding(Ui.dp(c, 14), 0, 0, 0);
        head.addView(title, Ui.lp(0, -2, 1));
        statusLine = Ui.text(c, "", 13, Ui.TEXT2, false);
        head.addView(statusLine);
        root.addView(head);
        root.addView(Ui.space(c, 14));

        ScrollView scroll = new ScrollView(c);
        root.addView(scroll, Ui.lp(-1, 0, 1));
        LinearLayout body = Ui.col(c);
        scroll.addView(body, new ViewGroup.LayoutParams(-1, -2));
        LinearLayout grid = Ui.row(c);
        grid.setGravity(Gravity.TOP);
        body.addView(grid);

        // ---------------- left column
        LinearLayout left = Ui.col(c);
        grid.addView(left, Ui.lp(0, -2, 1));
        grid.addView(new View(c), Ui.lp(Ui.dp(c, 40), 1));
        LinearLayout right = Ui.col(c);
        grid.addView(right, Ui.lp(0, -2, 1));

        left.addView(Ui.label(c, R.string.set_input_section));
        left.addView(Ui.space(c, 12));
        left.addView(Ui.text(c, c.getString(R.string.set_mode_label), 14, Ui.TEXT, true));
        left.addView(Ui.space(c, 8));
        final String[] modes = {"auto", "pen", "touch"};
        final TextView modeHint = Ui.text(c, "", 12, Ui.TEXT3, false);
        left.addView(Ui.segmented(c, new String[] {c.getString(R.string.set_mode_auto), c.getString(R.string.set_mode_pen),
                c.getString(R.string.set_mode_touch)}, indexOf(modes, pr.mode), new Ui.OnPick() {
            public void picked(int i) {
                pr.mode = modes[i];
                pr.save();
                setModeHint(modeHint);
            }
        }));
        setModeHint(modeHint);
        modeHint.setPadding(0, Ui.dp(c, 8), 0, 0);
        left.addView(modeHint);
        left.addView(Ui.space(c, 22));
        left.addView(Ui.label(c, R.string.set_gestures_section));
        left.addView(Ui.space(c, 10));
        final Ui.Toggle ringsToggle = new Ui.Toggle(c, pr.gestures && pr.rings);
        final LinearLayout ringsRow = switchRow(c, R.string.set_rings_label, R.string.set_rings_hint, ringsToggle);
        final Ui.Toggle gToggle = new Ui.Toggle(c, pr.gestures);
        gToggle.setContentDescription(c.getString(R.string.set_gestures_label));
        ringsToggle.setContentDescription(c.getString(R.string.set_rings_label));
        gToggle.setOnClickListener(new OnClickListener() {
            public void onClick(View v) {
                pr.gestures = !pr.gestures;
                pr.save();
                gToggle.set(pr.gestures);
                ringsToggle.set(pr.gestures && pr.rings);
                ringsRow.setAlpha(pr.gestures ? 1f : 0.45f);
            }
        });
        ringsToggle.setOnClickListener(new OnClickListener() {
            public void onClick(View v) {
                if (!pr.gestures) return;
                pr.rings = !pr.rings;
                pr.save();
                ringsToggle.set(pr.rings);
            }
        });
        left.addView(switchRow(c, R.string.set_gestures_label, R.string.set_gestures_hint, gToggle));
        left.addView(Ui.space(c, 6));
        ringsRow.setAlpha(pr.gestures ? 1f : 0.45f);
        left.addView(ringsRow);

        left.addView(Ui.space(c, 22));
        left.addView(Ui.label(c, R.string.set_screen_section));
        left.addView(Ui.space(c, 10));
        LinearLayout br = Ui.row(c);
        br.addView(Ui.text(c, c.getString(R.string.set_bright_label), 14, Ui.TEXT, true), Ui.lp(0, -2, 1));
        final TextView bv = Ui.text(c, Ui.f(c.getString(R.string.set_bright_value), "n", pr.brightness), 13, Ui.TEXT2, false);
        br.addView(bv);
        left.addView(br);
        SeekBar sb = new SeekBar(c);
        sb.setMax(95);
        sb.setProgress(pr.brightness - 5);
        sb.getProgressDrawable().setTint(Ui.ACCENT);
        sb.getThumb().setTint(Ui.ACCENT);
        sb.setContentDescription(c.getString(R.string.set_bright_label));
        sb.setOnSeekBarChangeListener(new SeekBar.OnSeekBarChangeListener() {
            public void onProgressChanged(SeekBar s, int v, boolean user) {
                pr.brightness = v + 5;
                bv.setText(Ui.f(act.getString(R.string.set_bright_value), "n", pr.brightness));
                act.applyBrightness();
            }
            public void onStartTrackingTouch(SeekBar s) {}
            public void onStopTrackingTouch(SeekBar s) { pr.save(); }
        });
        left.addView(sb, Ui.lp(-1, Ui.dp(c, 44)));
        left.addView(Ui.text(c, c.getString(R.string.set_bright_hint), 12, Ui.TEXT3, false));

        left.addView(Ui.space(c, 16));
        left.addView(Ui.text(c, c.getString(R.string.set_idle_label), 14, Ui.TEXT, true));
        left.addView(Ui.space(c, 8));
        final int[] idles = {5, 10, 15, 30, 0};
        String[] idleLabels = new String[idles.length];
        int idleSel = 1;
        for (int i = 0; i < idles.length; i++) {
            idleLabels[i] = idles[i] == 0 ? c.getString(R.string.set_idle_never) : Ui.plural(c, c.getString(R.string.set_idle_minutes), idles[i]);
            if (idles[i] == pr.idleMinutes) idleSel = i;
        }
        left.addView(Ui.segmented(c, idleLabels, idleSel, new Ui.OnPick() {
            public void picked(int i) {
                pr.idleMinutes = idles[i];
                pr.save();
            }
        }));
        TextView idleHint = Ui.text(c, c.getString(R.string.set_idle_hint), 12, Ui.TEXT3, false);
        idleHint.setPadding(0, Ui.dp(c, 8), 0, 0);
        left.addView(idleHint);

        left.addView(Ui.space(c, 16));
        final Ui.Toggle rotToggle = new Ui.Toggle(c, pr.rotate180);
        rotToggle.setContentDescription(c.getString(R.string.set_rotate_label));
        rotToggle.setOnClickListener(new OnClickListener() {
            public void onClick(View v) {
                pr.rotate180 = !pr.rotate180;
                pr.save();
                rotToggle.set(pr.rotate180);
                act.applyRotation();
            }
        });
        left.addView(switchRow(c, R.string.set_rotate_label, R.string.set_rotate_hint, rotToggle));

        // ---------------- right column
        right.addView(Ui.label(c, R.string.set_buttons_section));
        right.addView(Ui.space(c, 12));
        right.addView(Ui.text(c, c.getString(R.string.set_buttons_position), 14, Ui.TEXT, true));
        right.addView(Ui.space(c, 8));
        final String[] edges = {"top", "left", "right"};
        right.addView(Ui.segmented(c, new String[] {c.getString(R.string.set_buttons_top), c.getString(R.string.set_buttons_left),
                c.getString(R.string.set_buttons_right)}, indexOf(edges, pr.edge), new Ui.OnPick() {
            public void picked(int i) {
                pr.edge = edges[i];
                pr.save();
            }
        }));
        TextView pcnote = Ui.text(c, c.getString(R.string.set_buttons_pcnote), 12, Ui.TEXT3, false);
        pcnote.setPadding(0, Ui.dp(c, 8), 0, 0);
        right.addView(pcnote);

        // Appearance: System follows Android's dark theme setting.
        right.addView(Ui.space(c, 22));
        right.addView(Ui.text(c, c.getString(R.string.set_appearance_label), 14, Ui.TEXT, true));
        right.addView(Ui.space(c, 8));
        final String[] looks = {"system", "light", "dark"};
        int lookSel = 0;
        for (int i = 0; i < 3; i++) if (looks[i].equals(pr.appearance)) lookSel = i;
        right.addView(Ui.segmented(c, new String[] {c.getString(R.string.set_appearance_system), c.getString(R.string.set_appearance_light),
                c.getString(R.string.set_appearance_dark)}, lookSel, new Ui.OnPick() {
            public void picked(int i) {
                pr.appearance = looks[i];
                pr.save();
                act.applyAppearance();
            }
        }));
        TextView lookHint = Ui.text(c, c.getString(R.string.set_appearance_hint), 12, Ui.TEXT3, false);
        lookHint.setPadding(0, Ui.dp(c, 8), 0, 0);
        right.addView(lookHint);

        right.addView(Ui.space(c, 14));
        LinearLayout langRow = Ui.row(c);
        langRow.setBackground(Ui.box(Ui.CARD, Ui.LINE, 10, c));
        langRow.setPadding(Ui.dp(c, 14), 0, Ui.dp(c, 14), 0);
        langRow.setMinimumHeight(Ui.dp(c, 50));
        langRow.addView(Ui.text(c, c.getString(R.string.set_language_label), 14, Ui.TEXT, true), Ui.lp(0, -2, 1));
        langValue = Ui.text(c, currentLanguageName(), 14, Ui.TEXT2, false);
        langRow.addView(langValue);
        langRow.setClickable(true);
        langRow.setOnClickListener(new OnClickListener() { public void onClick(View v) { showLanguages(); } });
        right.addView(langRow);

        right.addView(Ui.space(c, 22));
        right.addView(Ui.label(c, R.string.set_paired_label));
        right.addView(Ui.space(c, 10));
        pairedList = Ui.col(c);
        right.addView(pairedList);
        buildPaired();

        right.addView(Ui.space(c, 16));
        LinearLayout links = Ui.row(c);
        TextView logLink = Ui.text(c, c.getString(R.string.set_log), 14, Ui.ACCENT, true);
        logLink.setMinHeight(Ui.dp(c, 44));
        logLink.setGravity(Gravity.CENTER_VERTICAL);
        logLink.setClickable(true);
        logLink.setOnClickListener(new OnClickListener() { public void onClick(View v) { showLog(); } });
        links.addView(logLink);
        TextView aboutLink = Ui.text(c, c.getString(R.string.set_about), 14, Ui.ACCENT, true);
        aboutLink.setMinHeight(Ui.dp(c, 44));
        aboutLink.setGravity(Gravity.CENTER_VERTICAL);
        aboutLink.setPadding(Ui.dp(c, 28), 0, 0, 0);
        aboutLink.setClickable(true);
        aboutLink.setOnClickListener(new OnClickListener() { public void onClick(View v) { showAbout(); } });
        links.addView(aboutLink);
        right.addView(links);

        // footer
        LinearLayout foot = Ui.row(c);
        foot.setPadding(0, Ui.dp(c, 10), 0, 0);
        String ver = "0.1.0";
        try { ver = c.getPackageManager().getPackageInfo(c.getPackageName(), 0).versionName; } catch (Exception e) { /* */ }
        foot.addView(Ui.text(c, Ui.f(c.getString(R.string.set_footer_about), "version", ver), 12, Ui.c(0xFF8A8A93), false), Ui.lp(0, -2, 1));
        foot.addView(Ui.text(c, c.getString(R.string.set_footer_hand), 12, Ui.c(0xFF8A8A93), false));
        root.addView(foot);

        refresh();
    }

    private void setModeHint(TextView t) {
        int id = pr.mode.equals("pen") ? R.string.set_mode_pen_hint : pr.mode.equals("touch") ? R.string.set_mode_touch_hint : R.string.set_mode_auto_hint;
        t.setText(act.getString(id));
    }

    private static int indexOf(String[] a, String v) {
        for (int i = 0; i < a.length; i++) if (a[i].equals(v)) return i;
        return 0;
    }

    private TextView aboutCheck, aboutStatus, aboutDl;

    /** The update check finished or started: refresh About if it's open. */
    void updateChanged() {
        if (aboutCheck == null) return;
        Context c = getContext();
        int st = Update.state;
        aboutCheck.setText(c.getString(st == Update.CHECKING ? R.string.about_update_checking : R.string.about_update_check));
        String t = st == Update.FOUND ? Ui.f(c.getString(R.string.about_update_available), "version", Update.found)
                : st == Update.LATEST ? c.getString(R.string.about_update_latest)
                : st == Update.FAILED ? c.getString(R.string.about_update_failed) : "";
        aboutStatus.setText(t);
        aboutDl.setVisibility(st == Update.FOUND ? VISIBLE : GONE);
    }

    private LinearLayout switchRow(Context c, int label, int hint, Ui.Toggle t) {
        LinearLayout r = Ui.row(c);
        r.setBackground(Ui.box(Ui.CARD, Ui.LINE, 10, c));
        r.setPadding(Ui.dp(c, 14), Ui.dp(c, 6), Ui.dp(c, 6), Ui.dp(c, 6));
        LinearLayout tx = Ui.col(c);
        tx.addView(Ui.text(c, c.getString(label), 14, Ui.TEXT, true));
        TextView h = Ui.text(c, c.getString(hint), 12, Ui.TEXT3, false);
        h.setPadding(0, Ui.dp(c, 2), 0, 0);
        tx.addView(h);
        r.addView(tx, Ui.lp(0, -2, 1));
        r.addView(t);
        return r;
    }

    void refresh() {
        Net n = act.net();
        if (n.state == Net.State.CONNECTED) {
            String net = act.getString(n.viaUsb ? R.string.net_usb : R.string.net_wifi);
            statusLine.setText(Ui.f(act.getString(R.string.set_status_connected), "pc", n.pcName, "net", net));
        } else {
            statusLine.setText(act.getString(R.string.set_status_disconnected));
        }
        buildPaired();
    }

    // ------------------------------------------------------------ language

    private String currentLanguageName() {
        if (pr.language.length() == 0) return act.getString(R.string.set_language_system);
        int r = getResources().getIdentifier("lang_" + pr.language.replace('-', '_'), "string", act.getPackageName());
        return r != 0 ? act.getString(r) : pr.language;
    }

    private void showLanguages() {
        Context c = getContext();
        LinearLayout box = dialogBox(c, R.string.set_language_label);
        String[] tags = new String[LOCALES.length + 1];
        tags[0] = "";
        System.arraycopy(LOCALES, 0, tags, 1, LOCALES.length);
        for (final String tag : tags) {
            String label;
            if (tag.length() == 0) label = c.getString(R.string.set_language_system);
            else {
                int r = getResources().getIdentifier("lang_" + tag.replace('-', '_'), "string", act.getPackageName());
                label = c.getString(r);
            }
            TextView t = Ui.text(c, label, 15, tag.equals(pr.language) ? Ui.ACCENT : Ui.TEXT, tag.equals(pr.language));
            t.setTypeface(android.graphics.Typeface.DEFAULT); // each name in its own script
            t.setMinHeight(Ui.dp(c, 44));
            t.setGravity(Gravity.CENTER_VERTICAL);
            t.setClickable(true);
            t.setOnClickListener(new OnClickListener() {
                public void onClick(View v) {
                    pr.language = tag;
                    pr.save();
                    closeOverlay();
                    act.recreateForLanguage();
                }
            });
            box.addView(t);
        }
        showOverlay(box, 360);
    }

    // ------------------------------------------------------------ paired PCs

    private void buildPaired() {
        if (pairedList == null) return;
        Context c = getContext();
        pairedList.removeAllViews();
        for (Map.Entry<String, String> e : pr.paired.entrySet()) {
            final String name = e.getKey();
            LinearLayout r = Ui.row(c);
            r.setBackground(Ui.box(Ui.CARD, Ui.LINE, 10, c));
            r.setPadding(Ui.dp(c, 14), Ui.dp(c, 4), Ui.dp(c, 4), Ui.dp(c, 4));
            r.addView(Ui.iconView(c, "monitor", Ui.TEXT2, 18));
            TextView n = Ui.text(c, name, 14, Ui.TEXT, false);
            n.setPadding(Ui.dp(c, 10), 0, 0, 0);
            r.addView(n, Ui.lp(0, -2, 1));
            TextView f = Ui.button(c, c.getString(R.string.set_paired_forget), false);
            f.setOnClickListener(new OnClickListener() { public void onClick(View v) { confirmForget(name); } });
            r.addView(f);
            LinearLayout.LayoutParams q = Ui.lp(-1, -2);
            q.bottomMargin = Ui.dp(c, 6);
            pairedList.addView(r, q);
        }
        if (pr.paired.isEmpty()) {
            pairedList.addView(Ui.text(c, "—", 14, Ui.TEXT3, false));
        }
    }

    private void confirmForget(final String name) {
        Context c = getContext();
        LinearLayout box = dialogBox(c, 0);
        box.addView(Ui.text(c, Ui.f(c.getString(R.string.set_paired_forget_confirm), "pc", name), 15, Ui.TEXT, false));
        LinearLayout btns = Ui.row(c);
        btns.setGravity(Gravity.END);
        btns.setPadding(0, Ui.dp(c, 18), 0, 0);
        TextView no = Ui.button(c, c.getString(R.string.set_paired_forget_no), false);
        TextView yes = Ui.button(c, c.getString(R.string.set_paired_forget_yes), true);
        no.setOnClickListener(new OnClickListener() { public void onClick(View v) { closeOverlay(); } });
        yes.setOnClickListener(new OnClickListener() {
            public void onClick(View v) {
                act.net().forgetPc(name);
                closeOverlay();
                buildPaired();
            }
        });
        btns.addView(no, Ui.lp(-2, Ui.dp(c, 44)));
        LinearLayout.LayoutParams q = Ui.lp(-2, Ui.dp(c, 44));
        q.leftMargin = Ui.dp(c, 8);
        btns.addView(yes, q);
        box.addView(btns);
        showOverlay(box, 440);
    }

    // ------------------------------------------------------------ log

    private void showLog() {
        final Context c = getContext();
        LinearLayout box = dialogBox(c, R.string.log_title);
        final TextView body = Ui.text(c, "", 11, Ui.TEXT2, false);
        body.setTypeface(android.graphics.Typeface.MONOSPACE);
        body.setTextIsSelectable(true);
        String t = TLog.asText();
        body.setText(t.length() == 0 ? c.getString(R.string.log_empty) : t);
        ScrollView sv = new ScrollView(c);
        sv.setBackground(Ui.box(Ui.c(0xFF101013), Ui.c(0xFF2C2C33), 8, c));
        int p = Ui.dp(c, 10);
        sv.setPadding(p, p, p, p);
        sv.addView(body);
        box.addView(sv, Ui.lp(-1, Ui.dp(c, 300)));
        LinearLayout btns = Ui.row(c);
        btns.setGravity(Gravity.END);
        btns.setPadding(0, Ui.dp(c, 14), 0, 0);
        final TextView copy = Ui.button(c, c.getString(R.string.log_copy), false);
        TextView clear = Ui.button(c, c.getString(R.string.log_clear), false);
        TextView ok = Ui.button(c, "OK", true);
        copy.setOnClickListener(new OnClickListener() {
            public void onClick(View v) {
                android.content.ClipboardManager cm = (android.content.ClipboardManager) c.getSystemService(Context.CLIPBOARD_SERVICE);
                if (cm != null) cm.setPrimaryClip(android.content.ClipData.newPlainText("log", TLog.asText()));
                copy.setText(c.getString(R.string.log_copied));
            }
        });
        clear.setOnClickListener(new OnClickListener() {
            public void onClick(View v) {
                TLog.clear();
                body.setText(c.getString(R.string.log_empty));
            }
        });
        ok.setOnClickListener(new OnClickListener() { public void onClick(View v) { closeOverlay(); } });
        btns.addView(copy, Ui.lp(-2, Ui.dp(c, 44)));
        LinearLayout.LayoutParams q = Ui.lp(-2, Ui.dp(c, 44));
        q.leftMargin = Ui.dp(c, 8);
        btns.addView(clear, q);
        LinearLayout.LayoutParams q2 = Ui.lp(-2, Ui.dp(c, 44));
        q2.leftMargin = Ui.dp(c, 8);
        btns.addView(ok, q2);
        box.addView(btns);
        showOverlay(box, 640);
        sv.post(new Runnable() { public void run() { ((ScrollView) body.getParent()).fullScroll(View.FOCUS_DOWN); } });
    }

    // ------------------------------------------------------------ about

    private void showAbout() {
        Context c = getContext();
        LinearLayout box = dialogBox(c, 0);
        LinearLayout cols = Ui.row(c);
        cols.setGravity(Gravity.TOP);

        // left: icon, name, tagline, version, the About text
        LinearLayout left = Ui.col(c);
        LinearLayout head = Ui.row(c);
        head.addView(Ui.appTile(c, 64));
        LinearLayout ht = Ui.col(c);
        ht.setPadding(Ui.dp(c, 16), 0, 0, 0);
        ht.addView(Ui.text(c, c.getString(R.string.app_name), 24, Ui.TEXT, true));
        ht.addView(Ui.text(c, c.getString(R.string.about_tagline), 15, Ui.TEXT2, false));
        String ver = "1.0.0";
        try { ver = c.getPackageManager().getPackageInfo(c.getPackageName(), 0).versionName; } catch (Exception e) { /* */ }
        ht.addView(Ui.text(c, Ui.f(c.getString(R.string.about_version), "version", ver) + " · made by Sam", 13, Ui.c(0xFF8A8A93), false));
        head.addView(ht);
        left.addView(head);
        TextView page = Ui.text(c, "bigdamnhero6.itch.io/slate-tablet", 14, Ui.ACCENT, true);
        page.setMinHeight(Ui.dp(c, 44));
        page.setGravity(Gravity.CENTER_VERTICAL);
        page.setClickable(true);
        page.setOnClickListener(new OnClickListener() {
            public void onClick(View v) {
                try {
                    getContext().startActivity(new android.content.Intent(android.content.Intent.ACTION_VIEW, android.net.Uri.parse("https://bigdamnhero6.itch.io/slate-tablet")));
                } catch (Exception e) { /* no browser */ }
            }
        });
        left.addView(page);
        TextView desc = Ui.text(c, c.getString(R.string.about_description), 15, Ui.c(0xFFD4D4DB), false);
        desc.setLineSpacing(0, 1.3f);
        desc.setJustificationMode(android.text.Layout.JUSTIFICATION_MODE_INTER_WORD);
        desc.setPadding(0, Ui.dp(c, 8), 0, 0);
        left.addView(desc);
        cols.addView(left, Ui.lp(0, -2, 1));

        // right: licence, update check, credits
        LinearLayout right = Ui.col(c);
        right.setPadding(Ui.dp(c, 40), 0, 0, 0);
        right.addView(Ui.text(c, c.getString(R.string.about_license), 14, Ui.TEXT2, false));
        if (!BuildFlags.FDROID) {
            // update check (left out of the F-Droid build, where F-Droid handles updates)
            LinearLayout up = Ui.row(c);
            up.setPadding(0, Ui.dp(c, 14), 0, 0);
            aboutCheck = Ui.button(c, c.getString(R.string.about_update_check), false);
            aboutCheck.setOnClickListener(new OnClickListener() {
                public void onClick(View v) {
                    act.checkUpdates();
                    updateChanged();
                }
            });
            up.addView(aboutCheck, Ui.lp(-2, Ui.dp(c, 44)));
            aboutStatus = Ui.text(c, "", 13, Ui.TEXT2, false);
            aboutStatus.setPadding(Ui.dp(c, 12), 0, Ui.dp(c, 12), 0);
            up.addView(aboutStatus, Ui.lp(0, -2, 1));
            aboutDl = Ui.button(c, c.getString(R.string.about_update_download), true);
            aboutDl.setOnClickListener(new OnClickListener() { public void onClick(View v) { ConnectView.openItch(getContext()); } });
            up.addView(aboutDl, Ui.lp(-2, Ui.dp(c, 44)));
            right.addView(up);
            right.addView(Ui.space(c, 12));
            final Ui.Toggle ut = new Ui.Toggle(c, Core.prefs.updateCheck);
            ut.setContentDescription(c.getString(R.string.about_update_startup));
            ut.setOnClickListener(new OnClickListener() {
                public void onClick(View v) {
                    Core.prefs.updateCheck = !Core.prefs.updateCheck;
                    Core.prefs.save();
                    ut.set(Core.prefs.updateCheck);
                }
            });
            right.addView(switchRow(c, R.string.about_update_startup, R.string.about_update_where, ut));
            updateChanged();
        }
        // Support Slate (opens the itch.io page)
        LinearLayout sup = Ui.row(c);
        sup.setPadding(0, Ui.dp(c, 14), 0, 0);
        TextView sb = Ui.button(c, c.getString(R.string.about_support), false);
        sb.setOnClickListener(new OnClickListener() { public void onClick(View v) { ConnectView.openItch(getContext()); } });
        sup.addView(sb, Ui.lp(-2, Ui.dp(c, 44)));
        TextView sn = Ui.text(c, c.getString(R.string.about_support_note), 13, Ui.TEXT2, false);
        sn.setPadding(Ui.dp(c, 12), 0, 0, 0);
        sup.addView(sn, Ui.lp(0, -2, 1));
        right.addView(sup);
        View div = new View(c);
        div.setBackgroundColor(Ui.LINE);
        LinearLayout.LayoutParams dl = Ui.lp(-1, Ui.dp(c, 1));
        dl.topMargin = Ui.dp(c, 20);
        dl.bottomMargin = Ui.dp(c, 16);
        right.addView(div, dl);
        TextView cr = Ui.label(c, R.string.about_credits);
        cr.setPadding(0, 0, 0, Ui.dp(c, 8));
        right.addView(cr);
        int[] lines = {R.string.about_credit_fonts, R.string.about_credit_icons};
        for (int id : lines) {
            TextView t = Ui.text(c, c.getString(id), 14, Ui.TEXT2, false);
            t.setPadding(0, 0, 0, Ui.dp(c, 6));
            right.addView(t);
        }
        cols.addView(right, Ui.lp(0, -2, 1));
        box.addView(cols);

        TextView ok = Ui.button(c, "OK", true);
        ok.setOnClickListener(new OnClickListener() { public void onClick(View v) { closeOverlay(); } });
        LinearLayout.LayoutParams q = Ui.lp(-2, Ui.dp(c, 44));
        q.topMargin = Ui.dp(c, 20);
        q.gravity = Gravity.END;
        box.addView(ok, q);
        showOverlay(box, 880);
    }

    // ------------------------------------------------------------ overlay helpers

    private LinearLayout dialogBox(Context c, int titleId) {
        LinearLayout box = Ui.col(c);
        box.setBackground(Ui.box(Ui.c(0xFF17171C), Ui.c(0xFF2C2C33), 16, c));
        int p = Ui.dp(c, 24);
        box.setPadding(p, p, p, p);
        if (titleId != 0) {
            TextView t = Ui.text(c, c.getString(titleId), 18, Ui.TEXT, true);
            t.setPadding(0, 0, 0, Ui.dp(c, 14));
            box.addView(t);
        }
        return box;
    }

    private void showOverlay(View box, int widthDp) {
        closeOverlay();
        Context c = getContext();
        overlay = new FrameLayout(c);
        overlay.setBackgroundColor(Ui.overlay());
        overlay.setClickable(true);
        ScrollView sv = new ScrollView(c);
        sv.addView(box);
        overlay.addView(sv, new LayoutParams(Ui.dp(c, widthDp), -2, Gravity.CENTER));
        addView(overlay, new LayoutParams(-1, -1));
    }

    boolean closeOverlay() {
        if (overlay == null) return false;
        removeView(overlay);
        overlay = null;
        return true;
    }
}
