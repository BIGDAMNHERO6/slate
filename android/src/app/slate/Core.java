package app.slate;

import android.content.Context;

/** Process-wide state shared by the activity and the background service. */
final class Core {
    static Prefs prefs;
    static Net net;
    static boolean reopenSettings;  // after switching light/dark, come back to Settings

    private Core() {}

    static synchronized void init(Context c) {
        String ver = "?";
        try { ver = c.getPackageManager().getPackageInfo(c.getPackageName(), 0).versionName; } catch (Exception e) { /* */ }
        TLog.init(c.getApplicationContext(), ver);
        if (prefs == null) prefs = new Prefs(c.getApplicationContext());
        if (net == null) net = new Net(c.getApplicationContext(), prefs);
    }
}
