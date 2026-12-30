package app.slate;

import android.os.Handler;
import android.os.Looper;

import java.io.ByteArrayOutputStream;
import java.io.InputStream;
import java.net.HttpURLConnection;
import java.net.URL;
import java.util.regex.Matcher;
import java.util.regex.Pattern;

/**
 * Update check: reads the itch.io devlog (post titles like "Slate 1.2.0 is out") and the VERSION file on GitHub,
 * and uses the newer of the two. Never downloads or installs anything; Download opens the itch.io page.
 * Left out of the F-Droid build.
 */
final class Update {
    static final String ITCH = "https://bigdamnhero6.itch.io/slate-tablet";
    static final String DEVLOG = "https://bigdamnhero6.itch.io/slate-tablet/devlog";
    static final String VERSION = "https://raw.githubusercontent.com/BIGDAMNHERO6/slate/main/VERSION";

    static final int IDLE = 0, CHECKING = 1, LATEST = 2, FOUND = 3, FAILED = 4;
    static volatile int state = IDLE;
    static volatile String found = "";

    private static final Pattern SLATE = Pattern.compile(
            "(?i)(?<![A-Za-z0-9/_-])slate(?: |&nbsp;)v?(\\d{1,6})\\.(\\d{1,6})(?:\\.(\\d{1,6}))?(?![A-Za-z0-9]|\\.\\d)");

    private Update() {}

    static int[] parse(String s) {
        if (s == null) return null;
        Matcher m = Pattern.compile("^\\s*[vV]?(\\d{1,6})\\.(\\d{1,6})(?:\\.(\\d{1,6}))?\\s*$").matcher(s);
        if (!m.find()) return null;
        return new int[] {Integer.parseInt(m.group(1)), Integer.parseInt(m.group(2)), m.group(3) == null ? 0 : Integer.parseInt(m.group(3))};
    }

    static boolean newer(String a, String b) {
        int[] x = parse(a), y = parse(b);
        if (x == null) return false;
        if (y == null) return true;
        for (int i = 0; i < 3; i++) if (x[i] != y[i]) return x[i] > y[i];
        return false;
    }

    static String highestSlate(String page) {
        String best = "";
        if (page == null) return best;
        Matcher m = SLATE.matcher(page);
        while (m.find()) {
            String v = m.group(1) + "." + m.group(2) + "." + (m.group(3) == null ? "0" : m.group(3));
            if (best.isEmpty() || newer(v, best)) best = v;
        }
        return best;
    }

    static String versionFile(String text) {
        if (text == null) return "";
        int nl = text.indexOf('\n');
        String first = nl >= 0 ? text.substring(0, nl) : text;
        int[] v = first.length() <= 32 ? parse(first) : null;
        return v == null ? "" : v[0] + "." + v[1] + "." + v[2];
    }

    private static String get(String url, String version) {
        HttpURLConnection c = null;
        try {
            c = (HttpURLConnection) new URL(url).openConnection();
            c.setConnectTimeout(8000);
            c.setReadTimeout(10000);
            c.setRequestProperty("User-Agent", "Slate/" + version + " (Android; update check)");
            if (c.getResponseCode() != 200) return "";
            InputStream in = c.getInputStream();
            ByteArrayOutputStream out = new ByteArrayOutputStream();
            byte[] b = new byte[8192];
            int n;
            while ((n = in.read(b)) > 0 && out.size() < (4 << 20)) out.write(b, 0, n);
            return out.toString("UTF-8");
        } catch (Exception e) {
            return "";
        } finally {
            if (c != null) c.disconnect();
        }
    }

    /** Checks in the background; `done` runs on the main thread. */
    static void check(final String current, final Runnable done) {
        if (state == CHECKING) return;
        state = CHECKING;
        new Thread(new Runnable() {
            public void run() {
                String page = get(DEVLOG, current), file = get(VERSION, current);
                String a = highestSlate(page), b = versionFile(file);
                String best = newer(b, a) ? b : a;
                if (best.isEmpty()) best = b;
                String v = newer(best, current) ? best : "";
                found = v;
                state = !v.isEmpty() ? FOUND : (a.isEmpty() && b.isEmpty()) ? FAILED : LATEST;
                TLog.add(!v.isEmpty() ? "Update check: Slate " + v + " is available"
                        : state == FAILED ? "Update check: couldn't reach itch.io or GitHub" : "Update check: up to date");
                new Handler(Looper.getMainLooper()).post(done);
            }
        }, "update-check").start();
    }
}
