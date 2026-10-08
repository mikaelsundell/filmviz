#!/usr/bin/env python3
"""Draw the generated EXR 50D CSV curves over the source PDF graph pixels."""

import argparse
import csv
import hashlib
import math
import tempfile
from pathlib import Path

from PIL import Image, ImageDraw

from preview_pdf_vectors import SOURCE_SHA256, SCALE, make_overview, render_pdf
from digitize_profile import PREFIX


COLORS = ((35, 95, 230), (22, 160, 72), (230, 50, 50))


def rows(directory, suffix):
    with (directory / f"{PREFIX}_{suffix}.csv").open(newline="") as handle:
        return list(csv.DictReader(handle))


def draw_series(image, records, key, transform, color):
    points = []
    draw = ImageDraw.Draw(image, "RGBA")
    for row in records:
        if not row[key]:
            if len(points) > 1:
                draw.line(points, fill=(*color, 235), width=3)
            points = []
            continue
        xy = transform(row, float(row[key]))
        points.append(tuple(round(value * SCALE) for value in xy))
    if len(points) > 1:
        draw.line(points, fill=(*color, 235), width=3)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("pdf", type=Path)
    parser.add_argument("--resources-dir", type=Path, default=Path("resources/profiles/exr_50d_5245"))
    parser.add_argument("--output-dir", type=Path, required=True)
    args = parser.parse_args()
    if hashlib.sha256(args.pdf.read_bytes()).hexdigest() != SOURCE_SHA256:
        parser.error("PDF revision differs from the verified source; recheck graph geometry")
    args.output_dir.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(prefix="filmviz_exr50d_overlay_") as temp:
        prefix = Path(temp) / "page"
        render_pdf(args.pdf, prefix)
        pages = {n: Image.open(f"{prefix}-{n}.png").convert("RGB") for n in (3, 4)}

        characteristic = rows(args.resources_dir, "sensitometric_curves")
        for key, color in zip(("curve_high_density", "curve_mid_density", "curve_low_density"), COLORS):
            draw_series(pages[3], characteristic, key,
                        lambda row, d: (462.5 + float(row["camera_stops"]) * 111.0 / 12.0,
                                        275.4 - d * 184.9 / 3.0), color)

        mtf = rows(args.resources_dir, "modulation_transfer_function_curves")
        for key, color in zip(("blue_mtf_percent", "green_mtf_percent", "red_mtf_percent"), COLORS):
            draw_series(pages[3], mtf, key,
                        lambda row, value: (350.8 + 202.5 * math.log(float(row["cycles_per_mm"])) / math.log(600.0),
                                            534.0 - 66.75 * math.log10(value)), color)

        sensitivity = rows(args.resources_dir, "spectral_sensitivity_curves")
        for key, color in zip(("yellow_forming_layer", "magenta_forming_layer", "cyan_forming_layer"),
                              ((225, 175, 0), (200, 30, 170), (0, 160, 190))):
            draw_series(pages[4], sensitivity, key,
                        lambda row, value: (74.65 + 0.4019 * (float(row["wavelength_nm"]) - 250.0),
                                            504.1 - 38.05 * value), color)

        dye = rows(args.resources_dir, "spectral_dye_density_curves")
        for key, color in zip(("minimum_density", "midscale_neutral_density", "cyan_peak_normalized",
                               "magenta_peak_normalized", "yellow_peak_normalized"),
                              ((90, 90, 90), (20, 20, 20), (0, 160, 190), (200, 30, 170), (225, 175, 0))):
            draw_series(pages[4], dye, key,
                        lambda row, value: (358.6 + 0.3690 * (float(row["wavelength_nm"]) - 300.0),
                                            228.6 - 92.3 * value), color)

        granularity = rows(args.resources_dir, "diffuse_rms_granularity_curves")
        for key, color in zip(("blue_density", "green_density", "red_density"), COLORS):
            draw_series(pages[4], granularity, key,
                        lambda row, value: (63.623 + float(row["plot_x_fraction"]) * (248.13 - 63.623),
                                            246.3 - 46.1 * value), color)
        for key, color in zip(("blue_granularity_sigma_d", "green_granularity_sigma_d",
                               "red_granularity_sigma_d"), COLORS):
            draw_series(pages[4], granularity, key,
                        lambda row, value: (63.623 + float(row["plot_x_fraction"]) * (248.13 - 63.623),
                                            245.4 - 42.6 * (math.log10(value) + 3.0)), color)

        for number, image in pages.items():
            image.save(args.output_dir / f"exr_50d_page_{number}_csv_overlay.png")
        overview = args.output_dir / "exr_50d_csv_overview.png"
        make_overview(pages, overview, "EXR 50D 5245 - digitized CSV over source PDF")
        print(overview)


if __name__ == "__main__":
    main()
