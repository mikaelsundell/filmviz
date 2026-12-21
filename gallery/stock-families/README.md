# FilmViz family gallery

44 stocks, 132 matched production-CLI renders.

[Open gallery](index.html) · [Manifest](review.json)

ARRI Helen / John and bundled LogC3 charts, using explicit AWG3/LogC3 EI800. Charts have no independent colour-space tag; this interpretation is a test convention.

Inputs are resampled in linear AWG3 to 1440 pixels before processing. All spatial effects are off; this is a colour/tone first pass. Each stock uses its own existing exposure reference. One default variant per stock. No individual white balance, timing or output normalization. Colour negatives share 2383; B&W negatives share 2302; reversals use no print. Print stocks share Verita (colour) or Double-X (B&W).

Click previews for 16-bit Gamma 2.4 files. Browser previews are sRGB. These bounded previews include FilmViz preview gamut compression, without another tone map. Source status and model qualifications remain explicit. All protected measurements, policies, packages and binaries were unchanged.

Reproduce with `python3 -B tools/profile_import/review_stock_families.py --output gallery/stock-families`. For a separate exposure-bracket review, add `--exposures -2 0 2` and choose a new output directory.
