#import <Foundation/Foundation.h>

#include "OneCryptoKit.hpp"
#include <cstring>
#include <stdexcept>

@interface OneCryptoKit : NSObject
+ (nullable NSData*)perform:(NSString*)operation
                     inputs:(NSArray<NSData*>*)inputs
               outputLength:(NSInteger)outputLength
                      error:(NSError**)error;
@end

namespace margelo::nitro::one {

std::shared_ptr<ArrayBuffer> runCryptoKitPrimitive(
    const std::string& operation, const std::vector<std::vector<uint8_t>>& inputs, size_t outputLength) {
  @autoreleasepool {
    NSMutableArray<NSData*>* arguments = [NSMutableArray arrayWithCapacity:inputs.size()];
    for (const auto& input : inputs) {
      [arguments addObject:[NSData dataWithBytes:input.data() length:input.size()]];
    }
    NSString* name = [[NSString alloc] initWithBytes:operation.data()
                                             length:operation.size()
                                           encoding:NSUTF8StringEncoding];
    NSError* error = nil;
    NSData* result = [OneCryptoKit perform:name ?: @"" inputs:arguments outputLength:outputLength error:&error];
    if (result == nil) {
      throw std::runtime_error(error.localizedDescription.UTF8String ?: "CryptoKit failed");
    }
    auto output = ArrayBuffer::allocate(result.length);
    if (result.length) std::memcpy(output->data(), result.bytes, result.length);
    return output;
  }
}

} // namespace margelo::nitro::one
