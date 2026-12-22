# Capture One style representations

Two user-supplied reference style packs were inspected as data. They are retained
under ignored `working/captureone-references/`, outside the public upload folder.
No preset coefficients have been adopted as film calibration.

## Reference packs

The monochrome reference contains five `.costyle` XML files and no ICC files.
Each has identical red/green/blue gradation curves with 13 knots, B&W enablement
and six B&W colour-mixer values. The colour reference contains 35 styles and no
ICC files. Each uses a 13-knot luma curve, three 13-knot RGB curves, shadow/midtone/
highlight colour balance and 24 colour-correction entries. Both use an `SL`
element with Engine 1300 and native Capture One adjustment keys.

Neither pack contains a sampled 3D table, an ICC-profile selection, an explicit
ACES input conversion or calibration/validation provenance. ACES in a filename
does not establish an ACES processing contract. These settings might have been
chosen or fitted from other data, but the files do not establish that origin.
Successful import or an attractive result does not establish agreement with
Filmviz's native renderer.

## Current Filmviz adapter

The current experimental pack contains 42 styles plus ICC sidecars. Each style
selects its generated ICC profile rather than encoding a set of native curve and
colour-editor adjustments. Device coordinates assume encoded Adobe RGB (1998),
not camera sensor RGB. This can affect the camera-profile stage, so the pack
must not be described as a universal RAW look or as equivalent to Adobe creative
profiles. Its LittleCMS numerical tests do not establish Capture One behavior.
See the [catalogue guide](../../../catalogue/README.md).

A native-controls exporter is a separate useful approach: it can leave the
camera's existing ICC selection untouched, remain small and expose editable
controls. However, a few curves and colour regions cannot be assumed to reproduce
an arbitrary 3D spectral response. Any adapter should be derived from native
Filmviz render samples, retain independent holdouts and report its errors.
Capture One's curve interpolation, colour-editor behavior and processing order
require real host renders for verification. Do not copy reference coefficients
or adjust measured film calibration to make a host preset appear to match.

The reference packs use a `Styles/` top-level folder; the experimental ICC pack
currently groups styles under `Filmviz/`. The directory difference is worth
checking in host import tests, but these files alone do not prove one layout is
required or that ICC sidecar import works.
