#ifndef PEACH_CLIPBOARD_H_
#define PEACH_CLIPBOARD_H_
#include "service_future.h"
#include "pasteboard_url.h"
#include "service_map.h"
#include <functional>
#include <optional>
namespace peach::services {
enum class ClipboardIO { Export, ReadExternal, ReadType, ReadText, NormalizeImage, ReadImage, ReadBytes };
enum class ClipboardOperation { ReadText, ReadString, ReadURL, ReadItems, ReadPresence, ReadImage, ReadImageData, WriteString, WriteURL, WriteItems, WriteImage, WriteImageData };
struct ClipboardHost {
  peach_service_scheduler scheduler;
  std::function<bool()> available;
  std::function<void()> observe;
  std::function<Reply(const std::string&)> text;
  std::function<Future(ClipboardIO, Value)> request;
  std::function<void(std::string)> listenerError;
};
class Clipboard : public std::enable_shared_from_this<Clipboard> {
  ClipboardHost host_;
  std::string source_;
  bool observing_ = false;
  double count_ = 0, revision_ = 0;
  uint64_t listenerSequence_ = 0, eventSequence_ = 0;
  std::optional<std::string> lastChange_, hostText_;
  Value types_ = Value::array(), strings_ = Value::array(), url_, payload_ = Value::null(), presence_;
  double scale_ = 1;
  struct Listener { uint64_t identity; std::function<std::optional<std::string>(const Value&)> callback; };
  OrderedMap<Listener> listeners_;
  Future writes_, imports_, exports_;
  Future resolved(Value value = {}) const { return Future::resolved(host_.scheduler, std::move(value)); }
  Future rejected(std::optional<std::string> error) const { return Future::rejected(host_.scheduler, std::move(error)); }
  void observe();
  void updatePresence();
  void publish();
  Value url() const;
  void commit(Value payload, Value types, double scale, Value items = {});
  Future run(ClipboardOperation operation, Value arguments);
 public:
  Clipboard(ClipboardHost host, std::string source);
  Future call(ClipboardOperation operation, Value arguments = {});
  void syncHostText(std::string text);
  void changed(std::string id, Value types);
  uint64_t subscribe(uint64_t identity, std::function<std::optional<std::string>(const Value&)> callback);
  void unsubscribe(uint64_t identity);
};
}
#endif
