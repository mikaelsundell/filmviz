#!/usr/bin/env python3
# SPDX-License-Identifier: BSD-3-Clause
# Copyright (c) 2026 - present Mikael Sundell
# https://github.com/mikaelsundell/filmviz

"""Freeze and check the per-stock rendering baseline.

The baseline records, for the installed runtime packages, what every stock
renders today, so that a later change to profile data can be compared stock by
stock against it. It has four layers:

A. curves    every package series the runtime reads, as a SHA-256 digest of its
             points plus point count and x/y range (package identity first);
B. probes    per-stage values from FilmPipeline::probe for a fixed set of AP0
             colours: negative Status-M density, calibrated negative density,
             print density and output AP0;
C. renders   the same probe colours rendered through the exact CPU image path
             (no LUT acceleration, no grain, halation or MTF), output linear AP0
             written as 16-bit PPM (integer-only, limited to 0..1);
S. stills    optional: reference images downscaled to 512 px, rendered through
             the exact CPU path; 16 x 9 block means are stored, the images are
             written under the ignored working/ directory only.

Configurations: every renderable negative variant with every compatible print
and with no print, and every reversal variant with no print (the pipeline
refuses a print for a reversal). The default configuration of a film is colour
negative with kodak-2383, black-and-white negative with kodak-2302 and reversal
with no print.

`freeze` writes the baseline under tests/baselines/stocks/. `check` recomputes
layers A-C (and S with --stills) and compares them with the baseline. The
default tolerances detect any change beyond float noise on the same platform
(probe values to 1e-5, 16-bit renders to one step per channel); `--tolerance
standard` applies the proposed acceptance tolerances for a profile-data change
(colour: Delta E 2000 mean 0.2, p99 0.5, max 1.0; density: 0.005 D neutral,
0.01 D elsewhere).
"""

import argparse
import datetime
import gzip
import hashlib
import json
import math
import os
import platform
import shutil
import struct
import subprocess
import sys
import tempfile

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
CURVE_KINDS = ("characteristic", "spectral_density", "spectral_sensitivity", "granularity", "mtf")
STAGES = ("negative_status_m", "negative_calibrated", "print_density", "output_ap0")
STILLS = (
    "ARRI_jonas.dpx",
    "ARRi_horse.dpx",
    "ARRI_mikael.dpx",
    "logctool_LogC3_colorchecker_DCI_2K.exr",
    "logctool_LogC3_stepchart_DCI_2K.exr",
)
STILL_WIDTH = 512
BLOCKS_X, BLOCKS_Y = 16, 9
PROBE_WIDTH = 32
# exact: any change beyond float noise. Renders are 16-bit, and a value lying on
# a rounding tie can flip by one step with a last-bit float difference, so
# renders may differ by one step per channel; Delta E is reported, not gated,
# because one step near black is already Delta E 2000 ~0.05. Probe values are
# unquantized floats and must agree to 1e-5 (relative for output AP0).
# standard: proposed acceptance tolerances for a profile-data change.
TOLERANCES = {
    "exact": {"delta_e_mean": None, "delta_e_p99": None, "delta_e_max": None, "render_steps": 1,
              "density_neutral": 1e-5, "density_other": 1e-5, "output_relative": 1e-5},
    "standard": {"delta_e_mean": 0.2, "delta_e_p99": 0.5, "delta_e_max": 1.0, "render_steps": None,
                 "density_neutral": 0.005, "density_other": 0.01, "output_relative": None},
}


# ----------------------------------------------------------------------------
# Probe set


def probe_colours():
    """Return (group, AP0 RGB) pairs: neutral ramp, saturated hues, AP0 cube."""
    probes = []
    for step in range(-24, 25):
        value = 0.18 * 2.0 ** (step / 3.0)
        probes.append(("neutral", (value, value, value)))
    hues = ((1, 0, 0), (0, 1, 0), (0, 0, 1), (0, 1, 1), (1, 0, 1), (1, 1, 0))
    for stops in (-2, 0, 2):
        on = 0.18 * 2.0 ** stops
        for hue in hues:
            probes.append(("saturated", tuple(on if c else on / 32.0 for c in hue)))
    levels = [0.0] + [0.18 * 2.0 ** s for s in (-4, -2, -1, 0, 1, 3)]
    for r in levels:
        for g in levels:
            for b in levels:
                probes.append(("cube", (r, g, b)))
    return probes


# OpenImageIO reads PFM scanlines top row first (y = 0 first), unlike the
# bottom-up order of the original PFM description; the writer follows
# OpenImageIO so that probe pixel (u, v) and render pixel index agree.


def write_pfm(path, width, height, pixels):
    """Write a little-endian RGB PFM in OpenImageIO row order; pixels are top row first."""
    with open(path, "wb") as out:
        out.write(b"PF\n%d %d\n-1.0\n" % (width, height))
        for y in range(height):
            for x in range(width):
                out.write(struct.pack("<3f", *pixels[y * width + x]))


def read_ppm16(path):
    """Read the 16-bit binary PPM that ImageProcessor writes; returns (width, height, RGB in 0..1, top row first)."""
    with open(path, "rb") as source:
        data = source.read()
    fields, position = [], 0
    while len(fields) < 4:
        while data[position:position + 1].isspace():
            position += 1
        if data[position:position + 1] == b"#":
            position = data.index(b"\n", position)
            continue
        end = position
        while not data[end:end + 1].isspace():
            end += 1
        fields.append(data[position:end])
        position = end
    position += 1
    if fields[0] != b"P6" or int(fields[3]) != 65535:
        raise RuntimeError("not a 16-bit binary PPM: " + path)
    width, height = int(fields[1]), int(fields[2])
    values = struct.unpack(">%dH" % (width * height * 3), data[position:position + width * height * 6])
    return width, height, [(values[i] / 65535.0, values[i + 1] / 65535.0, values[i + 2] / 65535.0)
                           for i in range(0, len(values), 3)]


# ----------------------------------------------------------------------------
# Colour difference: AP0 (D60) -> XYZ -> Bradford D50 -> CIELAB -> Delta E 2000

AP0_TO_XYZ = ((0.9525523959, 0.0, 0.0000936786),
              (0.3439664498, 0.7281660966, -0.0721325464),
              (0.0, 0.0, 1.0088251844))
BRADFORD = ((0.8951, 0.2664, -0.1614), (-0.7502, 1.7135, 0.0367), (0.0389, -0.0685, 1.0296))
D60 = (0.95265, 1.0, 1.00883)
D50 = (0.96422, 1.0, 0.82521)


def _mul(m, v):
    return tuple(sum(m[r][c] * v[c] for c in range(3)) for r in range(3))


def _inverse(m):
    a, b, c = m
    det = (a[0] * (b[1] * c[2] - b[2] * c[1]) - a[1] * (b[0] * c[2] - b[2] * c[0])
           + a[2] * (b[0] * c[1] - b[1] * c[0]))
    return (((b[1] * c[2] - b[2] * c[1]) / det, (a[2] * c[1] - a[1] * c[2]) / det, (a[1] * b[2] - a[2] * b[1]) / det),
            ((b[2] * c[0] - b[0] * c[2]) / det, (a[0] * c[2] - a[2] * c[0]) / det, (a[2] * b[0] - a[0] * b[2]) / det),
            ((b[0] * c[1] - b[1] * c[0]) / det, (a[1] * c[0] - a[0] * c[1]) / det, (a[0] * b[1] - a[1] * b[0]) / det))


def _adaptation():
    source, target = _mul(BRADFORD, D60), _mul(BRADFORD, D50)
    scale = ((target[0] / source[0], 0, 0), (0, target[1] / source[1], 0), (0, 0, target[2] / source[2]))
    inverse = _inverse(BRADFORD)
    left = tuple(tuple(sum(inverse[r][k] * scale[k][c] for k in range(3)) for c in range(3)) for r in range(3))
    return tuple(tuple(sum(left[r][k] * BRADFORD[k][c] for k in range(3)) for c in range(3)) for r in range(3))


ADAPT = _adaptation()


def ap0_to_lab(rgb):
    xyz = _mul(ADAPT, _mul(AP0_TO_XYZ, rgb))

    def f(t):
        return t ** (1.0 / 3.0) if t > 216.0 / 24389.0 else (24389.0 / 27.0 * t + 16.0) / 116.0

    fx, fy, fz = (f(max(xyz[i], 0.0) / D50[i]) for i in range(3))
    return (116.0 * fy - 16.0, 500.0 * (fx - fy), 200.0 * (fy - fz))


def delta_e_2000(lab1, lab2):
    l1, a1, b1 = lab1
    l2, a2, b2 = lab2
    c1, c2 = math.hypot(a1, b1), math.hypot(a2, b2)
    cm = (c1 + c2) / 2.0
    g = 0.5 * (1.0 - math.sqrt(cm ** 7 / (cm ** 7 + 25.0 ** 7)))
    a1p, a2p = (1.0 + g) * a1, (1.0 + g) * a2
    c1p, c2p = math.hypot(a1p, b1), math.hypot(a2p, b2)
    h1p = math.degrees(math.atan2(b1, a1p)) % 360.0
    h2p = math.degrees(math.atan2(b2, a2p)) % 360.0
    dl, dc = l2 - l1, c2p - c1p
    if c1p * c2p == 0.0:
        dh = 0.0
    else:
        dh = h2p - h1p
        dh -= 360.0 if dh > 180.0 else 0.0
        dh += 360.0 if dh < -180.0 else 0.0
    dhh = 2.0 * math.sqrt(c1p * c2p) * math.sin(math.radians(dh / 2.0))
    lm, cmp_ = (l1 + l2) / 2.0, (c1p + c2p) / 2.0
    if c1p * c2p == 0.0:
        hm = h1p + h2p
    elif abs(h1p - h2p) <= 180.0:
        hm = (h1p + h2p) / 2.0
    else:
        hm = (h1p + h2p + 360.0) / 2.0 if h1p + h2p < 360.0 else (h1p + h2p - 360.0) / 2.0
    t = (1.0 - 0.17 * math.cos(math.radians(hm - 30.0)) + 0.24 * math.cos(math.radians(2.0 * hm))
         + 0.32 * math.cos(math.radians(3.0 * hm + 6.0)) - 0.20 * math.cos(math.radians(4.0 * hm - 63.0)))
    sl = 1.0 + 0.015 * (lm - 50.0) ** 2 / math.sqrt(20.0 + (lm - 50.0) ** 2)
    sc, sh = 1.0 + 0.045 * cmp_, 1.0 + 0.015 * cmp_ * t
    rt = (-2.0 * math.sqrt(cmp_ ** 7 / (cmp_ ** 7 + 25.0 ** 7))
          * math.sin(math.radians(60.0 * math.exp(-(((hm - 275.0) / 25.0) ** 2)))))
    return math.sqrt((dl / sl) ** 2 + (dc / sc) ** 2 + (dhh / sh) ** 2 + rt * (dc / sc) * (dhh / sh))


def delta_e_stats(reference, current):
    indexed = [delta_e_2000(ap0_to_lab(a), ap0_to_lab(b)) for a, b in zip(reference, current)]
    if not indexed:
        return {"mean": 0.0, "p99": 0.0, "max": 0.0, "worst": -1}
    values = sorted(indexed)
    return {"mean": sum(values) / len(values), "p99": values[min(len(values) - 1, int(0.99 * len(values)))],
            "max": values[-1], "worst": indexed.index(values[-1])}


# ----------------------------------------------------------------------------
# Inventory and configurations


def load_module(module_dir):
    sys.path.insert(0, os.path.abspath(module_dir))
    import filmviz_python  # noqa: E402
    return filmviz_python


def inventory(fv, resources):
    variants = []
    for stock in fv.profile_inventory(resources):
        for variant in stock["variants"]:
            variants.append({"stock": stock["identifier"], "asset": stock["asset"], "function": stock["function"],
                             "monochrome": stock["image_type"] == "monochrome",
                             "identifier": variant["identifier"], "renderable": variant["renderable"]})
    return variants


def configurations(variants):
    films = [v for v in variants if v["renderable"] and v["function"] in ("negative", "reversal")]
    prints = [v for v in variants if v["renderable"] and v["function"] == "print"]
    configs = []
    for film in films:
        if film["function"] == "reversal":
            default = "none"
        else:
            default = "kodak-2302" if film["monochrome"] else "kodak-2383"
        # A reversal is the viewed positive: the pipeline refuses a print for it.
        compatible = [] if film["function"] == "reversal" else [
            p["identifier"] for p in prints if p["monochrome"] == film["monochrome"]]
        for paired in compatible + ["none"]:
            configs.append({"negative": film["identifier"], "print": paired, "default": paired == default})
    return configs


def config_key(config):
    return config["negative"] + "|" + config["print"]


# ----------------------------------------------------------------------------
# Layers


def file_sha256(path):
    digest = hashlib.sha256()
    with open(path, "rb") as source:
        for block in iter(lambda: source.read(1 << 20), b""):
            digest.update(block)
    return digest.hexdigest()


def package_identity(resources):
    native = os.path.join(resources, "profiles", "native")
    catalog = json.load(open(os.path.join(native, "catalog.json")))
    return {
        "catalog_source_revision": catalog.get("source_revision"),
        "renderer_policies_sha256": file_sha256(os.path.join(resources, "profiles", "renderer-policies.json")),
        "packages": {name: file_sha256(os.path.join(native, name)) for name in sorted(os.listdir(native))
                     if name.endswith(".fvprofile") or name == "catalog.json"},
    }


def curve_layer(fv, resources, variants):
    curves = {}
    for variant in variants:
        entry = {}
        for kind in CURVE_KINDS:
            try:
                unit, series = fv.profile_curves(resources, "inventory", variant["identifier"], kind)
            except RuntimeError:
                continue
            for name, points in series:
                digest = hashlib.sha256(repr([(float(x), float(y)) for x, y in points]).encode()).hexdigest()
                xs, ys = [p[0] for p in points], [p[1] for p in points]
                entry[kind + ":" + name] = {"unit": unit, "count": len(points), "sha256": digest,
                                            "x": [min(xs), max(xs)] if xs else [], "y": [min(ys), max(ys)] if ys else []}
        curves[variant["identifier"]] = entry
    return curves


def probe_image(directory, probes):
    height = (len(probes) + PROBE_WIDTH - 1) // PROBE_WIDTH
    pixels = [p[1] for p in probes] + [(0.18, 0.18, 0.18)] * (PROBE_WIDTH * height - len(probes))
    path = os.path.join(directory, "probe.pfm")
    write_pfm(path, PROBE_WIDTH, height, pixels)
    return path, height


def probe_uv(index, height):
    return ((index % PROBE_WIDTH) / (PROBE_WIDTH - 1.0), (index // PROBE_WIDTH) / max(height - 1.0, 1.0))


def stage_layer(fv, resources, image, height, probes, config, indices):
    result = {stage: [] for stage in STAGES}
    for index in indices:
        u, v = probe_uv(index, height)
        values = fv.probe_image_pixel(resources=resources, input_filename=image, input="ap0-linear",
                                      negative=config["negative"], print=config["print"], u=u, v=v)
        expected = probes[index][1]
        if max(abs(a - b) for a, b in zip(values["ap0_input"], expected)) > 1e-6 * max(1.0, max(expected)):
            raise RuntimeError("probe %d read %s, expected %s" % (index, values["ap0_input"], expected))
        for stage in STAGES:
            result[stage].append([float(x) for x in values[stage]])
    return result


def render_layer(fv, resources, image, config, directory, count):
    output = os.path.join(directory, "render.ppm")
    fv.process_image(resources=resources, input_filename=image, output_filename=output, input="ap0-linear",
                     negative=config["negative"], print=config["print"], output="ap0-linear",
                     use_lut_acceleration=False)
    _, _, pixels = read_ppm16(output)
    return [list(p) for p in pixels[:count]]


def find_oiiotool():
    candidates = [shutil.which("oiiotool")]
    if os.environ.get("THIRDPARTY_DIR"):
        candidates.append(os.path.join(os.environ["THIRDPARTY_DIR"], "bin", "oiiotool"))
    for candidate in candidates:
        if candidate and os.path.exists(candidate):
            return candidate
    raise RuntimeError("oiiotool not found: put it on PATH or set THIRDPARTY_DIR")


def block_means(pixels, width, height):
    means = []
    for by in range(BLOCKS_Y):
        for bx in range(BLOCKS_X):
            x0, x1 = bx * width // BLOCKS_X, (bx + 1) * width // BLOCKS_X
            y0, y1 = by * height // BLOCKS_Y, (by + 1) * height // BLOCKS_Y
            total, count = [0.0, 0.0, 0.0], 0
            for y in range(y0, y1):
                row = y * width
                for x in range(x0, x1):
                    p = pixels[row + x]
                    total[0] += p[0]
                    total[1] += p[1]
                    total[2] += p[2]
                    count += 1
            means.append([t / max(count, 1) for t in total])
    return means


def still_layer(fv, resources, configs, prints, work):
    """Render downscaled stills for default configurations and one reference film per print."""
    oiiotool = find_oiiotool()
    inputs = os.path.join(work, "inputs")
    renders = os.path.join(work, "renders")
    os.makedirs(inputs, exist_ok=True)
    os.makedirs(renders, exist_ok=True)
    sources = {}
    for name in STILLS:
        source = os.path.join(ROOT, "resources", "references", "images", name)
        target = os.path.join(inputs, os.path.splitext(name)[0] + "_%d.exr" % STILL_WIDTH)
        if not os.path.exists(target):
            subprocess.check_call([oiiotool, source, "--resize", "%dx0" % STILL_WIDTH, "-d", "float", "-o", target])
        sources[name] = target
    reference_film = {False: "vision250d5246", True: "double-x-5222"}
    selected = [c for c in configs if c["default"]]
    for paired in prints:
        film = reference_film[paired["monochrome"]]
        selected += [c for c in configs if c["negative"] == film and c["print"] == paired["identifier"]
                     and not c["default"]]
    result = {}
    for config in selected:
        entry = {}
        for name, source in sources.items():
            stem = "%s__%s__%s" % (config["negative"], config["print"], os.path.splitext(name)[0])
            output = os.path.join(renders, stem + ".ppm")
            fv.process_image(resources=resources, input_filename=source, output_filename=output,
                             input="awg3-logc3-ei800", negative=config["negative"], print=config["print"],
                             output="ap0-linear", use_lut_acceleration=False)
            width, height, pixels = read_ppm16(output)
            entry[name] = block_means(pixels, width, height)
        result[config_key(config)] = entry
        print("  stills", config_key(config), flush=True)
    return result


# ----------------------------------------------------------------------------
# Freeze and check


def rounded(value):
    if isinstance(value, float):
        return float("%.7g" % value)
    if isinstance(value, list):
        return [rounded(v) for v in value]
    if isinstance(value, dict):
        return {k: rounded(v) for k, v in value.items()}
    return value


def write_json(path, data, compress=False):
    text = json.dumps(rounded(data), sort_keys=True, separators=(",", ":"))
    if compress:
        with gzip.GzipFile(path, "wb", mtime=0) as out:
            out.write(text.encode())
    else:
        with open(path, "w") as out:
            out.write(json.dumps(rounded(data), sort_keys=True, indent=1) + "\n")


def read_json(path):
    if path.endswith(".gz"):
        with gzip.open(path, "rb") as source:
            return json.loads(source.read().decode())
    return json.load(open(path))


def git_commit():
    try:
        commit = subprocess.check_output(["git", "-C", ROOT, "rev-parse", "HEAD"], text=True).strip()
        dirty = subprocess.check_output(["git", "-C", ROOT, "status", "--porcelain", "--", "sources", "resources",
                                         "python"], text=True).strip()
        return commit + ("-dirty" if dirty else "")
    except (OSError, subprocess.CalledProcessError):
        return "unknown"


def compute(fv, resources, args, configs, probes, neutral_saturated, everything, work):
    probes_out, renders_out = {}, {}
    image, height = probe_image(work, probes)
    for number, config in enumerate(configs, 1):
        key = config_key(config)
        indices = everything if (config["default"] and not args.quick) else neutral_saturated
        if args.quick and not config["default"]:
            indices = []
        if indices:
            probes_out[key] = stage_layer(fv, resources, image, height, probes, config, indices)
        renders_out[key] = render_layer(fv, resources, image, config, work, len(probes))
        if indices:
            probed, rendered = probes_out[key]["output_ap0"][0], renders_out[key][indices[0]]
            # PPM holds 16-bit integers, so the render is the probe limited to 0..1 and quantized.
            if max(abs(min(max(a, 0.0), 1.0) - b) for a, b in zip(probed, rendered)) > 2.0 / 65535.0:
                raise RuntimeError("%s: render pixel %s differs from probe %s" % (key, rendered, probed))
        if args.verbose:
            print("  %3d/%d %s" % (number, len(configs), key), flush=True)
    return probes_out, renders_out


def freeze(fv, args):
    resources = os.path.abspath(args.resources)
    out = args.baseline_dir
    os.makedirs(out, exist_ok=True)
    variants = inventory(fv, resources)
    configs = configurations(variants)
    probes = probe_colours()
    everything = list(range(len(probes)))
    neutral_saturated = [i for i, p in enumerate(probes) if p[0] != "cube"]
    with tempfile.TemporaryDirectory() as work:
        print("curves", flush=True)
        curves = curve_layer(fv, resources, variants)
        print("probes and renders: %d configurations" % len(configs), flush=True)
        probes_out, renders_out = compute(fv, resources, args, configs, probes, neutral_saturated, everything, work)
    manifest = {
        "generated": datetime.datetime.now(datetime.timezone.utc).strftime("%Y-%m-%dT%H:%M:%SZ"),
        "filmviz_commit": git_commit(),
        "machine": {"system": platform.system(), "release": platform.release(), "machine": platform.machine(),
                    "python": platform.python_version()},
        "identity": package_identity(resources),
        "variants": variants,
        "configurations": configs,
        "probes": [{"group": g, "ap0": list(rgb)} for g, rgb in probes],
        "stages": list(STAGES),
        "render": "exact CPU path, use_lut_acceleration=False, input ap0-linear, output ap0-linear, "
                  "no grain, halation, MTF or lens effects; ImageProcessor writes 16-bit integers, so rendered "
                  "values are clipped to 0..1 and quantized to 1/65535; probes hold the unclipped float values",
        "probe_coverage": "default configurations: all probes; other configurations: neutral and saturated probes",
    }
    write_json(os.path.join(out, "manifest.json"), manifest)
    write_json(os.path.join(out, "curves.json"), curves)
    write_json(os.path.join(out, "probes.json.gz"), probes_out, compress=True)
    write_json(os.path.join(out, "renders.json.gz"), renders_out, compress=True)
    if args.stills:
        prints = [v for v in variants if v["renderable"] and v["function"] == "print"]
        stills = still_layer(fv, resources, configs, prints, args.work_dir)
        write_json(os.path.join(out, "stills.json.gz"), {"width": STILL_WIDTH, "blocks": [BLOCKS_X, BLOCKS_Y],
                                                         "inputs": list(STILLS), "means": stills}, compress=True)
    print("baseline written to", out)
    return 0


def check(fv, args):
    resources = os.path.abspath(args.resources)
    base = args.baseline_dir
    manifest = read_json(os.path.join(base, "manifest.json"))
    tolerance = TOLERANCES[args.tolerance]
    failures = []

    identity = package_identity(resources)
    old = manifest["identity"]
    changed = sorted(k for k in set(old["packages"]) | set(identity["packages"])
                     if old["packages"].get(k) != identity["packages"].get(k))
    if changed or old["renderer_policies_sha256"] != identity["renderer_policies_sha256"]:
        print("package data differs from the baseline:", ", ".join(changed) or "renderer-policies.json")

    variants = inventory(fv, resources)
    configs = configurations(variants)
    if [config_key(c) for c in configs] != [config_key(c) for c in manifest["configurations"]]:
        failures.append("configuration list differs from the baseline (inventory changed)")
        configs = [c for c in manifest["configurations"] if config_key(c) in {config_key(x) for x in configs}]
    probes = [(p["group"], tuple(p["ap0"])) for p in manifest["probes"]]
    groups = [g for g, _ in probes]

    curves_old = read_json(os.path.join(base, "curves.json"))
    curves_new = curve_layer(fv, resources, variants)
    curve_changes = [variant + " " + name for variant in sorted(set(curves_old) | set(curves_new))
                     for name in sorted(set(curves_old.get(variant, {})) | set(curves_new.get(variant, {})))
                     if curves_old.get(variant, {}).get(name, {}).get("sha256")
                     != curves_new.get(variant, {}).get(name, {}).get("sha256")]
    for change in curve_changes[:20]:
        print("curve changed:", change)
    if len(curve_changes) > 20:
        print("... %d curve changes in all" % len(curve_changes))

    probes_old = read_json(os.path.join(base, "probes.json.gz"))
    renders_old = read_json(os.path.join(base, "renders.json.gz"))
    everything = list(range(len(probes)))
    neutral_saturated = [i for i, g in enumerate(groups) if g != "cube"]
    with tempfile.TemporaryDirectory() as work:
        probes_new, renders_new = compute(fv, resources, args, configs, probes, neutral_saturated, everything, work)

    worst = []
    for config in configs:
        key = config_key(config)
        stats = delta_e_stats(renders_old[key], renders_new[key])
        density = 0.0
        if key in probes_new:
            old_stage, new_stage = probes_old[key], probes_new[key]
            count = len(new_stage["output_ap0"])
            stored = len(old_stage["output_ap0"])
            # Quick checks probe neutral and saturated colours only, which come first in the probe order.
            for stage in STAGES[:3]:
                for i in range(min(count, stored)):
                    limit = tolerance["density_neutral"] if groups[i] == "neutral" else tolerance["density_other"]
                    delta = max(abs(a - b) for a, b in zip(old_stage[stage][i], new_stage[stage][i]))
                    density = max(density, delta)
                    if delta > limit:
                        failures.append("%s %s probe %d: density changed by %.5f" % (key, stage, i, delta))
                        break
            if tolerance["output_relative"] is not None:
                for i in range(min(count, stored)):
                    a, b = old_stage["output_ap0"][i], new_stage["output_ap0"][i]
                    delta = max(abs(x - y) / max(abs(x), 1e-6) for x, y in zip(a, b))
                    if delta > tolerance["output_relative"]:
                        failures.append("%s output_ap0 probe %d: relative change %.2e" % (key, i, delta))
                        break
        if tolerance["render_steps"] is not None:
            steps = max(abs(x - y) * 65535.0 for a, b in zip(renders_old[key], renders_new[key]) for x, y in zip(a, b))
            if steps > tolerance["render_steps"] + 0.5:
                failures.append("%s: render differs by %.0f 16-bit steps" % (key, steps))
        for name in ("mean", "p99", "max"):
            if tolerance["delta_e_" + name] is not None and stats[name] > tolerance["delta_e_" + name]:
                index = stats["worst"]
                failures.append("%s: Delta E 2000 %s %.4f exceeds %.4f (worst probe %d %s: %s -> %s)" % (
                    key, name, stats[name], tolerance["delta_e_" + name], index, groups[index],
                    renders_old[key][index], renders_new[key][index]))
        worst.append((stats["max"], key, stats, density))

    if args.stills:
        stills_old = read_json(os.path.join(base, "stills.json.gz"))
        prints = [v for v in variants if v["renderable"] and v["function"] == "print"]
        stills_new = still_layer(fv, resources, configs, prints, args.work_dir)
        for key, entry in stills_new.items():
            for name, means in entry.items():
                old_means = stills_old["means"][key][name]
                if tolerance["render_steps"] is not None:
                    # Block means average many 16-bit pixels, so a few tie flips stay below one step.
                    steps = max(abs(x - y) * 65535.0 for a, b in zip(old_means, means) for x, y in zip(a, b))
                    if steps > tolerance["render_steps"]:
                        failures.append("%s %s: block mean differs by %.2f 16-bit steps" % (key, name, steps))
                else:
                    stats = delta_e_stats(old_means, means)
                    if stats["max"] > tolerance["delta_e_max"]:
                        failures.append("%s %s: block Delta E 2000 max %.4f" % (key, name, stats["max"]))

    worst.sort(reverse=True)
    print("checked %d configurations against %s (%s tolerances)" % (len(configs), manifest["filmviz_commit"],
                                                                     args.tolerance))
    for value, key, stats, density in worst[:args.report]:
        print("  %-48s dE mean %.4f p99 %.4f max %.4f  density %.5f" % (key, stats["mean"], stats["p99"],
                                                                         stats["max"], density))
    for failure in failures[:40]:
        print("FAIL", failure)
    if failures:
        print("%d failures" % len(failures))
        return 1
    print("baseline unchanged")
    return 0


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("command", choices=("freeze", "check"))
    parser.add_argument("--module-dir", required=True, help="directory holding the filmviz_python module")
    parser.add_argument("--resources", default=os.path.join(ROOT, "resources"))
    parser.add_argument("--baseline-dir", default=os.path.join(ROOT, "tests", "baselines", "stocks"))
    parser.add_argument("--work-dir", default=os.path.join(ROOT, "working", "baselines"),
                        help="ignored directory for downscaled inputs and rendered stills")
    parser.add_argument("--stills", action="store_true", help="also render and compare the reference stills")
    parser.add_argument("--quick", action="store_true",
                        help="check: probe neutral and saturated colours for default configurations only")
    parser.add_argument("--tolerance", choices=sorted(TOLERANCES), default="exact")
    parser.add_argument("--report", type=int, default=10, help="configurations listed in the check summary")
    parser.add_argument("--verbose", action="store_true")
    args = parser.parse_args()
    fv = load_module(args.module_dir)
    return freeze(fv, args) if args.command == "freeze" else check(fv, args)


if __name__ == "__main__":
    sys.exit(main())
