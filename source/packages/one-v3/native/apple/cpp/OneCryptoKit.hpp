#pragma once

#include <NitroModules/ArrayBuffer.hpp>
#include <string>
#include <vector>

namespace margelo::nitro::one {

std::shared_ptr<ArrayBuffer> runCryptoKitPrimitive(
    const std::string& operation, const std::vector<std::vector<uint8_t>>& inputs, size_t outputLength);

} // namespace margelo::nitro::one
