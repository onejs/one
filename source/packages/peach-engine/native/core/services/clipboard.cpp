#include "clipboard.h"
#include <cmath>
namespace peach::services {
namespace {
Value list(std::initializer_list<Value> entries) { auto value = Value::array(); value.items = entries; return value; }
bool includes(const Value& values, const std::string& value) { for (const auto& entry : values.items) if (entry.text == value) return true; return false; }
bool starts(const std::string& value, const std::string& prefix) { return value.compare(0, prefix.size(), prefix) == 0; }
Value nativeType(const std::string& type) {
  if (type == "text/plain") return "public.utf8-plain-text";
  if (type == "text/html") return "public.html";
  if (type == "text/uri-list") return "public.url";
  if (type == "image/png") return "public.png";
  if (type == "image/jpeg") return "public.jpeg";
  if (type == "image/webp") return "org.webmproject.webp";
  if (type == "image/gif") return "com.compuserve.gif";
  return type;
}
Value contentTypes(const Value& types) {
  auto value = Value::array();
  if (includes(types, "public.utf8-plain-text")) value.items.push_back("plain-text");
  if (includes(types, "public.html")) value.items.push_back("html");
  for (const auto& type : types.items) if (includes(list({"com.apple.uikit.image", "public.png", "public.jpeg", "public.heic", "org.webmproject.webp", "com.compuserve.gif"}), type.text)) { value.items.push_back("image"); break; }
  if (includes(types, "public.url")) value.items.push_back("url");
  return value;
}
Value withoutBOM(Value text) { if (starts(text.text, "\xef\xbb\xbf")) text.text.erase(0, 3); return text; }
}
Clipboard::Clipboard(ClipboardHost host, std::string source) : host_(std::move(host)), source_(std::move(source)), presence_(record({{"strings", false}, {"images", false}, {"urls", false}})), writes_(resolved()), imports_(resolved()), exports_(resolved()) {}
void Clipboard::observe() { if (!observing_ && host_.available()) { observing_ = true; host_.observe(); } }
Value Clipboard::url() const { if (url_.defined()) return url_; const auto parsed = pasteboardURL(strings_.items.empty() ? std::string() : strings_.items[0].text); return parsed ? Value(*parsed) : Value::null(); }
void Clipboard::updatePresence() {
  bool urls = includes(types_, "public.url") || url_.defined();
  for (const auto& text : strings_.items) if (pasteboardURL(text.text)) urls = true;
  presence_ = record({{"strings", includes(types_, "public.utf8-plain-text")}, {"images", includes(contentTypes(types_), "image")}, {"urls", urls}});
}
void Clipboard::publish() {
  auto content = contentTypes(types_);
  if (presence_.get("urls").truthy() && !includes(types_, "public.url")) content.items.push_back("url");
  auto change = record({{"changeCount", count_}, {"types", types_}, {"contentTypes", std::move(content)}}); change.event_id = ++eventSequence_;
  std::vector<Listener> listeners; for (const auto& [key, listener] : listeners_) listeners.push_back(listener);
  for (const auto& listener : listeners) { auto error = listener.callback(change); if (error) host_.listenerError(std::move(*error)); }
}
uint64_t Clipboard::subscribe(uint64_t identity, std::function<std::optional<std::string>(const Value&)> callback) {
  observe();
  for (const auto& [key, listener] : listeners_) if (listener.identity == identity) return identity;
  listeners_.set(std::to_string(++listenerSequence_), {identity, std::move(callback)}); return identity;
}
void Clipboard::unsubscribe(uint64_t identity) { for (const auto& [key, listener] : listeners_) if (listener.identity == identity) { auto selected = key; listeners_.erase(selected); return; } }
void Clipboard::commit(Value payload, Value types, double scale, Value items) {
  observe();
  bool different = types.items.size() != types_.items.size();
  for (const auto& type : types.items) if (!includes(types_, type.text)) different = true;
  strings_ = items.get("strings").defined() ? items.get("strings") : Value::array(); url_ = items.get("url"); payload_ = payload; types_ = std::move(types); scale_ = scale;
  updatePresence(); ++revision_; ++count_; publish(); if (different) publish();
  auto self = shared_from_this();
  exports_ = exports_.then([self, payload](const Reply&) {
    auto exported = payload.kind == PEACH_SERVICE_NULL ? self->host_.text("") : Reply{payload, {}};
    if (exported.error) return self->rejected(exported.error);
    return self->host_.request(ClipboardIO::Export, record({{"payload", std::move(exported.value)}, {"source", self->source_}})).map([self](const Reply& reply) { if (!reply.error) self->hostText_ = reply.value.text; return reply; });
  }).map([](const Reply&) { return Reply{}; });
}
void Clipboard::syncHostText(std::string text) {
  if (text.empty() || (hostText_ && text == *hostText_)) return;
  auto blob = host_.text(text);
  if (blob.error) { host_.listenerError(*blob.error); return; }
  hostText_ = text; strings_ = list({text}); url_ = {}; payload_ = std::move(blob.value); types_ = list({"public.utf8-plain-text"}); scale_ = 1;
  updatePresence(); ++revision_; ++count_; publish();
}
Future Clipboard::run(ClipboardOperation operation, Value args) {
  auto self = shared_from_this();
  switch (operation) {
    case ClipboardOperation::ReadText:
      return payload_.get("mime").text == "text/plain" ? host_.request(ClipboardIO::ReadText, payload_) : resolved("");
    case ClipboardOperation::ReadString: return resolved(strings_.items.empty() ? Value::null() : withoutBOM(strings_.items[0]));
    case ClipboardOperation::ReadURL: return resolved(url());
    case ClipboardOperation::ReadPresence: return resolved(presence_);
    case ClipboardOperation::ReadItems: {
      auto strings = strings_; for (auto& value : strings.items) value = withoutBOM(std::move(value));
      return resolved(record({{"strings", std::move(strings)}, {"url", url()}, {"presence", presence_}}));
    }
    case ClipboardOperation::ReadImage:
    case ClipboardOperation::ReadImageData: {
      if (!starts(payload_.get("mime").text, "image/")) return resolved(Value::null());
      const auto payload = payload_; const auto scale = scale_;
      return host_.request(operation == ClipboardOperation::ReadImage ? ClipboardIO::ReadImage : ClipboardIO::ReadBytes, payload).map([operation, payload, scale](const Reply& reply) {
        if (reply.error) return reply;
        auto image = record({{"bytes", operation == ClipboardOperation::ReadImage ? reply.value.get("bytes") : reply.value}});
        if (operation == ClipboardOperation::ReadImage) { image.set("mimeType", payload.get("mime")); for (size_t i = 0; i < reply.value.keys.size() && i < reply.value.items.size(); ++i) if (reply.value.keys[i] != "bytes") image.set(reply.value.keys[i], reply.value.items[i]); }
        image.set("scale", scale); return Reply{std::move(image), {}};
      });
    }
    case ClipboardOperation::WriteString: args = record({{"strings", args.kind == PEACH_SERVICE_NULL ? Value::array() : list({args})}}); break;
    case ClipboardOperation::WriteURL:
      if (args.kind == PEACH_SERVICE_NULL) args = record({{"strings", Value::array()}});
      else { auto payload = host_.text(args.text); if (payload.error) return rejected(payload.error); commit(std::move(payload.value), list({"public.url", "public.utf8-plain-text"}), 1, record({{"strings", list({args})}, {"url", args}})); return resolved(); }
      break;
    case ClipboardOperation::WriteItems: break;
    case ClipboardOperation::WriteImage: {
      return host_.request(ClipboardIO::NormalizeImage, args).map([self, args](const Reply& reply) {
        if (reply.error) return reply;
        auto types = args.get("types");
        if (!types.defined() || types.kind == PEACH_SERVICE_NULL) types = args.get("kind").text == "bitmap" ? list({"com.apple.uikit.image", "public.png", "public.jpeg"}) : list({nativeType(args.get("mimeType").text)});
        const auto scale = args.get("scale");
        const double imageScale = scale.defined() && scale.kind == PEACH_SERVICE_NUMBER && std::isfinite(scale.number) && scale.number > 0 ? scale.number : 1;
        self->commit(reply.value, std::move(types), imageScale); return Reply{};
      });
    }
    case ClipboardOperation::WriteImageData: {
      const auto scale = args.get("scale");
      const double imageScale = scale.defined() && scale.kind == PEACH_SERVICE_NUMBER && std::isfinite(scale.number) && scale.number > 0 ? scale.number : 1;
      auto blob = args.get("payload");
      commit(blob, blob.kind == PEACH_SERVICE_NULL ? Value::array() : list({"com.apple.uikit.image", "public.png", "public.jpeg"}), imageScale);
      return resolved();
    }
  }
  auto types = args.get("strings").items.empty() ? Value::array() : list({"public.utf8-plain-text"});
  if (args.get("url").defined()) types.items.push_back("public.url");
  auto payload = Value::null();
  if (!args.get("strings").items.empty()) {
    std::string text; for (size_t i = 0; i < args.get("strings").items.size(); ++i) { if (i) text += '\n'; text += args.get("strings").items[i].text; }
    auto blob = host_.text(text); if (blob.error) return rejected(blob.error); payload = std::move(blob.value);
  }
  commit(std::move(payload), std::move(types), 1, std::move(args)); return resolved();
}
Future Clipboard::call(ClipboardOperation operation, Value args) {
  auto self = shared_from_this();
  auto result = writes_.then([self, operation, args](const Reply&) { return self->run(operation, args); });
  if (operation == ClipboardOperation::ReadText || operation == ClipboardOperation::ReadImage) return result;
  writes_ = result.map([](const Reply&) { return Reply{}; }); return result;
}
void Clipboard::changed(std::string id, Value types) {
  if (lastChange_ && *lastChange_ == id) return;
  lastChange_ = std::move(id); const auto observed = revision_; auto self = shared_from_this();
  imports_ = imports_.then([self, observed, types](const Reply&) {
    if (self->revision_ != observed) return self->resolved();
    return self->host_.request(ClipboardIO::ReadExternal, {}).then([self, observed, types](const Reply& read) {
      if (read.error) return self->rejected(read.error);
      auto scan = self->resolved(false);
      for (const auto& item : read.value.items) if (includes(item.get("types"), "web application/x-peach-clipboard-source")) scan = scan.then([self, item](const Reply& prior) {
        if (prior.error || prior.value.truthy()) return prior.error ? self->rejected(prior.error) : self->resolved(true);
        return self->host_.request(ClipboardIO::ReadType, record({{"item", item}, {"type", "web application/x-peach-clipboard-source"}})).then([self](const Reply& payload) { return payload.error ? self->rejected(payload.error) : self->host_.request(ClipboardIO::ReadText, payload.value); }).map([self](const Reply& text) { return Reply{text.value.text == self->source_, text.error}; });
      });
      return scan.then([self, observed, types, items = read.value](const Reply& echo) {
        if (echo.error) return self->rejected(echo.error);
        if (echo.value.truthy() || self->revision_ != observed) return self->resolved();
        auto payload = self->resolved(Value::null());
        for (const auto& item : items.items) {
          std::string selected;
          for (const auto& type : item.get("types").items) if (starts(type.text, "image/")) { selected = type.text; break; }
          if (selected.empty() && includes(item.get("types"), "text/plain")) selected = "text/plain";
          if (!selected.empty()) { payload = self->host_.request(ClipboardIO::ReadType, record({{"item", item}, {"type", selected}})); break; }
        }
        return payload.then([self, observed, types](const Reply& result) {
          if (result.error) return self->rejected(result.error);
          if (self->revision_ != observed) return self->resolved();
          const auto payload = result.value;
          auto text = payload.get("mime").text == "text/plain" ? self->host_.request(ClipboardIO::ReadText, payload) : self->resolved(Value::null());
          return text.map([self, observed, types, payload](const Reply& read) {
            if (read.error || self->revision_ != observed) return Reply{{}, read.error};
            self->strings_ = read.value.kind == PEACH_SERVICE_NULL ? Value::array() : list({read.value}); self->hostText_ = read.value.kind == PEACH_SERVICE_NULL ? std::string() : read.value.text; self->url_ = {}; self->payload_ = payload; self->types_ = Value::array();
            for (const auto& type : types.items) if (type.text != "web application/x-peach-clipboard-source") self->types_.items.push_back(nativeType(type.text));
            self->scale_ = 1; self->updatePresence(); ++self->count_; self->publish(); return Reply{};
          });
        });
      });
    });
  }).map([](const Reply&) { return Reply{}; });
}
}
