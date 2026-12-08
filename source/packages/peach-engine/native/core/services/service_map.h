#ifndef PEACH_SERVICE_MAP_H_
#define PEACH_SERVICE_MAP_H_

#include <list>
#include <string>
#include <unordered_map>
#include <utility>

namespace peach::services {
template<class T> class OrderedMap {
  using Entries = std::list<std::pair<std::string, T>>;
  Entries entries_;
  std::unordered_map<std::string, typename Entries::iterator> index_;
 public:
  OrderedMap() = default;
  OrderedMap(const OrderedMap& other) { for (const auto& [key, value] : other) set(key, value); }
  OrderedMap& operator=(const OrderedMap& other) {
    if (this != &other) { clear(); for (const auto& [key, value] : other) set(key, value); }
    return *this;
  }
  auto begin() { return entries_.begin(); }
  auto end() { return entries_.end(); }
  auto begin() const { return entries_.begin(); }
  auto end() const { return entries_.end(); }
  size_t size() const { return entries_.size(); }
  T* get(const std::string& key) {
    auto found = index_.find(key);
    return found == index_.end() ? nullptr : &found->second->second;
  }
  const T* get(const std::string& key) const {
    auto found = index_.find(key);
    return found == index_.end() ? nullptr : &found->second->second;
  }
  void set(const std::string& key, T value) {
    auto found = index_.find(key);
    if (found != index_.end()) found->second->second = std::move(value);
    else { entries_.emplace_back(key, std::move(value)); index_[key] = std::prev(entries_.end()); }
  }
  bool erase(const std::string& key) {
    auto found = index_.find(key);
    if (found == index_.end()) return false;
    entries_.erase(found->second);
    index_.erase(found);
    return true;
  }
  void clear() { index_.clear(); entries_.clear(); }
};
}

#endif
