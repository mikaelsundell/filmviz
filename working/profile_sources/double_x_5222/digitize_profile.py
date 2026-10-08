#!/usr/bin/env python3
"""Trace embedded raster graphs from Kodak H-1-5222 and write FilmViz resources.

The source PDF is supplied separately. Curve extraction follows seeded dark
pixel ridges in the original embedded images; the overlay is the audit.
"""

import argparse
import csv
import hashlib
import io
import math
from pathlib import Path

import numpy as np
from PIL import Image, ImageDraw
from pypdf import PdfReader


PREFIX = "eastman_double_x_5222"
SOURCE_SHA256 = "bd51f37e9fb6123e8de21ebf0954a41f2cbcc9060ad0e7b7ebdecb461b2c585f"


def trace(image, x_first, x_last, y_start, grid_rows, grid_columns, width=7, slope_limit=2.5):
    pixels = np.asarray(image.convert("L"))
    y = float(y_start)
    slope = 0.0
    points = []
    direction = 1 if x_last >= x_first else -1
    for x in range(x_first, x_last + direction, direction):
        predicted = y + slope
        if any(abs(x - column) <= 1 for column in grid_columns):
            points.append((x, predicted))
            y = predicted
            continue
        candidates = []
        for yy in range(max(1, int(predicted) - width),
                        min(pixels.shape[0] - 1, int(predicted) + width + 1)):
            if any(abs(yy - row) <= 1 for row in grid_rows):
                continue
            shade = float(pixels[yy, x]) / 255.0
            if shade > 0.72:
                continue
            score = 3.0 * shade + 0.50 * abs(yy - predicted)
            candidates.append((score, yy))
        if candidates:
            next_y = float(min(candidates)[1])
            slope = max(-slope_limit, min(slope_limit, 0.72 * slope + 0.28 * (next_y - y)))
            y = next_y
        else:
            y = predicted
        points.append((x, y))
    return points if direction > 0 else list(reversed(points))


def interpolate(points, x):
    if x <= points[0][0]:
        return points[0][1]
    if x >= points[-1][0]:
        return points[-1][1]
    lo = int(math.floor(x)) - points[0][0]
    t = x - math.floor(x)
    return (1.0 - t) * points[lo][1] + t * points[lo + 1][1]


def write_csv(path, heading, data):
    with path.open("w", newline="") as handle:
        writer = csv.writer(handle, lineterminator="\n")
        writer.writerow(heading)
        writer.writerows(data)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("pdf", type=Path)
    parser.add_argument("--output-dir", type=Path, required=True)
    parser.add_argument("--overlay-dir", type=Path, required=True)
    args = parser.parse_args()
    digest = hashlib.sha256(args.pdf.read_bytes()).hexdigest()
    if digest != SOURCE_SHA256:
        parser.error("source PDF differs from audited Kodak H-1-5222 copy")
    reader = PdfReader(args.pdf)
    if len(reader.pages) != 3:
        parser.error("expected the three-page Kodak H-1-5222 technical data PDF")
    images = {
        "characteristic": Image.open(io.BytesIO(reader.pages[2].images[0].data)).convert("RGB"),
        "sensitivity": Image.open(io.BytesIO(reader.pages[2].images[1].data)).convert("RGB"),
        "mtf": Image.open(io.BytesIO(reader.pages[1].images[0].data)).convert("RGB"),
    }
    for name in ("characteristic_4m", "characteristic_5m", "characteristic_9m", "characteristic_12m"):
        images[name] = images["characteristic"].copy()
    if [images[key].size for key in ("characteristic", "sensitivity", "mtf")] != [
        (734, 751), (740, 688), (741, 615)
    ]:
        parser.error("graph image geometry changed; recheck axis anchors and seeds")

    paths = {
        "characteristic": trace(images["characteristic"], 469, 110, 430,
                                (100, 241, 383, 524, 666), (101, 243, 385, 527, 669)),
        "characteristic_9m": trace(images["characteristic_9m"], 469, 110, 385,
                                   (100, 241, 383, 524, 666), (101, 243, 385, 527, 669)),
        "characteristic_4m": trace(images["characteristic_4m"], 469, 110, 489,
                                   (100, 241, 383, 524, 666), (101, 243, 385, 527, 669)),
        "characteristic_5m": trace(images["characteristic_5m"], 469, 110, 467,
                                   (100, 241, 383, 524, 666), (101, 243, 385, 527, 669)),
        "characteristic_12m": trace(images["characteristic_12m"], 469, 110, 310,
                                    (100, 241, 383, 524, 666), (101, 243, 385, 527, 669)),
        "sensitivity": trace(images["sensitivity"], 291, 622, 162,
                             (48, 164, 281, 397, 514),
                             (103, 165, 227, 289, 350, 412, 473, 535, 596, 658, 719),
                             width=15, slope_limit=12.0),
        "mtf": trace(images["mtf"], 182, 540, 109,
                     (61, 120, 153, 189, 227, 262, 326, 389, 455, 530),
                     (95, 161, 200, 229, 249, 315, 385, 474, 540, 606, 716)),
    }

    args.output_dir.mkdir(parents=True, exist_ok=True)
    args.overlay_dir.mkdir(parents=True, exist_ok=True)
    for name, image in images.items():
        draw = ImageDraw.Draw(image)
        draw.line(paths[name], fill=(230, 35, 45), width=2)
        image.save(args.overlay_dir / f"double_x_{name}_overlay.png")

    for name, filename, gamma in (
        ("characteristic", f"{PREFIX}_sensitometric_curves.csv", 0.66),
        ("characteristic_9m", f"{PREFIX}_d96_9m_sensitometric_curves.csv", 0.84),
        ("characteristic_4m", f"{PREFIX}_d96_4m_sensitometric_curves.csv", 0.50),
        ("characteristic_5m", f"{PREFIX}_d96_5m_sensitometric_curves.csv", 0.56),
        ("characteristic_12m", f"{PREFIX}_d96_12m_sensitometric_curves.csv", 1.05),
    ):
        observed_log_e_max = -3.0 + (paths[name][-1][0] - 101.0) / 142.0
        observed_density_max = (666.0 - paths[name][-1][1]) / 141.5
        characteristic = []
        for tenth in range(-80, 81):
            stops = tenth / 10.0
            log_e = -1.7 + stops * math.log10(2.0)
            x = 101.0 + (log_e + 3.0) * 142.0
            if log_e > observed_log_e_max:
                # The chart terminates before any measured shoulder. Extend
                # its straight portion with Kodak's labeled control gamma;
                # never silently flatten highlights at the last plot pixel.
                density = observed_density_max + gamma * (log_e - observed_log_e_max)
            else:
                density = max(0.0, (666.0 - interpolate(paths[name], x)) / 141.5)
            characteristic.append((f"{stops:.4f}", f"{log_e:.6f}",
                                   f"{density:.6f}", f"{density:.6f}", f"{density:.6f}"))
        write_csv(args.output_dir / filename,
                  ("camera_stops", "log_exposure_lux_seconds", "curve_high_density",
                   "curve_mid_density", "curve_low_density"), characteristic)

    sensitivity = []
    for nm in range(380, 701, 5):
        x = 103.0 + (nm - 250.0) * 1.232
        value = "" if x < paths["sensitivity"][0][0] or x > paths["sensitivity"][-1][0] else \
            f"{(397.0 - interpolate(paths['sensitivity'], x)) / 116.5:.6f}"
        sensitivity.append((f"{nm:.1f}", value, value, value))
    write_csv(args.output_dir / f"{PREFIX}_spectral_sensitivity_curves.csv",
              ("wavelength_nm", "yellow_forming_layer", "magenta_forming_layer",
               "cyan_forming_layer"), sensitivity)

    mtf = []
    for index in range(161):
        frequency = math.exp(math.log(600.0) * index / 160.0)
        x = 95.0 + math.log10(frequency) * (621.0 / math.log10(600.0))
        value = "" if x < paths["mtf"][0][0] or x > paths["mtf"][-1][0] else \
            f"{10 ** ((120.0 - interpolate(paths['mtf'], x)) / 205.0) * 100.0:.6f}"
        mtf.append((f"{frequency:.6f}", value, value, value))
    write_csv(args.output_dir / f"{PREFIX}_modulation_transfer_function_curves.csv",
              ("cycles_per_mm", "blue_mtf_percent", "green_mtf_percent", "red_mtf_percent"), mtf)

    # The PDF contains one scalar observation, RMS granularity 14 at net
    # diffuse visual density 1.0 and a 48-micrometer aperture. A constant
    # density law is a transparent placeholder, not a measured grain curve.
    write_csv(args.output_dir / f"{PREFIX}_diffuse_rms_granularity_curves.csv",
              ("plot_x_fraction", "blue_density", "green_density", "red_density",
               "blue_granularity_sigma_d", "green_granularity_sigma_d",
               "red_granularity_sigma_d"),
              [(f"{i / 16.0:.6f}", f"{i / 4.0:.6f}", f"{i / 4.0:.6f}",
                f"{i / 4.0:.6f}", "0.0140000", "0.0140000", "0.0140000")
               for i in range(17)])
    print(f"source_sha256={digest}")
    print(args.output_dir)
    print(args.overlay_dir)


if __name__ == "__main__":
    main()
