package app.slate;
import java.io.*; import java.net.*;
public class ProtoTest {
  static void frame(OutputStream o, byte[] m) throws IOException { o.write(m.length & 0xFF); o.write(m.length >> 8); o.write(m); o.flush(); }
  static byte[] read(DataInputStream in) throws IOException { int lo=in.read(), hi=in.read(); byte[] m=new byte[lo|(hi<<8)]; in.readFully(m); return m; }
  public static void main(String[] a) throws Exception {
    Socket s = new Socket("127.0.0.1", Proto.TCP_PORT); s.setTcpNoDelay(true);
    OutputStream o = s.getOutputStream(); DataInputStream in = new DataInputStream(s.getInputStream());
    frame(o, Proto.hello("java-dev", "Galaxy Tab S6 Lite (Java)", ""));
    byte[] w = read(in); Proto.R r = new Proto.R(w, 1, w.length-1);
    int res = r.u8(); long sess = r.u32(); String pc = r.str(), os = r.str(), code = r.str(), tok = r.str();
    System.out.println("WELCOME res="+res+" pc="+pc+" os="+os+" mon="+r.u16()+"x"+r.u16()+" #"+r.u8());
    frame(o, Proto.status(87, true));
    frame(o, Proto.pen(sess, 1, Proto.F_RANGE, Proto.clamp16(0.25f), Proto.clamp16(0.75f), 0, 127, 127));
    frame(o, Proto.pen(sess, 2, Proto.F_RANGE|Proto.F_CONTACT|Proto.F_BARREL, Proto.clamp16(0.26f), Proto.clamp16(0.74f), Proto.clamp16(0.5f), 10, -20));
    frame(o, Proto.key(3, 'Z'));
    frame(o, Proto.touch(sess, 3, new int[]{1,2}, new int[]{0,65535}, new int[]{65535,0}, 2));
    frame(o, Proto.ping(1234));
    byte[] m = read(in); System.out.println("got type="+m[0]+(m[0]==Proto.PONG? " PONG ok":""));
    Thread.sleep(500); s.close();
  }
}
