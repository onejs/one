#pragma once

// what the host loop names of JavaScriptCore's C API in a build that runs no JavaScript
struct OpaqueJSValue;
using JSGlobalContextRef = struct OpaqueJSContext*;
using JSValueRef = const OpaqueJSValue*;
using JSObjectRef = OpaqueJSValue*;
using JSStringRef = struct OpaqueJSString*;
