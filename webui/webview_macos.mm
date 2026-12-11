// SPDX-License-Identifier: GPL-3.0-or-later
#include "webview_macos.hpp"

#if defined(__APPLE__)

#import <Cocoa/Cocoa.h>

namespace webui {

namespace {

NSMenuItem* item(NSString* title, SEL action, NSString* key) {
  return [[NSMenuItem alloc] initWithTitle:title
                                    action:action
                             keyEquivalent:key];
}

}  // namespace

void installMacMenu() {
  [NSApplication sharedApplication];
  NSString* appName = [[NSProcessInfo processInfo] processName];
  NSMenu* menubar = [[NSMenu alloc] init];

  // ---- application menu --------------------------------------------------
  NSMenuItem* appItem = [[NSMenuItem alloc] init];
  [menubar addItem:appItem];
  NSMenu* appMenu = [[NSMenu alloc] initWithTitle:appName];

  [appMenu addItem:item([@"About " stringByAppendingString:appName],
                        @selector(orderFrontStandardAboutPanel:), @"")];
  [appMenu addItem:[NSMenuItem separatorItem]];

  [appMenu addItem:item([@"Hide " stringByAppendingString:appName],
                        @selector(hide:), @"h")];
  NSMenuItem* hideOthers =
      item(@"Hide Others", @selector(hideOtherApplications:), @"h");
  [hideOthers setKeyEquivalentModifierMask:(NSEventModifierFlagOption |
                                            NSEventModifierFlagCommand)];
  [appMenu addItem:hideOthers];
  [appMenu addItem:item(@"Show All", @selector(unhideAllApplications:), @"")];

  [appMenu addItem:[NSMenuItem separatorItem]];
  [appMenu addItem:item([@"Quit " stringByAppendingString:appName],
                        @selector(terminate:), @"q")];
  [appItem setSubmenu:appMenu];

  // ---- edit menu ---------------------------------------------------------
  NSMenuItem* editItem = [[NSMenuItem alloc] init];
  [menubar addItem:editItem];
  NSMenu* editMenu = [[NSMenu alloc] initWithTitle:@"Edit"];

  [editMenu addItem:item(@"Undo", @selector(undo:), @"z")];
  [editMenu addItem:item(@"Redo", @selector(redo:), @"Z")];
  [editMenu addItem:[NSMenuItem separatorItem]];
  [editMenu addItem:item(@"Cut", @selector(cut:), @"x")];
  [editMenu addItem:item(@"Copy", @selector(copy:), @"c")];
  [editMenu addItem:item(@"Paste", @selector(paste:), @"v")];
  [editMenu addItem:item(@"Delete", @selector(delete:), @"")];
  [editMenu addItem:[NSMenuItem separatorItem]];
  [editMenu addItem:item(@"Select All", @selector(selectAll:), @"a")];
  [editItem setSubmenu:editMenu];

  // ---- window menu -------------------------------------------------------
  NSMenuItem* windowItem = [[NSMenuItem alloc] init];
  [menubar addItem:windowItem];
  NSMenu* windowMenu = [[NSMenu alloc] initWithTitle:@"Window"];

  [windowMenu addItem:item(@"Minimize", @selector(performMiniaturize:), @"m")];
  [windowMenu addItem:item(@"Zoom", @selector(performZoom:), @"")];
  [windowMenu addItem:[NSMenuItem separatorItem]];
  [windowMenu addItem:item(@"Bring All to Front", @selector(arrangeInFront:), @"")];
  [windowItem setSubmenu:windowMenu];

  [NSApp setMainMenu:menubar];
  [NSApp setWindowsMenu:windowMenu];
}

}  // namespace webui

#endif  // __APPLE__
