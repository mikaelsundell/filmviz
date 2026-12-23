// SPDX-License-Identifier: BSD-3-Clause
// Copyright (c) 2025 - present Mikael Sundell
// https://github.com/mikaelsundell/filmviz

#include "filmvizsavedialog.h"
#import <AppKit/AppKit.h>
#import <UniformTypeIdentifiers/UniformTypeIdentifiers.h>
#include <dispatch/dispatch.h>

std::string
filmviz_save_lut_dialog(std::string& error)
{
    error.clear();
    __block NSString* selected = nil;
    void (^showPanel)(void) = ^{
        NSSavePanel* panel = [NSSavePanel savePanel];
        panel.title = @"Export Filmviz LUT";
        panel.nameFieldStringValue = @"Filmviz.cube";
        panel.allowedContentTypes = @[ [UTType typeWithFilenameExtension:@"cube" conformingToType:UTTypeData] ];
        panel.canCreateDirectories = YES;
        if ([panel runModal] == NSModalResponseOK)
            selected = panel.URL.path;
    };

    if ([NSThread isMainThread])
        showPanel();
    else
        dispatch_sync(dispatch_get_main_queue(), showPanel);

    return selected ? std::string(selected.UTF8String) : std::string();
}
