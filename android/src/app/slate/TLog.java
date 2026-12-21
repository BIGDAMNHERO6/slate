package app.slate;

import android.content.Context;

import java.io.File;
import java.io.FileOutputStream;
import java.io.PrintWriter;
import java.io.StringWriter;
import java.nio.charset.Charset;
import java.text.SimpleDateFormat;
import java.util.ArrayList;
import java.util.Date;
import java.util.List;
import java.util.Locale;

/**
 * Tablet log. Kept in a file across restarts (so a crash leaves a trace), and also forwarded to the PC
 * so both sides appear in one log there. Over 512 KB the file moves to log-old.txt.
 */
final class TLog {
    interface Sink { void line(String l); }

    private static final ArrayList<String> lines = new ArrayList<>();
    private static final SimpleDateFormat fmt = new SimpleDateFormat("HH:mm:ss", Locale.ROOT);
    private static final Charset UTF8 = Charset.forName("UTF-8");
    private static Sink sink;
    private static File file;

    private TLog() {}

    /** Called once at start: loads the end of earlier sessions and records crashes from now on. */
    static synchronized void init(Context c, String version) {
        if (file != null) return;
        file = new File(c.getFilesDir(), "log.txt");
        if (file.length() > 512 * 1024) file.renameTo(new File(c.getFilesDir(), "log-old.txt"));
        try {
            if (file.exists()) {
                byte[] data = new byte[(int) file.length()];
                java.io.FileInputStream in = new java.io.FileInputStream(file);
                int got = 0;
                while (got < data.length) {
                    int r = in.read(data, got, data.length - got);
                    if (r < 0) break;
                    got += r;
                }
                in.close();
                String[] all = new String(data, 0, got, UTF8).split("\n");
                for (int i = Math.max(0, all.length - 300); i < all.length; i++) if (all[i].length() > 0) lines.add(all[i]);
            }
        } catch (Exception e) { /* start empty */ }
        String head = "———— " + new SimpleDateFormat("yyyy-MM-dd HH:mm", Locale.ROOT).format(new Date()) + "  Slate " + version + " ————";
        lines.add(head);
        write(head);

        final Thread.UncaughtExceptionHandler previous = Thread.getDefaultUncaughtExceptionHandler();
        Thread.setDefaultUncaughtExceptionHandler(new Thread.UncaughtExceptionHandler() {
            public void uncaughtException(Thread t, Throwable e) {
                try {
                    StringWriter sw = new StringWriter();
                    e.printStackTrace(new PrintWriter(sw));
                    String trace = sw.toString();
                    if (trace.length() > 3000) trace = trace.substring(0, 3000);
                    write(fmt.format(new Date()) + "  Crashed (" + t.getName() + "): " + trace.replace("\n", "\n    "));
                } catch (Throwable ignored) { /* nothing more to do */ }
                if (previous != null) previous.uncaughtException(t, e);
            }
        });
    }

    static synchronized void setSink(Sink s) { sink = s; }

    static void add(String text) {
        String l;
        Sink s;
        synchronized (TLog.class) {
            l = fmt.format(new Date()) + "  " + text;
            lines.add(l);
            while (lines.size() > 1000) lines.remove(0);
            write(l);
            s = sink;
        }
        if (s != null) s.line(text);
        android.util.Log.i("Slate", text);
    }

    private static synchronized void write(String l) {
        if (file == null) return;
        try {
            FileOutputStream out = new FileOutputStream(file, true);
            out.write((l + "\n").getBytes(UTF8));
            out.close();
        } catch (Exception e) { /* log is best-effort */ }
    }

    static synchronized List<String> snapshot() { return new ArrayList<>(lines); }

    /** Clears the view; the file keeps its history. */
    static synchronized void clear() { lines.clear(); }

    static synchronized String asText() {
        StringBuilder b = new StringBuilder();
        for (String l : lines) b.append(l).append('\n');
        return b.toString();
    }
}
