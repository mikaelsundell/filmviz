#!/usr/bin/env python3
"""Show the EXR 50D graph paths directly over Kodak's PDF pages.

This is an extraction diagnostic, not a calibrated FilmViz negative profile.
Requires pdfplumber, Pillow, and pdftoppm. The path groups are verified for
the May 2003 H-1-5245t PDF identified by SOURCE_SHA256 below.
"""

import argparse
import csv
import hashlib
import subprocess
import tempfile
from pathlib import Path

import pdfplumber
from PIL import Image, ImageDraw, ImageFont


SOURCE_SHA256 = "a9feb879fdbc0953721239bfaa194b41956eb813a9cdf6e38b5ec4912cfa6d71"
SCALE = 3  # 216 dpi / 72 PDF points per inch
GROUPS = {
    3: (
        ("Status-M characteristic", (7, 8, 9, 10), (221, 33, 54, 225)),
        ("Modulation transfer", (11, 12, 13), (13, 109, 230, 225)),
    ),
    4: (
        ("Granularity dashed", tuple(range(73)), (190, 81, 196, 200)),
        ("Granularity density", (73, 74, 75), (221, 33, 54, 225)),
        ("Spectral sensitivity", (76, 77, 78), (13, 109, 230, 225)),
        ("Spectral dye density", tuple(range(79, 86)), (14, 145, 99, 225)),
    ),
}


def render_pdf(pdf, prefix):
    result = subprocess.run(
        ["pdftoppm", "-f", "3", "-l", "4", "-r", "216", "-png", str(pdf), str(prefix)],
        capture_output=True,
        text=True,
    )
    if result.returncode:
        raise RuntimeError(result.stderr[-2000:])


def overlay(page, image, groups):
    draw = ImageDraw.Draw(image, "RGBA")
    for label, indices, color in groups:
        for index in indices:
            points = page.curves[index]["pts"]
            if len(points) >= 2:
                draw.line([(round(x * SCALE), round(y * SCALE)) for x, y in points],
                          fill=color, width=4 if len(indices) < 10 else 3, joint="curve")
    return image


def panel(image, bounds, title):
    crop = image.crop(tuple(round(value * SCALE) for value in bounds))
    margin, title_height = 18, 56
    cell = Image.new("RGB", (crop.width + 2 * margin, crop.height + title_height + margin), "white")
    cell.paste(crop, (margin, title_height))
    font = ImageFont.truetype("/System/Library/Fonts/Helvetica.ttc", 24)
    ImageDraw.Draw(cell).text((margin, 12), title, fill="black", font=font)
    return cell


def make_overview(pages, output, title="EXR 50D 5245 - PDF vector-path extraction preview"):
    specs = (
        (3, (326, 70, 572, 302), "Status-M characteristic curves"),
        (3, (322, 360, 577, 572), "Modulation transfer curves"),
        (4, (39, 45, 286, 288), "Granularity and density"),
        (4, (54, 399, 295, 628), "Spectral sensitivity"),
        (4, (330, 36, 574, 290), "Spectral dye density"),
    )
    cells = [panel(pages[number], bounds, title) for number, bounds, title in specs]
    columns = 3
    cell_width = max(cell.width for cell in cells)
    cell_height = max(cell.height for cell in cells)
    board = Image.new("RGB", (columns * cell_width, 2 * cell_height + 70), "#e9edf2")
    font = ImageFont.truetype("/System/Library/Fonts/Helvetica.ttc", 30)
    ImageDraw.Draw(board).text((18, 16), title,
                               fill="black", font=font)
    for index, cell in enumerate(cells):
        board.paste(cell, ((index % columns) * cell_width, 70 + (index // columns) * cell_height))
    board.save(output)


def write_paths(pdf, output):
    with output.open("w", newline="") as handle:
        writer = csv.writer(handle)
        writer.writerow(("page", "graph", "path_index", "point_index", "pdf_x_pt", "pdf_y_pt"))
        for number, groups in GROUPS.items():
            page = pdf.pages[number - 1]
            for label, indices, _ in groups:
                for index in indices:
                    for point_index, (x, y) in enumerate(page.curves[index]["pts"]):
                        writer.writerow((number, label, index, point_index, f"{x:.6f}", f"{y:.6f}"))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("pdf", type=Path)
    parser.add_argument("--output-dir", type=Path, required=True)
    args = parser.parse_args()
    digest = hashlib.sha256(args.pdf.read_bytes()).hexdigest()
    if digest != SOURCE_SHA256:
        parser.error(f"unexpected PDF revision: {digest}; inspect and remap its vector paths")
    args.output_dir.mkdir(parents=True, exist_ok=True)
    pages = {}
    with tempfile.TemporaryDirectory(prefix="filmviz_exr50d_") as temp:
        prefix = Path(temp) / "page"
        render_pdf(args.pdf, prefix)
        with pdfplumber.open(args.pdf) as pdf:
            for number, groups in GROUPS.items():
                page = pdf.pages[number - 1]
                expected = max(index for _, indices, _ in groups for index in indices)
                if len(page.curves) <= expected:
                    raise ValueError(f"page {number}: expected vector path {expected}, found {len(page.curves)}")
                image = Image.open(f"{prefix}-{number}.png").convert("RGB")
                pages[number] = overlay(page, image, groups)
                pages[number].save(args.output_dir / f"exr_50d_page_{number}_overlay.png")
            write_paths(pdf, args.output_dir / "exr_50d_vector_paths.csv")
    overview = args.output_dir / "exr_50d_vector_overview.png"
    make_overview(pages, overview)
    print(overview)


if __name__ == "__main__":
    main()
