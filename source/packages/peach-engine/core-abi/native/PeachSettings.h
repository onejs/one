#pragma once
#import <Foundation/Foundation.h>
#include <cmath>

// user defaults can contain plist leaves that cannot be sent as json.
inline id PeachSettingsJSON(id value) {
  if ([value isKindOfClass:NSString.class] || [value isKindOfClass:NSNull.class]) return value;
  if ([value isKindOfClass:NSNumber.class]) return std::isfinite([value doubleValue]) ? value : @0;
  if ([value isKindOfClass:NSDictionary.class]) {
    NSMutableDictionary* clean = [NSMutableDictionary dictionaryWithCapacity:[value count]];
    [value enumerateKeysAndObjectsUsingBlock:^(id key, id item, BOOL*) { clean[key] = PeachSettingsJSON(item); }];
    return clean;
  }
  if ([value isKindOfClass:NSArray.class]) {
    NSMutableArray* clean = [NSMutableArray arrayWithCapacity:[value count]];
    for (id item in value) [clean addObject:PeachSettingsJSON(item)];
    return clean;
  }
  return NSNull.null;
}

inline void PeachSetSettings(NSUserDefaults* defaults, NSDictionary* values) {
  [values enumerateKeysAndObjectsUsingBlock:^(NSString* key, id value, BOOL*) {
    if (value == NSNull.null) [defaults removeObjectForKey:key];
    else [defaults setObject:value forKey:key];
  }];
}
