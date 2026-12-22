# Local Filmviz galleries

The repository stores the gallery generator and its inputs. HTML galleries,
rendered images, resized input copies, logs and manifests are local output and
are not committed.

From the repository root, after building Filmviz:

```sh
./scripts/filmviz_gallery.sh
# Choose another local output directory:
./scripts/filmviz_gallery.sh --output working/stock-families
```

On Windows use `scripts\filmviz_gallery.bat`. `--help` lists the executable,
resources, image-tool, exposure and concurrency options without generating files.
Pass `--filmviz` for a custom or multi-configuration build layout.

The default output is ignored `working/stock-families/`; after generation open
its `index.html`. The generator discovers stocks from the installed `.fvprofile`
inventory and uses the same renderer policies as the application. It has no
source-checkout dependency and does not modify profile data or calibration.

[Review conditions](../skills/import-film-profiles/references/stock-family-gallery.md)
describe the input encodings, family grouping and preview limitations. Source
images remain subject to their own usage terms; generating a local review does
not grant permission to publish the reference image or processed derivatives.
