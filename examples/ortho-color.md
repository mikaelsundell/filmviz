# Ortho-inspired colour with Double-X

This Python example builds a warm, low-chroma look on the bundled Jonas still.
It uses the Filmviz CLI for stock rendering and Python for the channel mix,
colour blend and finish. Profile packages come from the normal Filmviz resources.

From the Filmviz repository root, with the CLI built and the Python dependencies
installed:

```sh
python3 -m pip install numpy OpenImageIO OpenColorIO Pillow
python3 examples/example_ortho_color.py \
    --filmviz build/bin/filmviz \
    --config resources/configs/studio-config-v4.0.0_aces-v2.0_ocio-v2.5.ocio
```

Set `--filmviz` to your build's CLI path. To try another RGB image encoded in
ARRI Wide Gamut 3 / LogC3 EI800, pass `--input`. The output directory defaults
to `working/ortho-color`.

1. Decode LogC3 to linear AWG3. Mix 80% green and 20% blue for the monochrome input.
2. Render the monochrome positive with Double-X 5222 and Kodak 2302. Render a
   separate colour positive with Vision3 500T and Kodak 2383.
3. Blend 8% of the colour positive at 250% saturation into the monochrome
   positive in linear Rec.709. The finish uses neutral highlight compression
   and gentle edge darkening to retain the warm colour of the blend.
4. Save the finished linear Rec.709 EXR, an sRGB preview, and a comparison with
   the clean blend. The two lower crops show the centre of the frame at 1:1.

The textured pass uses measured Double-X grain at strength 1, grain size 1.25,
neutral grain and negative MTF at 0.35. The green/blue weights, print stocks and
finish are example choices. This is a creative recipe for Filmviz.
