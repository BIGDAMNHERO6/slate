package app.slate;

import android.content.Context;
import android.net.DhcpInfo;
import android.net.wifi.WifiManager;
import android.os.Handler;
import android.os.Looper;
import android.os.SystemClock;

import java.io.DataInputStream;
import java.io.IOException;
import java.io.OutputStream;
import java.net.DatagramPacket;
import java.net.DatagramSocket;
import java.net.InetAddress;
import java.net.InetSocketAddress;
import java.net.Socket;
import java.util.ArrayList;
import java.util.LinkedHashMap;
import java.util.List;
import java.util.concurrent.CopyOnWriteArrayList;
import java.util.concurrent.LinkedBlockingQueue;

/**
 * Connection manager. USB: TCP to 127.0.0.1 through `adb reverse`. Wi-Fi: TCP control link plus UDP pen data,
 * checked with a probe on connect and the PC's acknowledgements while drawing; falls back to TCP if UDP is blocked.
 * "Connected" is only reported while pen data is known to get through.
 */
final class Net {
    enum State { IDLE, CONNECTING, PAIRING, CONNECTED, RECONNECTING }

    interface Listener {
        void onNetChanged();
        void onPairing(String pc, String code);
        void onPairResult(boolean ok);
        void onError(int stringId, String pc);
        void onConnectionLost();
        void onButtons();
    }

    static final class Pc {
        String name, os, ip;
        int port;
        long seen;
    }

    static final class Button {
        boolean enabled;
        String icon, name;
        int index;
    }

    private final Context ctx;
    private final Prefs prefs;
    private final CopyOnWriteArrayList<Listener> listeners = new CopyOnWriteArrayList<>();
    private final Handler main = new Handler(Looper.getMainLooper());

    volatile State state = State.IDLE;
    volatile boolean viaUsb;
    volatile String pcName = "", pcOs = "";
    volatile int monW = 16, monH = 9, monIndex = 1;
    volatile int rttMs = -1;
    volatile boolean usbPlugged, adbEnabled, wifiOn = true;
    volatile boolean discovering = true;
    volatile long discoveryStarted = SystemClock.uptimeMillis();
    volatile boolean penOverTcp;
    final LinkedHashMap<String, Pc> pcs = new LinkedHashMap<>();
    volatile List<Button> buttons = defaultButtons();

    private volatile long session;
    private volatile long seq = 1;
    private volatile Socket sock;
    private volatile DatagramSocket udp;
    private volatile InetAddress pcAddr;
    private volatile long lastRecv;
    private volatile Pc target;
    private volatile boolean targetUsb;
    private volatile long reconnectUntil;
    private volatile boolean userCancelled, userInitiated;
    private volatile boolean foreground = true;
    private long nextUsbTry, nextWifiTry, nextDiscover, nextPing;
    private int battery = -1;
    private boolean charging;
    private final LinkedBlockingQueue<Object[]> sendQ = new LinkedBlockingQueue<>();
    private WifiManager.WifiLock wifiLock;
    private volatile boolean running = true;

    // pen-path health (Wi-Fi)
    private volatile long probeNonce;
    private volatile boolean probeOk;
    private volatile long probeDeadline;
    private volatile long pcRxCount = -1, lastProgress, lastPenSent;
    private volatile int udpSentSinceProgress;

    Net(Context c, Prefs p) {
        ctx = c.getApplicationContext();
        prefs = p;
        TLog.setSink(new TLog.Sink() {
            public void line(String l) {
                if (state == State.CONNECTED || state == State.PAIRING) sendTcp(new Proto.W(Proto.LOG).str(l).bytes());
            }
        });
        new Thread(new Runnable() { public void run() { loop(); } }, "net-loop").start();
        new Thread(new Runnable() { public void run() { senderLoop(); } }, "net-send").start();
        new Thread(new Runnable() { public void run() { discoveryLoop(); } }, "net-disc").start();
    }

    void addListener(Listener l) { listeners.addIfAbsent(l); }

    void removeListener(Listener l) { listeners.remove(l); }

    static List<Button> defaultButtons() {
        List<Button> b = new ArrayList<>();
        String[] icons = {"undo", "redo"};
        for (int i = 0; i < 2; i++) {
            Button x = new Button();
            x.enabled = true;
            x.icon = icons[i];
            x.name = "";
            x.index = i;
            b.add(x);
        }
        return b;
    }

    // ---------------------------------------------------------------- public API

    void connectWifi(Pc pc) {
        userCancelled = false;
        userInitiated = true;
        target = pc;
        targetUsb = false;
        nextWifiTry = 0;
        startConnect(pc.ip, false);
    }

    void connectAddress(String ip) {
        Pc pc = new Pc();
        pc.ip = ip.trim();
        pc.name = prefs.nameForIp(pc.ip);
        pc.os = "";
        connectWifi(pc);
    }

    void cancelPairing() {
        userCancelled = true;
        TLog.add("Pairing cancelled on the tablet");
        closeSession();
        setState(State.IDLE);
    }

    /** From the notification's Disconnect button: stay disconnected until the app is opened again. */
    void disconnectByUser() {
        userCancelled = true;
        TLog.add("Disconnected from the notification");
        closeSession();
        setState(State.IDLE);
    }

    void allowAutoConnect() {
        if (state == State.IDLE) userCancelled = false;
    }

    void retry() {
        userCancelled = false;
        nextUsbTry = 0;
        nextWifiTry = 0;
        if (target != null && !targetUsb) { userInitiated = true; startConnect(target.ip, false); }
    }

    void forgetPc(String name) {
        prefs.paired.remove(name);
        if (name.equals(prefs.lastPc)) prefs.lastPc = "";
        prefs.save();
        if (state == State.CONNECTED && !viaUsb && name.equals(pcName)) closeSession();
    }

    boolean isPaired(String name) { return prefs.paired.containsKey(name); }

    List<Pc> pcList() {
        synchronized (pcs) {
            long now = SystemClock.uptimeMillis();
            List<Pc> out = new ArrayList<>();
            for (Pc p : pcs.values()) if (now - p.seen < 6000) out.add(p);
            return out;
        }
    }

    void setBattery(int pct, boolean chg) {
        if (pct == battery && chg == charging) return;
        battery = pct;
        charging = chg;
        if (state == State.CONNECTED) sendTcp(Proto.status(pct, chg));
    }

    void setForeground(boolean fg) {
        if (foreground == fg) return;
        foreground = fg;
        TLog.add(fg ? "App is in front" : "App went to the background");
        if (state == State.CONNECTED) sendFlags();
    }

    void sendPen(int flags, int x, int y, int pressure, int tiltX, int tiltY) {
        if (state != State.CONNECTED) return;
        sendFast(Proto.pen(session, seq++, flags, x, y, pressure, tiltX, tiltY));
    }

    void sendTouch(int[] ids, int[] xs, int[] ys, int count) {
        if (state != State.CONNECTED) return;
        sendFast(Proto.touch(session, seq++, ids, xs, ys, count));
    }

    void sendButton(int index) {
        if (state == State.CONNECTED) sendTcp(new Proto.W(Proto.BUTTON).u8(index).bytes());
    }

    private void sendFast(byte[] msg) {
        if (viaUsb || penOverTcp) {
            sendTcp(msg);
        } else {
            lastPenSent = SystemClock.uptimeMillis();
            udpSentSinceProgress++;
            sendQ.offer(new Object[] {msg, Boolean.TRUE});
        }
    }

    void sendTcp(byte[] msg) {
        if (sock == null) return;
        sendQ.offer(new Object[] {msg, Boolean.FALSE});
    }

    private void sendFlags() {
        sendTcp(new Proto.W(Proto.FLAGS).u8((foreground ? 1 : 0) | (penOverTcp ? 2 : 0)).bytes());
    }

    // ---------------------------------------------------------------- threads

    private void loop() {
        while (running) {
            long now = SystemClock.uptimeMillis();
            try {
                adbEnabled = android.provider.Settings.Global.getInt(ctx.getContentResolver(), "adb_enabled", 0) == 1;
                WifiManager wm = (WifiManager) ctx.getSystemService(Context.WIFI_SERVICE);
                wifiOn = wm != null && wm.isWifiEnabled();
            } catch (Exception e) { /* ignore */ }

            State s = state;
            if (s == State.CONNECTED) {
                if (now >= nextPing) {
                    nextPing = now + 500;
                    sendTcp(Proto.ping(now & 0xFFFFFFFFL));
                }
                if (now - lastRecv > 3000) {
                    TLog.add("No reply from the PC for 3 seconds");
                    connectionDropped();
                }
                checkPenPath(now);
            } else if (s == State.IDLE || s == State.RECONNECTING) {
                if (s == State.RECONNECTING && now > reconnectUntil) {
                    TLog.add("Could not reconnect within 10 seconds");
                    setState(State.IDLE);
                    post(new Runnable() { public void run() { for (Listener l : listeners) l.onError(R.string.conn_failed, null); } });
                }
                boolean usbWanted = adbEnabled && !userCancelled && (s == State.IDLE || targetUsb);
                if (usbWanted && now >= nextUsbTry) {
                    nextUsbTry = now + 1000;
                    tryConnect("127.0.0.1", true);
                } else if (state != State.CONNECTED && !userCancelled && now >= nextWifiTry) {
                    Pc t = (s == State.RECONNECTING && !targetUsb) ? target : autoTarget();
                    if (t != null) {
                        userInitiated = false;
                        nextWifiTry = now + 1500;
                        target = t;
                        tryConnect(t.ip, false);
                    }
                }
            }
            sleep(200);
        }
    }

    /** Wi-Fi only: make sure pen packets actually reach the PC. */
    private void checkPenPath(long now) {
        if (viaUsb) return;
        if (!probeOk && !penOverTcp && probeDeadline > 0) {
            if (now > probeDeadline) {
                penOverTcp = true;
                probeDeadline = 0;
                TLog.add("Wi-Fi pen packets are blocked (firewall or router); sending pen data over the control link instead");
                sendFlags();
            } else if (probeNonce != 0) {
                sendProbe();
            }
        }
        // While drawing, the PC's acknowledgements must keep counting up.
        boolean drawing = now - lastPenSent < 400;
        if (!penOverTcp && drawing && udpSentSinceProgress > 25 && now - lastProgress > 1500) {
            penOverTcp = true;
            TLog.add("Pen packets stopped reaching the PC over Wi-Fi; switched to the control link");
            sendFlags();
            lastProgress = now;
        }
    }

    private void sendProbe() {
        DatagramSocket u = udp;
        InetAddress a = pcAddr;
        if (u == null || a == null) return;
        byte[] m = new Proto.W(Proto.PROBE).u32(session).u32(probeNonce).bytes();
        sendQ.offer(new Object[] {m, Boolean.TRUE});
    }

    private Pc autoTarget() {
        if (prefs.lastPc.length() == 0 || !prefs.paired.containsKey(prefs.lastPc)) return null;
        synchronized (pcs) {
            Pc p = pcs.get(prefs.lastPc);
            if (p != null && SystemClock.uptimeMillis() - p.seen < 6000) return p;
        }
        return null;
    }

    private void startConnect(final String ip, final boolean usb) {
        new Thread(new Runnable() { public void run() { tryConnect(ip, usb); } }, "net-connect").start();
    }

    private synchronized void tryConnect(String ip, boolean usb) {
        if (state == State.CONNECTED || state == State.PAIRING || state == State.CONNECTING) return;
        State before = state;
        if (before != State.RECONNECTING && !usb) setState(State.CONNECTING);
        Socket s = new Socket();
        try {
            s.connect(new InetSocketAddress(ip, Proto.TCP_PORT), usb ? 400 : 2500);
            s.setTcpNoDelay(true);
            s.setSoTimeout(4000);
            sock = s;
            viaUsb = usb;
            pcAddr = InetAddress.getByName(ip);
            OutputStream out = s.getOutputStream();
            String name = "";
            Pc t = target;
            if (!usb && t != null) name = t.name == null ? "" : t.name;
            String token = prefs.paired.containsKey(name) ? prefs.paired.get(name) : "";
            writeFrame(out, Proto.hello(prefs.deviceId, deviceName(), token));
            DataInputStream in = new DataInputStream(s.getInputStream());
            byte[] msg = readFrame(in);
            if (msg == null || msg[0] != Proto.WELCOME) throw new IOException("bad welcome");
            Proto.R r = new Proto.R(msg, 1, msg.length - 1);
            int result = r.u8();
            session = r.u32();
            pcName = r.str();
            pcOs = r.str();
            String code = r.str();
            String newToken = r.str();
            monW = Math.max(1, r.u16());
            monH = Math.max(1, r.u16());
            monIndex = r.u8();
            lastRecv = SystemClock.uptimeMillis();
            if (result == 0) {
                if (!usb) rememberPc(pcName, newToken, ip);
                s.setSoTimeout(0);
                targetUsb = usb;
                onConnected();
                startReader(in);
            } else if (result == 1) {
                s.setSoTimeout(0);
                setState(State.PAIRING);
                TLog.add("Pairing with " + pcName + ", code shown on both screens");
                final String pn = pcName, c = code;
                post(new Runnable() { public void run() { for (Listener l : listeners) l.onPairing(pn, c); } });
                startReader(in);
            } else {
                closeQuiet(s);
                sock = null;
                TLog.add("The PC refused the connection (" + (result == 3 ? "Wi-Fi connections are off on the PC" : "refused") + ")");
                setState(before == State.RECONNECTING ? State.RECONNECTING : State.IDLE);
                if (!usb) {
                    final String pn = pcName;
                    post(new Runnable() { public void run() { for (Listener l : listeners) l.onError(R.string.pair_err_declined, pn); } });
                    userCancelled = true;
                }
            }
        } catch (IOException e) {
            closeQuiet(s);
            if (sock == s) sock = null;
            if (!usb) TLog.add("Could not reach " + ip + ": " + e.getMessage());
            if (state == State.CONNECTING) {
                setState(State.IDLE);
                if (!usb && target != null && userInitiated) {
                    final String pn = target.name == null || target.name.length() == 0 ? ip : target.name;
                    post(new Runnable() { public void run() { for (Listener l : listeners) l.onError(R.string.pair_err_unreachable, pn); } });
                    userCancelled = true;
                }
            }
        }
    }

    private void rememberPc(String name, String token, String ip) {
        if (token != null && token.length() > 0) prefs.paired.put(name, token);
        prefs.lastPc = name;
        prefs.rememberIp(ip, name);
        prefs.save();
    }

    private void onConnected() {
        userCancelled = false;
        nextPing = 0;
        seq = 1;                       // the counter belongs to this connection
        penOverTcp = false;
        probeOk = viaUsb;
        pcRxCount = -1;
        lastProgress = SystemClock.uptimeMillis();
        udpSentSinceProgress = 0;
        acquireWifiLock(!viaUsb);
        if (!viaUsb) {
            try {
                if (udp == null) udp = new DatagramSocket();
            } catch (IOException e) {
                penOverTcp = true;
            }
            probeNonce = (System.nanoTime() & 0x7FFFFFFFL) | 1;
            probeDeadline = SystemClock.uptimeMillis() + 1500;
            sendProbe();
        } else {
            probeDeadline = 0;
        }
        setState(State.CONNECTED);
        TLog.add("Connected to " + pcName + (viaUsb ? " over USB" : " over Wi-Fi"));
        if (battery >= 0) sendTcp(Proto.status(battery, charging));
        sendFlags();
    }

    private void startReader(final DataInputStream in) {
        final Socket mine = sock;
        new Thread(new Runnable() {
            public void run() {
                try {
                    while (running && sock == mine) {
                        byte[] m = readFrame(in);
                        if (m == null) break;
                        lastRecv = SystemClock.uptimeMillis();
                        handle(m);
                    }
                } catch (IOException e) { /* dropped */ }
                if (sock == mine) {
                    TLog.add("The connection closed");
                    connectionDropped();
                }
            }
        }, "net-read").start();
    }

    private void handle(byte[] m) {
        Proto.R r = new Proto.R(m, 1, m.length - 1);
        switch (m[0]) {
            case Proto.PAIR_RESULT: {
                final boolean ok = r.u8() == 1;
                String token = r.str();
                if (ok) {
                    rememberPc(pcName, token, pcAddr != null ? pcAddr.getHostAddress() : "");
                    TLog.add("Paired with " + pcName);
                    onConnected();
                } else {
                    TLog.add("Pairing was declined on the PC");
                    closeSession();
                    setState(State.IDLE);
                    userCancelled = true;
                }
                post(new Runnable() { public void run() { for (Listener l : listeners) l.onPairResult(ok); } });
                break;
            }
            case Proto.MONITOR:
                monW = Math.max(1, r.u16());
                monH = Math.max(1, r.u16());
                monIndex = r.u8();
                notifyChanged();
                break;
            case Proto.PING:
                sendTcp(Proto.pong(r.u32()));
                break;
            case Proto.PONG: {
                long t = r.u32();
                long now = SystemClock.uptimeMillis() & 0xFFFFFFFFL;
                rttMs = (int) ((now - t) & 0xFFFFFFFFL);
                break;
            }
            case Proto.ACK: {
                r.u32();
                long count = r.u32();
                if (count != pcRxCount) {
                    pcRxCount = count;
                    lastProgress = SystemClock.uptimeMillis();
                    udpSentSinceProgress = 0;
                }
                break;
            }
            case Proto.PROBE_OK: {
                long nonce = r.u32();
                if (nonce == probeNonce && !probeOk) {
                    probeOk = true;
                    probeDeadline = 0;
                    TLog.add("Wi-Fi pen path checked: OK");
                }
                break;
            }
            case Proto.BUTTONS: {
                int n = r.u8();
                List<Button> list = new ArrayList<>();
                for (int i = 0; i < n; i++) {
                    Button b = new Button();
                    b.enabled = r.u8() == 1;
                    b.icon = r.str();
                    b.name = r.str();
                    b.index = i;
                    list.add(b);
                }
                buttons = list;
                post(new Runnable() { public void run() { for (Listener l : listeners) l.onButtons(); } });
                break;
            }
            default:
                break;
        }
    }

    private void connectionDropped() {
        boolean wasConnected = state == State.CONNECTED;
        closeSession();
        if (wasConnected && !userCancelled) {
            reconnectUntil = SystemClock.uptimeMillis() + 10000;
            nextUsbTry = 0;
            nextWifiTry = SystemClock.uptimeMillis() + 300;
            setState(State.RECONNECTING);
            TLog.add("Reconnecting…");
            post(new Runnable() { public void run() { for (Listener l : listeners) l.onConnectionLost(); } });
        } else if (state == State.PAIRING) {
            setState(State.IDLE);
            post(new Runnable() { public void run() { for (Listener l : listeners) l.onError(R.string.pair_err_timeout, null); } });
        } else if (state != State.RECONNECTING) {
            setState(State.IDLE);
        }
    }

    private void closeSession() {
        Socket s = sock;
        sock = null;
        closeQuiet(s);
        acquireWifiLock(false);
    }

    private void senderLoop() {
        while (running) {
            try {
                Object[] item = sendQ.take();
                byte[] msg = (byte[]) item[0];
                if (msg == null) continue;
                if ((Boolean) item[1]) {
                    DatagramSocket u = udp;
                    InetAddress a = pcAddr;
                    if (u != null && a != null) u.send(new DatagramPacket(msg, msg.length, a, Proto.UDP_PORT));
                } else {
                    Socket s = sock;
                    if (s != null) writeFrame(s.getOutputStream(), msg);
                }
            } catch (InterruptedException e) {
                return;
            } catch (IOException e) {
                /* reader thread will notice the drop */
            }
        }
    }

    private void discoveryLoop() {
        DatagramSocket ds = null;
        byte[] buf = new byte[512];
        while (running) {
            try {
                if (ds == null) {
                    ds = new DatagramSocket();
                    ds.setBroadcast(true);
                    ds.setSoTimeout(300);
                }
                long now = SystemClock.uptimeMillis();
                boolean wanted = discovering || state == State.RECONNECTING || (state == State.IDLE && prefs.lastPc.length() > 0);
                if (wanted && wifiOn && now >= nextDiscover) {
                    nextDiscover = now + 1500;
                    byte[] d = Proto.discover();
                    for (InetAddress a : broadcastAddrs()) {
                        try { ds.send(new DatagramPacket(d, d.length, a, Proto.DISC_PORT)); } catch (IOException e) { /* next */ }
                    }
                }
                DatagramPacket p = new DatagramPacket(buf, buf.length);
                try {
                    ds.receive(p);
                } catch (java.net.SocketTimeoutException e) {
                    continue;
                }
                if (p.getLength() > 5 && buf[0] == Proto.DISCOVER_REPLY && buf[1] == 'T' && buf[2] == 'P' && buf[3] == 'R' && buf[4] == '1') {
                    Proto.R r = new Proto.R(buf, 5, p.getLength() - 5);
                    Pc pc = new Pc();
                    pc.name = r.str();
                    pc.os = r.str();
                    pc.port = r.u16();
                    pc.ip = p.getAddress().getHostAddress();
                    pc.seen = SystemClock.uptimeMillis();
                    boolean isNew;
                    synchronized (pcs) {
                        isNew = !pcs.containsKey(pc.name) || !pcs.get(pc.name).ip.equals(pc.ip);
                        pcs.put(pc.name, pc);
                    }
                    if (isNew) notifyChanged();
                }
            } catch (IOException e) {
                if (ds != null) ds.close();
                ds = null;
                sleep(1000);
            }
        }
    }

    private List<InetAddress> broadcastAddrs() {
        List<InetAddress> out = new ArrayList<>();
        try {
            WifiManager wm = (WifiManager) ctx.getSystemService(Context.WIFI_SERVICE);
            DhcpInfo d = wm != null ? wm.getDhcpInfo() : null;
            if (d != null && d.ipAddress != 0) {
                int bc = (d.ipAddress & d.netmask) | ~d.netmask;
                if (d.netmask == 0) bc = d.ipAddress | 0xFF000000;
                byte[] q = new byte[4];
                for (int k = 0; k < 4; k++) q[k] = (byte) ((bc >> (k * 8)) & 0xFF);
                out.add(InetAddress.getByAddress(q));
            }
            out.add(InetAddress.getByName("255.255.255.255"));
        } catch (Exception e) { /* ignore */ }
        return out;
    }

    // ---------------------------------------------------------------- helpers

    private void acquireWifiLock(boolean on) {
        try {
            if (on) {
                if (wifiLock == null) {
                    WifiManager wm = (WifiManager) ctx.getSystemService(Context.WIFI_SERVICE);
                    int mode = android.os.Build.VERSION.SDK_INT >= 29 ? WifiManager.WIFI_MODE_FULL_LOW_LATENCY : WifiManager.WIFI_MODE_FULL_HIGH_PERF;
                    wifiLock = wm.createWifiLock(mode, "slate");
                    wifiLock.setReferenceCounted(false);
                }
                wifiLock.acquire();
            } else if (wifiLock != null && wifiLock.isHeld()) {
                wifiLock.release();
            }
        } catch (Exception e) { /* optional */ }
    }

    private String deviceName() {
        String n = null;
        try { n = android.provider.Settings.Global.getString(ctx.getContentResolver(), "device_name"); } catch (Exception e) { /* */ }
        if (n == null || n.length() == 0) n = android.os.Build.MODEL;
        return n;
    }

    private void setState(State s) {
        if (state == s) return;
        state = s;
        notifyChanged();
    }

    private void notifyChanged() {
        post(new Runnable() { public void run() { for (Listener l : listeners) l.onNetChanged(); } });
    }

    private void post(Runnable r) { main.post(r); }

    private static void writeFrame(OutputStream out, byte[] msg) throws IOException {
        byte[] f = new byte[msg.length + 2];
        f[0] = (byte) (msg.length & 0xFF);
        f[1] = (byte) ((msg.length >> 8) & 0xFF);
        System.arraycopy(msg, 0, f, 2, msg.length);
        synchronized (out) {
            out.write(f);
            out.flush();
        }
    }

    private static byte[] readFrame(DataInputStream in) throws IOException {
        int lo = in.read();
        if (lo < 0) return null;
        int hi = in.read();
        if (hi < 0) return null;
        int len = lo | (hi << 8);
        if (len == 0) return null;
        byte[] m = new byte[len];
        in.readFully(m);
        return m;
    }

    private static void closeQuiet(Socket s) {
        if (s != null) try { s.close(); } catch (IOException e) { /* ignore */ }
    }

    private static void sleep(long ms) {
        try { Thread.sleep(ms); } catch (InterruptedException e) { /* ignore */ }
    }
}
