// SPDX-License-Identifier: BSD-3-Clause
// Copyright (c) 2026 - present Mikael Sundell
// https://github.com/mikaelsundell/filmviz

#pragma once

/**
 * @file filmvizrenderquality.h
 * @brief User-selected OFX render quality: full output or a fast colour-only preview.
 */

/**
 * @brief OFX Quality choice. Values are stored in projects; append, never reorder.
 *
 * Hosts such as DaVinci Resolve 19 report identical render hints for viewer, playback and
 * Deliver frames, so the plug-in cannot detect a final render. The user chooses instead.
 */
enum class FilmvizRenderQuality : int {
    Full = 0,     ///< Every enabled effect renders, identically in viewer and final render.
    Preview = 1,  ///< Film colour only; spatial effects are skipped for fast interaction.
};

/**
 * @brief Applies the selected quality to resolved render settings, after every other override.
 *
 * Preview skips grain, halation, negative/print MTF and the spatial optical effects (focus
 * falloff, swirl, oval, distortion, fringing, vignette, glow, flare and ghosts). Spectral tint is
 * kept because it changes film colour rather than the image structure. Stored parameter values are
 * never modified; Full leaves the settings untouched.
 *
 * @tparam Settings FilmvizOfxRenderSettings or a type with the same fields.
 */
template <class Settings>
void
filmviz_apply_render_quality(FilmvizRenderQuality quality, Settings& settings)
{
    if (quality != FilmvizRenderQuality::Preview)
        return;
    settings.grain_enabled = false;
    settings.halation_enabled = false;
    settings.negative_mtf_amount = 0.0f;
    settings.print_mtf_amount = 0.0f;
    auto& lens = settings.lens;
    lens.edge_softness = lens.swirl = lens.oval = lens.distortion = lens.chromatic_spread = 0.0f;
    lens.vignette_stops = lens.bloom_strength = lens.flare_strength = lens.ghost_strength = 0.0f;
    lens.enabled = lens.enabled && lens.glass_tone != 0.0f;
}
