#pragma once

#include <cstdint>
#include <deque>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace peach_node_wire {
struct StyleField { int key, value, kind; };
struct NodeInputRecords {
  static constexpr int kPartialObject = 128;
  struct Field { int key, value; bool enumerable, accessor = false; };
  struct Record {
    int kind;
    double payload;
    bool plain;
    std::u16string text;
    std::vector<Field> ownedFields;
    std::span<const Field> borrowedFields{};

    std::span<const Field> fields() const {
      return borrowedFields.empty() ? std::span(ownedFields) : borrowedFields;
    }
    std::vector<Field>& editFields() {
      if (!borrowedFields.empty()) {
        ownedFields.assign(borrowedFields.begin(), borrowedFields.end());
        borrowedFields = {};
      }
      return ownedFields;
    }
  };
 private:
  std::vector<Field> packetFields;
  std::vector<Record> records;
  std::vector<Record*> indices;
  std::optional<std::deque<Record>> added;
  std::span<const Record> names;

 public:
  NodeInputRecords(const NodeInputRecords&) = delete;
  NodeInputRecords& operator=(const NodeInputRecords&) = delete;
  explicit NodeInputRecords(const double* data, std::span<const Record> names = {}) : names(names) {
    if (!data) return;
    const auto words = size_t(data[0]);
    const auto end = data + words;
    const auto recordCount = size_t(data[1]);
    const auto maxId = size_t(data[2]);
    records.reserve(recordCount);
    if (maxId > names.size()) indices.resize(maxId - names.size());
    packetFields.reserve((words - 3) / 3);
    for (data += 3; data < end;) {
      const int id = *data++;
      const int kind = *data++;
      const double payload = *data++;
      const size_t count = *data++;
      Record record{kind, payload, count != 0, {}, {}};
      if (kind & 64) {
        const size_t chunks = (size_t(payload) + 5) / 6;
        record.text.reserve(chunks * 3);
        for (size_t i = 0; i < chunks; ++i) {
          const auto word = uint64_t(*data++);
          record.text.push_back(char16_t(word));
          record.text.push_back(char16_t(word >> 16));
          record.text.push_back(char16_t(word >> 32));
        }
      } else if ((kind & 15) == 4) {
        const size_t units = size_t(payload);
        record.text.resize(units);
        for (size_t i = 0; i < units; i += 3) {
          const auto word = uint64_t(*data++);
          record.text[i] = char16_t(word);
          if (i + 1 < units) record.text[i + 1] = char16_t(word >> 16);
          if (i + 2 < units) record.text[i + 2] = char16_t(word >> 32);
        }
      } else if (count > 1) {
        const auto start = packetFields.size();
        for (size_t i = 1; i < count; ++i) {
          const int flags = data[2];
          packetFields.push_back({int(data[0]), int(data[1]), bool(flags & 1), bool(flags & 2)});
          data += 3;
        }
        record.borrowedFields = std::span(packetFields).subspan(start, count - 1);
      }
      const auto index = size_t(id) - names.size() - 1;
      indices[index] = &records.emplace_back(std::move(record));
    }
  }
  const Record* get(int id) const {
    if (id > 0 && size_t(id) <= names.size()) return &names[id - 1];
    const size_t index = size_t(id) - names.size() - 1;
    if (index >= indices.size() || !indices[index]) return nullptr;
    const auto* record = indices[index];
    return record->kind >= 0 ? record : nullptr;
  }
  Record* mutableRecord(int id) {
    const size_t index = size_t(id) - names.size() - 1;
    if (index >= indices.size() || !indices[index]) return nullptr;
    auto* record = indices[index];
    return record->kind >= 0 ? record : nullptr;
  }
  void store(int id, Record record) {
    if (id <= int(names.size())) return;
    const size_t index = size_t(id) - names.size() - 1;
    if (indices.size() <= index) indices.resize(index + 1);
    if (auto* entry = indices[index]) *entry = std::move(record);
    else {
      if (!added) added.emplace();
      indices[index] = &added->emplace_back(std::move(record));
    }
  }
  void erase(int id) {
    if (auto* record = mutableRecord(id)) *record = {-1, 0, false, {}, {}};
  }
  static const Field* field(const Record& record, int key) {
    for (const auto& field : record.fields())
      if (field.key == key) return &field;
    return nullptr;
  }
  static int index(const std::u16string& key) {
    if (key.empty() || (key.size() > 1 && key.front() == u'0')) return -1;
    uint64_t result = 0;
    for (const auto unit : key) {
      if (unit < u'0' || unit > u'9') return -1;
      result = result * 10 + (unit - u'0');
      if (result > INT32_MAX) return -1;
    }
    return int(result);
  }

  struct Comparison {
    int left, right;
    const Comparison* parent;
  };
  bool wireEqual(int a, int b, const Comparison* parent = nullptr) const {
    const auto* left = get(a);
    const auto* right = get(b);
    if (left && right && (left->kind & 15) == 3 && (right->kind & 15) == 3)
      return left->payload == right->payload;
    if (a == b) return true;
    if (!left || !right || (left->kind & 15) != 8 || left->kind != right->kind) return false;
    if (left->kind & 64) return left->payload == right->payload && left->text == right->text;
    const bool array = left->kind & 16;
    if (array && left->payload != right->payload) return false;
    for (auto link = parent; link; link = link->parent)
      if ((link->left == a && link->right == b) || (link->left == b && link->right == a)) return true;
    const Comparison pair{a, b, parent};
    const auto matches = [&](const Record& from, const Record& to) {
      for (const auto& item : from.fields()) {
        if (array) {
          const auto* key = get(item.key);
          const int at = key ? index(key->text) : -1;
          if (at < 0 || at >= from.payload) continue;
        } else if (!item.enumerable) continue;
        const auto* other = field(to, item.key);
        if (!array && (!other || !other->enumerable)) return false;
        if (!wireEqual(item.value, other ? other->value : 0, &pair)) return false;
      }
      return true;
    };
    return matches(*left, *right) && matches(*right, *left);
  }

};
}
