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

Each Filmviz style selects its paired ICC and applies a shared 0.92 RGB scale.
The ICC maps Capture One device RGB back to encoded Adobe RGB before looking up
the Filmviz result. The style pack targets rendered Adobe RGB (1998) TIFFs.
VISION3 50D, Fuji F-64D and Fuji Reala 500D through Kodak 2383 were checked in
Capture One 16.9.3.21 in the viewer and in normal TIFF exports. RAW inputs and
the remaining looks are outside that host validation.
See the [catalogue guide](../../../catalogue/README.md#capture-one).

A native-controls exporter is a separate useful approach: it can leave the
camera's existing ICC selection untouched, remain small and expose editable
controls. However, a few curves and colour regions cannot be assumed to reproduce
an arbitrary 3D spectral response. Any adapter should be derived from native
Filmviz render samples, retain independent holdouts and report its errors.
Capture One's curve interpolation, colour-editor behavior and processing order
require real host renders for verification. Do not copy reference coefficients
or adjust measured film calibration to make a host preset appear to match.

The reference packs use a `Styles/` top-level folder; the Filmviz ICC pack
currently groups styles under `Filmviz/`. The directory difference is worth
checking in host import tests, but these files alone do not prove one layout is
required or that ICC sidecar import works.
