"""Render an orthochromatic-inspired colour look using the Filmviz CLI."""

import argparse
from pathlib import Path
import subprocess
import tempfile

import numpy as np
import OpenImageIO as oiio
import PyOpenColorIO as ocio
from PIL import Image, ImageDraw


CAMERA = "ARRI LogC3 (EI800)"
CAMERA_LINEAR = "Linear ARRI Wide Gamut 3"
ACES = "ACES2065-1"
LINEAR_709 = "Linear Rec.709 (sRGB)"
SRGB = "sRGB Encoded Rec.709 (sRGB)"
LUMA = np.array([0.2126, 0.7152, 0.0722], dtype=np.float32)


def read_rgb(path):
    image = oiio.ImageInput.open(str(path))
    if image is None:
        raise OSError(f"Cannot open {path}: {oiio.geterror()}")
    try:
        if image.spec().nchannels < 3:
            raise ValueError(f"{path} requires at least three channels")
        return image.read_image(0, 0, 0, 3, oiio.FLOAT)
    finally:
        image.close()


def write_exr(path, pixels):
    height, width, channels = pixels.shape
    image = oiio.ImageOutput.create(str(path))
    if not image.open(str(path), oiio.ImageSpec(width, height, channels, oiio.FLOAT)):
        raise OSError(image.geterror())
    try:
        if not image.write_image(np.ascontiguousarray(pixels, dtype=np.float32)):
            raise OSError(image.geterror())
    finally:
        image.close()


def convert(config, pixels, source, target):
    result = np.array(pixels, dtype=np.float32, order="C", copy=True)
    config.getProcessor(source, target).getDefaultCPUProcessor().applyRGB(result)
    return result


def render(args, source, output, negative, print_stock, encoding, effects=()):
    subprocess.run(
        [
            str(args.filmviz), "--resources", str(args.resources),
            "--threads", str(args.threads), "--lutsize", "33",
            "--input", encoding, "--output", "ap0-linear",
            "--negative", negative, "--print", print_stock,
            "--input-image", str(source), "--output-image", str(output),
            *effects,
        ],
        check=True,
    )


def finish(pixels):
    # Apply the same tone adjustment to all channels to preserve the warm colour.
    exposure = np.float32(0.90)
    shoulder = np.float32(0.28)
    luminance = np.maximum(pixels @ LUMA, 0.0)
    scale = exposure / (1.0 + shoulder * luminance)

    height, width = luminance.shape
    x = np.linspace(-1, 1, width, dtype=np.float32)[None, :]
    y = np.linspace(-1, 1, height, dtype=np.float32)[:, None]
    corner_distance_squared = (x * x + y * y) / 2.0
    scale *= np.exp2(-0.45 * corner_distance_squared**2)
    return pixels * scale[..., None]


def write_previews(config, output, clean, finished):
    display = []
    for label, pixels in (("Clean blend", clean), ("Double-X grain, MTF and finish", finished)):
        encoded = convert(config, np.clip(pixels, 0, 1), LINEAR_709, SRGB)
        frame = Image.fromarray(np.rint(encoded.clip(0, 1) * 255).astype(np.uint8))
        if pixels is finished:
            frame.save(output / "ortho-color.png")
        tile = frame.copy()
        tile.thumbnail((920, 680), Image.Resampling.LANCZOS)
        display.append((label, tile))

    size = min(520, clean.shape[0], clean.shape[1])
    height, width = clean.shape[:2]
    box = ((width - size) // 2, (height - size) // 2)
    for index, (label, pixels) in enumerate(zip(("Clean blend", "Finished"), (clean, finished))):
        x, y = box
        encoded = convert(config, np.clip(pixels[y:y + size, x:x + size], 0, 1), LINEAR_709, SRGB)
        crop = Image.fromarray(np.rint(encoded.clip(0, 1) * 255).astype(np.uint8))
        display.append((f"{label} | 1:1 centre crop", crop))

    width, height = display[0][1].size
    sheet = Image.new("RGB", (2 * width + 48, height + size + 96), "#171a1e")
    draw = ImageDraw.Draw(sheet)
    for row in range(2):
        for column in range(2):
            label, tile = display[row * 2 + column]
            x = 16 + column * (width + 16)
            y = 12 + row * (height + 40)
            draw.text((x, y), label, fill="#ecedf0")
            sheet.paste(tile, (x, y + 22))
    sheet.save(output / "comparison.png")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--filmviz", type=Path, required=True, help="Path to the Filmviz CLI")
    parser.add_argument("--resources", type=Path, default=Path("resources"))
    parser.add_argument("--config", type=Path, required=True, help="Filmviz Studio OCIO config")
    parser.add_argument("--input", type=Path, help="LogC3 EI800 / ARRI Wide Gamut 3 RGB image")
    parser.add_argument("--output", type=Path, default=Path("working/ortho-color"))
    parser.add_argument("--threads", type=int, default=6)
    args = parser.parse_args()
    args.filmviz = args.filmviz.resolve()
    source = args.input or args.resources / "references/images/ARRI_jonas.dpx"
    config = ocio.Config.CreateFromFile(str(args.config))
    args.output.mkdir(parents=True, exist_ok=True)

    with tempfile.TemporaryDirectory(dir=args.output) as directory:
        work = Path(directory)
        camera = convert(config, read_rgb(source), CAMERA, CAMERA_LINEAR)
        # Work in camera coordinates. Weights sum to one to preserve neutral exposure.
        scalar = np.maximum(0.8 * camera[..., 1] + 0.2 * camera[..., 2], 0)
        mono = np.repeat(scalar[..., None], 3, axis=2)
        del camera, scalar
        write_exr(work / "mono.exr", mono)
        del mono

        render(args, source, work / "color.exr", "kodak-500t", "kodak-2383", CAMERA)
        render(args, work / "mono.exr", work / "clean.exr", "double-x-5222", "kodak-2302", ACES)
        render(
            args, work / "mono.exr", work / "textured.exr", "double-x-5222", "kodak-2302", ACES,
            ("--negative-grain", "1", "--grain-chroma", "0", "--grain-seed", "1",
             "--negative-mtf", "0.35", "--grain-size", "1.25"),
        )

        color = convert(config, read_rgb(work / "color.exr"), ACES, LINEAR_709)
        luminance = (color @ LUMA)[..., None]
        color = 0.08 * (luminance + 2.5 * (color - luminance))
        clean = 0.92 * convert(config, read_rgb(work / "clean.exr"), ACES, LINEAR_709) + color
        textured = 0.92 * convert(config, read_rgb(work / "textured.exr"), ACES, LINEAR_709) + color
        finished = finish(textured)

    if not np.isfinite(finished).all():
        raise ValueError("The finished render contains non-finite pixels")
    write_exr(args.output / "ortho-color-linear-rec709.exr", finished)
    write_previews(config, args.output, clean, finished)


if __name__ == "__main__":
    main()
