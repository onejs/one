#include "wire_contract.h"
#include "../handle_table.h"
#include <charconv>
#include <map>
#include <memory>
#include <unordered_map>

namespace peach::services {
namespace {
struct Target { int client; double token; };
struct NameState { uint64_t value = 0; std::vector<Target> listeners; };
using Names = std::unordered_map<std::string, std::shared_ptr<NameState>>;
struct Device { Names names; unsigned connections = 0; };
std::unordered_map<std::string, std::shared_ptr<Device>> devices;
bool prefix(const std::string& name, const char* text) {
  for (size_t i = 0; text[i]; ++i)
    if (name.size() <= i * 2 + 1 || name[i * 2] != text[i] || name[i * 2 + 1]) return false;
  return true;
}
struct Registration { std::string name; std::shared_ptr<NameState> state; };
struct Client {
  int id = 0;
  std::string scope;
  std::shared_ptr<Device> device;
  Names local;
  std::map<double, Registration> registrations;
  explicit Client(std::string key) : scope(std::move(key)) {
    auto& shared = devices[scope];
    if (!shared) shared = std::make_shared<Device>();
    device = shared;
    ++device->connections;
  }
  Names& names(const std::string& name) { return prefix(name, "self.") ? local : device->names; }
  int cancel(double token) {
    auto found = registrations.find(token);
    if (found == registrations.end()) return 2;
    auto& registration = found->second;
    auto& listeners = registration.state->listeners;
    listeners.erase(std::remove_if(listeners.begin(), listeners.end(), [&](const Target& target) {
      return target.client == id && target.token == token;
    }), listeners.end());
    if (listeners.empty()) names(registration.name).erase(registration.name);
    registrations.erase(found);
    return 0;
  }
  ~Client() {
    while (!registrations.empty()) cancel(registrations.begin()->first);
    if (--device->connections == 0) devices.erase(scope);
  }
};
peach::HandleTable<Client> clients;
Value status(int number) { auto reply = Value::object(); reply.set("status", static_cast<double>(number)); return reply; }
}
WireResult darwinNotify(WireContract contract, const Value& value) {
  if (contract == WireContract::DarwinCreate) {
    const auto& scope = value.get("scope");
    if (scope.kind != PEACH_SERVICE_TEXT) return {{}, "invalid Darwin notification scope"};
    const int id = clients.create(scope.text);
    clients[id].id = id;
    return {Value(static_cast<double>(id))};
  }
  const auto& clientValue = value.get("client");
  if (clientValue.kind != PEACH_SERVICE_NUMBER || !std::isfinite(clientValue.number) ||
      clientValue.number < 0 || clientValue.number > 2147483647.0 ||
      std::trunc(clientValue.number) != clientValue.number) {
    if (contract == WireContract::DarwinClose) return {Value::null()};
    return {{}, "invalid Darwin notification client"};
  }
  const int id = static_cast<int>(clientValue.number);
  if (contract == WireContract::DarwinClose) { clients.release(id); return {Value::null()}; }
  auto* live = clients.get(id);
  if (!live) return {{}, "Darwin notification process has exited"};
  auto& client = *live;
  const auto& tokenValue = value.get("token");
  const double token = tokenValue.number;
  if (contract == WireContract::DarwinRegistered) {
    if (tokenValue.kind != PEACH_SERVICE_NUMBER || !std::isfinite(token)) return {Value(false)};
    return {Value(client.registrations.count(token) != 0)};
  }
  auto reply = status(0);
  auto deliveries = Value::array();
  const auto& type = value.get("type").text;
  const auto& payload = value.get("value");
  const auto& nameValue = value.get("name");
  const auto& name = nameValue.text;
  if (value.kind != PEACH_SERVICE_OBJECT ||
      (type != "register" && type != "post" && type != "cancel" && type != "get" && type != "set") ||
      ((type == "register" || type == "post") && nameValue.kind != PEACH_SERVICE_TEXT) ||
      (type != "post" && (value.get("token").kind != PEACH_SERVICE_NUMBER ||
                          !std::isfinite(token) || token < 0 || std::trunc(token) != token)) ||
      (type == "set" && (payload.kind != PEACH_SERVICE_TEXT || payload.text.empty() ||
          std::any_of(payload.text.begin(), payload.text.end(), [](char c) { return c < '0' || c > '9'; }))))
    return {{}, "invalid Darwin notification request"};
  if (prefix(name, "com.apple.") || prefix(name, "user.uid.")) {
    reply = status(1000000);
    reply.set("error", "protected Darwin notification namespaces are unmeasured");
  } else if (type == "register") {
    if (client.registrations.count(token)) return {{}, "duplicate Darwin notification token"};
    auto& state = client.names(name)[name];
    if (!state) state = std::make_shared<NameState>();
    state->listeners.push_back({id, token});
    client.registrations.emplace(token, Registration{name, state});
  } else if (type == "post") {
    auto& names = client.names(name);
    auto state = names.find(name);
    if (state != names.end()) for (const auto& target : state->second->listeners) {
      auto delivery = Value::object();
      delivery.set("client", static_cast<double>(target.client));
      delivery.set("token", target.token);
      deliveries.items.push_back(std::move(delivery));
    }
  } else if (type == "cancel") reply = status(client.cancel(token));
  else {
    auto registration = client.registrations.find(token);
    if (registration == client.registrations.end()) reply = status(2);
    else if (type == "get") {
      char decimal[20];
      auto end = std::to_chars(decimal, decimal + sizeof(decimal), registration->second.state->value).ptr;
      reply.set("value", std::string(decimal, end));
    } else {
      const auto& decimal = payload.text;
      uint64_t state = 0;
      if (std::from_chars(decimal.data(), decimal.data() + decimal.size(), state).ec == std::errc::result_out_of_range)
        return {{}, "Darwin notification state exceeds uint64"};
      registration->second.state->value = state;
    }
  }
  auto result = Value::object();
  result.set("reply", std::move(reply));
  result.set("deliveries", std::move(deliveries));
  return {std::move(result)};
}
}
