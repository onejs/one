#ifndef PEACH_SERVICE_PREFERENCES_H_
#define PEACH_SERVICE_PREFERENCES_H_

#include "service_future.h"

namespace peach::services {
using ReadPreference = std::function<Value(const std::string&)>;
using Convert = std::function<Value(bool number, const Value&)>;
bool validSettings(const Value& specifiers, uint32_t depth = 0);
Value cloneSettings(const Value& specifiers, const Value& values = {});
Value collectSettings(const Value& specifiers, bool defaults = false, Value values = Value::object());
const Value* findSetting(const Value& specifiers, const std::string& key);
Reply updateSetting(const Value& specifiers, const std::string& key, const Value& value);
Value storedSettings(const Value& specifiers, const ReadPreference& read, const Convert& convert);
Value parseSetting(const Value& specifier, const Value& text, const Convert& convert);
}

#endif
