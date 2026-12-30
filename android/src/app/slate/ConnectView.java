package app.slate;

import android.content.Context;
import android.graphics.drawable.GradientDrawable;
import android.os.SystemClock;
import android.view.Gravity;
import android.view.View;
import android.view.ViewGroup;
import android.widget.FrameLayout;
import android.widget.ImageView;
import android.widget.LinearLayout;
import android.widget.ScrollView;
import android.widget.TextView;

import java.util.List;

/** Shown while not connected: USB status, PCs on Wi-Fi, first-time USB guide, pairing dialog. */
final class ConnectView extends FrameLayout {
    private final MainActivity act;
    private final LinearLayout usbCard, pcList;
    private final TextView errorText;
    private final LinearLayout updateRow;
    private final TextView updateText;
    private FrameLayout pairOverlay;
    private String errorMsg;

    ConnectView(final MainActivity a) {
        super(a);
        act = a;
        Context c = a;
        setBackgroundColor(Ui.BG);
        setClickable(true);

        ScrollView scroll = new ScrollView(c);
        scroll.setFillViewport(true);
        LinearLayout grid = Ui.row(c);
        grid.setGravity(Gravity.TOP);
        int pad = Ui.dp(c, 36);
        grid.setPadding(pad, Ui.dp(c, 32), pad, Ui.dp(c, 28));
        scroll.addView(grid, new ViewGroup.LayoutParams(-1, -2));
        addView(scroll, new LayoutParams(-1, -1));

        // ---- left column
        LinearLayout left = Ui.col(c);
        grid.addView(left, Ui.lp(0, -2, 1));
        left.addView(Ui.text(c, c.getString(R.string.conn_title), 26, Ui.TEXT, true));
        TextView sub = Ui.text(c, c.getString(R.string.conn_subtitle), 14, Ui.TEXT2, false);
        sub.setPadding(0, Ui.dp(c, 6), 0, Ui.dp(c, 18));
        left.addView(sub);

        left.addView(Ui.label(c, R.string.conn_usb_section));
        left.addView(Ui.space(c, 10));
        usbCard = card(c);
        left.addView(usbCard);

        left.addView(Ui.space(c, 22));
        left.addView(Ui.label(c, R.string.conn_wifi_section));
        left.addView(Ui.space(c, 10));
        errorText = Ui.text(c, "", 13, Ui.RED, false);
        errorText.setVisibility(GONE);
        errorText.setPadding(0, 0, 0, Ui.dp(c, 8));
        left.addView(errorText);
        pcList = Ui.col(c);
        left.addView(pcList);
        TextView manual = Ui.text(c, c.getString(R.string.conn_manual_link), 14, Ui.ACCENT, true);
        manual.setMinHeight(Ui.dp(c, 44));
        manual.setGravity(Gravity.CENTER_VERTICAL);
        manual.setClickable(true);
        manual.setOnClickListener(new OnClickListener() { public void onClick(View v) { showManual(); } });
        left.addView(manual);
        TextView help = Ui.text(c, c.getString(R.string.conn_wifi_help), 12, Ui.TEXT3, false);
        left.addView(help);
        TextView hotspot = Ui.text(c, c.getString(R.string.conn_wifi_hotspot), 12, Ui.TEXT3, false);
        hotspot.setPadding(0, Ui.dp(c, 6), 0, 0);
        left.addView(hotspot);

        // a newer version was found: shown only then
        updateRow = Ui.row(c);
        updateRow.setBackground(Ui.box(Ui.c(0xFF1B2A3D), Ui.c(0xFF2A4A70), 10, c));
        updateRow.setPadding(Ui.dp(c, 14), Ui.dp(c, 6), Ui.dp(c, 6), Ui.dp(c, 6));
        updateRow.addView(Ui.iconView(c, "download", Ui.ACCENT, 20));
        updateText = Ui.text(c, "", 14, Ui.TEXT, true);
        updateText.setPadding(Ui.dp(c, 12), 0, Ui.dp(c, 12), 0);
        updateRow.addView(updateText, Ui.lp(0, -2, 1));
        TextView dl = Ui.button(c, c.getString(R.string.about_update_download), true);
        dl.setOnClickListener(new OnClickListener() { public void onClick(View v) { openItch(getContext()); } });
        updateRow.addView(dl, Ui.lp(-2, Ui.dp(c, 40)));
        updateRow.setVisibility(GONE);
        LinearLayout.LayoutParams ul = Ui.lp(-1, -2);
        ul.topMargin = Ui.dp(c, 20);
        left.addView(updateRow, ul);
        showUpdate();

        // ---- right column: first-time USB guide
        View gap = new View(c);
        grid.addView(gap, Ui.lp(Ui.dp(c, 36), 1));
        LinearLayout guide = Ui.col(c);
        guide.setBackground(Ui.box(Ui.PANEL, Ui.LINE, 14, c));
        int gp = Ui.dp(c, 24);
        guide.setPadding(gp, gp, gp, gp);
        grid.addView(guide, Ui.lp(0, -2, 1));
        guide.addView(Ui.text(c, c.getString(R.string.conn_guide_title), 17, Ui.TEXT, true));
        TextView gs = Ui.text(c, c.getString(R.string.conn_guide_subtitle), 13, Ui.TEXT2, false);
        gs.setPadding(0, Ui.dp(c, 6), 0, Ui.dp(c, 12));
        guide.addView(gs);
        int[] steps = {R.string.conn_guide_step1, R.string.conn_guide_step2, R.string.conn_guide_step3, R.string.conn_guide_step4};
        for (int i = 0; i < steps.length; i++) {
            LinearLayout r = Ui.row(c);
            r.setGravity(Gravity.TOP);
            TextView num = Ui.text(c, (i + 1) + ".", 14, Ui.TEXT3, true);
            r.addView(num, Ui.lp(Ui.dp(c, 22), -2));
            TextView st = Ui.text(c, c.getString(steps[i]), 14, Ui.c(0xFFD4D4DB), false);
            st.setLineSpacing(0, 1.2f);
            r.addView(st, Ui.lp(0, -2, 1));
            r.setPadding(0, 0, 0, Ui.dp(c, 10));
            guide.addView(r);
        }
        TextView other = Ui.text(c, c.getString(R.string.conn_guide_otherbrands), 12, Ui.TEXT3, false);
        other.setPadding(0, Ui.dp(c, 4), 0, Ui.dp(c, 10));
        guide.addView(other);
        TextView safety = Ui.text(c, c.getString(R.string.conn_guide_safety), 12, Ui.TEXT3, false);
        guide.addView(safety);

        // settings (top-right)
        ImageView gear = new ImageView(c);
        gear.setImageDrawable(Ui.icon(c, "settings", Ui.c(0xFF8A8A93)));
        int gpad = Ui.dp(c, 12);
        gear.setPadding(gpad, gpad, gpad, gpad);
        gear.setContentDescription(c.getString(R.string.surf_btn_settings_a11y));
        gear.setClickable(true);
        gear.setOnClickListener(new OnClickListener() { public void onClick(View v) { act.openSettings(); } });
        LayoutParams gl = new LayoutParams(Ui.dp(c, 48), Ui.dp(c, 48), Gravity.TOP | Gravity.END);
        gl.topMargin = Ui.dp(c, 8);
        gl.rightMargin = Ui.dp(c, 8);
        addView(gear, gl);

        refresh();
    }

    static void openItch(Context c) {
        try {
            c.startActivity(new android.content.Intent(android.content.Intent.ACTION_VIEW, android.net.Uri.parse(Update.ITCH)));
        } catch (Exception e) { /* no browser */ }
    }

    void showUpdate() {
        String v = Update.found;
        if (v.isEmpty()) { updateRow.setVisibility(GONE); return; }
        updateText.setText(Ui.f(getContext().getString(R.string.update_notify_title), "version", v));
        updateRow.setVisibility(VISIBLE);
    }

    private static LinearLayout card(Context c) {
        LinearLayout l = Ui.row(c);
        l.setBackground(Ui.box(Ui.CARD, Ui.CARD_BORDER, 12, c));
        l.setPadding(Ui.dp(c, 16), Ui.dp(c, 12), Ui.dp(c, 12), Ui.dp(c, 12));
        l.setMinimumHeight(Ui.dp(c, 68));
        return l;
    }

    void showError(String msg) {
        errorMsg = msg;
        refresh();
    }

    void refresh() {
        Context c = getContext();
        Net net = act.net();

        // USB card
        usbCard.removeAllViews();
        int title, body;
        boolean badge = false;
        if (!net.usbPlugged) { title = R.string.conn_usb_none_title; body = R.string.conn_usb_none_body; badge = true; }
        else if (!net.adbEnabled) { title = R.string.conn_usb_debugoff_title; body = R.string.conn_usb_debugoff_body; }
        else { title = R.string.conn_usb_waitingpc_title; body = R.string.conn_usb_waitingpc_body; }
        usbCard.addView(Ui.iconView(c, "usb", Ui.c(0xFFC9C9D1), 22));
        LinearLayout tx = Ui.col(c);
        tx.setPadding(Ui.dp(c, 14), 0, Ui.dp(c, 10), 0);
        tx.addView(Ui.text(c, c.getString(title), 15, Ui.TEXT, true));
        TextView b = Ui.text(c, c.getString(body), 13, Ui.TEXT2, false);
        b.setPadding(0, Ui.dp(c, 2), 0, 0);
        tx.addView(b);
        usbCard.addView(tx, Ui.lp(0, -2, 1));
        if (badge) {
            TextView bd = Ui.text(c, c.getString(R.string.conn_usb_none_badge), 12, Ui.AMBER, true);
            bd.setBackground(Ui.box(Ui.c(0xFF2A2113), 0, 999, c));
            bd.setPadding(Ui.dp(c, 10), Ui.dp(c, 5), Ui.dp(c, 10), Ui.dp(c, 5));
            usbCard.addView(bd);
        }

        // error line
        if (errorMsg != null) {
            errorText.setText(errorMsg);
            errorText.setVisibility(VISIBLE);
        } else {
            errorText.setVisibility(GONE);
        }

        // Wi-Fi list
        pcList.removeAllViews();
        List<Net.Pc> list = net.pcList();
        if (!net.wifiOn) {
            pcList.addView(Ui.text(c, c.getString(R.string.conn_wifi_off), 14, Ui.TEXT2, false));
        } else if (list.isEmpty()) {
            boolean searching = SystemClock.uptimeMillis() - net.discoveryStarted < 6000;
            pcList.addView(Ui.text(c, c.getString(searching ? R.string.conn_wifi_searching : R.string.conn_wifi_none), 14, Ui.TEXT2, false));
        } else {
            boolean first = true;
            for (final Net.Pc pc : list) {
                LinearLayout r = card(c);
                r.addView(Ui.iconView(c, "monitor", Ui.c(0xFFC9C9D1), 22));
                LinearLayout t = Ui.col(c);
                t.setPadding(Ui.dp(c, 14), 0, Ui.dp(c, 10), 0);
                t.addView(Ui.text(c, pc.name, 15, Ui.TEXT, true));
                int osStr = "linux".equals(pc.os) ? R.string.conn_wifi_pc_linux : "mac".equals(pc.os) ? R.string.conn_wifi_pc_mac : R.string.conn_wifi_pc_windows;
                t.addView(Ui.text(c, Ui.f(c.getString(osStr), "ip", pc.ip), 13, Ui.TEXT2, false));
                r.addView(t, Ui.lp(0, -2, 1));
                if (net.isPaired(pc.name)) {
                    TextView pb = Ui.text(c, c.getString(R.string.conn_wifi_pc_paired), 12, Ui.TEXT2, true);
                    pb.setPadding(0, 0, Ui.dp(c, 12), 0);
                    r.addView(pb);
                }
                TextView btn = Ui.button(c, c.getString(R.string.conn_wifi_btn_connect), first);
                btn.setOnClickListener(new OnClickListener() {
                    public void onClick(View v) {
                        errorMsg = null;
                        act.net().connectWifi(pc);
                        refresh();
                    }
                });
                r.addView(btn);
                LinearLayout.LayoutParams q = Ui.lp(-1, -2);
                q.bottomMargin = Ui.dp(c, 8);
                pcList.addView(r, q);
                first = false;
            }
        }
    }

    // ------------------------------------------------------------ pairing dialog

    void showPairing(String pc, String code) {
        hidePairing();
        Context c = getContext();
        pairOverlay = new FrameLayout(c);
        pairOverlay.setBackgroundColor(Ui.overlay());
        pairOverlay.setClickable(true);
        LinearLayout box = Ui.col(c);
        box.setGravity(Gravity.CENTER_HORIZONTAL);
        box.setBackground(Ui.box(Ui.c(0xFF17171C), Ui.c(0xFF2C2C33), 16, c));
        int p = Ui.dp(c, 28);
        box.setPadding(p, p, p, p);
        TextView t = Ui.text(c, Ui.f(c.getString(R.string.pair_title), "pc", pc), 13, Ui.TEXT2, false);
        t.setGravity(Gravity.CENTER);
        box.addView(t);
        String shown = code.length() == 6 ? code.substring(0, 3) + " " + code.substring(3) : code;
        TextView cd = Ui.text(c, Ui.f(c.getString(R.string.pair_code), "code", shown), 40, Ui.c(0xFFFFFFFE), true);
        cd.setLetterSpacing(0.14f);
        cd.setPadding(0, Ui.dp(c, 12), 0, Ui.dp(c, 12));
        box.addView(cd);
        TextView body = Ui.text(c, c.getString(R.string.pair_body), 14, Ui.c(0xFFC9C9D1), false);
        body.setGravity(Gravity.CENTER);
        body.setPadding(0, 0, 0, Ui.dp(c, 16));
        box.addView(body);
        TextView cancel = Ui.button(c, c.getString(R.string.pair_btn_cancel), false);
        cancel.setOnClickListener(new OnClickListener() {
            public void onClick(View v) {
                act.net().cancelPairing();
                hidePairing();
            }
        });
        box.addView(cancel);
        pairOverlay.addView(box, new LayoutParams(Ui.dp(c, 420), -2, Gravity.CENTER));
        addView(pairOverlay, new LayoutParams(-1, -1));
    }

    // ------------------------------------------------------------ manual address

    private void showManual() {
        hidePairing();
        final Context c = getContext();
        pairOverlay = new FrameLayout(c);
        pairOverlay.setBackgroundColor(Ui.overlay());
        pairOverlay.setClickable(true);
        LinearLayout box = Ui.col(c);
        box.setBackground(Ui.box(Ui.c(0xFF17171C), Ui.c(0xFF2C2C33), 16, c));
        int p = Ui.dp(c, 24);
        box.setPadding(p, p, p, p);
        box.addView(Ui.text(c, c.getString(R.string.conn_manual_title), 18, Ui.TEXT, true));
        TextView lab = Ui.text(c, c.getString(R.string.conn_manual_label), 13, Ui.TEXT2, true);
        lab.setPadding(0, Ui.dp(c, 14), 0, Ui.dp(c, 6));
        box.addView(lab);
        final android.widget.EditText field = new android.widget.EditText(c);
        field.setHint(c.getString(R.string.conn_manual_hint));
        field.setHintTextColor(Ui.c(0xFF6E6E78));
        field.setTextColor(Ui.TEXT);
        field.setSingleLine(true);
        field.setInputType(android.text.InputType.TYPE_CLASS_TEXT | android.text.InputType.TYPE_TEXT_VARIATION_URI);
        field.setBackground(Ui.box(Ui.c(0xFF1A1A1F), Ui.c(0xFF34343C), 8, c));
        field.setPadding(Ui.dp(c, 12), 0, Ui.dp(c, 12), 0);
        String last = act.prefs().ipNames.isEmpty() ? "" : act.prefs().ipNames.keySet().iterator().next();
        field.setText(last);
        box.addView(field, Ui.lp(-1, Ui.dp(c, 46)));
        TextView help = Ui.text(c, c.getString(R.string.conn_manual_help), 12, Ui.TEXT3, false);
        help.setPadding(0, Ui.dp(c, 6), 0, Ui.dp(c, 16));
        box.addView(help);
        LinearLayout btns = Ui.row(c);
        btns.setGravity(Gravity.END);
        TextView cancel = Ui.button(c, c.getString(R.string.conn_manual_cancel), false);
        TextView go = Ui.button(c, c.getString(R.string.conn_manual_connect), true);
        cancel.setOnClickListener(new OnClickListener() { public void onClick(View v) { hidePairing(); } });
        go.setOnClickListener(new OnClickListener() {
            public void onClick(View v) {
                String ip = field.getText().toString().trim();
                if (ip.length() == 0) return;
                hidePairing();
                errorMsg = null;
                act.net().connectAddress(ip);
                refresh();
            }
        });
        btns.addView(cancel, Ui.lp(-2, Ui.dp(c, 44)));
        LinearLayout.LayoutParams q = Ui.lp(-2, Ui.dp(c, 44));
        q.leftMargin = Ui.dp(c, 8);
        btns.addView(go, q);
        box.addView(btns);
        pairOverlay.addView(box, new LayoutParams(Ui.dp(c, 420), -2, Gravity.CENTER));
        addView(pairOverlay, new LayoutParams(-1, -1));
    }

    void hidePairing() {
        if (pairOverlay != null) {
            removeView(pairOverlay);
            pairOverlay = null;
        }
    }

    @SuppressWarnings("unused")
    private static GradientDrawable unused() { return null; }
}
