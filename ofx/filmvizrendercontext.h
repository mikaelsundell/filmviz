// SPDX-License-Identifier: BSD-3-Clause
// Copyright (c) 2025 - present Mikael Sundell
// https://github.com/mikaelsundell/filmviz

#pragma once

/**
 * @file filmvizrendercontext.h
 * @brief Classifies explicit host render hints without guessing delivery status.
 */

/**
 * @class FilmvizRenderContext
 * @brief Host observations for workflow diagnostics; never reduces render quality.
 *
 * A value of -1 means the optional property was not supplied. Sequential frame
 * order, a full-quality request or a reduced render scale alone cannot identify
 * a Resolve Deliver render. Non-interactive sequences may also be cache renders.
 */
struct FilmvizRenderContext {
    int draft = -1;
    int interactive = -1;
    int sequence_interactive = -1;
    int sequential = -1;

    /**
     * @brief Adds automatic sequence grain without overriding the manual preview switch.
     *
     * Unknown host hints fail closed; an explicit manual enable always wins,
     * including during draft playback. Stored strengths are never modified.
     */
    bool grain_enabled(bool manual, bool on_noninteractive_render) const
    {
        return manual || (on_noninteractive_render && sequence_interactive == 0 && interactive == 0 && draft == 0);
    }

    /** @brief Returns a conservative label for the explicitly observed context. */
    const char* label() const
    {
        if (draft == 1)
            return "draft-preview";
        if (interactive == 1 || sequence_interactive == 1)
            return "interactive";
        if (sequence_interactive == 0)
            return "non-interactive-sequence";
        return "unknown";
    }
};
