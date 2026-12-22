# FilmViz generated-file catalogue

`basic-v1.json` is the versioned recipe for locally generated LUT/XMP packs.
Only the recipe and generation tools are stored in Git. Output under
`downloads/basic-v1/` is ignored and generated only on request.
Each pack includes this guide and a manifest containing exact settings, stock
identifiers, colour spaces, resource/sampler hashes and per-file checksums.
The basic-v1 recipe contains these eight fixed negative/development looks;
additional renderable stocks are available in the application and CLI:
Verita 200D, Vision3 50D, EXR 50D, and Double-X at D-96 4, 5, 6.5, 9 and
12 minutes. Colour negatives use Vision 2383; Double-X uses 2302 D-97 5 min.
The 44 imported upstream stocks are an inventory, not 44 validated renderers.

## Packs and colour management

| Pack | Input at the LUT | Output from the LUT | Grid |
| --- | --- | --- | --- |
| `adobe-srgb` | encoded sRGB / Rec.709 primaries, D65 | same | 32³ RGBTable, uint16 |
| `resolve-srgb` | encoded sRGB / Rec.709 primaries, D65 | same | 32³ `.cube` |
| `resolve-logc3-rec709` | ARRI Wide Gamut 3 / LogC3 EI800 | Rec.709 / Gamma 2.4 preview | 33³ `.cube` |
| `resolve-logc3-ap0` | ARRI Wide Gamut 3 / LogC3 EI800 | linear ACES2065-1 / AP0 | 33³ `.cube` |

sRGB uses OCIO's **sRGB Encoded Rec.709 (sRGB)** scene-reference space at both
ends, with the piecewise sRGB transfer function. It is not the OCIO display
view. The native C++ executable samples that exact 32³ grid directly. XMP
packing uses a standard-library Python adapter; no film or colour model is
reimplemented in Python. Its matching Resolve cube contains exactly the same
quantized/clamped node values. Hosts can interpolate and place the table
differently, so matching nodes do not establish matching rendered images.
Rec.709 preview has no ACES RRT/ODT. AP0 output needs a separately configured
display transform and is not ready to view directly. LogC3 cube output retains
out-of-range values; sRGB Adobe tables are clipped to [0,1] and quantized to
16 bits. Each sRGB export reports clipping counts, original ranges and maximum
quantization error. This clipping is a delivery limitation, not a model change.

The settings are exposure/flash/push-pull 0, colour-density trim 0, colour-depth
1, bleach bypass 0, printer lights 25/25/25, master 0, 3200 K printer and middle
gray 0.18. These are pointwise transforms: **no grain, halation, MTF or spatial
lens effects**. Use the FilmViz image renderer or OFX plug-in for those effects.
These are experimental SDR looks, not camera input profiles or HDR transforms.

## Resolve

Unzip a `.cube` pack into a FilmViz subfolder in Resolve's LUT folder (open it
from Project Settings → Color Management → Lookup Tables), then update the LUT
list. Set a node's input to the pack's stated encoding before applying it.
For managed DWG/Intermediate projects, use explicit colour-space transforms
around the LUT or a correctly configured node colour space. Avoid a second
input transform or a second display conversion. An sRGB pack requires actual
encoded sRGB values at its input; it is not a camera-log look.
For the AP0 pack, return from linear AP0 to the working space before the
project's display transform. The Rec.709 preview pack already produces its
stated display encoding. Choose tetrahedral LUT interpolation for evaluation.
Resolve host installation and rendered comparisons remain pending.

## Adobe Camera Raw / Lightroom

Unzip the XMP pack and use the application's profile/preset import command;
look under the **FilmViz / basic-v1** group in the Profile Browser. Adobe host
import/render testing is still pending; these downloads are experimental.
The XMPs are creative `Look` profiles with embedded RGBTable data, not develop
presets, raw sidecars, camera calibrations or a replacement for a camera base
profile. Do not select a camera-log input for them. The encoded sRGB domain is
the embedded table's domain; it does not prescribe the export-file colour space.
The host chooses how the creative table combines with its base camera profile,
white balance and tone processing. Applying this look to a developed image is
not equivalent to feeding the original camera data directly to FilmViz.

Before calling an Adobe configuration supported: import identity, asymmetric
channel-permutation and film profiles; record ACR/Lightroom version and base
profile; test neutral ramps and saturated patches at Amount 0/50/100/150/200;
compare a 16-bit exported chart with the paired sRGB cube/reference; check RGB
and raw inputs, group/name, duplicate UUID handling and SDR-only applicability.
Do not tune FilmViz to compensate for an unexplained host difference. The
private Adobe specimen named in the handover was unavailable; synthetic binary
golden fingerprints are tested, but the original specimen and real host gates
remain open.

## Generate and publish

From the repository root, with Python 3.9+ and a built FilmViz executable:

```bash
./scripts/filmviz_catalogue.sh --filmviz ./build.release/bin/filmviz
# Explicit replacement after reviewing recipe/model changes:
./scripts/filmviz_catalogue.sh --filmviz ./build.release/bin/filmviz --overwrite
```

The script generates four ZIP packs, `manifest.json`, `DOWNLOADS.md` and `SHA256SUMS` into
`downloads/basic-v1/`. ZIP ordering/timestamps and catalogue UUIDs are stable.
Binary/compiler/OCIO changes can still change numerical results or provenance;
byte-identical output across toolchains is not promised. Increment the catalogue
ID, output directory and UUID namespace path when publishing a revised recipe
that should coexist with an older one. Ordinary single-profile exports create
fresh UUIDs. Generation writes ignored local output. Nothing is uploaded or committed.
On Windows use `scripts\filmviz_catalogue.bat` with the same arguments.

For an individual native sRGB profile and paired Resolve LUT:

```bash
python3 -B tools/xmp/export_xmp.py native \
  --filmviz ./build.release/bin/filmviz --resources ./resources \
  --negative verita-200d --print kodak-2383 \
  --name 'FilmViz Verita / sRGB' --output /tmp/verita.xmp \
  --matching-cube /tmp/verita.cube
python3 -B tools/xmp/export_xmp.py inspect /tmp/verita.xmp
```

`--settings file.json` overrides only supported pointwise CLI settings. Export
from a pre-existing cube with `from-cube input.cube --source-space
srgb-in-srgb-out --name ... --output ...`; this explicitly confirms **both**
colour-space endpoints. Unit-domain 3D cubes of 2..65 divisions are accepted;
non-32 sources are tetrahedrally resampled. Shapers and custom domains are
rejected. Files are not overwritten unless `--overwrite` is given.

## Local generated downloads

The default ignored output directory is `downloads/basic-v1/`: four ZIP packs, the
individual profiles/LUTs under `files/<format>/`, `manifest.json`, `SHA256SUMS`
and `DOWNLOADS.md`. The generated table links each stock's files relative to the output directory.
The repository README describes the recipe and commands, without links to
uncommitted generated packs. No external hosting,
credentials or upload step is needed. The checksum list covers both individual
files and packs. Override `--output` to generate into a separate directory.

## Interoperability reference

RGBTable v1 field layout, differential predictor, little-endian Adobe base85
and fingerprint semantics follow the public
[DNG SDK `dng_big_table.cpp`, pinned revision](https://android.googlesource.com/platform/external/dng_sdk/+/52ff589c0c55941630811c5f1af165ed7c6a63e5/source/dng_big_table.cpp).
MD5 is used only as Adobe's required table identifier, not as a security check;
artifact integrity/provenance uses SHA-256. No Adobe runtime or third-party
codec source is bundled. The generation/download workflow was inspired by
[LogCTool's chart script](https://github.com/mikaelsundell/logctool/blob/master/scripts/logccharts.sh).
