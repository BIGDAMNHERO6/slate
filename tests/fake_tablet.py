# Mirrors android Proto.java byte-for-byte to test the PC core.
import socket, struct, time, sys
def s16(s): b=s.encode(); return struct.pack('<H',len(b))+b
def frame(m): return struct.pack('<H',len(m))+m
def rd(sock):
    h=sock.recv(2,socket.MSG_WAITALL); n=struct.unpack('<H',h)[0]; return sock.recv(n,socket.MSG_WAITALL)
def rstr(b,i): n=struct.unpack_from('<H',b,i)[0]; return b[i+2:i+2+n].decode(), i+2+n
def welcome(m):
    assert m[0]==2; res=m[1]; sess=struct.unpack_from('<I',m,2)[0]; i=6
    pc,i=rstr(m,i); os_,i=rstr(m,i); code,i=rstr(m,i); tok,i=rstr(m,i); w,h,idx=struct.unpack_from('<HHB',m,i)
    return res,sess,pc,os_,code,tok,(w,h,idx)
def pen(sess,seq,flags,x,y,p): return bytes([10])+struct.pack('<IIBHHHbb',sess,seq,flags,x,y,p,127,127)
mode=sys.argv[1]; host=sys.argv[2]
# discovery
d=socket.socket(socket.AF_INET,socket.SOCK_DGRAM); d.setsockopt(socket.SOL_SOCKET,socket.SO_BROADCAST,1); d.settimeout(1)
d.sendto(bytes([20])+b'TPD1',(host,47822)); r,a=d.recvfrom(512); print('DISC', r[:5], rstr(r,5)[0], a[0])
s=socket.create_connection((host,47821)); s.setsockopt(socket.IPPROTO_TCP,socket.TCP_NODELAY,1)
s.sendall(frame(bytes([1,1])+s16('dev-123')+s16('Galaxy Tab S6 Lite')+s16('')))
res,sess,pc,os_,code,tok,mon=welcome(rd(s)); print('WELCOME',res,pc,os_,code,mon)
if res==1:
    m=rd(s); print('PAIR_RESULT', m[0], m[1], rstr(m,2)[0][:8]+'...')
s.sendall(frame(bytes([13,12,0])))  # status 12% not charging
u=socket.socket(socket.AF_INET,socket.SOCK_DGRAM)
def send_pen(seq,fl,x,y,p):
    msg=pen(sess,seq,fl,x,y,p)
    if mode=='usb': s.sendall(frame(msg))
    else: u.sendto(msg,(host,47820))
send_pen(1,1,32768,32768,0); time.sleep(0.02)
send_pen(2,3,33000,33000,40000); time.sleep(0.02)
send_pen(2,3,1,1,1)   # duplicate seq -> must be ignored
time.sleep(0.3)        # no packets -> PC must lift contact then range
s.sendall(frame(bytes([12,1])+struct.pack('<H',ord('Z'))))
t=bytes([11])+struct.pack('<IIB',sess,10,2)+bytes([5])+struct.pack('<HH',100,200)+bytes([6])+struct.pack('<HH',300,400)
if mode=='usb': s.sendall(frame(t))
else: u.sendto(t,(host,47820))
time.sleep(0.5)
s.close(); time.sleep(0.3); print('done')
