#ifndef PEACH_CORE_WIRE_CONTRACT_H_
#define PEACH_CORE_WIRE_CONTRACT_H_
#include "service_value.h"

namespace peach::services {
inline constexpr double kMaxMetalLibraryBytes = 16.0 * 1024.0 * 1024.0;
enum class WireContract { KotlinInput, KotlinFrame, KotlinSemantics, MetalMetadata, SecureItemOperation, SecureItemReply, ClipboardText, ClipboardPresence, ClipboardImageReply, ClipboardImage, MetalDirectOperation, MetalDirectResponse, MetalDimensions, MetalCompiledLibrary, AudioInputProcessing, AudioInputRequest, AudioInputResponse, AudioOutputRequest, AudioOutputResponse, AudioNativeOperation, AudioNativeResponse, MetalShaderLibrary, MetalShaderCompileRequest, MetalShaderEffectFilter, DarwinCreate, DarwinRequest, DarwinClose, DarwinRegistered, BarcodeFormats, BarcodeMask, BarcodePacket, MetalCompilerSource, MetalCompilerWorkgroup, KotlinDeviceInfo, MetalSourceMetadata, MetalSourceResponse, MetalSourceChunk, MetalSourceDigest, MetalTextureFormat, MetalEntrySelection, CoreTextAssetUrl };
struct WireResult {
  Value value;
  const char* error = nullptr;
  // dynamic errors carry their message in value.
  bool dynamicError = false;
  bool rangeError = false;
  bool failed() const { return error || dynamicError; }
};
WireResult secureItemContract(const Value& arguments, bool reply);
WireResult clipboardContract(WireContract contract, const Value& value);
WireResult barcodeContract(WireContract contract, const Value& value);
WireResult darwinNotify(WireContract contract, const Value& value);
bool metalSourceEntries(const Value& value);
WireResult metalSourcePack(WireContract contract, const Value& value);
bool metalLibraryBytes(const Value& value, double limit);
WireResult metalShaderContract(WireContract contract, const Value& arguments);
WireResult audioContract(WireContract contract, const Value& arguments);
WireResult metalDirectContract(WireContract contract, const Value& value);
WireResult readMetalMetadata(const Value& value);
WireResult readWireContract(WireContract contract, const Value& value);
}
#endif
