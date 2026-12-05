#!/usr/bin/env python3
"""Convert EasyRPG's existing PC desktop icon into AuroraOS's 32x32 mono icon."""
import argparse
from pathlib import Path
from PIL import Image, ImageOps

def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--input", required=True)
    parser.add_argument("--output", required=True)
    args = parser.parse_args()

    image = Image.open(args.input).convert("RGBA")
    # Preserve the complete PC icon and fit it into the 32x32 app-icon canvas.
    background = Image.new("RGBA", image.size, (255, 255, 255, 255))
    background.alpha_composite(image)
    gray = ImageOps.grayscale(background.convert("RGB"))
    fitted = ImageOps.contain(gray, (28, 28), Image.Resampling.LANCZOS)
    canvas = Image.new("L", (32, 32), 255)
    canvas.paste(fitted, ((32 - fitted.width) // 2, (32 - fitted.height) // 2))
    # Threshold after downsampling so fine details do not create noisy pixels.
    pixels = canvas.load()
    rows = []
    for y in range(32):
        rows.append(" " + "".join("#" if pixels[x, y] < 150 else " " for x in range(32)) + " ")
    Path(args.output).write_text(
        "; EasyRPG, converted from the original PC desktop icon, 32x32 AURICON1 monochrome app icon\n"
        + "\n".join(rows) + "\n",
        encoding="ascii",
    )

if __name__ == "__main__":
    main()
