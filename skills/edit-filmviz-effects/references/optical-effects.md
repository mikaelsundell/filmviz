# Optical Effects controls reference

Optical Effects is an optional, empirical image look. It is disabled by default.
The controls below are shared by the OFX plug-in's Metal/OpenCL render path and
the Python application's realtime Metal preview. They are not measured profiles
of particular lenses and are not included in CPU image conversion or LUT export.

Most Optical Effects operations act on scene-linear ACES2065-1 (AP0) RGB after
the input transform and before film exposure. **Spectral Tint** is the exception: it tilts
the reconstructed scene spectrum during negative exposure. None of these
controls changes the fixed film or print calibration.

## Units and ranges

`px` means pixels at the **current render resolution**, not physical sensor
dimensions. A proxy or smaller Python preview therefore changes the apparent
size of a pixel-valued effect at the same setting. For approximately the same
image-relative size, scale the value with the render-width ratio. Values
called *amount* or *coefficient* are dimensionless. All ranges below are the
limits exposed by both interfaces.

| UI control | Unit | Default | Range | Meaning |
| --- | --- | ---: | ---: | --- |
| Enable Optical Effects | switch | Off | Off/On | Enables the effects stage; Off leaves the calibrated baseline unchanged. |
| Optical Center X | normalized image width | 0.5 | 0–1 | Horizontal center for field effects, flare asymmetry, and ghosts; 0 is left, 1 is right. |
| Optical Center Y | normalized image height | 0.5 | 0–1 | Vertical center; 0 is top, 1 is bottom. |
| Focus Falloff | px, nominal PSF radius | 0 | 0–8 | Directional focus falloff. Near zero at the optical center; the nominal major-axis radius reaches the setting at the most distant corner. It does not infer scene depth. |
| Focus Swirl | signed amount | 0 | −1–1 | Rotates the Focus Falloff axis tangentially, extends its blur through the mid-field, and narrows its cross-axis spread. At the outermost field, ±1 corresponds to approximately ±90°. Requires Focus Falloff above zero. |
| Oval Focus Shape | amount | 0 | 0–1 | Turns the Focus Falloff axis toward vertical and narrows its perpendicular axis. Requires Focus Falloff above zero. It changes the spatial PSF, including non-highlight detail; it is not depth-aware bokeh. |
| Distortion | signed radial coefficient | 0 | −0.5–0.5 | Positive gives barrel, negative pincushion. The render is scaled to fill the frame. |
| Color Fringing | px, per-channel offset | 0 | 0–4 | Opposite radial red/blue displacements that grow from center to edge; green is not displaced. The maximum red-to-blue separation is approximately twice the setting. |
| Vignette | stops at the farthest corner | 0 | 0–10 | Smooth radial exposure reduction. A value of 4 gives about 1/16 transmission at the farthest corner; the optical center remains unchanged. With an off-center optical center, other corners may receive fewer stops. |
| Spectral Tint | signed spectral tilt | 0 | −1–1 | Multiplies reconstructed light by `2^(amount × (wavelength_nm − 560) / 320)`. Positive favors longer wavelengths; negative favors shorter wavelengths. The multiplier is 1 at 560 nm. |
| Highlight Glow | additive amount | 0 | 0–2 | Spreads above-threshold highlights as a soft, roughly round glow. Zero disables Highlight Glow. |
| Glow Radius | px, nominal scale | 24 | 1–100 | Sets the Highlight Glow spread scale. Also sets the size of Flare Ghosts, even when Highlight Glow is zero. It is not a sharp outer boundary. |
| Highlight Threshold | scene-linear AP0 luminance | 0.8 | 0–4 | Shared onset for Highlight Glow, Horizontal Flare, and Flare Ghosts, measured before film exposure. Lower values admit more of the image into the highlight mask. |
| Horizontal Flare | additive amount | 0 | 0–2 | Creates a round halo and a soft, gently varying horizontal beam from selected bright sources. Zero disables this component. |
| Flare Length | px, nominal scale | 160 | 1–3000 | Controls horizontal beam falloff, not a hard cutoff or exact end-to-end length. Its apparent span also depends on strength, threshold, source brightness, and frame boundaries. |
| Flare Ghosts | additive amount | 0 | 0–2 | Adds soft copies of selected sources reflected around the Optical Center. Their size is linked to Glow Radius. Zero disables ghosts. |

The image-field effects use distance from the Optical Center. Focus Falloff
rolls off slowly near the center and more strongly toward the corners; its
point-spread function becomes mildly astigmatic even when Oval Focus Shape is
zero. Focus Swirl turns that axis more decisively through the mid-field and
narrows its perpendicular spread, so high settings read as tangential smear
without changing the optical center. This models degradation of the nominal
focus plane, **not** true depth-of-field or a per-object circle of confusion.
Already soft background detail may still be softened further.

Highlight Glow spreads all above-threshold highlights. Flare and Ghosts instead select
up to four strong, distinct, compact highlight regions. Large bright areas
such as skies are rejected as discrete flare sources. This source selection
means the same threshold may produce Highlight Glow without a visible Flare or Ghost.

For a quick dependency check: Focus Swirl and Oval Focus Shape need Focus Falloff;
Glow Radius changes Highlight Glow and Ghost size; Flare Length needs Horizontal Flare;
Highlight Threshold affects Highlight Glow, Flare, and Ghosts. Enable Optical Effects gates every
control. A zero amount disables its corresponding contribution.

All pixel-valued controls operate on the current render: Focus Falloff and
Color Fringing sample at full resolution, while Highlight Glow, Flare, and Ghosts
build their light fields at quarter resolution and upsample them. The latter
three use smooth falloffs, so their radius and length values should be treated
as tuning scales. Optical Effects rendering preserves the input alpha channel.

## Internal parameter identifiers

These identifiers do not appear as control labels. Resolve uses the OFX
identifiers to restore saved values and animation; Python look presets and
`MetalPreview.render(...)` use the Python keys. The new Optical Effects IDs
replace the earlier `lens` IDs. The Python app reads older look presets with
`lens_` keys and saves them with the new keys next time they are stored. OFX
projects created with the earlier IDs need their Optical Effects values set
again after installing this version.

| UI control | OFX identifier | Python key |
| --- | --- | --- |
| Enable Optical Effects | `effectsEnabled` | `effects_enabled` |
| Optical Center X | `effectsCenterX` | `effects_center_x` |
| Optical Center Y | `effectsCenterY` | `effects_center_y` |
| Focus Falloff | `effectsFocusFalloff` | `effects_focus_falloff` |
| Focus Swirl | `effectsFocusSwirl` | `effects_focus_swirl` |
| Oval Focus Shape | `effectsOvalFocusShape` | `effects_oval_focus_shape` |
| Distortion | `effectsDistortion` | `effects_distortion` |
| Color Fringing | `effectsColorFringing` | `effects_color_fringing` |
| Vignette | `effectsVignette` | `effects_vignette` |
| Spectral Tint | `effectsSpectralTint` | `effects_spectral_tint` |
| Highlight Glow | `effectsHighlightGlow` | `effects_highlight_glow` |
| Glow Radius | `effectsGlowRadius` | `effects_glow_radius` |
| Highlight Threshold | `effectsHighlightThreshold` | `effects_highlight_threshold` |
| Horizontal Flare | `effectsHorizontalFlare` | `effects_horizontal_flare` |
| Flare Length | `effectsFlareLength` | `effects_flare_length` |
| Flare Ghosts | `effectsFlareGhosts` | `effects_flare_ghosts` |
