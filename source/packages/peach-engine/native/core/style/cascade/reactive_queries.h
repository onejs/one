#pragma once

#include "query_wire.h"

#include <array>
#include <memory>
#include <unordered_map>
#include <unordered_set>

namespace peach::css {

using QueryElement = uint64_t;
constexpr uint32_t queryElementSlot(QueryElement element) { return uint32_t(element) - 1; }

struct QueryTree {
  const void* data;
  QueryElement (*parent)(const void*, QueryElement);
  bool (*hasLocalProperty)(const void*, QueryElement, uint32_t);
  bool (*propertyInherits)(const void*, uint32_t);
  std::optional<std::string_view> (*property)(const void*, QueryElement, uint32_t);
  std::string_view (*atomText)(const void*, uint32_t);
  bool (*propertySet)(const void*, QueryElement, uint32_t);
};

struct QueryCustomRead {
  uint32_t name;
  bool parent;
  bool inherits;
  bool operator==(const QueryCustomRead&) const = default;
};

struct QueryContainerRead {
  QueryElement container;
  uint32_t query;
  uint8_t axis;
  bool operator==(const QueryContainerRead&) const = default;
};

struct QueryValueReads {
  QueryInputs inputs = 0;
  std::vector<QueryCustomRead> custom;
  std::vector<uint32_t> declarations;

  bool empty() const { return !inputs && custom.empty() && declarations.empty(); }
  bool operator==(const QueryValueReads&) const = default;
};

struct QueryReads {
  QueryInputs inputs = 0;
  std::shared_ptr<const QueryValueReads> values;
  std::vector<QueryContainerRead> containers;
  bool operator==(const QueryReads&) const = default;
};

struct QueryContentBox {
  QueryElement element;
  std::optional<QuerySize> size;
};

struct QueryChanges {
  std::vector<QueryElement> elements;
  std::vector<uint32_t> media;
};

class ReactiveQueries {
 public:
  explicit ReactiveQueries(QueryTree tree) : tree_(tree) {}

  // zero is reserved for an absent condition; each sheet gets a contiguous range
  uint32_t addRules(std::vector<RuleQuery>);
  void removeRules(uint32_t first, uint32_t count);
  bool matchesMedia(uint32_t query) const;
  bool matchesContainer(uint32_t query, QueryElement, QueryReads&) const;
  double containerSize(QueryElement, QueryAxis, bool viewportVertical, QueryReads&) const;

  const QueryEnvironment& environment() const { return environment_; }
  void setEnvironment(QueryEnvironment);
  void setContainer(QueryElement, std::span<const uint32_t> names, uint8_t containedAxes,
                    double font, bool vertical);
  bool readsContainerSize(QueryElement) const;
  void sizeReaders(std::vector<QueryElement>&) const;
  bool setContentBoxes(std::span<const QueryContentBox>);
  void customPropertiesChanged(QueryElement, std::span<const uint32_t> names);
  void propertyRegistrationsChanged(std::span<const uint32_t> names);
  void setReads(QueryElement, QueryReads);
  // joins reads to the element's own until its next setReads
  void addReads(QueryElement, const QueryReads&);
  // whether a container's size is asked that nobody asked before, so it can stand as it once was
  bool unmeasured() const { return unmeasured_; }
  void measured() { unmeasured_ = false; }
  void retire(QueryElement);
  bool hasPendingChanges() const { return !pending_.empty() || !flippedMedia_.empty(); }
  QueryChanges takeChanges();

 private:
  struct Condition {
    RuleQuery query;
    std::vector<uint32_t> children;
    std::vector<uint32_t> styleNames;
    bool matches = false;
    bool active = false;
  };
  struct Container {
    std::vector<uint32_t> names;
    uint8_t axes = 0;
    QueryContainer value;
  };
  struct ContainerKeyHash {
    size_t operator()(const QueryContainerRead& read) const;
  };
  using Elements = std::unordered_set<QueryElement>;
  using ContainerKeys = std::unordered_set<QueryContainerRead, ContainerKeyHash>;
  struct ValueWatch {
    const QueryValueReads* values = nullptr;
    std::vector<QueryElement> elements;
  };
  using ValueWatches = std::unordered_set<const ValueWatch*>;
  struct Reader {
    QueryElement element = 0;
    QueryReads reads;
    size_t groupIndex = 0;
  };
  struct ContainerWatch {
    Elements readers;
    bool matches = false;
  };

  Reader* findReader(QueryElement);
  Reader& ensureReader(QueryElement);
  QueryElement findContainer(QueryElement, uint32_t name, uint8_t axes) const;
  bool testContainer(QueryElement, const Condition&) const;
  bool seesProperty(QueryElement source, QueryElement scope, uint32_t name, bool inherits);
  void updateSelection(QueryElement, std::span<const uint32_t> names);
  void updateContainerInputs(QueryElement, QueryInputs);
  void updateWatch(const QueryContainerRead&);
  void removeReads(QueryElement, const QueryReads&);
  void leaveValueWatch(QueryElement, Reader&);
  void joinValueWatch(QueryElement, Reader&, const QueryValueReads&);
  uint32_t containerName(const QueryContainerRead&) const;
  bool asksSize(const QueryContainerRead&) const;
  void mark(std::span<const QueryElement> readers);
  void mark(const Elements& readers);
  void mark(const ValueWatches& watches);

  QueryTree tree_;
  QueryEnvironment environment_;
  uint32_t nextQuery_ = 1;
  std::unordered_map<uint32_t, Condition> conditions_;
  std::array<std::unordered_set<uint32_t>, QueryInput::globalSlots> mediaInputs_;
  std::array<Elements, QueryInput::globalSlots> valueInputs_;
  std::vector<Reader> reads_;
  std::unordered_map<const QueryValueReads*, ValueWatch> valueWatches_;
  ValueWatch* lastValueWatch_ = nullptr;
  std::array<ValueWatches, QueryInput::globalSlots> valueInputWatches_;
  std::unordered_map<uint32_t, ValueWatches> customReaders_;
  std::unordered_map<uint32_t, ValueWatches> registeredDeclarations_;
  std::unordered_map<uint32_t, Elements> selectionReaders_;
  std::unordered_map<QueryElement, Container> containers_;
  std::unordered_map<QueryElement, ContainerKeys> containerWatches_;
  std::unordered_map<QueryContainerRead, ContainerWatch, ContainerKeyHash> watches_;
  bool unmeasured_ = false;
  std::unordered_map<uint32_t, ContainerKeys> styleWatches_;
  ContainerKeys rootFontWatches_;
  struct PropertyReach {
    QueryElement element = 0;
    uint64_t revision = 0;
    bool visible = false;
  };
  uint64_t propertyRevision_ = 0;
  std::vector<PropertyReach> propertyReach_;
  std::vector<QueryElement> propertyPath_;
  std::vector<QueryElement> pending_;
  std::unordered_set<uint32_t> flippedMedia_;
};

}
