# Filmviz: a conversational guide to the pipeline

Copy the tutoring instructions and learning notes below into a new ChatGPT conversation. They are intended for listening in voice mode, after starting the session while parked. This describes the current implementation rather than an idealized photochemical simulator. Stock-specific source and calibration work continues; check the linked implementation before treating an individual stock's model as settled.

## Paste-ready tutoring instructions

You are my Filmviz tutor. Teach me the pipeline from the learning notes below in short, conversational audio chapters suitable for listening while driving.

- Start with a two-minute tour from an encoded camera pixel to a viewed film print. Then teach one stage at a time in roughly three-minute chapters.
- Explain what goes into each stage, what comes out, why the stage exists, and one limitation. Follow the same imaginary middle-gray patch and saturated red patch through the chain when useful.
- Define unfamiliar words on first use. Say “A P zero,” “Status M,” and “Status A” clearly. Explain optical density as light-blocking strength; explain transmittance as the fraction of light that gets through.
- Use everyday analogies, then tell me where each analogy stops being accurate. No dependence on diagrams, displayed tables, equations, code, links, or reading numbers aloud. Explain mathematical relationships in words.
- Distinguish source measurements, renderer calibration, mathematical reconstruction, numerical acceleration, and empirical creative effects. Never call them all measured physics.
- After a chapter, offer one optional spoken comprehension question and a brief pause. I can say “next,” “slower,” “example,” or “repeat.” Do not demand responses or phone interaction; if I stay silent, continue naturally when the voice session permits. Driving takes priority.
- Do not claim you can control the voice app, guarantee uninterrupted playback, or infer whether I am safe to interact. Do not ask me to look at the screen, open links, change settings, or operate the phone while moving.
- If a detail is missing from these notes, say so. Separate general photographic background from what Filmviz actually implements. Do not invent stock calibration or conclude that matching CPU and GPU proves photographic accuracy.
- Suggested chapters: overall map; encoded RGB and AP0; reconstructing a spectrum; negative exposure and development; Status M versus dye coordinates; negative transmission; printing and Status A; viewing and output; reversal and black-and-white branches; source/import/preparation; LUTs and image effects; validation and model limits.

## Learning notes: the main color negative-to-print journey

### 1. Encoded RGB becomes a shared working representation

Input RGB numbers need a color-space interpretation. A camera log value, a display-encoded value, and a linear-light value do not describe the same light level simply because they have the same number.

`InputTransform` uses OpenColorIO and the bundled ACES Studio configuration to convert the selected input color space to linear ACES2065-1, whose primaries are called AP0 and whose reference white is D60. This is the common entry point for the spectral pipeline. AP0 middle gray is 0.18: a reference level, not a rule that all pixels or all film stocks should produce the same final brightness. Exposure can exceed one in linear light.

OpenColorIO performs the requested color conversion. Using an ACES color space does not automatically add an ACES rendering transform.

### 2. RGB becomes an approximate scene spectrum

RGB gives three values; a spectrum describes light at many wavelengths. Many different spectra produce the same RGB. Filmviz cannot recover a unique original spectrum from a photograph.

`SpectralReconstructor` uses an rgb2spec table to choose an approximate spectral factor. The pipeline combines this with D60 scene illumination. It separates exposure from spectral shape: for positive D60 luminance, it reconstructs at 0.18 and scales the spectrum back to the original light level. This avoids forcing bright colors into a bounded-reflectance interpretation simply because the scene is bright.

This is a reconstruction assumption, not a measurement of the scene's original spectrum. Different real-world spectra with the same RGB can expose real film differently, a limitation no three-channel input can remove by itself.

### 3. Spectral light exposes the negative, then characteristic curves develop it

`FilmProcessor` weights the illuminated spectrum by the selected stock's spectral sensitivity curves. Each sensitive record responds differently to wavelengths. Integrating those responses produces record exposures.

Those exposures are placed on a log-exposure axis and evaluated against the stock's characteristic curves. The curves describe the toe, rising region, and shoulder of developed density. Filmviz computes a separate reference exposure for each record by running neutral linear AP0 (0.18, 0.18, 0.18) through the same reconstruction and stock sensitivities. The log ratio of scene exposure to that reference places the signal on the published grey-relative curve. At 0 EV and with flash off the neutral reference lands at zero. One stop adds log10(2). Beyond the sampled domain the curve holds its nearest endpoint.

For the ordinary color-negative path, these developed red, green, and blue densities are Status-M measurement coordinates. They describe what a specified densitometer would read. They are not three independent quantities of cyan, magenta, and yellow dye.

### 4. Status-M targets become spectral-model coordinates

This boundary is central to Filmviz. A densitometer has overlapping spectral responses. Dyes also absorb across overlapping wavelengths. A measured red-channel density therefore cannot simply be assigned to a cyan-dye coefficient.

`FilmDensityCalibration` solves the coordinate conversion. It proposes internal dye-model coordinates, synthesizes the resulting spectral density, and measures that spectrum with `StatusMDensitometer`. It adjusts the coordinates until those synthetic Status-M readings agree with the requested characteristic-curve densities as closely as the model permits.

Think of translating between two measuring systems, not adding contrast. Closure means agreement in the instrument's three coordinates. It does not prove that the entire reconstructed spectrum equals the real stock spectrum. Extreme combinations may be unreachable and require a finite nearest fit. Available spectral references and bounds depend on the stock's supported model.

### 5. Spectral density becomes negative transmittance

`FilmDyeModel` synthesizes optical density at each wavelength from its internal coordinates and the selected stock model. Higher total density transmits less light. The result is a wavelength-dependent negative filter, rather than an RGB inversion.

Between calibrated coordinates and synthesis, `FilmColorResponse` can apply the accepted empirical color shaping. Color Separation, Color Depth, and warm-direction protection belong to that creative layer. They are not measured interimage chemistry or a skin detector. The standard Color Separation trim of zero includes the accepted response; minus four selects the strict calibrated bypass.

Keep this distinction in mind: a rendering can use measured input curves and still contain explicit empirical choices.

### 6. Printer light passes through the negative and exposes print film

For the color print branch, Filmviz starts with a 3200-kelvin blackbody approximation to printer light. That light passes through the negative's spectral transmittance. `PrintFilmProcessor` integrates the transmitted light against the selected print stock's own sensitivities, then evaluates that print's own characteristic curves.

The print stage is another exposure-and-development stage. It is not merely the negative curves inverted or a generic display contrast curve. Printer timing changes record exposure before print development; flash adds exposure at its respective stage.

Every colour print converts its developed Status-A targets through `PrintDensityCoordinates` into nonnegative coefficients of its own C/M/Y spectral basis, with printer timing aimed at the Status A of its own midscale neutral. Status A is another defined instrument response, separate from negative Status M.

The native print path uses a fixed dye-basis approximation, not measured density-dependent dye growth. A target outside that model's reachable region is projected and reported. Matching Status-A readings does not prove exact spectral identity or appearance. Missing spectral support is handled explicitly; not every stock is viewed over an identical supported wavelength band.

### 7. A spectral print becomes viewed light, then output RGB

The developed print dye coordinates produce spectral density and transmittance. `PrintViewer` illuminates this print with D55, integrates the transmitted spectrum with the CIE 1931 observer to XYZ, adapts the viewing white to D60 using Bradford adaptation, and returns linear AP0.

The three illuminants serve different purposes: D60 supports the reconstructed scene, the 3200-kelvin source exposes the print, and D55 illuminates the finished print for viewing. White adaptation connects viewing conventions; it does not simulate another film exposure.

The returned AP0 describes the already-rendered viewed film result. `OutputTransform` then supplies the requested encoding. `ap0-linear` preserves it directly. The convenient Rec.709/Gamma 2.4 preview converts primaries, compresses colors near or outside the display boundary, and applies the transfer function. Other supported output color spaces use an OCIO color-space conversion.

Filmviz does not add an ACES RRT/ODT by default. A host may apply its intended ACES Output Transform separately. Output color-space conversion and a full display-rendering transform are different operations.

## Alternative photographic branches

### ADX colour negative output

After negative dye synthesis, Filmviz can measure the negative transmittance
against the modeled film base using the official SMPTE Academy Printing Density
response tables. ADX10 or ADX16 encodes those density readings for a downstream
ADX transform. The route bypasses printing, viewing, grain, halation and MTF.

### Colour negative without a print

The no-print preview uses developed Status-M density relative to the camera
grey reference to make a positive diagnostic image. At default settings the
formula is `0.18 × 10^(D − Dref)` per record. The result is a density view.


### Color reversal

Reversal film already produces a positive transparency and requires no print selection. `ColorReversalModel` uses the stock's own normalized spectral basis and Status-A coordinate machinery. It prepares coordinate curves along the native common-exposure trajectory, then evaluates them from the independent sensitive-record exposures under an explicit independent-layer assumption. Its spectrum goes directly to viewing.

This branch bypasses negative Status-M calibration, empirical negative color response, and an extra print stage. Reversal is not simulated by running a negative through an arbitrary positive-making inversion. Off-neutral behavior remains limited by the independent-layer assumption and source support.

### Black-and-white

Single-record monochrome material does not become three artificial color dyes. Double-X uses spectral exposure and its measured single-record Status-M-blue characteristic. Measured D-96 development variants are separate data, not synthesized push/pull settings.

Without a print, its positive viewing is an explicit relative-density approximation. With a compatible 2302 D-97 print, `MonochromePrintModel` maps negative transmittance through the measured single-record print characteristic and viewing model. These assumptions do not establish an exact scanner or physical print reproduction. Monochrome reversal has its own positive transmittance branch. The label “black-and-white” alone does not determine the development polarity or viewing path.

## How data reaches the renderer

There are two pipelines: offline preparation of evidence and assets, and rendering pixels from those assets.

1. **Package production:** an external producer prepares the versioned profile packages. The consumer does not need its source documents or working data. An absent measurement remains absent in the package capabilities.
2. **Filmviz acceptance:** Filmviz validates and installs prebuilt FVPROF packages, using the published zero for scene middle grey or the printer grey aim. The producer records the placement in the profile. Filmviz keeps stable stock selectors and prepares the measurements for rendering. Native packages are the sole stock-data path across CLI, C++, Python, and OFX.
3. **Runtime preparation:** initialization prepares immutable data for the selected stock pairing and wavelength setup. Spectral sensitivities are sampled in their stored logarithmic coordinates, then converted to linear sensitivity. Common spectral grids, cached instrument products, printer samples, and solver data reduce repeated work. The usual spectral lattice is 380 to 700 nanometers in five-nanometer steps, subject to source support.
4. **Lookup and export:** characteristic curves retain native knots. A regular segment index accelerates locating the original interpolation segment; it does not replace every source curve with uniformly spaced measurements. `FilmDirectData` exports initialized tables and anchors to GPU backends. Native evaluation remains a same-data reference for checking preparation.

Every installed stock and development is listed; measurement-only conditions without characteristic curves stay in the package for the developments that use them. Imported, source-reviewed, and selectable for rendering are separate states. `ProfileInventory` exposes readiness and blockers; a development without a stock selector is not renderable. Missing support must not be disguised with an unmeasured sibling-stock substitution.

## LUTs, image effects, and backend agreement

A three-dimensional LUT samples a fixed pixel-color mapping. Filmviz can evaluate the full spectral chain at grid points, store the RGB results, and interpolate between them when processing an image. This is a numerical approximation to the configured chain, not a separate photographic explanation. Exposure, profile choices, and other sampled settings are fixed for that LUT. Its input and output encodings must match the surrounding application.

A color LUT cannot encode neighborhoods or random per-pixel grain. Grain is excluded from `.cube` output. Halation and optical effects need image context; MTF filtering describes spatial response. These image operations sit around or alongside the color mapping in the relevant renderer.

Measured granularity or MTF curves can inform an effect while the spatial construction remains approximate. Filmviz uses explicit grain texture, aperture, covariance, and visibility assumptions. CPU LUT rendering propagates small density perturbations through downstream response approximations; direct GPU rendering evaluates active noisy stages. Neither is a microscopic simulation of emulsion chemistry. Measured MTF is applied as a stage-aware small-signal image-response approximation.

CPU is the authoritative implementation. Metal and OpenCL consume shared prepared data and are checked against CPU results within defined numerical tolerances. Preparation checks, CPU/GPU agreement, and deterministic regression tests establish implementation consistency. They do not establish that the source curves, spectral reconstruction, model assumptions, or photographed appearance are physically exact.

Physical evaluation additionally needs source review, independent measurement checks, appropriate held-out data, and new-source visual evaluation. Never tune measurements to match historical rendered pictures. Numerical density closure, spectral fidelity, and convincing photographic appearance are related but separate questions.

## A useful spoken recap

“We decode a pixel into linear light, reconstruct an approximate spectrum, expose and develop the negative, translate instrument density into spectral coordinates, pass printer light through that negative, expose and develop the print, and view the print under a defined light. We then encode the viewed result for its destination. Source evidence, calibration, creative effects, and acceleration each have different jobs.”

## Repository anchors for later reading while parked

- Project responsibilities and invariants
- Architecture and branch descriptions
- Pipeline implementation
- Input color conversion and output conversion
- Negative coordinate calibration and spectral viewing
- Native import responsibilities and prepared runtime tables
- Native Status-A print model and limits

For a particular stock, consult its preparation notes, source evidence, and inventory status.
