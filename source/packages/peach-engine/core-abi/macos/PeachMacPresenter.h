#pragma once
#import <Foundation/Foundation.h>

// what an app shows over the simulator: pages, web sign-in and the photo and file pickers
// (duo_presenter.mm). done runs once on the main queue with "cancel", "success" and the sign-in's
// callback or the picked files' urls, or "failed" when nothing could be shown
typedef void (^PeachMacPresented)(NSString* _Nonnull result, NSArray<NSString*>* _Nullable urls);

#ifdef __cplusplus
extern "C" {
#endif

void PeachMacPresentPage(NSURL* _Nonnull url, PeachMacPresented _Nonnull done);
void PeachMacPresentSignIn(NSURL* _Nonnull url, NSString* _Nullable redirect, bool ephemeral,
                           PeachMacPresented _Nonnull done);
// each picked photo is a copy in a folder of its own, for the app to delete
void PeachMacPresentPhotos(bool images, bool videos, NSInteger limit, PeachMacPresented _Nonnull done);
// the picked files themselves, or the folder that got copies of `exported`
void PeachMacPresentFiles(NSArray<NSString*>* _Nonnull types, bool multiple, NSArray<NSString*>* _Nullable exported,
                          PeachMacPresented _Nonnull done);
void PeachMacDismiss(bool signIn);

#ifdef __cplusplus
}
#endif
