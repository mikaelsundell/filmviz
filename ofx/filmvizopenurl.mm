// SPDX-License-Identifier: BSD-3-Clause
// Copyright (c) 2025 - present Mikael Sundell
// https://github.com/mikaelsundell/filmviz

#include "filmvizopenurl.h"
#import <AppKit/AppKit.h>

bool
filmviz_open_url(const char* url)
{
    if (!url)
        return false;

    NSString* text = [NSString stringWithUTF8String:url];
    NSURL* destination = text ? [NSURL URLWithString:text] : nil;

    return destination && [[NSWorkspace sharedWorkspace] openURL:destination];
}
