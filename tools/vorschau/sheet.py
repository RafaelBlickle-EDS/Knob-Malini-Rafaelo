"""Setzt die Einzelbilder zu einer Uebersicht zusammen: sheet.py <ppm-Ordner> <Ziel.png>"""
import sys
from PIL import Image, ImageDraw, ImageFont

GROUPS = [
    ("Start – drehen wechselt den Bereich", [("home1", "Nächster Termin"), ("home2", "Ideen"), ("home3", "Erlebtes"), ("home4", "Galerie")]),
    ("Start, Fortsetzung", [("home5", "Nachrichten"), ("home6", "Einstellungen"), ("home_zeitraum", "Zeitraum"), ("erlebtes", "Erlebtes")]),
    ("Neue Nachricht", [("mail1", "Umschlag"), ("mail2", "Geöffnet"), ("mail3", "Mehrere"), ("mail4", "Langer Text")]),
    ("Nachrichten – drehen blättert", [("chat1", "Neueste"), ("chat2", "Ältere"), ("chat3", "Weitergedreht"), ("chat4", "GIF lädt")]),
    ("Ideen – drehen blättert", [("liste1", "Eintrag"), ("liste2", "Zeitraum"), ("liste3", "Geheim, verdeckt"), ("liste4", "Ort")]),
    ("Filter und Leerzustand", [("filter1", "Filter gewählt"), ("filter2", "Nur Orte"), ("leer", "Keine Ideen")]),
    ("Eintrag", [("detail1", "Detail"), ("detail2", "Weitergedreht")]),
    ("Fotos", [("detail3", "Foto im Eintrag"), ("galerie1", "Galerie 1"), ("galerie2", "Galerie 2"), ("galerie3", "Galerie 3")]),
    ("Einstellungen", [("einst1", "Menü"), ("pin1", "Code"), ("benutzer2", "Malin gewählt"), ("hell", "Helligkeit")]),
    ("Einstellungen, Fortsetzung", [("intervall", "Intervall"), ("wlan", "WLAN"), ("status", "Status")]),
    ("Verbindung", [("suche", "Start"), ("wlan_weg", "WLAN fehlt"), ("setup", "Neues WLAN"), ("offline", "Kein Internet")]),
]
D, CELL, ROW, LEFT = 300, 350, 420, 40


def font(size):
    for p in ("C:/Windows/Fonts/arial.ttf", "/System/Library/Fonts/Helvetica.ttc", "/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf"):
        try:
            return ImageFont.truetype(p, size)
        except OSError:
            pass
    return ImageFont.load_default(size)


sheet = Image.new("RGB", (LEFT * 2 + CELL * 4, 30 + ROW * len(GROUPS)), (236, 232, 234))
d = ImageDraw.Draw(sheet)
mask = Image.new("L", (D * 4, D * 4))
ImageDraw.Draw(mask).ellipse((0, 0, D * 4 - 1, D * 4 - 1), fill=255)
mask = mask.resize((D, D), Image.LANCZOS)
for r, (title, shots) in enumerate(GROUPS):
    y = 30 + r * ROW
    d.text((LEFT + 10, y), title, font=font(24), fill=(60, 40, 50))
    for c, (name, label) in enumerate(shots):
        x = LEFT + c * CELL + 25
        d.ellipse((x - 12, y + 32, x + D + 12, y + D + 56), fill=(34, 30, 33))
        sheet.paste(Image.open(f"{sys.argv[1]}/{name}.ppm").resize((D, D), Image.LANCZOS), (x, y + 44), mask)
        d.text((x + D / 2, y + D + 72), label, font=font(18), fill=(110, 84, 96), anchor="mm")
sheet.save(sys.argv[2], optimize=True)
