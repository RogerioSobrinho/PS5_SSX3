"""Build the installer backdrop and anti-aliased type at build time only."""
from pathlib import Path
import sys
from PIL import Image, ImageDraw, ImageFont


def generate(root):
    assets = root / "assets"
    source = assets / "sce_sys/pic0.dds"
    if not source.exists():
        source = assets / "pic0.dds"
    art = Image.open(source).convert("RGB").resize((1648, 927), Image.Resampling.LANCZOS)
    # Place the mountain beside the controls. Extend the edge under the footer.
    canvas = Image.new("RGB", (1920, 1080))
    canvas.paste(art, (558, 0))
    canvas.paste(art.crop((0, 774, 1648, 927)).transpose(Image.Transpose.FLIP_TOP_BOTTOM), (558, 927))
    shade = Image.new("RGB", canvas.size, "#061222")
    def fade(t):
        t = min(1, max(0, t))
        return t*t*(3-2*t)
    mask = Image.new("L", (480, 270))
    mask.putdata([round(255*fade((x-149)/139)*(1-fade((y-147)/105))*(.8+.2*fade(y/60)))
                  for y in range(270) for x in range(480)])
    canvas = Image.composite(canvas, shade, mask.resize(canvas.size, Image.Resampling.BILINEAR))
    data = bytearray(canvas.convert("RGBA").tobytes("raw", "BGRA"))
    lines = ["static const struct { unsigned offset, w, h, advance; } faces[][95] = {"]
    for size, bold in [(23, False), (28, False), (29, True), (67, True), (20, True)]:
        font = ImageFont.truetype("DejaVuSans-Bold.ttf" if bold else "DejaVuSans.ttf", size*2)
        lines.append("{")
        for n in range(32, 127):
            ch = chr(n)
            advance = round(font.getlength(ch))
            w, h = advance+10, size*3
            glyph = Image.new("L", (w, h))
            ImageDraw.Draw(glyph).text((4, size*2), ch, font=font, fill=255, anchor="ls")
            lines.append("{%d,%d,%d,%d}," % (len(data), w, h, advance))
            data.extend(glyph.tobytes())
        lines.append("},")
    lines.append("};")
    blob = (root / "src/setup_ui.bin").resolve()
    blob.write_bytes(data)
    lines += ['extern const unsigned char setup_ui[];',
              r'__asm__(".pushsection .rodata\n.balign 16\nsetup_ui:\n.incbin \"'
              + str(blob) + r'\"\n.popsection\n");']
    (root / "src/setup_ui.inc").write_text("\n".join(lines)+"\n")


if __name__ == "__main__":
    generate(Path(sys.argv[1]))
