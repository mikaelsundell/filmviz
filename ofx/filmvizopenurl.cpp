// SPDX-License-Identifier: BSD-3-Clause
// Copyright (c) 2025 - present Mikael Sundell
// https://github.com/mikaelsundell/filmviz

#include "filmvizopenurl.h"
#include <cstdint>

#if defined(_WIN32)
#    define NOMINMAX
#    include <shellapi.h>
#    include <windows.h>
#else
#    include <spawn.h>
#    include <sys/types.h>
#    include <sys/wait.h>
extern char** environ;
#endif

bool
filmviz_open_url(const char* url)
{
    if (!url)
        return false;
#if defined(_WIN32)
    return reinterpret_cast<std::intptr_t>(ShellExecuteA(nullptr, "open", url, nullptr, nullptr, SW_SHOWNORMAL)) > 32;
#else
    pid_t child = 0;
    char* const arguments[] = { const_cast<char*>("xdg-open"), const_cast<char*>(url), nullptr };

    if (posix_spawnp(&child, "xdg-open", nullptr, nullptr, arguments, environ) != 0)
        return false;

    int status = 0;

    return waitpid(child, &status, 0) == child && WIFEXITED(status) && WEXITSTATUS(status) == 0;
#endif
}
