# Slate wire protocol (v1)

All integers little-endian. Strings: u16 byte length + UTF-8 bytes.

## Ports
- TCP 47821: control channel (both USB and Wi-Fi). For USB, pen/touch also travel here.
  USB works through `adb reverse tcp:47821 tcp:47821`, so the tablet connects to 127.0.0.1.
- UDP 47820: pen/touch fast path for Wi-Fi.
- UDP 47822: discovery. Tablet broadcasts `DISCOVER`, PCs answer `DISCOVER_REPLY` to the sender.

## Framing
- TCP: `u16 length` + message.
- UDP: one message per datagram.
- Message = `u8 type` + body.

## Messages
| type | name | dir | body |
|---|---|---|---|
| 1 | HELLO | T→P | u8 proto(=1), str deviceId, str deviceName, str token |
| 2 | WELCOME | P→T | u8 result (0 ok, 1 pairing needed, 2 refused, 3 Wi-Fi disabled), u32 session, str pcName, str os, str code, str token, u16 monW, u16 monH, u8 monIndex |
| 3 | PAIR_RESULT | P→T | u8 ok, str token |
| 4 | MONITOR | P→T | u16 w, u16 h, u8 index (monitor number from 1; 0 = a custom pen area, since 1.2) |
| 10 | PEN | T→P | u32 session, u32 seq, u8 flags (1 in range, 2 contact, 4 barrel, 8 eraser), u16 x, u16 y, u16 pressure, i8 tiltX, i8 tiltY (127 = unknown) |
| 11 | TOUCH | T→P | u32 session, u32 seq, u8 count, count × (u8 id, u16 x, u16 y) — count 0 = all fingers up |
| 12 | KEY | T→P | u8 mods (1 Ctrl, 2 Shift, 4 Alt), u16 Windows virtual-key code |
| 13 | STATUS | T→P | u8 battery %, u8 charging |
| 14 | PING | both | u32 t |
| 15 | PONG | both | u32 t (echo) |
| 20 | DISCOVER | T→P UDP | "TPD1" |
| 16 | ACK | P→T | u32 last seq, u32 pen/touch packets received this connection (every 1 s; every 400 ms while drawing) |
| 17 | PROBE | T→P UDP | u32 session, u32 nonce — checks that Wi-Fi pen packets reach the PC |
| 18 | PROBE_OK | P→T | u32 nonce (sent back over TCP) |
| 19 | FLAGS | T→P | u8: 1 app in front, 2 pen data is sent over TCP (Wi-Fi fallback) |
| 21 | DISCOVER_REPLY | P→T UDP | "TPR1", str pcName, str os, u16 tcpPort |
| 30 | LOG | T→P | str line (tablet log lines, shown in the PC Log) |
| 31 | BUTTONS | P→T | u8 n, n × (u8 enabled, str icon, str name) — the active profile's shortcut buttons |
| 32 | BUTTON | T→P | u8 index — a shortcut button was tapped; the PC sends that profile's keys |

x/y are 0–65535 across the tablet's active area, which matches the chosen monitor's aspect ratio.

## Safety rules
- Tablet repeats the last pen state every 40 ms while the pen is in range.
- PC lifts the pen if no pen packet arrives for 150 ms while in contact, and drops "in range" after 300 ms.
- Packets with an older `seq` or another `session` are discarded.
- Either side drops the session after 3 s of silence (PING every 500 ms).
- USB connections (loopback) skip pairing; Wi-Fi requires pairing once.

## Link health (0.2)
- The pen/touch `seq` counter belongs to one connection: it starts at 1 after every WELCOME. The PC also resyncs if a counter jumps by more than 2000.
- Wi-Fi: right after connecting, the tablet sends PROBE over UDP. No PROBE_OK within 1.5 s → it sends pen data over TCP instead (FLAGS bit 2). While drawing, if the ACK count stops rising for 1.5 s, it switches the same way.
- A tablet keeps sending wrong-session packets (over 30/s) → the PC drops that link so it reconnects cleanly.
- The tablet only shows "Connected" while the link is up; the PC shows "Connected · tablet app in background" when FLAGS bit 1 is clear.


## iPad page (1.1)
- The PC app also answers plain web requests on TCP 47821 and serves the iPad page (`pc/web`, packed into `pc/common/web_gen.h` by `tools/gen_web.py`).
- The page opens a WebSocket on the same port. Each binary WebSocket message is one protocol message (no u16 length prefix). Pen and touch data go over this link (there is no UDP from a browser).
- The WebSocket is only accepted when its `Origin` matches the page's own address, so other websites can't connect.
- A page always pairs, even from the PC itself: it is never treated as a USB connection.
- The page reports `os` as usual through HELLO; PCs report `"windows"`, `"linux"` or `"mac"` in WELCOME / DISCOVER_REPLY.
