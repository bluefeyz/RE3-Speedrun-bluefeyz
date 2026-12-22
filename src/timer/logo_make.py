# Fabrique logo.bin (forme du logo de Feyz + "SPEEDRUN V1", 1 octet par pixel, 4 tailles) : python logo_make.py logo.png
# 8 pixels par unite du jeu (320x240) : bloc de 92 x 27 unites, logo a partir de x = 44
import sys
from PIL import Image, ImageDraw, ImageFont
W, H = 736, 216
src = Image.open(sys.argv[1]).convert("RGBA"); a = src.getchannel("A").crop(src.getchannel("A").getbbox())
a.thumbnail((W - 352 - 16, H - 16), Image.LANCZOS)
m = Image.new("L", (W, H)); m.paste(a, (W - 8 - a.width, (H - a.height) // 2))
def f(px):
    t = ImageFont.truetype(r"C:\Windows\Fonts\bahnschrift.ttf", px); t.set_variation_by_name("Bold SemiCondensed"); return t
d = ImageDraw.Draw(m); R = 332
d.text((R, 78), "SPEEDRUN", 255, f(70), anchor="rm")
d.rounded_rectangle((R - 88, 118, R, 176), 14, 255); d.text((R - 44, 148), "V1", 0, f(52), anchor="mm")
b = b""
for i in range(4): b += m.resize((W >> i, H >> i), Image.BOX).tobytes()
open("logo.bin", "wb").write(b); m.save(sys.argv[2]) if len(sys.argv) > 2 else None
