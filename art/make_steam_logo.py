"""Draws docs/steam/guide_logo.png (square guide icon for Steam), reusing the editor icon art."""
from pathlib import Path
from PIL import Image, ImageDraw, ImageFont, ImageFilter
import make_icon as mi

ROOT = Path(__file__).resolve().parent.parent
N = 1024
FONT = "C:/Windows/Fonts/segoeuib.ttf"


def main():
    # background: vertical purple gradient
    top, bot = (46, 16, 101), (17, 10, 38)
    bg = Image.new("RGBA", (N, N))
    d = ImageDraw.Draw(bg)
    for y in range(N):
        t = y / (N - 1)
        d.line([(0, y), (N, y)], fill=tuple(int(a + (b - a) * t) for a, b in zip(top, bot)) + (255,))
    # faint tile grid
    grid = Image.new("RGBA", (N, N))
    g = ImageDraw.Draw(grid)
    for x in range(0, N, 64):
        g.line([(x, 0), (x, N)], fill=(255, 255, 255, 14), width=2)
        g.line([(0, x), (N, x)], fill=(255, 255, 255, 14), width=2)
    bg = Image.alpha_composite(bg, grid)
    # soft glow behind the art
    glow = Image.new("L", (N, N))
    ImageDraw.Draw(glow).ellipse([212, 70, 812, 670], fill=120)
    bg.paste((168, 85, 247, 255), (0, 0), glow.filter(ImageFilter.GaussianBlur(90)))

    # the icon art, 640 px
    t = mi.tetromino()
    pad, outline = mi.controller()
    shadow = Image.new("RGBA", (N, N), (0, 0, 0, 0))
    shadow.paste((0, 0, 0, 150), (0, 24), outline.filter(ImageFilter.GaussianBlur(18)))
    art = Image.alpha_composite(Image.alpha_composite(t, shadow), pad).resize((640, 640), Image.LANCZOS)
    bg.alpha_composite(art, (192, 40))

    d = ImageDraw.Draw(bg)

    def centered(text, size, y, fill):
        f = ImageFont.truetype(FONT, size)
        w = d.textlength(text, font=f)
        d.text(((N - w) / 2 + 4, y + 5), text, font=f, fill=(0, 0, 0, 140))
        d.text(((N - w) / 2, y), text, font=f, fill=fill)

    centered("tetris-better", 132, 690, (255, 255, 255, 255))
    centered("CUSTOM GAMEPAD LAYOUTS", 58, 860, (216, 180, 254, 255))
    out = ROOT / "docs" / "steam" / "guide_logo.png"
    bg.convert("RGB").resize((512, 512), Image.LANCZOS).save(out)
    print("wrote", out)


if __name__ == "__main__":
    main()
