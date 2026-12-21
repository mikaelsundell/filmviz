---
name: edit-filmviz-effects
description: Maintain FilmViz's empirical Optical Effects controls and their shared OFX and Python Metal-preview behavior, units, defaults, parameter identifiers and documentation.
---

# Edit FilmViz optical effects

Read the [controls reference](references/optical-effects.md) for units, defaults,
ranges, dependencies and public parameter identifiers. Check it against the
current implementation before changing behavior or UI controls.

The shared lens implementation is `sources/effects/lensmodel.h`; GPU rendering
is in `ofx/filmvizdirectmetalprocessor.mm` and its translated OpenCL path.
OFX controls live in `ofx/filmvizofx.cpp`; Python controls and preset aliases
live in `python/filmviz_app.py` with the binding in `python/filmviz_pybind.cpp`.
Keep these interfaces and the reference synchronized. Preserve OFX parameter
IDs and Python preset compatibility when changing labels or control layout.

Optical Effects are empirical and disabled by default. Most operate on AP0
before film exposure; Spectral Tint modifies reconstructed spectral exposure.
They currently run in OFX and Python realtime Metal preview, not CPU image
conversion or LUT export. Do not imply those paths are supported without
implementing and verifying them.

Keep optical look controls separate from fixed stock calibration and measured
grain/MTF data. Verify alpha handling, resolution-dependent pixel units, zero
amount bypass and CPU-reference/GPU agreement where applicable. Use
`tests/test_lens_model.cpp` and relevant direct-backend comparisons for behavior
changes; consult the [development guide](../develop-filmviz/references/development.md)
for the build and test workflow.
