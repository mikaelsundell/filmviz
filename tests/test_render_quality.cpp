// SPDX-License-Identifier: BSD-3-Clause
// Copyright (c) 2026 - present Mikael Sundell
// https://github.com/mikaelsundell/filmviz

#include "ofx/filmvizofxprocessor.h"
#include "ofx/filmvizrenderquality.h"
#include <iostream>

namespace {

FilmvizOfxRenderSettings
everything_enabled()
{
    FilmvizOfxRenderSettings settings;
    settings.exposure_stops = 0.5f;
    settings.negative_mtf_amount = settings.print_mtf_amount = 1.0f;
    settings.grain_enabled = true;
    settings.negative_grain = settings.print_grain = 0.5f;
    settings.halation_enabled = true;
    settings.halation_strength = 0.5f;
    auto& lens = settings.lens;
    lens.enabled = true;
    lens.edge_softness = lens.swirl = lens.oval = lens.distortion = lens.chromatic_spread = 0.5f;
    lens.vignette_stops = lens.bloom_strength = lens.flare_strength = lens.ghost_strength = 0.5f;
    lens.glass_tone = 0.25f;
    return settings;
}

// Fields Preview may touch, plus the colour controls it must keep.
bool
same(const FilmvizOfxRenderSettings& a, const FilmvizOfxRenderSettings& b)
{
    const auto& x = a.lens;
    const auto& y = b.lens;
    return a.exposure_stops == b.exposure_stops && a.negative_mtf_amount == b.negative_mtf_amount
           && a.print_mtf_amount == b.print_mtf_amount && a.grain_enabled == b.grain_enabled
           && a.negative_grain == b.negative_grain && a.print_grain == b.print_grain
           && a.halation_enabled == b.halation_enabled && a.halation_strength == b.halation_strength
           && x.enabled == y.enabled && x.edge_softness == y.edge_softness && x.swirl == y.swirl && x.oval == y.oval
           && x.distortion == y.distortion && x.chromatic_spread == y.chromatic_spread
           && x.vignette_stops == y.vignette_stops && x.bloom_strength == y.bloom_strength
           && x.flare_strength == y.flare_strength && x.ghost_strength == y.ghost_strength
           && x.glass_tone == y.glass_tone;
}

int
fail(const char* message)
{
    std::cerr << message << '\n';
    return 1;
}

}  // namespace

int
main()
{
    // Full is the default and must leave every resolved setting untouched.
    FilmvizOfxRenderSettings full = everything_enabled();
    filmviz_apply_render_quality(FilmvizRenderQuality::Full, full);
    if (!same(full, everything_enabled()))
        return fail("Full quality changed render settings");

    const auto baseline = everything_enabled();
    for (const auto& test : { FilmvizEffectBypasses{ true, false, false, false },
                              FilmvizEffectBypasses{ false, true, false, false },
                              FilmvizEffectBypasses{ false, false, true, false },
                              FilmvizEffectBypasses{ false, false, false, true } }) {
        auto expected = baseline;
        if (test.grain)
            expected.grain_enabled = false;
        if (test.halation)
            expected.halation_enabled = false;
        if (test.mtf)
            expected.negative_mtf_amount = expected.print_mtf_amount = 0.0f;
        if (test.spatial_optics) {
            expected.lens = {};
            expected.lens.enabled = true;
            expected.lens.glass_tone = baseline.lens.glass_tone;
        }
        auto actual = baseline;
        filmviz_apply_render_quality(FilmvizRenderQuality::Full, actual, test);
        if (!same(actual, expected))
            return fail("Full quality bypass changed an unrelated control or kept a bypassed effect");
    }

    FilmvizOfxRenderSettings preview = everything_enabled();
    filmviz_apply_render_quality(FilmvizRenderQuality::Preview, preview);
    if (preview.grain_enabled || preview.halation_enabled || preview.negative_mtf_amount != 0.0f
        || preview.print_mtf_amount != 0.0f)
        return fail("Preview kept grain, halation or MTF");
    const auto& lens = preview.lens;
    if (lens.edge_softness != 0.0f || lens.swirl != 0.0f || lens.oval != 0.0f || lens.distortion != 0.0f
        || lens.chromatic_spread != 0.0f || lens.vignette_stops != 0.0f || lens.bloom_strength != 0.0f
        || lens.flare_strength != 0.0f || lens.ghost_strength != 0.0f)
        return fail("Preview kept a spatial optical effect");
    // Spectral tint is film colour, so Preview keeps it.
    if (!lens.enabled || lens.glass_tone != 0.25f)
        return fail("Preview dropped spectral tint");
    // Stored strengths and colour controls are untouched.
    if (preview.negative_grain != 0.5f || preview.halation_strength != 0.5f || preview.exposure_stops != 0.5f)
        return fail("Preview modified stored strengths or colour controls");
    // Without a spectral tint, Preview turns the optical-effects pass off entirely.
    FilmvizOfxRenderSettings untinted = everything_enabled();
    untinted.lens.glass_tone = 0.0f;
    filmviz_apply_render_quality(FilmvizRenderQuality::Preview, untinted);
    if (untinted.lens.enabled)
        return fail("Preview kept optical effects enabled without a spectral tint");
    // Preview output depends only on colour: a node with effects and one without must match.
    FilmvizOfxRenderSettings plain;
    plain.exposure_stops = 0.5f;
    filmviz_apply_render_quality(FilmvizRenderQuality::Preview, untinted);
    untinted.negative_grain = untinted.print_grain = 0.0f;
    untinted.halation_strength = 0.0f;
    untinted.lens = plain.lens;
    if (!same(untinted, plain))
        return fail("Preview differs from a plain node in a colour setting");
    return 0;
}
