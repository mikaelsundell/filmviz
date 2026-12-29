# Per-stock rendering baseline

This frozen snapshot compares profile and pipeline changes stock by stock.
Its manifest records 62 developments and 202 configurations from the
52-stock inventory, before Vivid 250D and Ektachrome 100D 5294/7294 were
installed. The current inventory has 54 stocks and 64 developments.
`tools/profile_import/stock_baseline.py` generates the snapshot. Review a
`check` report before refreshing it.

| File | Layer | Content |
| --- | --- | --- |
| `manifest.json` | identity | Filmviz commit, machine, catalog `source_revision`, SHA-256 of every `.fvprofile` and of `renderer-policies.json`, the variants, configurations and probe colours |
| `curves.json` | A | Every package series the runtime reads (characteristic, spectral density, spectral sensitivity, granularity, MTF): point count, x/y range and a SHA-256 of the points |
| `probes.json.gz` | B | `FilmPipeline` stage values per probe colour: negative Status-M density, calibrated negative density, print density, output AP0 (unclipped float) |
| `renders.json.gz` | C | The probe colours rendered through the exact CPU image path (no LUT acceleration, no grain, halation or MTF), output linear AP0 written as 32-bit float PFM, unclipped (values above 1 included) |
| `stills.json.gz` | S | 16 x 9 block means of five reference stills downscaled to 512 px, rendered through the exact CPU path |

Probe colours (410): a neutral ramp from -8 to +8 stops of AP0 0.18 in 1/3-stop
steps, six saturated hues at -2, 0 and +2 stops, and a 7 x 7 x 7 AP0 cube.

Configurations (202): every renderable negative variant with every compatible
print and with no print, and every reversal variant with no print (the pipeline
refuses a print for a reversal). The default configuration of a film is
colour negative with `kodak-2383`, black-and-white negative with `kodak-2302`
and reversal with no print. Default configurations are probed with all
colours, the others with the neutral and saturated colours. Stills cover the
default configurations plus every print with one reference film
(`vision250d5246` colour, `double-x-5222` black and white).

Measurement-only conditions (no characteristic curves) are not listed as
variants; layer A records their curves under the developments that use them.

## Commands

```bash
python3 tools/profile_import/stock_baseline.py check --module-dir build.release
python3 tools/profile_import/stock_baseline.py check --module-dir build.release --stills --tolerance standard
python3 tools/profile_import/stock_baseline.py freeze --module-dir build.release --stills
```

`check` reports changed packages and curves first, then the colour difference
(Delta E 2000 of AP0, D60 adapted to D50 with Bradford) and the largest density
change per configuration. The default `exact` tolerances detect any change
beyond float noise on the same platform: probe values, renders and still block
means must agree to 1e-5 relative (absolute below 1e-6); Delta E is reported but
not gated in exact mode. OpenImageIO writes PFM bottom row first but reads it
top row first; the script reads renders accordingly, and its render/probe
self-check fails if that changes. `--tolerance standard` applies the proposed acceptance
tolerances for a profile-data change: Delta E 2000 mean 0.2, p99 0.5, max 1.0;
density 0.005 D on the neutral ramp and 0.01 D elsewhere. `--stills` needs
`oiiotool` on `PATH` or under `$THIRDPARTY_DIR/bin`; downscaled inputs and
rendered stills go to the ignored `working/baselines/`.

CTest runs `test_stock_baseline`, a quick check: every configuration's render
and the neutral and saturated probes of the default configurations.
