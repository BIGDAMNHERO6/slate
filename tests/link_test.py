# 0.2 link checks against the PC core (tests/harness): probe, acks, buttons, flags, log,
# pen-over-TCP fallback, sequence counter restarting with each connection, bad-session flood.
import socket, struct, time, sys, threading

HOST = sys.argv[1] if len(sys.argv) > 1 else '127.0.0.1'
def s16(s): b = s.encode(); return struct.pack('<H', len(b)) + b
def frame(m): return struct.pack('<H', len(m)) + m
def rstr(b, i): n = struct.unpack_from('<H', b, i)[0]; return b[i+2:i+2+n].decode(), i+2+n
def pen(sess, seq, flags, x, y, p): return bytes([10]) + struct.pack('<IIBHHHbb', sess, seq, flags, x, y, p, 127, 127)

class Tab:
    def __init__(self, token=''):
        self.s = socket.create_connection((HOST, 47821))
        self.s.setsockopt(socket.IPPROTO_TCP, socket.TCP_NODELAY, 1)
        self.s.sendall(frame(bytes([1, 1]) + s16('dev-123') + s16('Galaxy Tab S6 Lite') + s16(token)))
        m = self.rd()
        assert m[0] == 2
        self.res = m[1]; self.sess = struct.unpack_from('<I', m, 2)[0]
        i = 6
        for _ in range(4): v, i = rstr(m, i);
        self.token = v
        if self.res == 1:
            m = self.rd(); self.token = rstr(m, 2)[0]
        self.msgs = []
        self.alive = True
        threading.Thread(target=self.reader, daemon=True).start()
        self.u = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    def rd(self):
        h = self.s.recv(2, socket.MSG_WAITALL)
        if len(h) < 2: return None
        n = struct.unpack('<H', h)[0]; return self.s.recv(n, socket.MSG_WAITALL)
    def reader(self):
        while self.alive:
            try: m = self.rd()
            except OSError: break
            if m is None: break
            if m[0] == 14: self.tcp(bytes([15]) + m[1:5])   # answer pings
            self.msgs.append(m)
    def tcp(self, m): self.s.sendall(frame(m))
    def udp(self, m): self.u.sendto(m, (HOST, 47820))
    def of(self, t): return [m for m in self.msgs if m[0] == t]
    def close(self): self.alive = False; self.s.close()

ok = True
def check(name, cond):
    global ok
    print(('PASS ' if cond else 'FAIL ') + name); ok = ok and cond

t = Tab()
check('connected', t.res in (0, 1))
time.sleep(0.3)
# buttons arrive after connecting
b = t.of(31)
check('BUTTONS received', len(b) >= 1)
if b:
    m = b[-1]; n = m[1]; i = 2; got = []
    for _ in range(n):
        en = m[i]; i += 1; ic, i = rstr(m, i); nm, i = rstr(m, i); got.append((en, ic, nm))
    check('BUTTONS content ' + str(got[:3]), got[:3] == [(1, 'undo', ''), (1, 'redo', ''), (1, 'eyedropper', 'Eyedropper')])
# probe over UDP -> PROBE_OK over TCP
t.udp(bytes([17]) + struct.pack('<II', t.sess, 0xABCDE))
time.sleep(0.2)
po = t.of(18)
check('PROBE_OK echoes nonce', any(struct.unpack_from('<I', m, 1)[0] == 0xABCDE for m in po))
# flags + log + button
t.tcp(bytes([19, 0]))                 # background
t.tcp(bytes([30]) + s16('hello from tablet'))
t.tcp(bytes([32, 2]))                 # button 3
time.sleep(0.2)
t.tcp(bytes([19, 1]))                 # foreground again
# pen over UDP, then ack counting
for k in range(1, 40):
    t.udp(pen(t.sess, k, 1, 30000 + k * 10, 30000, 0)); time.sleep(0.005)
time.sleep(1.2)
acks = t.of(16)
cnt = struct.unpack_from('<I', acks[-1], 5)[0] if acks else 0
check('ACK counts UDP pen packets (%d)' % cnt, cnt >= 39)
# pen over TCP (fallback path)
t.tcp(bytes([19, 3]))
for k in range(40, 60):
    t.tcp(pen(t.sess, k, 3, 31000, 31000, 20000)); time.sleep(0.005)
time.sleep(1.2)
acks = t.of(16)
cnt2 = struct.unpack_from('<I', acks[-1], 5)[0] if acks else 0
check('ACK counts TCP pen packets (%d)' % cnt2, cnt2 >= cnt + 20)
tok = t.token
t.close()
time.sleep(0.5)

# reconnect: the sequence counter starts again at 1 and must be accepted
t2 = Tab(tok)
check('reconnected without pairing', t2.res == 0)
time.sleep(0.2)
for k in range(1, 30):
    t2.udp(pen(t2.sess, k, 1, 20000, 20000, 0)); time.sleep(0.005)
time.sleep(1.2)
acks = t2.of(16)
c3 = struct.unpack_from('<I', acks[-1], 5)[0] if acks else 0
check('new connection: seq from 1 accepted (%d)' % c3, c3 >= 29)
# a big jump in the counter (e.g. tablet restarted mid-session) resyncs instead of dropping
for k in range(500000, 500020):
    t2.udp(pen(t2.sess, k, 1, 20000, 20000, 0)); time.sleep(0.005)
for k in range(5, 25):
    t2.udp(pen(t2.sess, k, 1, 20000, 20000, 0)); time.sleep(0.005)
time.sleep(1.2)
acks = t2.of(16)
c4 = struct.unpack_from('<I', acks[-1], 5)[0] if acks else 0
check('seq jump back resyncs (%d)' % c4, c4 >= c3 + 35)
t2.close()
time.sleep(0.4)
print('ALL OK' if ok else 'SOME FAILED')
