// SPDX-License-Identifier: BSD-3-Clause
// Copyright (c) 2025 - present Mikael Sundell
// https://github.com/mikaelsundell/filmviz

#include "ofx/filmvizrendercontext.h"
#include <cstring>
#include <iostream>

int
main()
{
    const FilmvizRenderContext cases[]
        = { {}, { 0, 0, -1, 1 }, { 1, 0, 0, 1 }, { 0, 1, 0, 1 }, { 0, 0, 1, 0 }, { -1, -1, 0, 1 } };
    const char* expected[] = { "unknown",     "unknown",     "draft-preview",
                               "interactive", "interactive", "non-interactive-sequence" };
    for (unsigned i = 0; i < sizeof(cases) / sizeof(cases[0]); ++i) {
        if (std::strcmp(cases[i].label(), expected[i]) != 0) {
            std::cerr << "Host render context misclassified: " << i << '\n';
            return 1;
        }
    }
    // Resolve viewer frames can report a non-interactive sequence while
    // omitting both per-frame hints. That observation must not enable grain.
    if (FilmvizRenderContext { -1, -1, 0, -1 }.grain_enabled(false, true))
        return 1;
    for (int draft : { -1, 0, 1 })
        for (int interactive : { -1, 0, 1 })
            for (int sequence : { -1, 0, 1 }) {
                FilmvizRenderContext context { draft, interactive, sequence, -1 };
                // Manual grain is available for still previews, playback and rendering.
                if (!context.grain_enabled(true, false) || !context.grain_enabled(true, true))
                    return 1;
                if (context.grain_enabled(false, false))
                    return 1;
                const bool expected = sequence == 0 && interactive == 0 && draft == 0;
                if (context.grain_enabled(false, true) != expected)
                    return 1;
            }
}
