#pragma once
#import <UIKit/UIKit.h>
#include "../../native/core/apple_alert_options.h"

UIViewController* PeachPresentAlert(UIWindow* window, const peach::apple_alert::Options& options,
                                    void (^callback)(NSArray*));
