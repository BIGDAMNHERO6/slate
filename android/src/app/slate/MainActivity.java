package app.slate;

import android.app.Activity;
import android.content.BroadcastReceiver;
import android.content.Context;
import android.content.Intent;
import android.content.IntentFilter;
import android.content.pm.ActivityInfo;
import android.content.pm.PackageManager;
import android.net.Uri;
import android.os.BatteryManager;
import android.os.Build;
import android.os.Bundle;
import android.os.Handler;
import android.os.PowerManager;
import android.provider.Settings;
import android.view.Gravity;
import android.view.View;
import android.view.Window;
import android.view.WindowManager;
import android.widget.FrameLayout;
import android.widget.LinearLayout;
import android.widget.TextView;

/** Hosts the drawing surface, connect screen and settings. The connection itself lives in TabletService. */
public final class MainActivity extends Activity implements Net.Listener, PadView.Host {
    private FrameLayout root;
    private PadView pad;
    private ConnectView connect;
    private SettingsView settings;
    private View bgPrompt;
    private final Handler handler = new Handler();
    int battery = -1;
    boolean charging;
    private boolean dimmed;

    private final BroadcastReceiver batteryRx = new BroadcastReceiver() {
        @Override
        public void onReceive(Context c, Intent i) { readBattery(i); }
    };

    private final Runnable ticker = new Runnable() {
        public void run() {
            if (connect != null && connect.getVisibility() == View.VISIBLE) connect.refresh();
            handler.postDelayed(this, 1000);
        }
    };

    @Override
    protected void attachBaseContext(Context base) {
        Core.init(base);
        super.attachBaseContext(Ui.wrapLocale(base, Core.prefs.language));
    }

    @Override
    protected void onCreate(Bundle b) {
        super.onCreate(b);
        Ui.loadFonts(this);
        Ui.setLight(Ui.wantsLight(this, Core.prefs.appearance));
        applyRotation();
        Window w = getWindow();
        w.addFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON);
        w.setBackgroundDrawableResource(android.R.color.black);
        Core.net.addListener(this);
        try {
            startForegroundService(new Intent(this, TabletService.class));
        } catch (Exception e) {
            TLog.add("Could not start the background service: " + e.getMessage());
        }
        if (Build.VERSION.SDK_INT >= 33 && checkSelfPermission("android.permission.POST_NOTIFICATIONS") != PackageManager.PERMISSION_GRANTED) {
            requestPermissions(new String[] {"android.permission.POST_NOTIFICATIONS"}, 1);
        }

        root = new FrameLayout(this);
        pad = new PadView(this, this);
        root.addView(pad, new FrameLayout.LayoutParams(-1, -1));
        connect = new ConnectView(this);
        root.addView(connect, new FrameLayout.LayoutParams(-1, -1));
        setContentView(root);
        applyBrightness();
        immersive();
        updateScreens();
        if (Core.reopenSettings) {
            Core.reopenSettings = false;
            openSettings();
        }
        if (!BuildFlags.FDROID && Core.prefs.updateCheck && Update.state == Update.IDLE) checkUpdates();
    }

    /** Looks for a newer version (itch.io and GitHub); shows it on the connect screen and in About. */
    void checkUpdates() {
        String ver = "0";
        try { ver = getPackageManager().getPackageInfo(getPackageName(), 0).versionName; } catch (Exception e) { /* */ }
        Update.check(ver, new Runnable() {
            public void run() {
                if (isDestroyed()) return;
                if (connect != null) connect.showUpdate();
                if (settings != null) settings.updateChanged();
            }
        });
    }

    /** Android's dark theme was switched: follow it if Appearance is "System". */
    @Override
    public void onConfigurationChanged(android.content.res.Configuration cfg) {
        super.onConfigurationChanged(cfg);
        if (Ui.wantsLight(this, Core.prefs.appearance) != Ui.light) {
            Core.reopenSettings = settings != null;
            recreate();
        }
    }

    /** Appearance changed in Settings. */
    void applyAppearance() {
        if (Ui.wantsLight(this, Core.prefs.appearance) == Ui.light) return;
        Core.reopenSettings = true;
        recreate();
    }

    @Override
    protected void onDestroy() {
        Core.net.removeListener(this);
        super.onDestroy();
    }

    @Override
    protected void onResume() {
        super.onResume();
        Intent sticky = registerReceiver(batteryRx, new IntentFilter(Intent.ACTION_BATTERY_CHANGED));
        if (sticky != null) readBattery(sticky);
        handler.post(ticker);
        immersive();
        Core.net.setForeground(true);
        Core.net.allowAutoConnect();
        updateScreens();
    }

    @Override
    protected void onPause() {
        super.onPause();
        try { unregisterReceiver(batteryRx); } catch (Exception e) { /* */ }
        handler.removeCallbacks(ticker);
        pad.releaseAll();
        Core.net.setForeground(false);
    }

    @Override
    public void onWindowFocusChanged(boolean hasFocus) {
        super.onWindowFocusChanged(hasFocus);
        if (hasFocus) immersive();
    }

    @SuppressWarnings("deprecation")
    private void immersive() {
        getWindow().getDecorView().setSystemUiVisibility(View.SYSTEM_UI_FLAG_IMMERSIVE_STICKY
                | View.SYSTEM_UI_FLAG_FULLSCREEN | View.SYSTEM_UI_FLAG_HIDE_NAVIGATION
                | View.SYSTEM_UI_FLAG_LAYOUT_FULLSCREEN | View.SYSTEM_UI_FLAG_LAYOUT_HIDE_NAVIGATION
                | View.SYSTEM_UI_FLAG_LAYOUT_STABLE);
        if (Build.VERSION.SDK_INT >= 28) {
            WindowManager.LayoutParams lp = getWindow().getAttributes();
            lp.layoutInDisplayCutoutMode = WindowManager.LayoutParams.LAYOUT_IN_DISPLAY_CUTOUT_MODE_SHORT_EDGES;
            getWindow().setAttributes(lp);
        }
    }

    /** One fixed landscape direction; never follows the sensor. */
    void applyRotation() {
        setRequestedOrientation(Core.prefs.rotate180 ? ActivityInfo.SCREEN_ORIENTATION_REVERSE_LANDSCAPE
                : ActivityInfo.SCREEN_ORIENTATION_LANDSCAPE);
    }

    /** Fixed brightness while the app is open; overrides auto-brightness for this window only. */
    void applyBrightness() {
        WindowManager.LayoutParams lp = getWindow().getAttributes();
        lp.screenBrightness = dimmed ? 0.01f : Math.max(0.02f, Core.prefs.brightness / 100f);
        getWindow().setAttributes(lp);
    }

    @Override
    public void setDimmed(boolean dim) {
        dimmed = dim;
        applyBrightness();
    }

    private void readBattery(Intent i) {
        int level = i.getIntExtra(BatteryManager.EXTRA_LEVEL, -1);
        int scale = i.getIntExtra(BatteryManager.EXTRA_SCALE, 100);
        int status = i.getIntExtra(BatteryManager.EXTRA_STATUS, -1);
        int plugged = i.getIntExtra(BatteryManager.EXTRA_PLUGGED, 0);
        if (level >= 0 && scale > 0) battery = Math.round(level * 100f / scale);
        charging = status == BatteryManager.BATTERY_STATUS_CHARGING || status == BatteryManager.BATTERY_STATUS_FULL;
        Core.net.usbPlugged = plugged == BatteryManager.BATTERY_PLUGGED_USB;
        Core.net.setBattery(battery, charging);
        pad.invalidate();
        if (connect != null) connect.refresh();
    }

    // ------------------------------------------------------------ screens

    private void updateScreens() {
        Net.State s = Core.net.state;
        boolean onPad = s == Net.State.CONNECTED || s == Net.State.RECONNECTING;
        connect.setVisibility(onPad ? View.GONE : View.VISIBLE);
        Core.net.discovering = !onPad;
        if (!onPad) {
            pad.releaseAll();
            connect.refresh();
        }
        if (s != Net.State.PAIRING) connect.hidePairing();
        if (settings != null) settings.refresh();
        pad.invalidate();
        if (s == Net.State.CONNECTED) maybeAskBackground();
    }

    /** Once: explain why the app should be allowed to run in the background, and offer the setting. */
    private void maybeAskBackground() {
        if (Core.prefs.bgPromptShown || bgPrompt != null) return;
        PowerManager pm = (PowerManager) getSystemService(POWER_SERVICE);
        if (pm != null && pm.isIgnoringBatteryOptimizations(getPackageName())) return;
        Core.prefs.bgPromptShown = true;
        Core.prefs.save();
        FrameLayout ov = new FrameLayout(this);
        ov.setBackgroundColor(Ui.overlay());
        ov.setClickable(true);
        LinearLayout box = Ui.col(this);
        box.setBackground(Ui.box(Ui.c(0xFF17171C), Ui.c(0xFF2C2C33), 16, this));
        int p = Ui.dp(this, 24);
        box.setPadding(p, p, p, p);
        box.addView(Ui.text(this, getString(R.string.bg_title), 18, Ui.TEXT, true));
        TextView body = Ui.text(this, getString(R.string.bg_body), 14, Ui.TEXT2, false);
        body.setPadding(0, Ui.dp(this, 10), 0, Ui.dp(this, 18));
        box.addView(body);
        LinearLayout btns = Ui.row(this);
        btns.setGravity(Gravity.END);
        TextView later = Ui.button(this, getString(R.string.bg_later), false);
        TextView open = Ui.button(this, getString(R.string.bg_open), true);
        later.setOnClickListener(new View.OnClickListener() { public void onClick(View v) { closeBgPrompt(); } });
        open.setOnClickListener(new View.OnClickListener() {
            public void onClick(View v) {
                closeBgPrompt();
                try {
                    startActivity(new Intent(Settings.ACTION_APPLICATION_DETAILS_SETTINGS, Uri.parse("package:" + getPackageName())));
                } catch (Exception e) { /* */ }
            }
        });
        btns.addView(later, Ui.lp(-2, Ui.dp(this, 44)));
        LinearLayout.LayoutParams q = Ui.lp(-2, Ui.dp(this, 44));
        q.leftMargin = Ui.dp(this, 8);
        btns.addView(open, q);
        box.addView(btns);
        ov.addView(box, new FrameLayout.LayoutParams(Ui.dp(this, 460), -2, Gravity.CENTER));
        bgPrompt = ov;
        root.addView(ov, new FrameLayout.LayoutParams(-1, -1));
    }

    private void closeBgPrompt() {
        if (bgPrompt != null) root.removeView(bgPrompt);
        bgPrompt = null;
    }

    @Override
    public void openSettings() {
        if (settings != null) return;
        pad.releaseAll();
        settings = new SettingsView(this);
        root.addView(settings, new FrameLayout.LayoutParams(-1, -1));
    }

    void closeSettings() {
        if (settings == null) return;
        root.removeView(settings);
        settings = null;
        pad.invalidate();
        immersive();
    }

    void recreateForLanguage() { recreate(); }

    @Override
    @SuppressWarnings("deprecation")
    public void onBackPressed() {
        if (bgPrompt != null) { closeBgPrompt(); return; }
        if (settings != null) {
            if (!settings.closeOverlay()) closeSettings();
            return;
        }
        moveTaskToBack(true);   // keep running; the connection stays up
    }

    // ------------------------------------------------------------ Net.Listener

    @Override
    public void onNetChanged() { updateScreens(); }

    @Override
    public void onPairing(String pc, String code) { connect.showPairing(pc, code); }

    @Override
    public void onPairResult(boolean ok) {
        connect.hidePairing();
        if (!ok) connect.showError(getString(R.string.pair_err_declined));
        updateScreens();
    }

    @Override
    public void onError(int stringId, String pc) {
        String msg = getString(stringId);
        if (pc != null) msg = Ui.f(msg, "pc", pc);
        connect.hidePairing();
        connect.showError(msg);
        updateScreens();
    }

    @Override
    public void onConnectionLost() {
        pad.releaseAll();
        pad.showToast(getString(R.string.conn_lost));
    }

    @Override
    public void onButtons() { pad.invalidate(); }

    // ------------------------------------------------------------ PadView.Host

    @Override
    public Net net() { return Core.net; }

    @Override
    public Prefs prefs() { return Core.prefs; }
}
