#pragma once
#import <Foundation/Foundation.h>

// an address written as a browser accepts it, in the form NSURL reads the same way everywhere.
// before macos and ios 27, one character that needs encoding made NSURL encode every % again
static inline NSString* PeachURLAddress(NSString* address) {
  // foundation treats a data url's fragment as part of the encoded bytes
  if ([address rangeOfString:@"data:" options:NSAnchoredSearch | NSCaseInsensitiveSearch].location == 0) {
    const NSRange fragment = [address rangeOfString:@"#"];
    if (fragment.location != NSNotFound) address = [address substringToIndex:fragment.location];
  }
  static NSCharacterSet* const allowed = [NSCharacterSet characterSetWithCharactersInString:
    @"ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-._~:/?#[]@!$&'()*+,;=%"];
  address = [address stringByReplacingOccurrencesOfString:@"%(?![0-9A-Fa-f]{2})" withString:@"%25"
                                                  options:NSRegularExpressionSearch
                                                    range:NSMakeRange(0, address.length)];
  return [address stringByAddingPercentEncodingWithAllowedCharacters:allowed];
}
