#!/usr/bin/env python3
"""Digitize Kodak H-1-2302 graph rasters and save visual audit overlays."""

import argparse
import csv
import hashlib
import io
import math
import shutil
import subprocess
import tempfile
from pathlib import Path

import numpy as np
from PIL import Image, ImageDraw
from pypdf import PdfReader

SOURCE_SHA256 = "ce5eadf62e0b0ddc1ba53d83ba44e3fda824301dd77266279cd67ac9c9b7ec24"


def pixels(image, first, last, top, bottom, kind="blue"):
    rgb = np.asarray(image.convert("RGB"), dtype=np.int16)
    points = []
    for x in range(first, last + 1):
        rows = []
        for y in range(top, bottom + 1):
            r, g, b = rgb[y, x]
            match = {
                "blue": b > 130 and b > 1.6 * r and b > 1.6 * g,
                "red": r > 190 and g < 80 and b < 80,
                "maroon": 65 < r < 190 and g < 0.42 * r and b < 0.42 * r,
                "olive": 65 < r < 190 and abs(r - g) < 25 and b < 0.42 * r,
                "black": max(r, g, b) < 45,
            }[kind]
            if match:
                rows.append(y)
        if rows:
            points.append((x, float(np.median(rows))))
    return points


def at(points, x):
    return float(np.interp(x, [p[0] for p in points], [p[1] for p in points]))


def without_spikes(points):
    kept = []
    for index, (x, y) in enumerate(points):
        if index == 0 or index + 1 == len(points):
            kept.append((x, y))
            continue
        left = points[index - 1]
        right = points[index + 1]
        expected = left[1] + (right[1] - left[1]) * (x - left[0]) / (right[0] - left[0])
        if abs(y - expected) <= 8.0:
            kept.append((x, y))
    return kept


def write(path, header, rows):
    with path.open("w", newline="") as stream:
        writer = csv.writer(stream, lineterminator="\n")
        writer.writerow(header)
        writer.writerows(rows)


def overlay(image, paths, output):
    copy = image.copy()
    draw = ImageDraw.Draw(copy)
    for path, color in paths:
        draw.line(path, fill=color, width=2)
    copy.save(output)


def page_overlay(page_image, placements, output):
    draw = ImageDraw.Draw(page_image)
    scale = page_image.width / 612.0
    for path, color, raster_size, transform in placements:
        width_pt, height_pt, left_pt, bottom_pt = transform
        mapped = [(scale * (left_pt + x * width_pt / raster_size[0]),
                   scale * (792.0 - bottom_pt - height_pt
                            + y * height_pt / raster_size[1]))
                  for x, y in path]
        draw.line(mapped, fill=color, width=max(2, int(scale * 1.2)))
    page_image.save(output)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("pdf", type=Path)
    parser.add_argument("--output-dir", type=Path, required=True)
    parser.add_argument("--overlay-dir", type=Path, required=True)
    args = parser.parse_args()
    digest = hashlib.sha256(args.pdf.read_bytes()).hexdigest()
    if digest != SOURCE_SHA256:
        parser.error("source PDF differs from audited H-1-2302 edition")
    pages = PdfReader(args.pdf).pages
    if len(pages) != 4:
        parser.error("expected four-page H-1-2302 technical sheet")
    images = {
        "mtf": Image.open(io.BytesIO(pages[1].images[0].data)).convert("RGB"),
        "granularity": Image.open(io.BytesIO(pages[2].images[0].data)).convert("RGB"),
        "characteristic": Image.open(io.BytesIO(pages[2].images[1].data)).convert("RGB"),
        "sensitivity": Image.open(io.BytesIO(pages[2].images[2].data)).convert("RGB"),
        "gamma": Image.open(io.BytesIO(pages[3].images[0].data)).convert("RGB"),
        "fog_hq": Image.open(io.BytesIO(pages[3].images[1].data)).convert("RGB"),
        "fog_aa": Image.open(io.BytesIO(pages[3].images[2].data)).convert("RGB"),
    }
    expected = {"mtf": (754, 565), "granularity": (759, 569),
                "characteristic": (719, 539), "sensitivity": (765, 573),
                "gamma": (1477, 1107), "fog_hq": (1477, 1107), "fog_aa": (1477, 1107)}
    if {k: im.size for k, im in images.items()} != expected:
        parser.error("graph geometry changed; recheck all chart anchors")
    args.output_dir.mkdir(parents=True, exist_ok=True)
    args.overlay_dir.mkdir(parents=True, exist_ok=True)

    chart = images["characteristic"]
    paths = {
        "2m": without_spikes(pixels(chart, 270, 610, 90, 462, "maroon")),
        "3_5m": without_spikes(pixels(chart, 270, 610, 90, 462, "red")),
        "5m": without_spikes(pixels(chart, 270, 597, 90, 462, "blue")),
        "7m": without_spikes(pixels(chart, 270, 585, 90, 462, "olive")),
    }
    # The nine-minute curve is black and dashed. Restrict black candidates
    # to the strip immediately above the traced seven-minute curve.
    rgb = np.asarray(chart, dtype=np.int16)
    # The black dashes merge into the graph baseline below x=380. They do
    # not establish a separately measurable fog value there. Follow the
    # adjacent seven-minute toe into the first resolvable nine-minute dash.
    nine = [(x, at(paths["7m"], x) - 4.0 * max(0.0, x - 320.0) / 60.0)
            for x in range(270, 380, 5)]
    for x in range(380, 560):
        estimate = at(paths["7m"], x) - max(4.0, 0.24 * (x - 350))
        candidates = [y for y in range(max(90, int(estimate) - 14),
                                        min(462, int(estimate) + 15))
                      if max(rgb[y, x]) < 45]
        if candidates:
            nine.append((x, float(min(candidates, key=lambda y: abs(y - estimate)))))
    paths["9m"] = nine
    if any(len(path) < 40 for path in paths.values()):
        parser.error("characteristic graph trace is too short")
    overlay(chart, [(paths[n], c) for n, c in
                    (("2m", "magenta"), ("3_5m", "cyan"), ("5m", "lime"),
                     ("7m", "orange"), ("9m", "red"))],
            args.overlay_dir / "kodak_2302_characteristic_overlay.png")
    for name, points in paths.items():
        rows = []
        previous = 0.0
        for step in range(-120, 121):
            log_e = step * 0.025
            x = 371.0 + log_e * (656.0 / 6.0)
            density = max(0.0, (462.0 - at(points, x)) * 4.0 / 373.0)
            density = max(previous, density)
            previous = density
            rows.append((f"{log_e:.4f}", f"{density:.6f}"))
        write(args.output_dir / f"kodak_2302_d97_{name}_characteristic.csv",
              ("log_exposure_lux_seconds", "diffuse_visual_density"), rows)

    mtf = pixels(images["mtf"], 170, 475, 210, 350)
    overlay(images["mtf"], [(mtf, "red")], args.overlay_dir / "kodak_2302_mtf_overlay.png")
    rows = []
    for step in range(141):
        frequency = 10 ** (step * 3.0 / 140.0)
        x = 97.0 + math.log10(frequency) * 196.0
        value = "" if x < mtf[0][0] or x > mtf[-1][0] else \
            f"{100 * 10 ** ((234.0 - at(mtf, x)) / 120.0):.6f}"
        rows.append((f"{frequency:.6f}", value, value, value))
    write(args.output_dir / "kodak_2302_modulation_transfer_function_curves.csv",
          ("cycles_per_mm", "blue_mtf_percent", "green_mtf_percent", "red_mtf_percent"), rows)

    sensitivity = pixels(images["sensitivity"], 250, 410, 145, 340)
    overlay(images["sensitivity"], [(sensitivity, "red")],
            args.overlay_dir / "kodak_2302_spectral_sensitivity_overlay.png")
    rows = []
    for nm in range(380, 701, 5):
        x = 103.0 + (nm - 250.0) * 1.2
        value = "" if x < sensitivity[0][0] or x > sensitivity[-1][0] else \
            f"{(220.0 - at(sensitivity, x)) / 91.5:.6f}"
        rows.append((f"{nm:.1f}", value))
    write(args.output_dir / "kodak_2302_spectral_sensitivity_curves.csv",
          ("wavelength_nm", "blue_sensitive_log_sensitivity"), rows)

    grain = images["granularity"]
    rgb = np.asarray(grain, dtype=np.int16)
    solid_guide = [(143, 480), (225, 474), (270, 455), (300, 428),
                   (330, 390), (360, 330), (390, 261), (420, 190), (437, 155)]
    dashed_guide = [(143, 460), (200, 451), (240, 442), (270, 432),
                    (300, 413), (330, 396), (360, 384), (390, 375), (437, 366)]
    density_path, grain_path = [], []
    for x in range(143, 440):
        candidates = [y for y in range(150, 485)
                      if rgb[y, x, 2] > 130 and rgb[y, x, 2] > 1.6 * rgb[y, x, 0]
                      and rgb[y, x, 2] > 1.6 * rgb[y, x, 1]]
        for guide, path in ((solid_guide, density_path), (dashed_guide, grain_path)):
            closest = min(candidates, key=lambda y: abs(y - at(guide, x)), default=None)
            if closest is not None and abs(closest - at(guide, x)) < 14:
                path.append((x, float(closest)))
    overlay(grain, [(density_path, "red"), (grain_path, "lime")],
            args.overlay_dir / "kodak_2302_granularity_overlay.png")
    rows = []
    for step in range(251):
        log_e = step * 0.01
        x = 143.0 + log_e * 114.5
        density = (485.0 - at(density_path, x)) / 97.25
        sigma = 0.001 * 10 ** ((485.0 - at(grain_path, x)) / 100.0)
        rows.append((f"{log_e:.4f}", *([f"{density:.6f}"] * 3),
                     *([f"{sigma:.7f}"] * 3)))
    write(args.output_dir / "kodak_2302_diffuse_rms_granularity_curves.csv",
          ("log_exposure_lux_seconds", "red_density", "green_density", "blue_density",
           "red_diffuse_rms_granularity", "green_diffuse_rms_granularity",
           "blue_diffuse_rms_granularity"), rows)

    # Process-control graphs are retained as traced measurements for review.
    process_paths = {}
    for name, image, top, bottom in (
        ("gamma", images["gamma"], 470, 810),
        ("fog_hq", images["fog_hq"], 790, 880),
        ("fog_aa", images["fog_aa"], 470, 810),
    ):
        points = pixels(image, 180, 1230, top, bottom)
        if points:
            process_paths[name] = points
            overlay(image, [(points, "red")],
                    args.overlay_dir / f"kodak_2302_{name}_overlay.png")
            # The AA panel is labeled as net fog but has a gamma axis and
            # repeats the gamma-shaped plot; do not encode it as fog data.
            if name == "fog_aa":
                continue
            rows = []
            for tenth in range(20, 91):
                minutes = tenth / 10.0
                x = 180.0 + (minutes - 2.0) * (1193.0 / 8.0)
                if x < points[0][0] or x > points[-1][0]:
                    continue
                y = at(points, x)
                value = (886.0 - y) * (3.0 / 603.0) + 1.0 if name == "gamma" \
                    else (886.0 - y) * (0.08 / 603.0) + 0.01
                rows.append((f"{minutes:.1f}", f"{value:.6f}"))
            write(args.output_dir / f"kodak_2302_d97_{name}_versus_time.csv",
                  ("development_minutes", "gamma" if name == "gamma" else "net_fog_density"), rows)

    if shutil.which("pdftoppm"):
        with tempfile.TemporaryDirectory() as temporary:
            prefix = Path(temporary) / "page"
            subprocess.run(["pdftoppm", "-f", "2", "-l", "4", "-r", "150",
                            "-png", str(args.pdf), str(prefix)], check=True)
            page2 = Image.open(f"{prefix}-2.png").convert("RGB")
            page3 = Image.open(f"{prefix}-3.png").convert("RGB")
            page4 = Image.open(f"{prefix}-4.png").convert("RGB")
            page_overlay(page2,
                         [(mtf, "red", images["mtf"].size,
                           (245.7499836, 184.1910973, 330.0, 98.9241065))],
                         args.overlay_dir / "kodak_2302_page2_mtf_overlay.png")
            chart_transform = (235.1591928, 176.2499758, 324.0, 259.1060117)
            chart_paths = [(paths[n], c, chart.size, chart_transform) for n, c in
                           (("2m", "magenta"), ("3_5m", "cyan"), ("5m", "lime"),
                            ("7m", "orange"), ("9m", "red"))]
            page_overlay(page3, chart_paths + [
                (density_path, "red", grain.size,
                 (247.5499763, 185.5402969, 42.0, 553.9496934)),
                (grain_path, "lime", grain.size,
                 (247.5499763, 185.5402969, 42.0, 553.9496934)),
                (sensitivity, "red", images["sensitivity"].size,
                 (248.6970578, 186.3999955, 324.0, 58.3959945)),
            ], args.overlay_dir / "kodak_2302_page3_curves_overlay.png")
            page_overlay(page4, [
                (process_paths["gamma"], "red", images["gamma"].size,
                 (246.649992, 184.8657291, 36.0, 557.5742733)),
                (process_paths["fog_hq"], "red", images["fog_hq"].size,
                 (241.8258139, 181.2499793, 40.5, 272.1304834)),
                (process_paths["fog_aa"], "orange", images["fog_aa"].size,
                 (242.0927393, 181.4499882, 329.749939, 558.4399043)),
            ], args.overlay_dir / "kodak_2302_page4_process_overlay.png")
    print(f"source_sha256={digest}")


if __name__ == "__main__":
    main()
