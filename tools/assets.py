#!/usr/bin/env python3
"""Erzeugt Schriften, Icons und Beispielfotos fuer firmware/Knob und die Vorschau.
Aufruf: assets.py <Montserrat[wght].ttf> <Ordner mit Noto-Emoji-PNGs, z.B. 1f3af.png> <Ordner mit Emojis fuer Nachrichten>
Statt der Schriftdatei "-": nur Icons und Emojis erzeugen.
Quellen: Montserrat (OFL 1.1), Noto Emoji (Apache 2.0)."""
import sys, math, random
from pathlib import Path
from PIL import Image, ImageDraw, ImageFont, ImageFilter

OUT = Path(__file__).resolve().parent.parent / "firmware/Knob"
ALL = [*range(0x20, 0x7F), *range(0xA0, 0x100), 0x2013, 0x2014, *range(0x2018, 0x201F), 0x2022, 0x2026, 0x20AC]
FONTS = [("font_m16", 16, 600, ALL, "lv_font_montserrat_18"), ("font_b20", 20, 700, ALL, "lv_font_montserrat_18"),
         ("font_b26", 26, 800, ALL, "lv_font_montserrat_28"), ("font_b64", 64, 800, [0x20, 0x25, *range(0x30, 0x3A)], "")]
HEAD = "// Erzeugt von tools/assets.py, nicht von Hand aendern\n"


def rows(data):
    return "\n".join("  " + ",".join(map(str, data[i:i + 40])) + "," for i in range(0, len(data), 40))


def font(path, name, size, weight, chars, fallback):
    f = ImageFont.truetype(path, size)
    f.set_variation_by_axes([weight])
    bitmap, glyphs = bytearray(), ["{0}"]
    for c in chars:
        ch = chr(c)
        x0, y0, x1, y1 = f.getbbox(ch, anchor="ls")
        w, h = x1 - x0, y1 - y0
        if c in (0x20, 0xA0) or w <= 0 or h <= 0:
            w = h = x0 = y1 = 0
        glyphs.append("{.bitmap_index=%d,.adv_w=%d,.box_w=%d,.box_h=%d,.ofs_x=%d,.ofs_y=%d}"
                      % (len(bitmap), round(f.getlength(ch) * 16), w, h, x0, -y1))
        if w:
            im = Image.new("L", (w, h))
            ImageDraw.Draw(im).text((-x0, -y0), ch, font=f, fill=255, anchor="ls")
            px = [round(v / 17) for v in im.tobytes()]
            px += [0] * (len(px) % 2)
            bitmap += bytes(px[i] << 4 | px[i + 1] for i in range(0, len(px), 2))
    asc, desc = f.getmetrics()
    line, base = (round(size * .76), 1) if len(chars) < 20 else (round(size * 1.22), round(size * .25))
    (OUT / f"{name}.c").write_text(HEAD + f"""// Montserrat {weight}, {size} px
#include <lvgl.h>
static const uint8_t bitmap[] = {{
{rows(bitmap)}
}};
static const lv_font_fmt_txt_glyph_dsc_t glyphs[] = {{
{chr(10).join('  ' + g + ',' for g in glyphs)}
}};
static const uint16_t chars[] = {{
{rows([c - 32 for c in chars])}
}};
static const lv_font_fmt_txt_cmap_t cmaps[] = {{{{
  .range_start = 32, .range_length = {chars[-1] - 32 + 1}, .glyph_id_start = 1,
  .unicode_list = chars, .list_length = {len(chars)}, .type = LV_FONT_FMT_TXT_CMAP_SPARSE_TINY}}}};
static const lv_font_fmt_txt_dsc_t dsc = {{
  .glyph_bitmap = bitmap, .glyph_dsc = glyphs, .cmaps = cmaps, .cmap_num = 1, .bpp = 4}};
const lv_font_t {name} = {{
  .get_glyph_dsc = lv_font_get_glyph_dsc_fmt_txt, .get_glyph_bitmap = lv_font_get_bitmap_fmt_txt,
  .line_height = {line}, .base_line = {base}, .underline_position = -1, .underline_thickness = 1,
  .dsc = &dsc, .fallback = {'&' + fallback if fallback else 'NULL'}}};
""", encoding="utf-8")


def image(name, im):
    """RGB565, bei Transparenz mit angehaengter Alpha-Ebene (RGB565A8)"""
    alpha = im.mode == "RGBA"
    data = bytearray()
    for r, g, b in im.convert("RGB").getdata():
        v = (r * 31 + 127) // 255 << 11 | (g * 63 + 127) // 255 << 5 | (b * 31 + 127) // 255
        data += bytes((v & 255, v >> 8))
    if alpha:
        data += im.getchannel("A").tobytes()
    w, h = im.size
    return (f"static const uint8_t {name}_px[] = {{\n{rows(data)}\n}};\n"
            f"const lv_image_dsc_t {name} = {{.header = {{.magic = LV_IMAGE_HEADER_MAGIC, "
            f".cf = LV_COLOR_FORMAT_{'RGB565A8' if alpha else 'RGB565'}, .w = {w}, .h = {h}, .stride = {w * 2}}}, "
            f".data_size = sizeof {name}_px, .data = {name}_px}};\n")


def icons(folder):
    c, h, table = [HEAD + '#include "assets.h"\n'], [], []
    for p in sorted(Path(folder).glob("*.png")):
        src = Image.open(p).convert("RGBA")
        for size in (56, 32, 18):
            n = f"icon_{p.stem}_{size}"
            c.append(image(n, src.resize((size, size), Image.LANCZOS)))
            h.append(f"LV_IMAGE_DECLARE({n});")
        table.append(f'  {{"{chr(int(p.stem, 16))}", &icon_{p.stem}_56, &icon_{p.stem}_32, &icon_{p.stem}_18}},')
    c.append("const Icon ICONS[] = {\n" + "\n".join(table) + f"\n}};\nconst int ICON_COUNT = {len(table)};\n")
    (OUT / "icons.c").write_text("".join(c), encoding="utf-8")
    fonts = "\n".join(f"LV_FONT_DECLARE({f[0]})" for f in FONTS)
    (OUT / "assets.h").write_text(HEAD + f"""#pragma once
#include <lvgl.h>
#ifdef __cplusplus
extern "C" {{
#endif
{fonts}
typedef struct {{ const char *emoji; const lv_image_dsc_t *big, *mid, *small; }} Icon;
extern const Icon ICONS[];
extern const int ICON_COUNT;
typedef struct {{ uint32_t code; const lv_image_dsc_t *image; }} Emoji;   // in Nachrichten, 20 px
extern const Emoji EMOJIS[];
extern const int EMOJI_COUNT;
#ifdef __cplusplus
}}
#endif
""", encoding="utf-8")


def emojis(folder):
    c, table = [HEAD + '#include "assets.h"\n'], []
    for p in sorted(Path(folder).glob("*.png")):
        c.append("static " + image(f"emoji_{p.stem}", Image.open(p).convert("RGBA").resize((20, 20), Image.LANCZOS)).replace("\nconst", "\nstatic const"))
        table.append(f"  {{0x{p.stem}, &emoji_{p.stem}}},")
    c.append("const Emoji EMOJIS[] = {\n" + "\n".join(table) + f"\n}};\nconst int EMOJI_COUNT = {len(table)};\n")
    (OUT / "emojis.c").write_text("".join(c).replace("static static", "static"), encoding="utf-8")


def sky(top, bottom):
    im = Image.new("RGB", (480, 480))
    d = ImageDraw.Draw(im)
    for y in range(480):
        d.line((0, y, 480, y), tuple(round(a + (b - a) * y / 480) for a, b in zip(top, bottom)))
    return im, d


def photos():
    """Gezeichnete Platzhalter, bis echte Fotos geladen werden"""
    random.seed(4)
    a, d = sky((58, 36, 92), (255, 166, 120))
    d.ellipse((200, 170, 290, 260), (255, 226, 178))
    for base, amp, col in ((300, 60, (122, 72, 120)), (350, 45, (78, 44, 88)), (410, 30, (38, 22, 50))):
        d.polygon([(0, 480)] + [(x, base - amp * abs(math.sin(x / 67 + base)) - amp * .4 * math.sin(x / 23)) for x in range(0, 484, 4)] + [(480, 480)], col)
    b, d = sky((120, 196, 226), (226, 242, 240))
    d.rectangle((0, 230, 480, 480), (38, 128, 158))
    for i in range(60):
        x, y = random.randrange(480), random.randrange(240, 380)
        d.line((x, y, x + 34, y), (112, 186, 202), 3)
    d.polygon([(0, 480), (0, 390), (160, 360), (330, 392), (480, 350), (480, 480)], (238, 214, 172))
    d.polygon([(250, 120), (250, 262), (330, 262)], (252, 250, 246)); d.polygon([(240, 150), (240, 262), (186, 262)], (255, 122, 160))
    d.polygon([(180, 270), (340, 270), (312, 300), (206, 300)], (120, 66, 50))
    c, d = sky((14, 14, 40), (70, 34, 78))
    glow = Image.new("RGB", (480, 480)); g = ImageDraw.Draw(glow)
    for i in range(70):
        x, y, r = random.randrange(480), random.randrange(130, 400), random.randrange(5, 22)
        g.ellipse((x - r, y - r, x + r, y + r), random.choice([(255, 184, 92), (255, 120, 150), (255, 224, 160)]))
    from PIL import ImageChops
    c = ImageChops.screen(c, glow.filter(ImageFilter.GaussianBlur(4)).point(lambda v: v * .75))
    d = ImageDraw.Draw(c)
    for i in range(6):
        x = i * 96 - 20
        d.polygon([(x, 480), (x, 390), (x + 45, 350), (x + 90, 390), (x + 90, 480)], (24, 14, 32))
        d.rectangle((x + 34, 410, x + 56, 440), (255, 196, 110))
    src = [HEAD + '#include <lvgl.h>\n']
    src += [image(f"demo_photo_{i}", im.resize((240, 240), Image.LANCZOS)) for i, im in enumerate((a, b, c), 1)]
    (OUT.parent.parent / "tools/vorschau/demo_photos.c").write_text("".join(src), encoding="utf-8")


if sys.argv[1] != "-":
    for spec in FONTS:
        font(sys.argv[1], *spec)
    photos()
icons(sys.argv[2])
emojis(sys.argv[3])
