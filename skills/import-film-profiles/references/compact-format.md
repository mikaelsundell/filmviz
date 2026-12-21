# FVPROF runtime contract

FVPROF version 1 packages use an eight-byte `FVPROF` signature and little-endian
header offsets/counts, a UTF-8 string table, typed series descriptors, packed
samples and a JSON metadata envelope. Coordinates are float64; values are
float32. Strict reader limits, overflow checks and finite/increasing-coordinate
checks apply before data is used.

Series retain record, role, variant, quantity/unit, density-system, interpolation
and supported-domain semantics. Runtime metadata binds the typed directory to
stock identity and variants. Opaque release/digest identifiers identify the
input snapshot without carrying source-document or workstation paths.

Only prebuilt catalogue/package files cross the producer boundary. Install a
bundle through `tools/profile_import/install_profiles.py` with the built
`filmviz_profile_inspect` executable. The install step validates all inputs
before touching the existing directory and copies no private reports.

`tests/compact_profile_fixture.py` is a synthetic test-fixture codec, not a
production data exporter. It exercises deterministic serialization, malformed
headers, numeric overflow, metadata consistency and independent C++ reading.
Renderer tests use the actual shipped runtime assets.
