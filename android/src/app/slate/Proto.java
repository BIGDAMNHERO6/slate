package app.slate;

import java.io.ByteArrayOutputStream;
import java.nio.ByteBuffer;
import java.nio.ByteOrder;
import java.nio.charset.Charset;

/** Wire protocol v1. See PROTOCOL.md. */
final class Proto {
    static final Charset UTF8 = Charset.forName("UTF-8");
    static final int TCP_PORT = 47821, UDP_PORT = 47820, DISC_PORT = 47822;

    static final int HELLO = 1, WELCOME = 2, PAIR_RESULT = 3, MONITOR = 4;
    static final int PEN = 10, TOUCH = 11, KEY = 12, STATUS = 13, PING = 14, PONG = 15;
    static final int ACK = 16, PROBE = 17, PROBE_OK = 18, FLAGS = 19, LOG = 30, BUTTONS = 31, BUTTON = 32;
    static final int DISCOVER = 20, DISCOVER_REPLY = 21;

    static final int F_RANGE = 1, F_CONTACT = 2, F_BARREL = 4, F_ERASER = 8;

    private Proto() {}

    /** Small growable little-endian writer. */
    static final class W {
        private final ByteArrayOutputStream b = new ByteArrayOutputStream(64);
        W(int type) { u8(type); }
        W u8(int v) { b.write(v & 0xFF); return this; }
        W u16(int v) { b.write(v & 0xFF); b.write((v >> 8) & 0xFF); return this; }
        W u32(long v) { for (int i = 0; i < 4; i++) b.write((int) (v >> (8 * i)) & 0xFF); return this; }
        W str(String s) {
            byte[] d = (s == null ? "" : s).getBytes(UTF8);
            u16(d.length);
            b.write(d, 0, d.length);
            return this;
        }
        byte[] bytes() { return b.toByteArray(); }
    }

    /** Little-endian reader. */
    static final class R {
        final ByteBuffer bb;
        R(byte[] d, int off, int len) { bb = ByteBuffer.wrap(d, off, len).order(ByteOrder.LITTLE_ENDIAN); }
        int u8() { return bb.get() & 0xFF; }
        int u16() { return bb.getShort() & 0xFFFF; }
        long u32() { return bb.getInt() & 0xFFFFFFFFL; }
        String str() {
            int n = u16();
            byte[] d = new byte[n];
            bb.get(d);
            return new String(d, UTF8);
        }
        boolean more() { return bb.hasRemaining(); }
    }

    static byte[] hello(String id, String name, String token) {
        return new W(HELLO).u8(1).str(id).str(name).str(token).bytes();
    }

    static byte[] pen(long session, long seq, int flags, int x, int y, int pressure, int tiltX, int tiltY) {
        return new W(PEN).u32(session).u32(seq).u8(flags).u16(x).u16(y).u16(pressure).u8(tiltX).u8(tiltY).bytes();
    }

    static byte[] touch(long session, long seq, int[] ids, int[] xs, int[] ys, int count) {
        W w = new W(TOUCH).u32(session).u32(seq).u8(count);
        for (int i = 0; i < count; i++) w.u8(ids[i]).u16(xs[i]).u16(ys[i]);
        return w.bytes();
    }

    static byte[] key(int mods, int vk) { return new W(KEY).u8(mods).u16(vk).bytes(); }

    static byte[] status(int battery, boolean charging) { return new W(STATUS).u8(battery).u8(charging ? 1 : 0).bytes(); }

    static byte[] ping(long t) { return new W(PING).u32(t).bytes(); }

    static byte[] pong(long t) { return new W(PONG).u32(t).bytes(); }

    static byte[] discover() { return new byte[] {DISCOVER, 'T', 'P', 'D', '1'}; }

    static int clamp16(float v01) {
        int v = Math.round(v01 * 65535f);
        return v < 0 ? 0 : (v > 65535 ? 65535 : v);
    }
}
