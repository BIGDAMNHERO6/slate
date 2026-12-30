// Slate for iPad (beta): the tablet side of Slate as a web page, served by the Slate PC app.
// Speaks the same protocol as the Android app (see PROTOCOL.md), over a WebSocket to the PC app.
"use strict";

const VERSION = "1.2.0";
const T = { HELLO: 1, WELCOME: 2, PAIR_RESULT: 3, MONITOR: 4, PEN: 10, TOUCH: 11, KEY: 12, STATUS: 13, PING: 14, PONG: 15,
  ACK: 16, FLAGS: 19, LOG: 30, BUTTONS: 31, BUTTON: 32 };

// ---------------------------------------------------------------- storage (may be unavailable)

const store = {
  get(k, d) { try { const v = localStorage.getItem("slate." + k); return v === null ? d : v; } catch (e) { return d; } },
  set(k, v) { try { localStorage.setItem("slate." + k, v); } catch (e) { /* private mode */ } },
};

function randomHex(n) {
  const a = new Uint8Array(n / 2);
  (window.crypto || window.msCrypto).getRandomValues(a);
  return Array.from(a, (b) => b.toString(16).padStart(2, "0")).join("");
}

const prefs = {
  edge: store.get("edge", "right"),          // top / left / right
  gestures: store.get("gestures", "1") === "1",
  mode: store.get("mode", "auto"),           // auto / pen / touch
  lang: store.get("lang", ""),
};
function savePrefs() {
  store.set("edge", prefs.edge);
  store.set("gestures", prefs.gestures ? "1" : "0");
  store.set("mode", prefs.mode);
  store.set("lang", prefs.lang);
}

let deviceId = store.get("id", "");
if (!deviceId) { deviceId = "web-" + randomHex(16); store.set("id", deviceId); }

// ---------------------------------------------------------------- text

function pickLocale() {
  if (prefs.lang && STRINGS[prefs.lang]) return prefs.lang;
  for (const l of navigator.languages || [navigator.language || "en"]) {
    const s = String(l);
    if (s.startsWith("pt")) return "pt-BR";
    if (s.startsWith("zh")) return "zh-CN";
    const hit = LOCALES.find((x) => x.slice(0, 2) === s.slice(0, 2));
    if (hit) return hit;
  }
  return "en";
}
let locale = pickLocale();
function S(id, vars) {
  let t = (STRINGS[locale] && STRINGS[locale][id]) || STRINGS.en[id] || id;
  if (vars) for (const k in vars) t = t.split("{" + k + "}").join(String(vars[k]));
  return t;
}
const $ = (id) => document.getElementById(id);

// ---------------------------------------------------------------- connection

const net = {
  ws: null, state: "connecting",       // connecting / pairing / connected / reconnecting / message
  session: 0, seq: 0, pcName: "", monW: 16, monH: 9, monIndex: 1,
  buttons: [], everConnected: false, retryUntil: 0, pairCode: "", lastRecv: 0,
};

function send(bytes) {
  if (net.ws && net.ws.readyState === 1) net.ws.send(bytes);
}

class Writer {
  constructor(type) { this.b = [type]; }
  u8(v) { this.b.push(v & 255); return this; }
  i8(v) { this.b.push((v < 0 ? v + 256 : v) & 255); return this; }
  u16(v) { this.b.push(v & 255, (v >> 8) & 255); return this; }
  u32(v) { for (let i = 0; i < 4; i++) this.b.push((v >>> (8 * i)) & 255); return this; }
  str(s) { const e = new TextEncoder().encode(s); this.u16(e.length); for (const x of e) this.b.push(x); return this; }
  bytes() { return new Uint8Array(this.b); }
}

class Reader {
  constructor(buf) { this.d = new DataView(buf); this.i = 0; }
  u8() { return this.d.getUint8(this.i++); }
  u16() { const v = this.d.getUint16(this.i, true); this.i += 2; return v; }
  u32() { const v = this.d.getUint32(this.i, true); this.i += 4; return v; }
  str() { const n = this.u16(); const s = new TextDecoder().decode(new Uint8Array(this.d.buffer, this.i, n)); this.i += n; return s; }
}

function tokenKey() { return "token"; }  // storage is per PC already (the page comes from the PC's address)

function connect() {
  clearTimeout(connect.timer);
  if (net.ws) { try { net.ws.close(); } catch (e) { /* closed */ } }
  const ws = new WebSocket("ws://" + location.host + "/");
  ws.binaryType = "arraybuffer";
  net.ws = ws;
  if (net.state !== "reconnecting") setState("connecting");
  ws.onopen = () => {
    const name = /iPad|Macintosh/.test(navigator.userAgent) && "ontouchend" in document ? "iPad" : "Web tablet";
    send(new Writer(T.HELLO).u8(1).str(deviceId).str(name).str(store.get(tokenKey(), "")).bytes());
  };
  ws.onmessage = (ev) => onMessage(ev.data);
  ws.onclose = () => { if (net.ws === ws) onClosed(); };
  ws.onerror = () => { /* onclose follows */ };
}

function onClosed() {
  net.ws = null;
  liftAll(false);
  const now = Date.now();
  if (net.state === "pairing") { showMessage(S("pair.err.timeout")); return; }
  if (net.state === "message") return;
  if (net.state === "connected") { net.retryUntil = now + 10000; setState("reconnecting"); }
  if (net.state === "reconnecting" && now > net.retryUntil) { showMessage(S("conn.failed")); return; }
  if (net.state === "connecting" && !net.everConnected) {
    if (!net.retryUntil) net.retryUntil = now + 10000;
    if (now > net.retryUntil) { showMessage(S("pair.err.unreachable", { pc: location.hostname })); return; }
  }
  connect.timer = setTimeout(connect, 1000);
}

function onMessage(buf) {
  const r = new Reader(buf);
  const type = r.u8();
  net.lastRecv = Date.now();
  if (type === T.WELCOME) {
    const result = r.u8();
    const session = r.u32();
    net.pcName = r.str(); r.str();
    const code = r.str(); r.str();
    net.monW = r.u16() || 16; net.monH = r.u16() || 9; net.monIndex = r.u8();
    if (result === 0) { net.session = session; onConnected(); }
    else if (result === 1) { net.session = session; net.pairCode = code; setState("pairing"); }
    else if (result === 3) showMessage(S("webpad.wifioff"));
    else showMessage(S("webpad.busy"));
  } else if (type === T.PAIR_RESULT) {
    const ok = r.u8();
    const token = r.str();
    if (ok) { store.set(tokenKey(), token); onConnected(); }
    else showMessage(S("pair.err.declined"));
  } else if (type === T.MONITOR) {
    net.monW = r.u16() || 16; net.monH = r.u16() || 9; net.monIndex = r.u8();
    draw();
  } else if (type === T.BUTTONS) {
    const n = r.u8();
    net.buttons = [];
    for (let i = 0; i < n; i++) net.buttons.push({ enabled: r.u8() === 1, icon: r.str(), name: r.str(), index: i });
    draw();
  } else if (type === T.PING) {
    send(new Writer(T.PONG).u32(r.u32()).bytes());
  }
}

function onConnected() {
  const first = !net.everConnected;
  net.everConnected = true;
  net.retryUntil = 0;
  net.seq = 0;
  setState("connected");
  sendFlags();
  const hover = matchMedia("(hover: hover)").matches;
  send(new Writer(T.LOG).str("iPad page " + VERSION + " in " + browserName() + (hover ? ", pen hover supported" : "")).bytes());
  if (first) toast(S("webpad.connected", { pc: net.pcName }));
  maybeShowInstall();
}

function browserName() {
  const ua = navigator.userAgent;
  if (/CriOS/.test(ua)) return "Chrome";
  if (/FxiOS/.test(ua)) return "Firefox";
  if (/EdgiOS/.test(ua)) return "Edge";
  return standalone() ? "Home Screen app" : "Safari";
}

function sendFlags() { send(new Writer(T.FLAGS).u8(document.hidden ? 0 : 1).bytes()); }

function disconnect() {
  net.state = "message";
  if (net.ws) { const ws = net.ws; net.ws = null; ws.close(); }
  liftAll(false);
  showMessage(S("set.status.disconnected"));
}

// Keep-alive: the PC drops a silent tablet after 3 s.
setInterval(() => {
  if (net.state === "connected" || net.state === "pairing") send(new Writer(T.PING).u32(Date.now() >>> 0).bytes());
  // A connection that stops answering (Wi-Fi gone, PC asleep) is closed and retried.
  if (net.ws && net.state === "connected" && Date.now() - net.lastRecv > 4000) { net.ws.close(); }
}, 500);

document.addEventListener("visibilitychange", () => {
  if (document.hidden) { liftAll(true); sendFlags(); return; }
  sendFlags();
  if (!net.ws && (net.state === "connected" || net.state === "reconnecting" || net.state === "connecting")) {
    net.retryUntil = Date.now() + 10000;
    connect();
  }
});

// ---------------------------------------------------------------- screens

function setState(s) {
  net.state = s;
  for (const id of ["connecting", "pairing", "message"]) $(id).classList.remove("on");
  if (s === "connecting") { $("connecting-text").textContent = S("webpad.connecting"); $("connecting").classList.add("on"); }
  if (s === "pairing") {
    const c = net.pairCode.length === 6 ? net.pairCode.slice(0, 3) + " " + net.pairCode.slice(3) : net.pairCode;
    $("pair-title").textContent = S("pair.title", { pc: net.pcName });
    $("pair-code").textContent = S("pair.code", { code: c });
    $("pair-body").textContent = S("pair.body");
    $("pair-cancel").textContent = S("pair.btn.cancel");
    $("pairing").classList.add("on");
  }
  draw();
}

function showMessage(text) {
  net.state = "message";
  for (const id of ["connecting", "pairing"]) $(id).classList.remove("on");
  $("message-text").textContent = text;
  $("message-retry").textContent = S("conn.btn.retry");
  $("message").classList.add("on");
  draw();
}

$("message-retry").onclick = () => {
  $("message").classList.remove("on");
  net.retryUntil = Date.now() + 10000;
  net.state = "connecting";
  connect();
};
$("pair-cancel").onclick = () => {
  net.state = "message";
  if (net.ws) net.ws.close();
  showMessage(S("pair.err.declined"));
};

function standalone() { return navigator.standalone === true || matchMedia("(display-mode: standalone)").matches; }

function maybeShowInstall() {
  if (standalone() || store.get("installSeen", "") === "1") return;
  $("install-title").textContent = S("webpad.install.title");
  $("install-body").textContent = S("webpad.install.body");
  $("install-tip").textContent = S("webpad.tip.autolock");
  $("install-ok").textContent = S("webpad.install.later");
  $("install").classList.add("on");
}
$("install-ok").onclick = () => { store.set("installSeen", "1"); $("install").classList.remove("on"); };

let toastText = "", toastUntil = 0;
function toast(t) {
  toastText = t; toastUntil = Date.now() + 3500;
  draw();
  setTimeout(draw, 3600);
}

// ---------------------------------------------------------------- settings

function svgIcon(id, size, color) {
  const paths = (ICONS[id] || []).map((d) => `<path d="${d}"/>`).join("");
  return `<svg width="${size}" height="${size}" viewBox="0 0 24 24" fill="none" stroke="${color}" stroke-width="2" ` +
    `stroke-linecap="round" stroke-linejoin="round">${paths}</svg>`;
}

function segmented(el, options, current, onPick) {
  el.innerHTML = "";
  for (const [value, label] of options) {
    const b = document.createElement("button");
    b.textContent = label;
    if (value === current) b.classList.add("on");
    b.onclick = () => onPick(value);
    el.appendChild(b);
  }
}

function openSettings() {
  liftAll(true);
  fillSettings();
  $("settings").classList.add("on");
}

function fillSettings() {
  $("set-back").innerHTML = svgIcon("back", 22, "#E6E6EA");
  $("set-back").setAttribute("aria-label", S("set.back.a11y"));
  $("set-title").textContent = S("set.title");
  $("set-status").textContent = net.state === "connected"
    ? S("set.status.connected", { pc: net.pcName, net: S("net.wifi") }) : S("set.status.disconnected");
  $("set-input").textContent = S("set.input.section");
  segmented($("set-mode"), [["auto", S("set.mode.auto")], ["pen", S("set.mode.pen")], ["touch", S("set.mode.touch")]], prefs.mode,
    (v) => { prefs.mode = v; savePrefs(); fillSettings(); });
  $("set-mode-hint").textContent = S("set.mode." + prefs.mode + ".hint");
  $("set-gestures-section").textContent = S("set.gestures.section");
  $("set-gestures-label").textContent = S("set.gestures.label");
  $("set-gestures").classList.toggle("on", prefs.gestures);
  $("set-gestures").setAttribute("aria-pressed", String(prefs.gestures));
  $("set-gestures").onclick = () => { prefs.gestures = !prefs.gestures; savePrefs(); fillSettings(); };
  $("set-gestures-hint").textContent = S("set.gestures.hint");
  $("set-buttons-section").textContent = S("set.buttons.section") + " · " + S("set.buttons.position");
  segmented($("set-edge"), [["top", S("set.buttons.top")], ["left", S("set.buttons.left")], ["right", S("set.buttons.right")]],
    prefs.edge, (v) => { prefs.edge = v; savePrefs(); fillSettings(); draw(); });
  $("set-buttons-note").textContent = S("set.buttons.pcnote");
  $("set-language-label").textContent = S("set.language.label");
  const sel = $("set-language");
  sel.innerHTML = "";
  const opts = [["", S("set.language.system")]].concat(LOCALES.map((l) => [l, NATIVE_NAMES[l]]));
  for (const [v, label] of opts) {
    const o = document.createElement("option");
    o.value = v; o.textContent = label;
    if (v === prefs.lang) o.selected = true;
    sel.appendChild(o);
  }
  sel.onchange = () => { prefs.lang = sel.value; savePrefs(); locale = pickLocale(); fillSettings(); draw(); };
  $("set-disconnect").textContent = S("webpad.disconnect");
  $("set-autolock").textContent = S("webpad.tip.autolock");
  $("set-footer").textContent = S("set.footer.about", { version: VERSION });
}

$("set-back").onclick = () => { $("settings").classList.remove("on"); draw(); };
$("set-disconnect").onclick = () => { $("settings").classList.remove("on"); disconnect(); };

// ---------------------------------------------------------------- layout and drawing

const canvas = $("pad");
const ctx = canvas.getContext("2d");
const geo = { k: 1, active: { x: 0, y: 0, w: 1, h: 1 }, segs: [], pill: null, settings: null, slots: [] };

function layout() {
  const W = window.innerWidth, H = window.innerHeight;
  const k = Math.min(W / 1000, H / 600);
  geo.k = k;
  geo.slots = net.buttons.filter((b) => b.enabled && b.icon);
  const n = geo.slots.length;
  let L = 64 * k, R = 64 * k, Tp = 78 * k, B = 40 * k;
  if (n > 0 && prefs.edge === "left") L = 92 * k;
  if (n > 0 && prefs.edge === "right") R = 92 * k;
  const aw0 = W - L - R, ah0 = H - Tp - B;
  const ratio = net.monW / net.monH;
  const aw = Math.min(aw0, ah0 * ratio), ah = aw / ratio;
  geo.active = { x: L + (aw0 - aw) / 2, y: Tp + (ah0 - ah) / 2, w: aw, h: ah };
  geo.segs = [];
  const segLong = 60 * k, segShort = 44 * k;
  if (n > 0) {
    if (prefs.edge === "top") {
      const w = segLong * n;
      geo.pill = { x: W / 2 - w / 2, y: 18 * k, w, h: segShort };
      for (let i = 0; i < n; i++) geo.segs.push({ x: geo.pill.x + i * segLong, y: geo.pill.y, w: segLong, h: segShort });
    } else {
      const h = segLong * n;
      const x = prefs.edge === "left" ? 22 * k : W - 22 * k - segShort;
      geo.pill = { x, y: H / 2 - h / 2, w: segShort, h };
      for (let i = 0; i < n; i++) geo.segs.push({ x, y: geo.pill.y + i * segLong, w: segShort, h: segLong });
    }
  } else {
    geo.pill = null;
  }
  geo.settings = { x: W - 18 * k - 44 * k, y: 18 * k, w: 44 * k, h: 44 * k };
}

function resize() {
  const dpr = window.devicePixelRatio || 1;
  canvas.width = Math.round(window.innerWidth * dpr);
  canvas.height = Math.round(window.innerHeight * dpr);
  ctx.setTransform(dpr, 0, 0, dpr, 0, 0);
  draw();
}
window.addEventListener("resize", resize);

const pathCache = {};
function drawIcon(id, x, y, size, color) {
  const paths = pathCache[id] || (pathCache[id] = (ICONS[id] || []).map((d) => new Path2D(d)));
  ctx.save();
  ctx.translate(x, y);
  ctx.scale(size / 24, size / 24);
  ctx.strokeStyle = color;
  ctx.lineWidth = 2;
  ctx.lineCap = "round";
  ctx.lineJoin = "round";
  for (const p of paths) ctx.stroke(p);
  ctx.restore();
}

function roundRect(x, y, w, h, r) {
  ctx.beginPath();
  ctx.moveTo(x + r, y);
  ctx.arcTo(x + w, y, x + w, y + h, r);
  ctx.arcTo(x + w, y + h, x, y + h, r);
  ctx.arcTo(x, y + h, x, y, r);
  ctx.arcTo(x, y, x + w, y, r);
  ctx.closePath();
}

function ratioLabel(w, h) {
  const common = [[16, 9], [16, 10], [21, 9], [32, 9], [4, 3], [3, 2], [5, 4]];
  for (const [a, b] of common) if (Math.abs(w / h - a / b) < 0.02) return a + ":" + b;
  const g = (x, y) => (y ? g(y, x % y) : x);
  const d = g(w, h);
  if (w / d <= 32 && h / d <= 32) return w / d + ":" + h / d;
  // an odd shape (a custom area): 1.52:1 or 1:1.52
  return w >= h ? (w / h).toFixed(2) + ":1" : "1:" + (h / w).toFixed(2);
}

let pressedSeg = -1, pressedUntil = 0, drawQueued = false;
function draw() {
  if (drawQueued) return;
  drawQueued = true;
  requestAnimationFrame(() => { drawQueued = false; paint(); });
}

function paint() {
  layout();
  const W = window.innerWidth, H = window.innerHeight, k = geo.k, a = geo.active;
  ctx.fillStyle = "#131316";
  ctx.fillRect(0, 0, W, H);
  ctx.textBaseline = "alphabetic";

  // status corner (top-left)
  const sy = 40 * k;
  let x = 22 * k;
  const reconnecting = net.state === "reconnecting";
  ctx.globalAlpha = reconnecting ? 0.9 : 0.55;
  ctx.fillStyle = reconnecting ? "#F2B14C" : net.state === "connected" ? "#3FCF8E" : "#5E5E67";
  ctx.beginPath(); ctx.arc(x + 3.5 * k, sy, 3.5 * k, 0, Math.PI * 2); ctx.fill();
  x += 14 * k;
  ctx.font = `500 ${10 * k}px -apple-system, sans-serif`;
  ctx.fillStyle = reconnecting ? "#F2B14C" : "#B5B5BD";
  ctx.fillText(reconnecting ? S("surf.status.reconnecting") : S("surf.status.wifi"), x, sy + 3.5 * k);
  ctx.globalAlpha = 1;

  // settings (top-right)
  const st = geo.settings;
  drawIcon("settings", st.x + st.w / 2 - 9 * k, st.y + st.h / 2 - 9 * k, 18 * k, "#5E5E67");

  // shortcut buttons
  if (geo.pill) {
    const p = geo.pill, r = Math.min(p.w, p.h) / 2;
    ctx.fillStyle = "#18181C";
    roundRect(p.x, p.y, p.w, p.h, r); ctx.fill();
    ctx.strokeStyle = "#222227"; ctx.lineWidth = Math.max(1, k); ctx.stroke();
    const now = Date.now();
    const vertical = prefs.edge !== "top";
    for (let i = 0; i < geo.segs.length; i++) {
      const s = geo.segs[i];
      const pressed = i === pressedSeg && now < pressedUntil;
      if (pressed) {
        ctx.save(); roundRect(p.x, p.y, p.w, p.h, r); ctx.clip();
        ctx.fillStyle = "#26262E"; ctx.fillRect(s.x, s.y, s.w, s.h);
        ctx.restore();
      }
      if (i > 0) {
        ctx.fillStyle = "#26262C";
        if (vertical) ctx.fillRect(s.x, s.y, s.w, Math.max(1, k)); else ctx.fillRect(s.x, s.y, Math.max(1, k), s.h);
      }
      drawIcon(geo.slots[i].icon, s.x + s.w / 2 - 9 * k, s.y + s.h / 2 - 9 * k, 18 * k, pressed ? "#E6E6EA" : "#7C7C86");
    }
    if (now < pressedUntil) setTimeout(draw, pressedUntil - now + 10);
  }

  // dot grid: tiles fit exactly so no dot is cut at an edge
  const cols = Math.max(1, Math.round(a.w / (26 * k))), rows = Math.max(1, Math.round(a.h / (26 * k)));
  const tw = a.w / cols, th = a.h / rows, dr = 1.15 * k;
  ctx.fillStyle = "#3A3A42";
  ctx.beginPath();
  for (let i = 0; i < cols; i++)
    for (let j = 0; j < rows; j++) {
      const cx = a.x + tw * (i + 0.5), cy = a.y + th * (j + 0.5);
      ctx.moveTo(cx + dr, cy); ctx.arc(cx, cy, dr, 0, Math.PI * 2);
    }
  ctx.fill();

  // corner marks
  ctx.strokeStyle = "#4A4A53"; ctx.lineWidth = 1.5 * k; ctx.lineCap = "butt";
  const o = 6 * k, m = 14 * k;
  const corner = (cx, cy, dx, dy) => { ctx.beginPath(); ctx.moveTo(cx, cy + dy); ctx.lineTo(cx, cy); ctx.lineTo(cx + dx, cy); ctx.stroke(); };
  corner(a.x - o, a.y - o, m, m);
  corner(a.x + a.w + o, a.y - o, -m, m);
  corner(a.x - o, a.y + a.h + o, m, -m);
  corner(a.x + a.w + o, a.y + a.h + o, -m, -m);

  // monitor label, barely visible
  ctx.font = `${10 * k}px -apple-system, sans-serif`;
  ctx.textAlign = "center";
  ctx.fillStyle = "#E6E6EA";
  ctx.globalAlpha = 0.18;
  const ratio = ratioLabel(net.monW, net.monH);
  ctx.fillText(net.monIndex === 0 ? S("surf.area", { ratio }) : S("surf.monitor", { n: net.monIndex, ratio }), W / 2, H - 12 * k);
  // first-time hint
  if (!seenPen && net.state === "connected") {
    ctx.globalAlpha = 0.35;
    ctx.font = `${13 * k}px -apple-system, sans-serif`;
    ctx.fillText(S("webpad.hint"), a.x + a.w / 2, a.y + a.h / 2);
  }
  ctx.globalAlpha = 1;

  // finger rings during a gesture
  if (gestureOn) {
    for (const t of touches.values()) {
      ctx.fillStyle = "rgba(76,155,255,0.12)";
      ctx.beginPath(); ctx.arc(t.cx, t.cy, 26 * k, 0, Math.PI * 2); ctx.fill();
      ctx.strokeStyle = "rgba(120,180,255,0.5)"; ctx.lineWidth = 1.5 * k;
      ctx.stroke();
    }
  }

  // toast
  if (Date.now() < toastUntil && toastText) {
    ctx.font = `${14 * k}px -apple-system, sans-serif`;
    const tw2 = ctx.measureText(toastText).width + 40 * k, thh = 40 * k;
    const tx = W / 2 - tw2 / 2, ty = H - 70 * k;
    ctx.fillStyle = "rgba(28,28,33,0.94)";
    roundRect(tx, ty, tw2, thh, thh / 2); ctx.fill();
    ctx.fillStyle = "#E6E6EA";
    ctx.textBaseline = "middle";
    ctx.fillText(toastText, W / 2, ty + thh / 2);
    ctx.textBaseline = "alphabetic";
  }
  ctx.textAlign = "left";
}

// ---------------------------------------------------------------- input

let seenPen = store.get("seenPen", "") === "1";
const pen = { inRange: false, contact: false, barrel: false, eraser: false, x: 0, y: 0, pressure: 0, tiltX: 127, tiltY: 127, id: -1 };
let lastPenContact = 0;
const touches = new Map();   // pointerId -> { x, y, cx, cy }
let gestureOn = false, uiCapture = null;
const touchPenIds = new Set();   // pointer ids that belong to a real pen

function inside(r, x, y) { return r && x >= r.x && y >= r.y && x < r.x + r.w && y < r.y + r.h; }
function toActive(cx, cy) {
  const a = geo.active;
  return [Math.min(1, Math.max(0, (cx - a.x) / a.w)), Math.min(1, Math.max(0, (cy - a.y) / a.h))];
}
function connected() { return net.state === "connected" && net.ws && !overlayOpen(); }
function overlayOpen() { return document.querySelector(".overlay.on") !== null; }

function sendPen() {
  if (net.state !== "connected") return;
  const f = (pen.inRange ? 1 : 0) | (pen.contact ? 2 : 0) | (pen.barrel ? 4 : 0) | (pen.eraser ? 8 : 0);
  send(new Writer(T.PEN).u32(net.session).u32(++net.seq).u8(f)
    .u16(Math.round(pen.x * 65535)).u16(Math.round(pen.y * 65535)).u16(Math.round(pen.pressure * 65535))
    .i8(pen.tiltX).i8(pen.tiltY).bytes());
}

function sendTouch() {
  if (net.state !== "connected") return;
  const w = new Writer(T.TOUCH).u32(net.session).u32(++net.seq);
  const list = gestureOn ? Array.from(touches.entries()).slice(0, 10) : [];
  w.u8(list.length);
  for (const [id, t] of list) w.u8(id & 255).u16(Math.round(t.x * 65535)).u16(Math.round(t.y * 65535));
  send(w.bytes());
}

function liftAll(sendIt) {
  if (pen.inRange || pen.contact) {
    pen.inRange = pen.contact = pen.barrel = false;
    pen.pressure = 0;
    if (sendIt) sendPen();
  }
  if (gestureOn) {
    gestureOn = false;
    touches.clear();
    if (sendIt) sendTouch();
  }
  touches.clear();
  uiCapture = null;
}

// The PC lifts the pen if it hears nothing for 300 ms: repeat the last state while the pen is near.
setInterval(() => { if (pen.inRange && connected()) sendPen(); }, 40);

function penFrom(e, contact) {
  const [x, y] = toActive(e.clientX, e.clientY);
  pen.x = x; pen.y = y;
  pen.inRange = true;
  pen.contact = contact;
  pen.pressure = contact ? (e.pointerType === "pen" ? Math.max(0.001, e.pressure || 0) : 1) : 0;
  const tx = e.tiltX, ty = e.tiltY;
  pen.tiltX = e.pointerType === "pen" && (tx || ty) ? Math.round(Math.max(-90, Math.min(90, tx))) : 127;
  pen.tiltY = e.pointerType === "pen" && (tx || ty) ? Math.round(Math.max(-90, Math.min(90, ty))) : 127;
  pen.barrel = (e.buttons & 2) !== 0;
  pen.eraser = (e.buttons & 32) !== 0;
}

// Fingers draw only in Touch mode, or in Auto mode until a pen has been seen.
function fingerDraws() { return prefs.mode === "touch" || (prefs.mode === "auto" && !seenPen); }

function uiTarget(x, y) {
  if (inside(geo.settings, x, y)) return { kind: "settings" };
  for (let i = 0; i < geo.segs.length; i++) if (inside(geo.segs[i], x, y)) return { kind: "button", i };
  return null;
}

function tapUi(t) {
  if (t.kind === "settings") { openSettings(); return; }
  const b = geo.slots[t.i];
  pressedSeg = t.i; pressedUntil = Date.now() + 180;
  draw();
  if (b && connected()) send(new Writer(T.BUTTON).u8(b.index).bytes());
}

canvas.addEventListener("pointerdown", (e) => {
  e.preventDefault();
  if (overlayOpen()) return;
  const ui = uiTarget(e.clientX, e.clientY);
  if (e.pointerType === "pen") {
    touchPenIds.add(e.pointerId);
    if (!seenPen) {
      seenPen = true; store.set("seenPen", "1");
      if (prefs.mode === "auto") toast(S("surf.toast.penfound"));
    }
    if (ui && !pen.contact) { uiCapture = ui; return; }
    if (prefs.mode === "touch") return;
    if (gestureOn) { gestureOn = false; touches.clear(); sendTouch(); }  // the pen touching ends a gesture
    penFrom(e, true);
    pen.id = e.pointerId;
    lastPenContact = Date.now();
    canvas.setPointerCapture(e.pointerId);
    sendPen();
    return;
  }
  // finger (or mouse when testing on a computer)
  if (ui && touches.size === 0) { uiCapture = ui; return; }
  if (Date.now() - lastPenContact < 300 || pen.contact) return;  // palm while drawing
  touches.set(e.pointerId, { x: 0, y: 0, cx: e.clientX, cy: e.clientY });
  const [x, y] = toActive(e.clientX, e.clientY);
  touches.get(e.pointerId).x = x; touches.get(e.pointerId).y = y;
  canvas.setPointerCapture(e.pointerId);
  if (touches.size >= 2 && prefs.gestures) {
    // A second finger turns finger drawing into a gesture.
    if (pen.inRange && !touchPenIds.has(pen.id)) { pen.inRange = pen.contact = false; pen.pressure = 0; sendPen(); pen.id = -1; }
    gestureOn = true;
    sendTouch();
    draw();
  } else if (touches.size === 1 && fingerDraws()) {
    if (!store.get("toastTouch", "")) { store.set("toastTouch", "1"); toast(S("surf.toast.touchmode")); }
    penFrom(e, true);
    pen.id = e.pointerId;
    sendPen();
  }
}, { passive: false });

canvas.addEventListener("pointerover", (e) => { if (e.pointerType === "pen") touchPenIds.add(e.pointerId); });

canvas.addEventListener("pointermove", (e) => {
  e.preventDefault();
  if (overlayOpen() || uiCapture) return;
  if (e.pointerType === "pen") {
    touchPenIds.add(e.pointerId);
    if (prefs.mode === "touch") return;
    const events = e.getCoalescedEvents ? e.getCoalescedEvents() : [e];
    for (const ev of events.length ? events : [e]) {
      const contact = (ev.buttons & 1) !== 0;
      if (!contact && inside(geo.settings, ev.clientX, ev.clientY)) continue;
      penFrom(ev, contact);
      pen.id = e.pointerId;
      if (contact) lastPenContact = Date.now();
      sendPen();
    }
    return;
  }
  const t = touches.get(e.pointerId);
  if (!t) return;
  const [x, y] = toActive(e.clientX, e.clientY);
  t.x = x; t.y = y; t.cx = e.clientX; t.cy = e.clientY;
  if (gestureOn) { sendTouch(); draw(); }
  else if (touches.size === 1 && fingerDraws() && pen.id === e.pointerId && pen.contact) { penFrom(e, true); sendPen(); }
}, { passive: false });

function pointerEnd(e, cancelled) {
  if (uiCapture) {
    const ui = uiTarget(e.clientX, e.clientY);
    const was = uiCapture;
    uiCapture = null;
    if (!cancelled && ui && ui.kind === was.kind && ui.i === was.i) tapUi(ui);
    return;
  }
  if (e.pointerType === "pen" || (pen.id === e.pointerId && pen.contact)) {
    if (pen.id !== e.pointerId) return;
    pen.contact = false;
    pen.pressure = 0;
    // After lifting, a pen that can hover stays in range until it leaves; a finger leaves now.
    if (e.pointerType !== "pen" || cancelled) pen.inRange = false;
    sendPen();
    if (e.pointerType !== "pen") { pen.id = -1; touches.delete(e.pointerId); }
    return;
  }
  if (touches.delete(e.pointerId)) {
    if (gestureOn) {
      if (touches.size < 2) { gestureOn = false; touches.clear(); }
      sendTouch();
      draw();
    }
  }
}
canvas.addEventListener("pointerup", (e) => { e.preventDefault(); pointerEnd(e, false); }, { passive: false });
canvas.addEventListener("pointercancel", (e) => pointerEnd(e, true));
canvas.addEventListener("pointerleave", (e) => {
  if (e.pointerType === "pen" && pen.id === e.pointerId && !pen.contact && pen.inRange) {
    pen.inRange = false;
    sendPen();
  }
});

// Stop Safari's own pinch-zoom, double-tap zoom, scrolling and text selection.
for (const ev of ["gesturestart", "gesturechange", "gestureend", "dblclick", "contextmenu", "selectstart"])
  document.addEventListener(ev, (e) => e.preventDefault(), { passive: false });
document.addEventListener("touchmove", (e) => { if (!e.target.closest || !e.target.closest("#settings .card")) e.preventDefault(); }, { passive: false });
document.addEventListener("touchstart", (e) => { if (e.target === canvas) e.preventDefault(); }, { passive: false });

// ---------------------------------------------------------------- start

document.documentElement.lang = locale;
resize();
connect();
