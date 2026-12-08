#pragma once
#import <Foundation/Foundation.h>

#if PEACH_DEFER_SWIFTUI
Class PeachRequireSwiftUIClass(NSString* name);
#define PEACH_SWIFTUI_CLASS(type, name) ([] { static Class value = PeachRequireSwiftUIClass(name); return value; }())
#else
#define PEACH_SWIFTUI_CLASS(type, name) type.class
#endif
