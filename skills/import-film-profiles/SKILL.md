---
name: import-film-profiles
description: Validate and consume prebuilt FVPROF packages, runtime preparation and shared profile inventory.
---

# Consume profile packages

The `.fvprofile` package is the input boundary. This repository does not produce
source measurement datasets or depend on a companion checkout. Never restore
stock CSV loaders or add direct source-JSON/PDF reads to rendering or tests.

Use `tools/profile_import/install_profiles.py` to validate a supplied bundle via
the C++ reader and install only its catalogue and packages. Native runtime
packages are the sole stock-data path for CLI, C++, Python and OFX. Source
approval, renderer readiness and photographic validation remain distinct.

Read [the package contract](references/compact-format.md),
[runtime integration](references/pipeline-adapters.md),
[prepared tables](references/prepared-runtime.md) and
[the consumer boundary](references/profile-import.md). Spectral sensitivities
retain their quantity/unit semantics and characteristic curves retain native
knots. Respect source support and measurement-coordinate calibration.

Keep physical calibration separate from empirical controls. Do not change
measurements to match a visual expectation or relax CPU/GPU tolerances. Use
self-contained runtime/format tests; synthetic fixture writers are test support,
not production exporters. Published galleries use the same runtime path and
prebuilt profiles as the application.
