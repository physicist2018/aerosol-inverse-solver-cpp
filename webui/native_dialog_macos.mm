// SPDX-License-Identifier: GPL-3.0-or-later
#include "native_dialog.hpp"

#if defined(__APPLE__)

#import <Cocoa/Cocoa.h>
#import <UniformTypeIdentifiers/UniformTypeIdentifiers.h>

#include <fstream>

namespace webui {

namespace {

NSString* titleFor(FileKind kind, bool save) {
  if (kind == FileKind::Batch)
    return save ? @"Сохранить batch-профиль" : @"Открыть batch-профиль";
  return save ? @"Сохранить JSON измерений" : @"Открыть JSON измерений";
}

NSArray<UTType*>* typesFor(FileKind kind) {
  return @[kind == FileKind::Batch ? UTTypePlainText : UTTypeJSON];
}

std::optional<std::string> pathOf(NSSavePanel* panel) {
  if (panel.URL == nil || panel.URL.path == nil) return std::nullopt;
  const char* utf8 = panel.URL.path.UTF8String;
  if (utf8 == nullptr) return std::nullopt;
  return std::string(utf8);
}

bool writeText(const std::string& path, const std::string& text) {
  std::ofstream out(path, std::ios::binary | std::ios::trunc);
  if (!out) return false;
  out.write(text.data(), static_cast<std::streamsize>(text.size()));
  return static_cast<bool>(out);
}

}  // namespace

std::optional<std::string> openFileDialog(FileKind kind) {
  @autoreleasepool {
    NSOpenPanel* panel = [NSOpenPanel openPanel];
    panel.canChooseFiles = YES;
    panel.canChooseDirectories = NO;
    panel.allowsMultipleSelection = NO;
    panel.title = titleFor(kind, false);
    panel.allowedContentTypes = typesFor(kind);
    [NSApp activateIgnoringOtherApps:YES];
    if ([panel runModal] != NSModalResponseOK) return std::nullopt;
    return pathOf(panel);
  }
}

std::optional<std::string> saveTextDialog(FileKind kind,
                                          const std::string& defaultName,
                                          const std::string& text) {
  @autoreleasepool {
    NSSavePanel* panel = [NSSavePanel savePanel];
    panel.title = titleFor(kind, true);
    panel.nameFieldStringValue = [NSString stringWithUTF8String:defaultName.c_str()];
    panel.allowedContentTypes = typesFor(kind);
    panel.canCreateDirectories = YES;
    [NSApp activateIgnoringOtherApps:YES];
    if ([panel runModal] != NSModalResponseOK) return std::nullopt;
    auto path = pathOf(panel);
    if (!path || !writeText(*path, text)) return std::nullopt;
    return path;
  }
}

}  // namespace webui

#endif  // __APPLE__
