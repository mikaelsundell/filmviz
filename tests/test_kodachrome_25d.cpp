// SPDX-License-Identifier: BSD-3-Clause
// Copyright (c) 2026 - present Mikael Sundell
// https://github.com/mikaelsundell/filmviz

#include "reversal_stock_verification.h"

int
main(int argc, char** argv)
{
    return verify_reversal_stock("kodachrome25d7267", "standard-reversal", .009f, argc, argv, NAN, false, true);
}
