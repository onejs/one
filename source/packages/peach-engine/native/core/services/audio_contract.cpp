#include "wire_contract.h"
#include "audio_host_abi.h"

namespace peach::services {
namespace {
bool object(const Value& value) { return value.kind == PEACH_SERVICE_OBJECT || value.kind == PEACH_SERVICE_ARRAY; }
bool kind(const Value& value, peach_service_value_kind type, std::initializer_list<const char*> keys) {
  return std::all_of(keys.begin(), keys.end(), [&](auto key) { return value.get(key).kind == type; });
}
bool choice(const Value& value, std::initializer_list<const char*> values) {
  return value.kind == PEACH_SERVICE_TEXT && std::any_of(values.begin(), values.end(), [&](auto item) { return value.text == item; });
}
bool shared(const Value& value) { return value.kind == PEACH_SERVICE_RESOURCE && value.text == "SharedArrayBuffer"; }
bool processing(const Value& value) { return object(value) && kind(value, PEACH_SERVICE_BOOLEAN, {"echoCancellation", "noiseSuppression", "autoGainControl"}); }
bool request(const Value& value, bool input) {
  if (!object(value) || !shared(value.get("reply")) || value.get("reply").number != audioReplyBytes || (value.has("ring") && !shared(value.get("ring")))) return false;
  if (!input) return choice(value.get("operation"), {"initialize", "resume", "suspend", "close", "snapshot", "session-activate", "session-deactivate", "session-release"}) && (!value.has("sampleRate") || kind(value, PEACH_SERVICE_NUMBER, {"sampleRate"})) && (!value.has("channels") || kind(value, PEACH_SERVICE_NUMBER, {"channels"}));
  if (!choice(value.get("operation"), {"prepare", "resume", "pause", "stop", "status", "configure", "dispose"}) || (value.get("processing").defined() && !processing(value.get("processing"))) || (value.get("muted").defined() && !kind(value, PEACH_SERVICE_BOOLEAN, {"muted"}))) return false;
  const auto& format = value.get("format");
  return !format.defined() || (object(format) && kind(format, PEACH_SERVICE_NUMBER, {"sampleRate", "channels"}));
}
bool response(const Value& value, bool input) {
  if (!object(value)) return false;
  const auto& ok = value.get("ok");
  if (ok.kind != PEACH_SERVICE_BOOLEAN) return false;
  if (!ok.truthy()) return kind(value, PEACH_SERVICE_TEXT, {"name", "message"}) && (input || !value.has("code") || kind(value, PEACH_SERVICE_NUMBER, {"code"}));
  const auto& snapshot = value.get("snapshot");
  if (!object(snapshot)) return false;
  if (!input) return choice(snapshot.get("state"), {"suspended", "running", "closed"}) && kind(snapshot, PEACH_SERVICE_NUMBER, {"sampleRate", "baseLatency", "outputLatency"});
  if (!choice(snapshot.get("state"), {"stopped", "recording", "paused"}) || !kind(snapshot, PEACH_SERVICE_NUMBER, {"sampleRate", "channels"}) || (snapshot.get("muted").defined() && !kind(snapshot, PEACH_SERVICE_BOOLEAN, {"muted"}))) return false;
  const auto& config = snapshot.get("processing");
  if (!config.defined()) return true;
  if (!object(config)) return false;
  for (auto key : {"echoCancellation", "noiseSuppression", "autoGainControl"}) {
    const auto& flag = config.get(key);
    if (flag.defined() && flag.kind != PEACH_SERVICE_BOOLEAN && !(std::string_view(key) == "echoCancellation" && flag.kind == PEACH_SERVICE_TEXT)) return false;
  }
  return true;
}
}
WireResult audioContract(WireContract contract, const Value& arguments) {
  const auto& value = arguments.get("payload");
  if (contract == WireContract::AudioNativeOperation) return {Value(choice(value, {"prepare", "snapshot", "play", "pause", "pan", "decodeMP3"}))};
  if (contract == WireContract::AudioInputProcessing) return {Value(processing(value))};
  if (contract == WireContract::AudioInputRequest || contract == WireContract::AudioOutputRequest) return {Value(request(value, contract == WireContract::AudioInputRequest))};
  if (contract == WireContract::AudioInputResponse || contract == WireContract::AudioOutputResponse) return {Value(response(value, contract == WireContract::AudioInputResponse))};
  if (!object(value) || value.get("ok").kind != PEACH_SERVICE_BOOLEAN) return {Value(false)};
  if (!value.get("ok").truthy()) return {Value(kind(value, PEACH_SERVICE_TEXT, {"error"}))};
  const auto& pcm = value.get("pcm");
  return {Value(kind(value, PEACH_SERVICE_NUMBER, {"duration", "channels", "sampleRate", "currentTime"}) &&
      kind(value, PEACH_SERVICE_BOOLEAN, {"playing", "ended"}) && (!value.has("pcm") ||
      (object(pcm) && kind(pcm, PEACH_SERVICE_NUMBER, {"frames"}) &&
       kind(pcm, PEACH_SERVICE_TEXT, {"base64"}))))};
}
}
