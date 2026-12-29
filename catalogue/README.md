# Filmviz download packages

Filmviz samples installed `.fvprofile` data through the native C++ pipeline.
Generation needs no companion source repository. Scripts and recipes are versioned;
LUTs, XMPs, ICCs, style packs and ZIPs stay under ignored `working/`.

## Packages and stock selection

The [`showcase-v1.json`](showcase-v1.json) recipe reads the installed runtime
inventory. With the current 54 stocks, it generates 52 fixed looks: one per
camera stock plus two additional colour-print pairings. Colour negatives use Kodak 2383; B&W negatives use Kodak 2302. Reversals
use no additional print. Additional 5386/2393 print examples use Verita 200D.
Default developments follow persistent stock-selector order. Measurement-only
conditions without characteristic curves are not developments and are not listed.

| Package | Contract |
| --- | --- |
| `filmviz-<version>-luts.zip` | 33³ AWG3/LogC3 EI800 input; separate Rec.709/Gamma 2.4 and linear AP0 outputs |
| `filmviz-<version>-xmp.zip` | Adobe RGB primaries, D65, Adobe RGBTable gamma-2.2 toe; 32³ uint16 nodes |
| `filmviz-<version>-captureone.costylepack` | ICC/style pairs for rendered Adobe RGB (1998) input |

The package version comes from CMake. Filenames identify the camera stock,
print pairing or `no-print`, and transform domain. The [main README](../README.md#download-packages)
lists the hosted release links and the current stock inventory.
These are fixed pointwise subsets of OFX functionality, without grain, halation,
MTF or spatial effects. No stock calibration, exposure reference or backend
tolerance is changed. All settings and qualifications remain in the manifest.

## Generate all three packages

Requirements: built Filmviz, Python 3.9+, Pillow 10.1+, LittleCMS shared library,
and OpenImageIO/OCIO tools from the dependency prefix. The ICC writer uses
LittleCMS directly; `--lcms` can select its shared library when system discovery
cannot find it. Never commit a machine-specific library path into the recipe.

```sh
./scripts/filmviz_packs.sh --filmviz ./build.release/bin/filmviz
```

Windows:

```bat
scripts\filmviz_packs.bat --filmviz build.release\bin\filmviz.exe
```

Use a new `--output` directory or explicit `--overwrite`. Generation is opt-in,
not part of building the app or OFX. This workflow **does not generate a gallery**.
It writes `working/filmviz-<version>/upload/` containing **exactly five files**:

- `filmviz-<version>-luts.zip`
- `filmviz-<version>-xmp.zip`
- `filmviz-<version>-captureone.costylepack`
- `manifest.json`
- `SHA256SUMS`

Upload the five files from `upload/` to the version directory recorded in
`UPLOAD.md`. Version 0.2.2 generates files for
`s3://mikaelsundell/github/filmviz/0.2.2/`. The main README links to the
separately hosted 0.2.0 files. Update those links after the new files are
publicly accessible and verified.

`SHA256SUMS` contains exactly four entries: the three packages and `manifest.json`.
It excludes itself. The manifest's file lists describe contents inside packages;
those assets are not individual hosted downloads. Verify uploaded files against
this checksum list. Check the five public URLs after upload. The checker reads the manifest from
the local upload folder. Use the same `--output` if you generated elsewhere.

```sh
./scripts/filmviz_packs.sh --check-links
```

HTTP 403 can mean a missing object or denied public access; check the versioned
prefix and your existing object-access setup.

Individual LUT/XMP assets, the full diagnostic manifest and `DOWNLOADS.md` stay
under local `catalogue/`, outside `upload/`. An outer upload ZIP containing the
same five files and `UPLOAD.md` are beside `upload/`. No upload is performed.

To rebuild only the upload folder and its checksums from existing packages,
without sampling any profiles:

```sh
./scripts/filmviz_packs.sh --refresh-upload --overwrite
```

The first refresh automatically retains an older complete upload tree as the
local catalogue before preparing the smaller upload folder.

For LUT/XMP files without Capture One:

```sh
./scripts/filmviz_catalogue.sh --filmviz ./build.release/bin/filmviz \
    --catalogue catalogue/showcase-v1.json --output working/catalogue-files
```

Two selected README images live in `docs/images/`. They can be regenerated
separately, without a browsable gallery or download package:

```sh
python3 -B tools/catalogue/generate_readme_previews.py \
    --filmviz ./build.release/bin/filmviz --output working/readme-previews
```

Review before copying the two JPEG strips to `docs/images/`. Both use 7280 in
the middle, VISION3 500T/2383 left and Double-X/2302 right. Jonas uses 0 EV;
all horse examples use +2 EV. Inputs are explicitly AWG3/LogC3 EI800 and resized
in linear light with a triangle filter before processing. Images remain © ARRI
and/or their respective rights holders. They are Filmviz previews, not film scans.

## Native output and exposure

The XMP recipe samples the native Rec.709 preview and uses the Adobe RGBTable
gamma-2.2 toe for input and output encoding. The AP0 LUT returns the film
result in linear AP0 for a downstream viewing transform. The Rec.709 preview
uses Filmviz’s gamut handling and Gamma 2.4. The older `basic-v1.json` recipe
is still available as an explicit selection.

Use independent render tests described in the
[validation guide](../skills/develop-filmviz/references/xmp-lut-validation.md).
Finite-grid interpolation and SDR-domain clipping are reported separately.
Equal EV labels do not imply equal processing: Filmviz exposes scene-linear AP0
before film response, while Adobe's Exposure and RAW base processing can differ.
Apply exposure before a LUT in scene-linear space to compare the same signal.
Do not fit stock contrast to cancel host differences.

## Resolve

Install the LUT ZIP in Resolve's LUT folder and refresh its list. Supply AWG3 /
LogC3 EI800 at the node input and select tetrahedral interpolation. For Rec.709
output, avoid another display conversion. For AP0 output, use an explicit managed
viewing transform. LogC3 remains the input for this release. ACEScct would be a
separate logarithmic input option; linear ACES is not interchangeable with LogC3.
Actual Resolve project rendering remains a separate host check.

## Adobe Camera Raw / Lightroom

Import the XMP ZIP with the profile/preset import command. Profiles appear under
Filmviz / Adobe RGB, with a B&W subgroup. Names show stock and descriptions show
pairing/settings; copyright and contact identify the project. These are creative
Look profiles, not RAW camera input profiles or sidecar develop settings.
The embedded table domain does not dictate the document's final ICC profile.
Do not relabel an unconverted LogC3 table as Adobe RGB.

XMP nodes are bounded and quantized to uint16. The normal format remains 32³.
ProPhoto and extended-size experiments are excluded from release packs; see
[their compatibility and precision findings](../skills/develop-filmviz/references/prophoto-domain-validation.md).
Camera Raw Filter tests on rendered RGB do not certify every camera RAW workflow.

## Capture One

The style pack follows Capture One's documented ZIP-style container with paired
ICC sidecars. [Importing a Styles Pack](https://support.captureone.com/hc/en-us/articles/360002620358-Importing-a-Styles-Pack).
Each style selects its paired ICC and applies the same straight 0.92 scale to
the red, green and blue curves. Keep the ICC and these curves active together.
Applying the style replaces existing RGB curves and leaves exposure, white
balance and camera tone curve selection as set.

The ICC reverses the scale and maps Capture One device RGB back to encoded
Adobe RGB before sampling the native Filmviz look. The same mapping applies to
every stock. LittleCMS converts native-preview sRGB to D50 Lab PCS on a 65³ grid
sampled from the native 33³ table. The pack manifest records the adapter and the
LittleCMS error against off-node samples of the native table.

The shared adapter was tested in Capture One 16.9.3.21 with an Adobe RGB TIFF chart
using VISION3 50D, Fuji F-64D and Fuji Reala 500D through Kodak 2383. The tests
covered the viewer and normal Adobe RGB and sRGB TIFF export. With the 0.2.2
VISION3 50D / Kodak 2383 style, Adobe RGB (1998) PNG and JPEG charts produced
pixel-identical exports to TIFF controls with matching decoded pixels and
embedded ICC profiles. Direct sRGB and RAW inputs remain unverified.

## Integrity and ownership

Manifests record native package/resource and sampler hashes, settings, clipping,
quantization, ICC numerical checks and per-file SHA-256 checksums. Packages contain
no reference photos, source PDFs or research datasets. ZIPs contain only declared
deliverables. Adobe's required MD5 RGBTable ID is a format field, not a security
claim. Bounded XML/decompression checks remain enforced. Preserve copyright and
trademark notices; Filmviz is not endorsed by film or host manufacturers.
