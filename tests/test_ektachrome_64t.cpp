// SPDX-License-Identifier: BSD-3-Clause
// Copyright (c) 2026 - present Mikael Sundell
// https://github.com/mikaelsundell/filmviz

#include "reversal_stock_verification.h"

int
main(int argc, char** argv)
{
    return verify_reversal_stock("kodakektachrome64t7280", "standard-reversal", NAN, argc, argv, -0.7997099758680681,
                                 true);
}
