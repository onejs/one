#pragma once

#import <Foundation/Foundation.h>

typedef void (^PeachAppleUpdateCallback)(NSString* event);

void peachAppleSetUpdateCallback(PeachAppleUpdateCallback callback);
void peachAppleStartUpdates(void);
void peachAppleCheckForUpdates(void);
void peachAppleInstallUpdate(void);
BOOL peachAppleSupportsUpdates(void);
