#include "shell_content.h"

namespace peach::services {
namespace {
void erase(Value& object, const std::string& key) {
  auto found = std::find(object.keys.begin(), object.keys.end(), key);
  if (found == object.keys.end()) return;
  object.items.erase(object.items.begin() + (found - object.keys.begin()));
  object.keys.erase(found);
}
Value content(std::string publication, Value scope, Value scopeKey, Value widget) {
  return record({{"publicationId", std::move(publication)}, {"scope", std::move(scope)},
                 {"scopeKey", std::move(scopeKey)}, {"widget", std::move(widget)},
                 {"activities", Value::object()}});
}
std::string activityKey(const std::string& app, const std::string& id) { return app + '\0' + id; }
bool sameOwner(const Value& a, const Value& b) {
  return a.get("appId").same(b.get("appId")) && a.get("surfaceId").same(b.get("surfaceId")) &&
         a.get("generation").same(b.get("generation"));
}
}

double ShellContent::revise(const std::string& app) {
  const double next = revisions_.get(app).number + 1;
  revisions_.set(app, next);
  return next;
}

Value ShellContent::call(const Value& command) {
  const auto& kind = command.get("kind").text;
  const auto appId = command.get("appId").text;
  if (kind == "source") {
    const auto& source = command.get("source");
    if (sources_.get(appId).same(source)) return false;
    if (source.kind == PEACH_SERVICE_NULL) { erase(sources_, appId); revise(appId); }
    else sources_.set(appId, source);
    if (apps_.has(appId)) {
      auto app = apps_.get(appId); app.set("widget", Value::null()); apps_.set(appId, std::move(app));
    }
    return true;
  }
  if (kind == "sources") {
    auto ids = Value::array();
    for (const auto& id : sources_.keys) ids.items.emplace_back(id);
    return ids;
  }
  if (kind == "begin-restore") return revise(appId);
  if (kind == "restore") {
    if (!revisions_.get(appId).same(command.get("revision")) || !sources_.get(appId).same(command.get("source"))) return false;
    auto app = apps_.get(appId);
    const auto& widget = command.get("widget");
    if (app.defined()) { app.set("widget", widget); apps_.set(appId, std::move(app)); }
    else if (widget.truthy()) apps_.set(appId, content("", Value::null(), Value::null(), widget));
    return true;
  }
  if (kind == "scope") return apps_.has(appId) ? apps_.get(appId).get("scope") : Value::null();
  if (kind == "snapshot") {
    const auto& app = apps_.get(appId);
    if (!app.defined()) return Value::null();
    auto activities = Value::array(); activities.items = app.get("activities").items;
    return record({{"appId", appId}, {"widget", app.get("widget")}, {"activities", std::move(activities)}});
  }
  if (kind == "presented") {
    auto best = Value::array(); std::vector<double> stamps;
    for (size_t i = 0; i < apps_.keys.size(); ++i) {
      const auto& id = apps_.keys[i];
      if (command.get("excludeAppId").kind == PEACH_SERVICE_TEXT && id == command.get("excludeAppId").text) continue;
      for (const auto& activity : apps_.items[i].get("activities").items) {
        const auto stamp = stamps_.get(activityKey(id, activity.get("id").text)).number;
        auto position = std::find_if(stamps.begin(), stamps.end(), [stamp](double held) { return stamp > held; });
        const auto index = position - stamps.begin();
        if (index >= 2) continue;
        stamps.insert(position, stamp);
        best.items.insert(best.items.begin() + index, record({{"appId", id}, {"activity", activity}}));
        if (stamps.size() > 2) { stamps.resize(2); best.items.resize(2); }
      }
    }
    return best;
  }
  const auto& publication = command.get("publication");
  const auto& owner = publication.get("owner");
  const auto id = owner.get("appId").text;
  const auto& publicationId = publication.get("publicationId");
  const auto& change = publication.get("change");
  const auto& type = change.get("type").text;
  auto app = apps_.get(id);
  auto changed = Value::array();
  if (type == "replace") {
    const auto& snapshot = change.get("snapshot");
    if (!snapshot.get("appId").same(owner.get("appId"))) return record({{"accepted", false}});
    auto accepted = publications_.get(id);
    if (!accepted.defined() || !sameOwner(accepted.get("owner"), owner))
      accepted = record({{"owner", owner}, {"ids", Value::array()}});
    auto ids = accepted.get("ids");
    for (const auto& previous : ids.items) if (previous.same(publicationId)) return record({{"accepted", false}});
    ids.items.push_back(publicationId); accepted.set("ids", std::move(ids)); publications_.set(id, std::move(accepted));
    for (size_t i = 0; i < apps_.keys.size(); ++i) {
      auto& previous = apps_.items[i]; const auto& previousId = apps_.keys[i];
      if (previousId == id || !previous.get("scope").truthy() || !previous.get("scopeKey").same(command.get("scopeKey"))) continue;
      for (const auto& activity : previous.get("activities").keys) erase(stamps_, activityKey(previousId, activity));
      previous.set("activities", Value::object()); changed.items.emplace_back(previousId);
    }
    for (const auto& activity : app.get("activities").keys) erase(stamps_, activityKey(id, activity));
    app = content(publicationId.text, publication.get("storage").get("scopeUrl"), command.get("scopeKey"), snapshot.get("widget"));
    auto activities = Value::object();
    for (const auto& activity : snapshot.get("activities").items) {
      if (activity.get("lifecycle").text != "active") continue;
      const auto& key = activity.get("id").text;
      activities.set(key, activity); stamps_.set(activityKey(id, key), ++nextStamp_);
    }
    app.set("activities", std::move(activities));
  } else {
    if (!app.defined() || !app.get("publicationId").same(publicationId)) return record({{"accepted", false}});
    if (type == "widget") app.set("widget", change.get("widget"));
    else {
      auto activities = app.get("activities");
      const auto key = type == "activity" ? change.get("activity").get("id").text : change.get("id").text;
      if (type == "activity") {
        const auto& activity = change.get("activity");
        if (activity.get("lifecycle").text != "active") return record({{"accepted", false}});
        activities.set(key, activity); stamps_.set(activityKey(id, key), ++nextStamp_);
      } else {
        if (!activities.has(key)) return record({{"accepted", false}});
        erase(activities, key); erase(stamps_, activityKey(id, key));
      }
      app.set("activities", std::move(activities));
    }
  }
  apps_.set(id, std::move(app)); revise(id); changed.items.emplace_back(id);
  return record({{"accepted", true}, {"changed", std::move(changed)}});
}
}
