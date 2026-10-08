#!/usr/bin/env python3
"""Digitize the verified vector graphs in Kodak H-1-5245t into FilmViz CSVs.

The source PDF is supplied as an argument, not bundled. See README.md for the
axis anchors and the limits of this measurement extraction.
"""

import argparse
import csv
import hashlib
import math
from pathlib import Path

import pdfplumber

from preview_pdf_vectors import SOURCE_SHA256


PREFIX = "eastman_exr_50d_5245"


def curve(page, *indices):
    points = [point for index in indices for point in page.curves[index]["pts"]]
    points.sort(key=lambda point: point[0])
    # Path joins occasionally repeat the same abscissa.
    result = []
    for x, y in points:
        if result and x - result[-1][0] < 1e-5:
            result[-1] = (x, 0.5 * (result[-1][1] + y))
        else:
            result.append((x, y))
    return result


def sample(points, x, *, left="none", right="none"):
    if x < points[0][0]:
        return points[0][1] if left == "clamp" else None
    if x > points[-1][0]:
        if right == "clamp":
            return points[-1][1]
        if right == "linear":
            # Use the last two PDF points separated by at least 3pt; using
            # adjacent Bezier tessellation points amplifies quantization.
            last = points[-1]
            prior = next(point for point in reversed(points[:-1]) if last[0] - point[0] >= 3.0)
            return last[1] + (x - last[0]) * (last[1] - prior[1]) / (last[0] - prior[0])
        return None
    lo, hi = 0, len(points) - 1
    while hi - lo > 1:
        mid = (lo + hi) // 2
        if points[mid][0] < x:
            lo = mid
        else:
            hi = mid
    x0, y0 = points[lo]
    x1, y1 = points[hi]
    return y0 + (x - x0) * (y1 - y0) / (x1 - x0)


def write_csv(output, suffix, header, rows):
    filename = output / f"{PREFIX}_{suffix}.csv"
    with filename.open("w", newline="") as handle:
        writer = csv.writer(handle)
        writer.writerow(header)
        writer.writerows(rows)
    return filename


def formatted(value, digits=6):
    return "" if value is None else f"{value:.{digits}f}"


def digitize_characteristic(page, output):
    # Camera-stop tick centers: -6 at x=407.0, 0 at x=462.5, +6 at x=518.0.
    # The lower axis gives log exposure -0.7 at zero camera stops.
    paths = (curve(page, 9, 10), curve(page, 8), curve(page, 7))  # B, G, R
    rows = []
    for tenth in range(-80, 81):
        stops = tenth / 10.0
        x = 462.5 + stops * (111.0 / 12.0)
        densities = []
        for path in paths:
            # The published paths end near +3 camera stops. Beyond the
            # measured domain, hold the last density rather than inventing a
            # straight-line shoulder.
            y = sample(path, x, left="clamp", right="clamp")
            densities.append(max(0.0, (275.4 - y) * (3.0 / 184.9)))
        rows.append((formatted(stops), formatted(-0.7 + math.log10(2.0) * stops),
                     *(formatted(density) for density in densities)))
    return write_csv(output, "sensitometric_curves",
                     ("camera_stops", "log_exposure_lux_seconds", "curve_high_density",
                      "curve_mid_density", "curve_low_density"), rows)


def digitize_mtf(page, output):
    paths = (curve(page, 12), curve(page, 11), curve(page, 13))  # B, G, R
    rows = []
    for index in range(161):
        frequency = math.exp(math.log(600.0) * index / 160.0)
        x = 350.8 + 202.5 * math.log(frequency) / math.log(600.0)
        values = []
        for path in paths:
            y = sample(path, x, left="clamp")
            values.append(None if y is None else 10.0 ** ((534.0 - y) / 66.75))
        rows.append((formatted(frequency), *(formatted(value) for value in values)))
    return write_csv(output, "modulation_transfer_function_curves",
                     ("cycles_per_mm", "blue_mtf_percent", "green_mtf_percent",
                      "red_mtf_percent"), rows)


def digitize_sensitivity(page, output):
    paths = (curve(page, 77), curve(page, 76), curve(page, 78))  # Y, M, C
    rows = []
    for wavelength in range(380, 701, 5):
        x = 74.65 + 0.4019 * (wavelength - 250.0)
        values = []
        for path in paths:
            y = sample(path, x)
            values.append(None if y is None else (504.1 - y) / 38.05)
        rows.append((formatted(wavelength, 1), *(formatted(value) for value in values)))
    return write_csv(output, "spectral_sensitivity_curves",
                     ("wavelength_nm", "yellow_forming_layer", "magenta_forming_layer",
                      "cyan_forming_layer"), rows)


def digitize_dye(page, output):
    paths = (curve(page, 80), curve(page, 79), curve(page, 84, 85),
             curve(page, 82, 83), curve(page, 81))  # minimum, neutral, C, M, Y
    rows = []
    for wavelength in range(380, 701, 5):
        x = 358.6 + 0.3690 * (wavelength - 300.0)
        values = []
        for path in paths:
            y = sample(path, x)
            values.append(None if y is None else max(0.0, (228.6 - y) / 92.3))
        rows.append((formatted(wavelength, 1), *(formatted(value) for value in values), "5", "5"))
    return write_csv(output, "spectral_dye_density_curves",
                     ("wavelength_nm", "minimum_density", "midscale_neutral_density",
                      "cyan_peak_normalized", "magenta_peak_normalized",
                      "yellow_peak_normalized", "source_spacing_nm", "working_spacing_nm"), rows)


def digitize_granularity(page, output):
    # The graph has no numeric exposure ticks. Its x coordinate is retained as
    # a normalized plot fraction; production sampling eliminates it by mapping
    # the measured Status-M density to the corresponding sigma on this graph.
    density = (curve(page, 74), curve(page, 73), curve(page, 75))  # B, G, R
    blue = curve(page, 2, *range(19, 35))
    green = curve(page, 1, 3, 6, 8, 9, 12, 13, 16, 18, 36, 37, 40, 42, 44,
                  45, 47, 50, 52, 71, 70, 68, 66, 63, 62, 59, 58, 54, 53)
    red = curve(page, 0, 4, 5, 7, 10, 11, 14, 15, 17, 35, 38, 39, 41, 43,
                46, 48, 49, 51, 72, 69, 67, 65, 64, 61, 60, 57, 56, 55)
    rows = []
    for index in range(186):
        x = 63.623 + index * (248.13 - 63.623) / 185.0
        d = [max(0.0, (246.3 - sample(path, x, left="clamp", right="clamp")) / 46.1)
             for path in density]
        sigmas = []
        for path in (blue, green, red):
            y = sample(path, x, left="clamp", right="clamp")
            sigmas.append(10.0 ** (-3.0 + (245.4 - y) / 42.6))
        rows.append((formatted(index / 185.0), *(formatted(value) for value in d),
                     *(formatted(value, 7) for value in sigmas)))
    return write_csv(output, "diffuse_rms_granularity_curves",
                     ("plot_x_fraction", "blue_density", "green_density", "red_density",
                      "blue_granularity_sigma_d", "green_granularity_sigma_d",
                      "red_granularity_sigma_d"), rows)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("pdf", type=Path)
    parser.add_argument("--output-dir", type=Path, required=True)
    args = parser.parse_args()
    digest = hashlib.sha256(args.pdf.read_bytes()).hexdigest()
    if digest != SOURCE_SHA256:
        parser.error(f"unexpected PDF revision: {digest}; inspect its axes and graph paths")
    args.output_dir.mkdir(parents=True, exist_ok=True)
    with pdfplumber.open(args.pdf) as pdf:
        files = (
            digitize_characteristic(pdf.pages[2], args.output_dir),
            digitize_mtf(pdf.pages[2], args.output_dir),
            digitize_sensitivity(pdf.pages[3], args.output_dir),
            digitize_dye(pdf.pages[3], args.output_dir),
            digitize_granularity(pdf.pages[3], args.output_dir),
        )
    for filename in files:
        print(filename)


if __name__ == "__main__":
    main()
