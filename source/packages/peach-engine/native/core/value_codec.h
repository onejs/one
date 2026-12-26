#ifndef PEACH_CORE_VALUE_CODEC_H_
#define PEACH_CORE_VALUE_CODEC_H_
#include "host_handle.h"
#include "services/service_value.h"
#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

// a javascript value tree crossing the engine boundary as bytes. typescript
// writes and reads them with src/engine/native-value.ts; both sides keep this
// layout. little endian, unaligned, framed by a u32 byte count:
//   u32 bytes, then one value:
//   0 undefined | 1 null | 2 false | 3 true | 9 array hole
//   4 number: f64
//   5 text: u32 length, utf-8 (lone surrogates as three bytes, like embind)
//   6 array: u32 count, values
//   7 object: u32 count, then per key: u32 length, utf-8, value
//   8 handle: u32 peach_handle, u32 length, utf-8 type, f64 byte length
//   10 bytes: u32 type length, utf-8 type, u32 byte length, raw bytes
// a handle is an opaque id for cold services. typed arrays cross inline via
// tag 10 so C++ reads raw bytes without calling back into JS.
namespace peach::value {
using Value = peach::services::Value;
enum Tag : uint8_t {
  kUndefined = 0, kNull, kFalse, kTrue, kNumber, kText, kArray, kObject, kHandle, kHole, kBytes,
};

inline void releaseHeld(void* id) { peach::releaseHandle(static_cast<peach_handle>(reinterpret_cast<uintptr_t>(id))); }
inline void releaseBytes(void* data) { delete static_cast<std::vector<uint8_t>*>(data); }

// a value owning one reference to `handle`
inline Value held(peach_handle handle, std::string type, double bytes = 0) {
  Value result(PEACH_SERVICE_RESOURCE);
  result.text = std::move(type);
  result.number = bytes;
  if (handle)
    result.resource = std::shared_ptr<peach_service_resource>(
        new peach_service_resource{reinterpret_cast<void*>(static_cast<uintptr_t>(handle)), releaseHeld});
  return result;
}
// a value owning inline raw bytes decoded from a typed array
inline Value heldBytes(std::string type, std::vector<uint8_t> bytes) {
  Value result(PEACH_SERVICE_RESOURCE);
  result.text = std::move(type);
  result.number = static_cast<double>(bytes.size());
  result.resource = std::shared_ptr<peach_service_resource>(
      new peach_service_resource{new std::vector<uint8_t>(std::move(bytes)), releaseBytes});
  return result;
}
// the inline byte payload a value holds, or nullptr when it holds none
inline const std::vector<uint8_t>* bytesOf(const Value& value) {
  return value.kind == PEACH_SERVICE_RESOURCE && value.resource && value.resource->release == releaseBytes
      ? static_cast<const std::vector<uint8_t>*>(value.resource->user) : nullptr;
}
// a typed array's storage a host lends for one synchronous call, which may write through it
struct Lent {
  uint8_t* data;
  size_t size;
};
inline void releaseLent(void* lent) { delete static_cast<Lent*>(lent); }
inline Value lent(std::string type, uint8_t* data, size_t size) {
  Value result(PEACH_SERVICE_RESOURCE);
  result.text = std::move(type);
  result.number = static_cast<double>(size);
  result.resource = std::shared_ptr<peach_service_resource>(
      new peach_service_resource{new Lent{data, size}, releaseLent});
  return result;
}
// the handle a value holds, or 0 when it holds none
inline peach_handle handleOf(const Value& value) {
  return value.kind == PEACH_SERVICE_RESOURCE && value.resource && value.resource->release == releaseHeld
      ? static_cast<peach_handle>(reinterpret_cast<uintptr_t>(value.resource->user)) : 0;
}
// an array slot javascript never assigned: undefined, marked so readers that
// distinguish holes (Reflect.has) still can
inline Value hole() { Value result; result.text = "hole"; return result; }
inline bool isHole(const Value& value) { return value.kind == PEACH_SERVICE_UNDEFINED && value.text == "hole"; }
// typeof value === 'object' && value !== null, arrays and buffers included
inline bool isObject(const Value& value) {
  return value.kind == PEACH_SERVICE_OBJECT || value.kind == PEACH_SERVICE_ARRAY ||
      (value.kind == PEACH_SERVICE_RESOURCE && value.text != "function" && value.text != "bigint" && value.text != "symbol");
}
inline bool isFunction(const Value& value) { return value.kind == PEACH_SERVICE_RESOURCE && value.text == "function"; }

class Reader {
 public:
  explicit Reader(const uint8_t* at) : at_(at) {}
  Value read() {
    switch (byte()) {
      case kNull: return Value::null();
      case kFalse: return false;
      case kTrue: return true;
      case kNumber: return f64();
      case kText: return text();
      case kHole: return hole();
      case kArray: {
        auto result = Value::array();
        const auto count = u32();
        result.items.reserve(count);
        for (uint32_t i = 0; i < count; ++i) result.items.push_back(read());
        return result;
      }
      case kObject: {
        auto result = Value::object();
        const auto count = u32();
        result.keys.reserve(count);
        result.items.reserve(count);
        for (uint32_t i = 0; i < count; ++i) {
          auto key = text();
          result.set(std::move(key), read());
        }
        return result;
      }
      case kHandle: {
        const auto handle = u32();
        auto type = text();
        return held(handle, std::move(type), f64());
      }
      case kBytes: {
        auto type = text();
        const auto count = u32();
        std::vector<uint8_t> data(at_, at_ + count);
        at_ += count;
        return heldBytes(std::move(type), std::move(data));
      }
      default: return {};
    }
  }

 private:
  uint8_t byte() { return *at_++; }
  uint32_t u32() { uint32_t v; std::memcpy(&v, at_, 4); at_ += 4; return v; }
  double f64() { double v; std::memcpy(&v, at_, 8); at_ += 8; return v; }
  std::string text() { const auto n = u32(); std::string s(reinterpret_cast<const char*>(at_), n); at_ += n; return s; }
  const uint8_t* at_;
};

class Writer {
 public:
  // keeps every handle it wrote alive as long as the writer
  std::vector<std::shared_ptr<peach_service_resource>> held;
  std::vector<uint8_t> bytes;
  void write(const Value& value) {
    switch (value.kind) {
      case PEACH_SERVICE_UNDEFINED: byte(isHole(value) ? kHole : kUndefined); return;
      case PEACH_SERVICE_NULL: byte(kNull); return;
      case PEACH_SERVICE_BOOLEAN: byte(value.truthy() ? kTrue : kFalse); return;
      case PEACH_SERVICE_NUMBER: byte(kNumber); f64(value.number); return;
      case PEACH_SERVICE_TEXT:
        if (value.raw) {
          const auto data = value.rawBytes();
          typedBytes("Uint8Array", data.data(), data.size());
        } else {
          byte(kText); text(value.text);
        }
        return;
      case PEACH_SERVICE_RESOURCE:
        if (const auto* data = bytesOf(value)) {
          typedBytes(value.text, data->data(), data->size());
          return;
        }
        byte(kHandle); u32(handleOf(value)); text(value.text); f64(value.number);
        if (value.resource) held.push_back(value.resource);
        return;
      case PEACH_SERVICE_ARRAY:
        byte(kArray); u32(static_cast<uint32_t>(value.items.size()));
        for (const auto& item : value.items) write(item);
        return;
      case PEACH_SERVICE_OBJECT:
        byte(kObject); u32(static_cast<uint32_t>(value.items.size()));
        for (size_t i = 0; i < value.items.size(); ++i) { text(value.keys[i]); write(value.items[i]); }
        return;
    }
  }
  // the framed encoding of `value`, valid until this writer writes again
  const uint8_t* frame(const Value& value) {
    held.clear();
    if (bytes.capacity() > 262144) std::vector<uint8_t>().swap(bytes);
    bytes.assign(4, 0);
    write(value);
    const auto count = static_cast<uint32_t>(bytes.size() - 4);
    std::memcpy(bytes.data(), &count, 4);
    return bytes.data();
  }

 private:
  void byte(uint8_t v) { bytes.push_back(v); }
  void raw(const void* data, size_t n) { const auto* p = static_cast<const uint8_t*>(data); bytes.insert(bytes.end(), p, p + n); }
  void u32(uint32_t v) { raw(&v, 4); }
  void f64(double v) { raw(&v, 8); }
  void text(const std::string& s) { u32(static_cast<uint32_t>(s.size())); raw(s.data(), s.size()); }
  void typedBytes(const std::string& type, const void* data, size_t size) {
    byte(kBytes); text(type); u32(static_cast<uint32_t>(size));
    if (size) raw(data, size);
  }
};

// the value typescript framed at `bytes` (writeNativeValue). decode before
// anything can call back into typescript: the next write reuses the buffer.
inline Value decode(const uint8_t* bytes) { return bytes ? Reader(bytes + 4).read() : Value(); }
// frames `value` for typescript (readNativeValue). an export returns this
// pointer; it and the handles it names stay valid until the next result().
inline const uint8_t* result(const Value& value) {
  static Writer writer;
  return writer.frame(value);
}
}
#endif
