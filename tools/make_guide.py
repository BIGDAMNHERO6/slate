"""Slate User Guide (1.2): a PDF with a clickable contents page and bookmarks."""
from reportlab.lib.pagesizes import letter
from reportlab.lib.units import inch
from reportlab.lib import colors
from reportlab.lib.styles import ParagraphStyle
from reportlab.lib.enums import TA_LEFT, TA_CENTER
from reportlab.pdfbase import pdfmetrics
from reportlab.pdfbase.ttfonts import TTFont
from reportlab.platypus import (BaseDocTemplate, PageTemplate, Frame, Paragraph, Spacer, Image, PageBreak,
                                Table, TableStyle, KeepTogether, Flowable, CondPageBreak)
from reportlab.platypus.tableofcontents import TableOfContents
from reportlab.graphics.shapes import Drawing, Rect, String, Line
from PIL import Image as PILImage

# Run from the repo root: python3 tools/make_guide.py /path/to/Roboto/static/  (the full Roboto fonts)
import os, sys
ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
F = (sys.argv[1] if len(sys.argv) > 1 else "/tmp/fonts/Roboto/static") + "/"
pdfmetrics.registerFont(TTFont("Roboto", F + "Roboto-Regular.ttf"))
pdfmetrics.registerFont(TTFont("Roboto-Medium", F + "Roboto-Medium.ttf"))
pdfmetrics.registerFont(TTFont("Roboto-Bold", F + "Roboto-Bold.ttf"))
pdfmetrics.registerFont(TTFont("Roboto-Italic", F + "Roboto-Italic.ttf"))
pdfmetrics.registerFontFamily("Roboto", normal="Roboto", bold="Roboto-Bold", italic="Roboto-Italic", boldItalic="Roboto-Bold")

INK = colors.HexColor("#16161A")
TEXT2 = colors.HexColor("#4A4A55")
MUTED = colors.HexColor("#8A8A93")
ACCENT = colors.HexColor("#1F6FE0")
LINE = colors.HexColor("#E2E2E8")
TIPBG = colors.HexColor("#EEF4FD")
WARNBG = colors.HexColor("#FDF3E7")
WARNLINE = colors.HexColor("#E0A050")

IMG = ROOT + "/docs/guide/"
DOCIMG = ROOT + "/docs/images/"

body = ParagraphStyle("body", fontName="Roboto", fontSize=11, leading=16, textColor=INK, spaceAfter=7)
small = ParagraphStyle("small", parent=body, fontSize=9.5, leading=13, textColor=TEXT2, spaceAfter=4)
cap = ParagraphStyle("cap", parent=small, alignment=TA_CENTER, textColor=MUTED, spaceBefore=4, spaceAfter=12)
h1 = ParagraphStyle("h1", fontName="Roboto-Bold", fontSize=22, leading=27, textColor=INK, spaceAfter=4)
kicker = ParagraphStyle("kicker", fontName="Roboto-Medium", fontSize=9.5, leading=12, textColor=ACCENT, spaceAfter=2)
h2 = ParagraphStyle("h2", fontName="Roboto-Bold", fontSize=13.5, leading=18, textColor=INK, spaceBefore=12, spaceAfter=5)
step = ParagraphStyle("step", parent=body, leftIndent=22, firstLineIndent=0, spaceAfter=5)
bullet = ParagraphStyle("bullet", parent=body, leftIndent=16, bulletIndent=4, spaceAfter=4)
q = ParagraphStyle("q", parent=body, fontName="Roboto-Bold", spaceBefore=8, spaceAfter=3)

story = []
section_no = [0]


class Bookmark(Flowable):
    """Zero-size marker: a link target, an outline entry and a contents line."""
    def __init__(self, key, title, level=0):
        super().__init__()
        self.key, self.title, self.level = key, title, level
        self.width = self.height = 0

    def draw(self):
        c = self.canv
        c.bookmarkPage(self.key)
        c.addOutlineEntry(self.title, self.key, level=self.level, closed=False)


def section(key, title, intro=None):
    section_no[0] += 1
    n = section_no[0]
    if n == 1:
        story.append(PageBreak())
    else:
        story.append(CondPageBreak(3.2 * inch))
        story.append(Spacer(1, 22))
    story.append(Bookmark(key, f"{n}. {title}"))
    story.append(Paragraph(f"SECTION {n}", kicker))
    p = Paragraph(title, h1)
    p._toc = (0, f"{n}.&nbsp;&nbsp;{title}", key)
    story.append(p)
    rule = Table([[""]], colWidths=[6.5 * inch], rowHeights=[2])
    rule.setStyle(TableStyle([("LINEABOVE", (0, 0), (-1, -1), 2, ACCENT)]))
    story.append(Spacer(1, 4))
    story.append(rule)
    story.append(Spacer(1, 8))
    if intro:
        story.append(Paragraph(intro, body))


sub_no = [0]


def sub(title, key=None):
    sub_no[0] += 1
    key = key or f"sub{sub_no[0]}"
    story.append(CondPageBreak(1.1 * inch))
    story.append(Bookmark(key, title, level=1))
    p = Paragraph(title, h2)
    p._toc = (1, title, key)
    story.append(p)


def para(t, style=body):
    story.append(Paragraph(t, style))


def steps(items):
    for i, t in enumerate(items, 1):
        story.append(Paragraph(f"<font name='Roboto-Bold' color='#1F6FE0'>{i}.</font>&nbsp;&nbsp;{t}",
                               ParagraphStyle("s", parent=step, firstLineIndent=-16, leftIndent=22)))


def bullets(items):
    for t in items:
        story.append(Paragraph(t, bullet, bulletText="•"))


def box(t, kind="tip"):
    bg, line, label = (TIPBG, ACCENT, "Tip") if kind == "tip" else (WARNBG, WARNLINE, "Important")
    p = Paragraph(f"<font name='Roboto-Bold'>{label}:</font> {t}", ParagraphStyle("bx", parent=body, spaceAfter=0))
    tb = Table([[p]], colWidths=[6.5 * inch])
    tb.setStyle(TableStyle([("BACKGROUND", (0, 0), (-1, -1), bg), ("LINEBEFORE", (0, 0), (0, -1), 3, line),
                            ("LEFTPADDING", (0, 0), (-1, -1), 12), ("RIGHTPADDING", (0, 0), (-1, -1), 12),
                            ("TOPPADDING", (0, 0), (-1, -1), 9), ("BOTTOMPADDING", (0, 0), (-1, -1), 9)]))
    story.append(Spacer(1, 4))
    story.append(tb)
    story.append(Spacer(1, 10))


def picture(path, width_in, caption=None):
    w, h = PILImage.open(path).size
    width = width_in * inch
    im = Image(path, width=width, height=width * h / w)
    parts = [im]
    if caption:
        parts.append(Paragraph(caption, cap))
    story.append(KeepTogether(parts))


def area_diagram():
    """A monitor with a custom area over the canvas, and the tablet taking the same shape."""
    d = Drawing(6.5 * inch, 2.45 * inch)
    # monitor
    mx, my, mw, mh = 4, 44, 220, 126
    d.add(Rect(mx, my, mw, mh, fillColor=colors.HexColor("#1E1E24"), strokeColor=colors.HexColor("#3A3A44"), strokeWidth=1))
    d.add(Rect(mx + 105, my - 18, 40, 18, fillColor=colors.HexColor("#3A3A44"), strokeColor=None))
    d.add(Rect(mx + 85, my - 22, 80, 5, fillColor=colors.HexColor("#3A3A44"), strokeColor=None))
    # app window with a canvas
    d.add(Rect(mx + 14, my + 12, mw - 28, mh - 24, fillColor=colors.HexColor("#2A2A31"), strokeColor=None))
    d.add(Rect(mx + 14, my + mh - 24, mw - 28, 12, fillColor=colors.HexColor("#33333B"), strokeColor=None))
    cx, cy, cw, ch = mx + 55, my + 20, 106, 80
    d.add(Rect(cx, cy, cw, ch, fillColor=colors.HexColor("#F4F4F0"), strokeColor=None))
    d.add(Rect(cx - 2, cy - 2, cw + 4, ch + 4, fillColor=None, strokeColor=colors.HexColor("#4C9BFF"), strokeWidth=2.5))
    d.add(String(cx + cw / 2, cy + ch / 2 - 4, "Custom area", fontName="Roboto-Medium", fontSize=10,
                 fillColor=colors.HexColor("#1F6FE0"), textAnchor="middle"))
    d.add(String(mx + mw / 2, 4, "Your PC screen", fontName="Roboto", fontSize=9.5, fillColor=MUTED, textAnchor="middle"))
    # arrow
    ax = mx + mw + 22
    d.add(Line(ax, my + mh / 2, ax + 70, my + mh / 2, strokeColor=ACCENT, strokeWidth=2))
    d.add(Line(ax + 70, my + mh / 2, ax + 62, my + mh / 2 + 6, strokeColor=ACCENT, strokeWidth=2))
    d.add(Line(ax + 70, my + mh / 2, ax + 62, my + mh / 2 - 6, strokeColor=ACCENT, strokeWidth=2))
    d.add(String(ax + 35, my + mh / 2 + 10, "same shape", fontName="Roboto", fontSize=9, fillColor=TEXT2, textAnchor="middle"))
    # tablet
    tx, ty, tw, th = ax + 90, 42, 140, 112
    d.add(Rect(tx, ty, tw, th, rx=8, ry=8, fillColor=colors.HexColor("#1A1A1F"), strokeColor=colors.HexColor("#3A3A44"), strokeWidth=1))
    sx, sy, sw, sh = tx + 8, ty + 8, tw - 16, th - 16
    d.add(Rect(sx, sy, sw, sh, fillColor=colors.HexColor("#2A2E3A"), strokeColor=None))
    aw = sh * cw / ch
    if aw > sw:
        aw = sw
    ah = aw * ch / cw
    d.add(Rect(sx + (sw - aw) / 2, sy + (sh - ah) / 2, aw, ah, fillColor=colors.HexColor("#3A4F72"),
               strokeColor=colors.HexColor("#4C9BFF"), strokeWidth=1.2))
    d.add(String(tx + tw / 2, 4, "Your tablet", fontName="Roboto", fontSize=9.5, fillColor=MUTED, textAnchor="middle"))
    story.append(Spacer(1, 6))
    story.append(d)
    story.append(Paragraph("The pen only moves inside the area you choose, and the tablet's drawing space takes the same shape.", cap))


# ------------------------------------------------------------------ cover
story.append(Spacer(1, 1.6 * inch))
story.append(Paragraph("SLATE 1.2", ParagraphStyle("ck", parent=kicker, fontSize=12, leading=16)))
story.append(Paragraph("User Guide", ParagraphStyle("ct", parent=h1, fontSize=40, leading=46, spaceAfter=10)))
story.append(Paragraph("A simpler way to draw.", ParagraphStyle("cs", parent=body, fontSize=16, leading=22, textColor=TEXT2)))
story.append(Spacer(1, 0.35 * inch))
story.append(Paragraph("Turn your Android tablet into a screenless drawing tablet for your PC: draw on the tablet "
                       "while you look at your monitor, just like a Wacom or XP-Pen.",
                       ParagraphStyle("cb", parent=body, fontSize=12, leading=18, textColor=TEXT2)))
story.append(Spacer(1, 0.4 * inch))
picture(DOCIMG + "tablet.jpg", 6.5)
story.append(Spacer(1, 0.4 * inch))
story.append(Paragraph("Made by Sam · Free and open source under GPL-3.0 · bigdamnhero6.itch.io/slate-tablet",
                       ParagraphStyle("cf", parent=small, textColor=MUTED)))

# ------------------------------------------------------------------ contents
story.append(PageBreak())
story.append(Bookmark("contents", "Contents"))
story.append(Paragraph("Contents", h1))
story.append(Paragraph("Click any topic to jump to it. Each page has a <font color='#1F6FE0'>Contents</font> link at the "
                       "bottom to come back here.", ParagraphStyle("ci", parent=body, textColor=TEXT2, spaceAfter=14)))
toc = TableOfContents()
toc.dotsMinLevel = 0
toc.levelStyles = [
    ParagraphStyle("t0", fontName="Roboto-Bold", fontSize=11.5, leading=15, textColor=INK, spaceBefore=8, leftIndent=0),
    ParagraphStyle("t1", fontName="Roboto", fontSize=10, leading=13.5, textColor=TEXT2, leftIndent=22, spaceBefore=1),
]
story.append(toc)

# ------------------------------------------------------------------ 1
section("start", "Before you start", "Here's what you need to use Slate.")
bullets([
    "<b>A PC.</b> Windows 10 (October 2018 Update) or later. Linux works too, in beta.",
    "<b>An Android tablet</b> running Android 8 or later. Tablets with an active stylus, like a Samsung Galaxy Tab "
    "with an S Pen, give you pressure and hover. A basic stylus or your finger can still draw, just without pressure.",
    "<b>A way to connect them.</b> Either the same Wi-Fi network for both, or a USB cable.",
    "<b>A drawing app</b> that supports Windows Ink, like Photoshop, Krita, Clip Studio Paint, Affinity or MediBang.",
])
para("Slate has two parts: the <b>PC app</b>, which turns what you draw into real pen input on your computer, and the "
     "<b>tablet app</b>, which you draw on. You need both, and both should be the same version.")
box("Stuck at any point? Click <b>Help</b> in Slate's main window or tray menu to open this guide.")

# ------------------------------------------------------------------ 2
section("pcinstall", "Install Slate on your PC")
sub("Windows")
steps([
    "Download <b>Slate-Setup</b> from the itch.io page (bigdamnhero6.itch.io/slate-tablet) and open it.",
    "If Windows shows <i>Windows protected your PC</i>, click <b>More info</b>, then <b>Run anyway</b>. Windows shows "
    "this for apps from small, independent makers.",
    "Choose <b>Install Slate on this PC</b> (recommended), or <b>Make a portable copy</b> to put Slate in a folder "
    "you choose, like a USB stick, without installing it. A portable copy keeps its settings in that folder; to remove "
    "it, delete the folder.",
    "Follow the rest of the installer. On the last page, tick <b>View the user guide</b> if you'd like to open this "
    "guide. Slate then opens and sits in the tray, near the clock.",
    "If Windows Firewall asks about Slate, allow it on <b>private networks</b>. Wi-Fi connections need this.",
])
sub("Linux (beta)")
steps([
    "Download <b>Slate-linux-beta.tar.gz</b> and extract it.",
    "Open a terminal in the extracted folder and run <font name='Courier'>./setup-uinput.sh</font> once. It asks for "
    "your password. This lets Slate create a virtual pen.",
    "Log out and back in.",
    "Start Slate with <font name='Courier'>./slate</font>.",
])
para("Slate needs GTK 3 and AppIndicator. On Ubuntu or Mint: <font name='Courier' size='9.5'>sudo apt install "
     "libgtk-3-0 libayatana-appindicator3-1</font>", small)
sub("Mac")
para("There's no ready-made Mac download yet. An experimental, untested Mac version is in the source code on GitHub "
     "if you'd like to build it yourself.")

# ------------------------------------------------------------------ 3
section("tabinstall", "Install the tablet app")
steps([
    "On your tablet, open the itch.io page in your browser and download <b>Slate.apk</b>.",
    "Open the downloaded file. If Android says your browser isn't allowed to install apps, tap <b>Settings</b>, turn on "
    "<b>Allow from this source</b>, then go back.",
    "Tap <b>Install</b>, then <b>Open</b>.",
    "When Slate asks to keep running in the background, tap <b>Open battery settings</b> and allow unrestricted battery "
    "use. This keeps you connected when the app is minimized or the screen locks.",
])
box("Coming from Slate 1.1.0? Uninstall the old tablet app first. Version 1.2 is signed differently, so Android won't "
    "install it over the old one. You'll pair your tablet with your PC again afterward, which takes a few seconds. "
    "Your PC settings stay as they are.", "warn")

# ------------------------------------------------------------------ 4
section("wifi", "Connect over Wi-Fi",
        "Wi-Fi is the easiest way to connect, and there's no cable in your way while you draw.")
sub("Connect for the first time")
steps([
    "Make sure your PC and tablet are on the <b>same Wi-Fi network</b>.",
    "Open Slate on your PC, then open Slate on your tablet.",
    "Your PC shows up under <b>On this Wi-Fi</b> on the tablet. Tap <b>Connect</b>.",
    "A pairing code appears on both screens. Check that they match, then click <b>Confirm</b> on your PC.",
])
para("That's it. Next time, the tablet connects to your PC by itself.")
sub("If your PC doesn't show up")
bullets([
    "<b>Check the firewall.</b> On Windows, make sure Slate is allowed through the firewall on private networks.",
    "<b>Enter the address yourself.</b> On the tablet, tap <b>Enter PC address</b> and type the address shown in the PC "
    "app's main window, next to <i>This PC's address</i>.",
    "<b>No Wi-Fi?</b> Turn on a hotspot on your phone or PC and connect both devices to it.",
    "<b>Still stuck?</b> Try USB instead. It's usually faster too.",
])

# ------------------------------------------------------------------ 5
section("usb", "Connect over USB",
        "USB has the lowest delay and charges your tablet while you draw. It needs a one-time setup on the tablet.")
sub("One-time setup: turn on USB debugging")
steps([
    "On the tablet, open <b>Settings › About tablet › Software information</b> and tap <b>Build number</b> 7 times. "
    "On other tablets, Build number is usually in <b>Settings › About tablet</b>.",
    "Go back to Settings, open <b>Developer options</b> and turn on <b>USB debugging</b>.",
    "Plug the tablet into your PC and tap <b>Allow</b> on the prompt. Tick <i>Always allow from this computer</i> so it "
    "doesn't ask every time.",
    "Make sure the PC app is running. Your tablet connects automatically.",
])
box("USB debugging gives a connected PC extra access to your tablet. Only allow PCs you trust. If you'd rather not "
    "turn it on, Wi-Fi works without it.")
sub("If USB doesn't connect")
bullets([
    "Try a different cable. Some cables only charge and don't carry data.",
    "If Windows says it can't communicate with your tablet, install your tablet maker's USB driver (for Samsung, the "
    "Samsung USB Driver) and try again.",
    "Check that <b>Allow USB connections</b> is on in the PC app's main window.",
])

# ------------------------------------------------------------------ 6
section("area", "Choose where the pen draws",
        "By default, the pen covers a whole monitor. You can pick a different monitor, or map the pen to just part "
        "of your screen, like your canvas.")
sub("Pick a monitor")
para("In the PC app's main window, under <b>Pen draws on</b>, click the monitor you want. The tablet's drawing space "
     "changes to match its shape, and the label at the bottom of the tablet shows which monitor you're on, like "
     "<i>Monitor 1 · 16:9</i>.")
story.append(CondPageBreak(3.6 * inch))
sub("Use a custom area", "customarea")
story.append(Spacer(1, 4))
picture(IMG + "fig-area.jpg", 6.5, "Drag a box over the part of the screen you want. The tablet's drawing space takes the same shape.")
steps([
    "In the main window, click <b>Custom area</b>, or <b>Choose area</b> to pick a new one.",
    "The screen dims. <b>Drag a box</b> over the part of the screen the pen should use, like your canvas. Or "
    "<b>click a window</b> to use all of it.",
    "Press <b>Enter</b> or click <b>Use this area</b> to save. Press <b>Esc</b> to cancel.",
])
para("The tablet takes the same shape, and its label changes to <i>Custom area</i>. To go back to the whole monitor, "
     "click <b>Whole monitor</b>, or click a monitor.")
box("The area stays where you put it. If you move or resize the window later, choose the area again.")
sub("Switch between the area and the whole monitor")
para("Sometimes you need the whole screen for a moment, for example to reach a menu. Set one of the tablet's buttons to "
     "<b>Switch area</b> (see <a href='#tabletbuttons' color='#1F6FE0'>Tablet buttons</a>). Each press switches between "
     "your custom area and the whole monitor. You can also do this from the tray menu.")
sub("A different area for each app (Windows)")
para("In <b>Pen settings</b>, open an app and go to the <b>Pen area</b> tab. Choose <b>Same as main window</b>, "
     "<b>Whole monitor</b> or <b>Custom area</b>. Slate uses that area whenever the app is in front.")
para("On Linux, clicking a window to pick it needs an X11 session. On Wayland, drag a box instead.", small)

# ------------------------------------------------------------------ 7
section("pensettings", "Pen settings",
        "Pen settings is where you tune how the pen feels and what the buttons do. Open it from the main window or "
        "the tray menu.")
sub("Global defaults and app profiles")
para("The first tile, <b>Global defaults</b>, applies to every app that doesn't have its own settings. To give an app "
     "its own settings, click <b>+</b> (Add app), then pick the app. You can search for it, or click <b>Browse</b> to "
     "select its program file. Its settings start as a copy of Global.")
para("After that, Slate switches to the app's settings by itself whenever that app is in front. The bar at the bottom "
     "of Pen settings shows which settings are in use, like <i>Using Global defaults</i>. To undo your changes, click "
     "<b>Reset</b>. To go back to Global for an app, use <b>Remove app</b>.")
sub("Pen pressure")
picture(IMG + "pset-pressure.png", 5.6, "The Pen pressure tab")
bullets([
    "Drag the <b>Soft – Heavy</b> slider for a quick change. Soft needs less force for a full stroke.",
    "For finer control, shape the <b>curve</b>. Click it to add a point, drag a point to move it, and drag a point off "
    "the graph to remove it.",
    "Draw in the <b>Preview</b> box to try it before going back to your drawing app.",
])
sub("Pen button")
para("Choose what the pen's side button does: <b>Right-click</b>, <b>Eraser (hold)</b>, <b>Shortcut</b> (hold to send "
     "keys you choose) or <b>Off</b>.")
box("On a Samsung tablet, if pressing the button opens Air command, turn it off in <b>Settings › Advanced features › "
    "S Pen</b> on the tablet.")
sub("Tablet buttons", "tabletbuttons")
picture(IMG + "pset-buttons.png", 6.2, "The Buttons tab, with an app's own settings")
para("The tablet can show up to five shortcut buttons. For each one, click <b>Set shortcut</b>, press the keys you want "
     "(for example <i>Ctrl+Z</i>), pick an icon, and save. Use the switch on the right to show or hide the button. "
     "Each app can have its own buttons.")
para("To make a button switch the pen area instead of pressing keys, turn on <b>Switch the pen area instead of "
     "pressing keys</b> in the same window.")
para("Where the buttons sit (top, left or right) is set on the tablet, in its settings.")
sub("Pen area")
para("Sets where the pen draws for this app. See <a href='#customarea' color='#1F6FE0'>Use a custom area</a>.")

# ------------------------------------------------------------------ 8
section("tablet", "Using the tablet",
        "While you're connected, the tablet shows a plain drawing surface. Draw on it while you look at your monitor.")
bullets([
    "<b>Top left:</b> how you're connected (Wi-Fi or USB) and the battery level.",
    "<b>Top (or the side):</b> your shortcut buttons.",
    "<b>Bottom:</b> which monitor or area the pen is mapped to.",
    "The bottom edge stays clear so your hand can rest there.",
])
sub("Tablet settings")
para("Tap the settings button on the drawing surface to open them.")
rows = [
    ["Mode", "Auto uses the pen when there is one and ignores your palm. Pen only ignores touch. Touch lets you draw "
             "with one finger, without pressure."],
    ["Pen side button", "Right-click, Eraser (hold) or Off. The PC app's Pen settings can change this per app."],
    ["Two-finger gestures", "Pinch to zoom, twist to rotate, drag to pan. They're off while the pen is in use."],
    ["Brightness while drawing", "Keeps the screen at the brightness you choose and stops it from locking."],
    ["Dim when idle", "Dims the screen when you haven't used the tablet for a while. Touch it to wake it."],
    ["Rotate 180°", "Turns the screen around if you'd rather hold the tablet the other way up."],
    ["Buttons › Position", "Shows the shortcut buttons at the top, left or right."],
    ["Appearance and Language", "Light or dark menus, and the app's language. The drawing surface always stays dark."],
    ["Paired PCs", "The PCs this tablet can connect to over Wi-Fi. Forget one to stop it connecting."],
]
t = Table([[Paragraph(f"<b>{a}</b>", ParagraphStyle("ta", parent=small, textColor=INK)), Paragraph(b, small)] for a, b in rows],
          colWidths=[1.75 * inch, 4.75 * inch])
t.setStyle(TableStyle([("VALIGN", (0, 0), (-1, -1), "TOP"), ("LINEBELOW", (0, 0), (-1, -2), 0.5, LINE),
                       ("TOPPADDING", (0, 0), (-1, -1), 6), ("BOTTOMPADDING", (0, 0), (-1, -1), 6),
                       ("LEFTPADDING", (0, 0), (-1, -1), 0)]))
story.append(t)

# ------------------------------------------------------------------ 9
section("main", "The PC app's main window")
mi = PILImage.open(IMG + "main.png").size
img = Image(IMG + "main.png", width=2.5 * inch, height=2.5 * inch * mi[1] / mi[0])
items = [
    "<b>Status</b> at the top shows if your tablet is connected, how, and its battery.",
    "<b>This PC's address</b> is what you type on the tablet if it can't find your PC.",
    "<b>Pen draws on</b> picks the monitor or custom area.",
    "<b>Start with Windows</b> opens Slate when you sign in.",
    "<b>Allow Wi-Fi / USB connections</b> turns each way of connecting on or off.",
    "<b>Appearance</b> and <b>Language</b> change how the app looks and reads.",
    "<b>Paired tablets</b> lists the tablets that can connect. Remove one to stop it.",
    "<b>Log</b> shows what Slate has been doing, which helps when something goes wrong.",
    "<b>About</b> has the version, update check and the Support Slate button.",
    "<b>iPad (beta)</b> shows how to draw with an iPad.",
    "<b>Help</b> opens this guide. It's in the tray menu too.",
]
txt = [Paragraph(s, ParagraphStyle("mb", parent=small, textColor=INK, leading=13.5, spaceAfter=5), bulletText="•") for s in items]
mt = Table([[img, txt]], colWidths=[2.75 * inch, 3.75 * inch])
mt.setStyle(TableStyle([("VALIGN", (0, 0), (-1, -1), "TOP"), ("LEFTPADDING", (0, 0), (-1, -1), 0)]))
story.append(mt)
story.append(Paragraph("The main window (shown here from 1.1; 1.2 adds the Whole monitor / Custom area row and Help).", cap))
para("Closing the window doesn't quit Slate. It keeps running in the tray so your tablet stays connected. To quit, "
     "right-click the tray icon and choose <b>Quit</b>.")

# ------------------------------------------------------------------ 10
section("apps", "Set up your drawing app",
        "Slate sends real pen input through Windows Ink, which most modern drawing apps support. Some apps need one "
        "setting changed to use it.")
rows = [
    ["Krita", "Settings › Configure Krita › Tablet settings › set Tablet input API to <b>Windows 8+ Pointer Input</b>."],
    ["Clip Studio Paint", "File › Preferences › Tablet › choose <b>Use TabletPC</b>."],
    ["Photoshop, Affinity, MediBang and others", "Usually work right away with Windows Ink."],
    ["Older apps", "Apps that only support the older Wintab system won't get pressure."],
]
t = Table([[Paragraph(f"<b>{a}</b>", ParagraphStyle("ta", parent=small, textColor=INK)), Paragraph(b, small)] for a, b in rows],
          colWidths=[1.9 * inch, 4.6 * inch])
t.setStyle(TableStyle([("VALIGN", (0, 0), (-1, -1), "TOP"), ("LINEBELOW", (0, 0), (-1, -2), 0.5, LINE),
                       ("TOPPADDING", (0, 0), (-1, -1), 7), ("BOTTOMPADDING", (0, 0), (-1, -1), 7),
                       ("LEFTPADDING", (0, 0), (-1, -1), 0)]))
story.append(t)
story.append(Spacer(1, 10))
box("If holding the pen still opens a right-click circle, turn off <b>Press and hold to right-click</b> in Windows "
    "Settings › Bluetooth &amp; devices › Pen &amp; Windows Ink.")
para("The pen can't draw in apps that are running as administrator. Open those apps normally.")

# ------------------------------------------------------------------ 11
section("ipad", "Use an iPad (beta)",
        "Slate can also run on an iPad as a web page that your PC app serves. This part is new and hasn't been tested "
        "much yet.")
steps([
    "Connect your iPad to the same Wi-Fi as your PC.",
    "In the PC app, click <b>iPad (beta)</b>. It shows an address.",
    "Open that address on the iPad in Safari or Chrome.",
    "Tap <b>Share › Add to Home Screen</b> so Slate opens full screen next time.",
])
para("It works over Wi-Fi, with Apple Pencil pressure and tilt. So the screen doesn't lock while you draw, set Auto-Lock "
     "to Never in the iPad's <b>Settings › Display &amp; Brightness</b>.")

# ------------------------------------------------------------------ 12
section("updates", "Updates and support")
sub("Updates")
para("Each time Slate starts, it checks the itch.io page and GitHub for a newer version. When one is out, Slate lets "
     "you know, and <b>Download</b> takes you to the itch.io page. It never downloads or installs anything by itself, "
     "and nothing about you is sent.")
para("You can check by hand with <b>Check for updates</b> in About, or turn the automatic check off there.")
box("Update the PC app and the tablet app together, so both are on the same version.")
sub("Support Slate")
para("Slate is free and always will be. If it helps you and you'd like to chip in, click <b>Support Slate</b> in About. "
     "It opens the itch.io page.")
sub("Found a bug or have an idea?")
para("Leave a comment on the itch.io page. It helps to copy the <b>Log</b> (main window › Log › Copy) into your message.")

# ------------------------------------------------------------------ 13
section("trouble", "Troubleshooting")
faq = [
    ("The tablet can't find my PC over Wi-Fi.",
     "Check that both are on the same network, that <b>Allow Wi-Fi connections</b> is on, and that Slate is allowed "
     "through the Windows firewall on private networks. Or tap <b>Enter PC address</b> on the tablet. "
     "See <a href='#wifi' color='#1F6FE0'>Connect over Wi-Fi</a>."),
    ("USB doesn't connect.",
     "Check that USB debugging is on, that you tapped <b>Allow</b> on the tablet, and that your cable carries data. "
     "See <a href='#usb' color='#1F6FE0'>Connect over USB</a>."),
    ("There's no pressure in my drawing app.",
     "Switch the app to Windows Ink (see <a href='#apps' color='#1F6FE0'>Set up your drawing app</a>). Draw in the "
     "Preview box in Pen settings first to check that pressure reaches your PC. If the tablet says <i>Touch mode is "
     "on</i>, it didn't find a pen; set Mode to <b>Pen only</b> or <b>Auto</b>."),
    ("The pen is on the wrong monitor, or doesn't reach every part of the screen.",
     "Check <b>Pen draws on</b> in the main window. If a custom area is on, click <b>Whole monitor</b>, or use your "
     "Switch area button."),
    ("The pen feels laggy.",
     "Over Wi-Fi, delay depends on your network. Move closer to the router, or use USB, which is the fastest."),
    ("The pen opens a right-click circle when I hold it still.",
     "Turn off <b>Press and hold to right-click</b> in Windows Settings › Bluetooth &amp; devices › Pen &amp; Windows Ink."),
    ("The side button opens Air command on my Samsung tablet.",
     "Turn off Air command in the tablet's <b>Settings › Advanced features › S Pen</b>."),
    ("It disconnects when the tablet screen turns off.",
     "Allow unrestricted battery use for Slate in the tablet's battery settings, and use <b>Dim when idle</b> instead "
     "of letting the screen lock."),
    ("The pen doesn't draw in one particular app.",
     "If that app runs as administrator, open it normally instead."),
    ("Android won't install the new tablet app.",
     "Uninstall the old Slate tablet app first, then install the new one."),
    ("Windows says a connection port is in use.",
     "Another app is using the port Slate needs. Close that app or restart your PC."),
]
for qq, a in faq:
    story.append(KeepTogether([Paragraph(qq, q), Paragraph(a, body)]))

# ------------------------------------------------------------------ 14
section("privacy", "Privacy")
para("Slate talks directly between your tablet and your PC, over your own Wi-Fi network or a USB cable. There's no "
     "tracking, no analytics and no account.")
para("The only time Slate goes online is the update check, which reads Slate's itch.io page and a small version file on "
     "GitHub. Nothing about you is sent, and you can turn it off in About.")
story.append(Spacer(1, 0.3 * inch))
para("Slate is made by Sam and is free and open source under the GNU GPL 3.0. The source code is on GitHub at "
     "github.com/BIGDAMNHERO6/slate.", small)


# ------------------------------------------------------------------ build
class Doc(BaseDocTemplate):
    def __init__(self, fn):
        super().__init__(fn, pagesize=letter, leftMargin=1 * inch, rightMargin=1 * inch, topMargin=0.9 * inch,
                         bottomMargin=0.9 * inch, title="Slate User Guide", author="Sam", subject="Slate 1.2 user guide")
        frame = Frame(self.leftMargin, self.bottomMargin, self.width, self.height, id="f")
        self.addPageTemplates([PageTemplate("p", [frame], onPage=self.footer)])

    def footer(self, c, doc):
        if doc.page == 1:
            return
        c.saveState()
        c.setStrokeColor(LINE)
        c.setLineWidth(0.6)
        c.line(1 * inch, 0.62 * inch, 7.5 * inch, 0.62 * inch)
        c.setFont("Roboto", 8.5)
        c.setFillColor(MUTED)
        c.drawString(1 * inch, 0.42 * inch, "Slate 1.2 User Guide")
        c.drawRightString(7.5 * inch, 0.42 * inch, str(doc.page))
        if doc.page != 2:
            c.setFillColor(ACCENT)
            c.setFont("Roboto-Medium", 8.5)
            w = pdfmetrics.stringWidth("Contents", "Roboto-Medium", 8.5)
            x = 4.25 * inch - w / 2
            c.drawString(x, 0.42 * inch, "Contents")
            c.linkAbsolute("", "contents", (x - 4, 0.36 * inch, x + w + 4, 0.56 * inch), Border="[0 0 0]")
        c.restoreState()

    def afterFlowable(self, f):
        if hasattr(f, "_toc"):
            level, text, key = f._toc
            self.notify("TOCEntry", (level, text, self.page, key))


doc = Doc(ROOT + "/docs/Slate-User-Guide.pdf")
doc.multiBuild(story)
print("ok")
