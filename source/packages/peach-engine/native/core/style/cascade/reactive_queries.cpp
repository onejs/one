#include "reactive_queries.h"

#include <algorithm>
#include <bit>
#include <utility>

namespace peach::css {
namespace {

template <typename F>
void forInput(QueryInputs inputs, F visit) {
  for (auto bits = inputs & QueryInput::global; bits; bits &= bits - 1)
    visit(std::countr_zero(bits));
}

template <typename Map, typename Key, typename Value>
void unindex(Map& map, const Key& key, const Value& value) {
  const auto entry = map.find(key);
  if (entry != map.end() && entry->second.erase(value) && entry->second.empty())
    map.erase(entry);
}

bool matches(const QueryProgram& program, const QueryEnvironment& environment) {
  return evaluateQuery(program, environment) == QueryResult::True;
}

QueryInputs physicalInputs(uint8_t axes) {
  return ((axes & QueryWidth) ? QueryInput::containerWidth : 0) |
    ((axes & QueryHeight) ? QueryInput::containerHeight : 0);
}

}

size_t ReactiveQueries::ContainerKeyHash::operator()(const QueryContainerRead& read) const {
  return std::hash<QueryElement>{}(read.container) ^ (size_t(read.query) * 0x9e3779b9u) ^ read.axis;
}

uint32_t ReactiveQueries::addRules(std::vector<RuleQuery> queries) {
  if (queries.empty()) return 0;
  const auto first = nextQuery_;
  for (auto& query : queries) {
    const auto id = nextQuery_++;
    if (query.parent) query.parent += first - 1;
    auto& record = conditions_[id];
    record.query = std::move(query);
    const auto& program = record.query.program;
    if (program.domain == QueryDomain::Media) {
      forInput(program.inputs, [&](auto bit) { mediaInputs_[bit].insert(id); });
      record.matches = matches(program, environment_);
      record.active = record.matches && matchesMedia(record.query.parent);
      if (record.query.parent) conditions_.at(record.query.parent).children.push_back(id);
    } else {
      for (const auto& op : program.code)
        if (op.feature == QueryFeature::Style) record.styleNames.push_back(op.atom);
      std::sort(record.styleNames.begin(), record.styleNames.end());
      record.styleNames.erase(std::unique(record.styleNames.begin(), record.styleNames.end()),
                              record.styleNames.end());
    }
  }
  return first;
}

void ReactiveQueries::removeRules(uint32_t first, uint32_t count) {
  Elements affected;
  for (auto it = watches_.begin(); it != watches_.end();) {
    const auto& read = it->first;
    if (read.query >= first && read.query - first < count) {
      const auto& condition = conditions_.at(read.query);
      for (const auto name : condition.styleNames) unindex(styleWatches_, name, read);
      rootFontWatches_.erase(read);
      unindex(containerWatches_, read.container, read);
      affected.insert(it->second.readers.begin(), it->second.readers.end());
      it = watches_.erase(it);
    } else {
      ++it;
    }
  }
  for (auto element : affected) {
    auto* reader = findReader(element);
    if (!reader) continue;
    auto& reads = reader->reads;
    for (const auto& read : reads.containers) unindex(selectionReaders_, containerName(read), element);
    std::erase_if(reads.containers, [&](const auto& read) {
      return read.query >= first && read.query - first < count;
    });
    for (const auto& read : reads.containers) selectionReaders_[containerName(read)].insert(element);
  }
  mark(affected);
  for (uint32_t i = 0; i < count; ++i) {
    const auto id = first + i;
    const auto& program = conditions_.at(id).query.program;
    if (program.domain == QueryDomain::Media)
      forInput(program.inputs, [&](auto bit) { mediaInputs_[bit].erase(id); });
    flippedMedia_.erase(id);
    conditions_.erase(id);
  }
}

bool ReactiveQueries::matchesMedia(uint32_t query) const {
  return query == 0 || conditions_.at(query).active;
}

QueryElement ReactiveQueries::findContainer(QueryElement element, uint32_t name, uint8_t axes) const {
  if ((axes || name) && containers_.empty()) return 0;
  for (auto slot = tree_.parent(tree_.data, element); slot; slot = tree_.parent(tree_.data, slot)) {
    if (!axes && !name) return slot;
    const auto found = containers_.find(slot);
    if (found == containers_.end()) continue;
    const auto& container = found->second;
    const auto required = physicalQueryAxes(axes, container.value.vertical);
    const auto available = physicalQueryAxes(container.axes, container.value.vertical);
    if ((required & available) == required &&
        (!name || std::ranges::find(container.names, name) != container.names.end())) return slot;
  }
  return 0;
}

bool ReactiveQueries::testContainer(QueryElement element, const Condition& condition) const {
  if (!element) return false;
  const auto found = containers_.find(element);
  const auto* container = found == containers_.end() ? nullptr : &found->second.value;
  struct Scope { const QueryTree& tree; QueryElement element; } scope{tree_, element};
  const QueryStyle style{
    &scope,
    [](const void* data, uint32_t name) {
      const auto& scope = *static_cast<const Scope*>(data);
      return scope.tree.property(scope.tree.data, scope.element, name);
    },
    [](const void* data, uint32_t name) {
      const auto& scope = *static_cast<const Scope*>(data);
      return scope.tree.atomText(scope.tree.data, name);
    },
    [](const void* data, uint32_t name) {
      const auto& scope = *static_cast<const Scope*>(data);
      return scope.tree.propertySet(scope.tree.data, scope.element, name);
    },
  };
  return evaluateQuery(condition.query.program, environment_, container, style) == QueryResult::True;
}

bool ReactiveQueries::matchesContainer(uint32_t id, QueryElement element, QueryReads& reads) const {
  bool result = true;
  while (id) {
    const auto& condition = conditions_.at(id);
    const auto& query = condition.query;
    const auto container = findContainer(element, query.name, query.program.axes);
    const QueryContainerRead key{container, id, 0};
    reads.containers.push_back(key);
    const auto old = watches_.find(key);
    result &= old != watches_.end() ? old->second.matches : testContainer(container, condition);
    id = query.parent;
  }
  return result;
}

double ReactiveQueries::containerSize(QueryElement element, QueryAxis axis, bool viewportVertical,
                                      QueryReads& reads) const {
  const auto container = findContainer(element, 0, axis);
  reads.containers.push_back({container, 0, axis});
  if (container) {
    const auto& value = containers_.at(container).value;
    if (value.content) return physicalQueryAxes(axis, value.vertical) == QueryWidth
      ? value.content->width : value.content->height;
  }
  const bool width = physicalQueryAxes(axis, viewportVertical) == QueryWidth;
  reads.inputs |= width ? QueryInput::width : QueryInput::height;
  const auto viewport = environment_.viewport.value_or(QuerySize{});
  return width ? viewport.width : viewport.height;
}

void ReactiveQueries::setEnvironment(QueryEnvironment environment) {
  const auto changed = changedQueryInputs(environment_, environment);
  environment_ = environment;
  if (!changed) return;
  std::unordered_set<uint32_t> changedMedia;
  forInput(changed, [&](auto bit) {
    changedMedia.insert(mediaInputs_[bit].begin(), mediaInputs_[bit].end());
    mark(valueInputs_[bit]);
    mark(valueInputWatches_[bit]);
  });
  for (auto id : changedMedia) {
    auto& condition = conditions_.at(id);
    condition.matches = matches(condition.query.program, environment_);
  }
  // parents always have lower IDs; propagate only actual changes to descendants
  std::vector<uint32_t> ordered(changedMedia.begin(), changedMedia.end());
  std::sort(ordered.begin(), ordered.end());
  for (auto id : ordered) {
    std::vector<uint32_t> pending{id};
    while (!pending.empty()) {
      const auto check = pending.back();
      pending.pop_back();
      auto& condition = conditions_.at(check);
      const bool active = condition.matches && matchesMedia(condition.query.parent);
      if (active == condition.active) continue;
      condition.active = active;
      if (!flippedMedia_.erase(check)) flippedMedia_.insert(check);
      pending.insert(pending.end(), condition.children.begin(), condition.children.end());
    }
  }
  if (changed & QueryInput::rootFont)
    for (const auto& key : rootFontWatches_) updateWatch(key);
}

uint32_t ReactiveQueries::containerName(const QueryContainerRead& read) const {
  return read.query ? conditions_.at(read.query).query.name : 0;
}

void ReactiveQueries::updateSelection(QueryElement element, std::span<const uint32_t> names) {
  const auto isAncestor = [this, element](QueryElement slot) {
    for (slot = tree_.parent(tree_.data, slot); slot; slot = tree_.parent(tree_.data, slot))
      if (slot == element) return true;
    return false;
  };
  for (auto name : names) {
    const auto found = selectionReaders_.find(name);
    if (found == selectionReaders_.end()) continue;
    for (auto reader : found->second) {
      if (!isAncestor(reader)) continue;
      const auto* entry = findReader(reader);
      if (!entry) continue;
      for (const auto& read : entry->reads.containers) {
        if (containerName(read) != name) continue;
        const auto axes = read.query ? conditions_.at(read.query).query.program.axes : read.axis;
        if (!axes && !name) continue;
        if (findContainer(reader, name, axes) != read.container) {
          pending_.push_back(reader);
          break;
        }
      }
    }
  }
}

void ReactiveQueries::setContainer(QueryElement element, std::span<const uint32_t> names,
                                   uint8_t axes, double font, bool vertical) {
  if (names.empty() && !axes && !containers_.contains(element)) return;
  auto& container = containers_[element];
  auto value = container.value;
  value.font = font;
  value.vertical = vertical;
  const auto changed = changedQueryInputs(container.value, value);
  const bool eligibility = container.axes != axes || (changed & QueryInput::containerWritingMode);
  const bool namesChanged = !std::ranges::equal(container.names, names);
  std::vector<uint32_t> affected;
  if (eligibility || namesChanged) {
    affected = container.names;
    affected.insert(affected.end(), names.begin(), names.end());
    if (eligibility) affected.push_back(0);
    std::sort(affected.begin(), affected.end());
    affected.erase(std::unique(affected.begin(), affected.end()), affected.end());
  }
  container.value = value;
  container.axes = axes;
  if (namesChanged) container.names.assign(names.begin(), names.end());
  updateContainerInputs(element, changed);
  updateSelection(element, affected);
}

bool ReactiveQueries::readsContainerSize(QueryElement element) const {
  const auto found = containerWatches_.find(element);
  return found != containerWatches_.end() && std::ranges::any_of(found->second, [&](const auto& read) {
    return read.axis || conditions_.at(read.query).query.program.axes;
  });
}

void ReactiveQueries::sizeReaders(std::vector<QueryElement>& out) const {
  out.clear();
  for (const auto& [element, _] : containerWatches_)
    if (readsContainerSize(element)) out.push_back(element);
}

bool ReactiveQueries::setContentBoxes(std::span<const QueryContentBox> boxes) {
  bool any = false;
  for (const auto& [element, size] : boxes) {
    const auto found = containers_.find(element);
    if (found == containers_.end()) continue;
    auto& old = found->second.value;
    auto current = old;
    current.content = size;
    const auto changed = changedQueryInputs(old, current);
    old = current;
    any |= changed != 0;
    updateContainerInputs(element, changed);
  }
  return any;
}

void ReactiveQueries::updateContainerInputs(QueryElement element, QueryInputs changed) {
  if (!changed) return;
  const auto found = containerWatches_.find(element);
  if (found == containerWatches_.end()) return;
  const bool vertical = containers_.at(element).value.vertical;
  for (const auto& read : found->second) {
    if (read.axis) {
      const auto axisInputs = physicalInputs(physicalQueryAxes(read.axis, vertical));
      const auto mode = (read.axis & (QueryInline | QueryBlock)) ? QueryInput::containerWritingMode : 0;
      if (changed & (axisInputs | mode)) mark(watches_.at(read).readers);
    } else if (changed & conditions_.at(read.query).query.program.inputs) {
      updateWatch(read);
    }
  }
}

void ReactiveQueries::updateWatch(const QueryContainerRead& key) {
  auto& watch = watches_.at(key);
  const bool result = testContainer(key.container, conditions_.at(key.query));
  if (result == watch.matches) return;
  watch.matches = result;
  mark(watch.readers);
}

bool ReactiveQueries::seesProperty(QueryElement source, QueryElement scope, uint32_t name,
                                  bool inherits) {
  if (scope == source) return true;
  if (!inherits) return false;
  bool visible = false;
  propertyPath_.clear();
  for (auto element = scope; element; element = tree_.parent(tree_.data, element)) {
    if (element == source) {
      visible = true;
      break;
    }
    const auto slot = queryElementSlot(element);
    if (slot >= propertyReach_.size()) propertyReach_.resize(size_t(slot) + 1);
    const auto& cached = propertyReach_[slot];
    if (cached.revision == propertyRevision_ && cached.element == element) {
      visible = cached.visible;
      break;
    }
    propertyPath_.push_back(element);
    if (tree_.hasLocalProperty(tree_.data, element, name)) break;
  }
  for (auto element : propertyPath_)
    propertyReach_[queryElementSlot(element)] = {element, propertyRevision_, visible};
  return visible;
}

void ReactiveQueries::customPropertiesChanged(QueryElement element, std::span<const uint32_t> names) {
  for (auto name : names) {
    ++propertyRevision_;
    const auto readers = customReaders_.find(name);
    if (readers != customReaders_.end()) {
      for (const auto* watch : readers->second) {
        const auto& dependencies = watch->values->custom;
        for (auto reader : watch->elements) {
          if (std::ranges::any_of(dependencies, [&](const auto& read) {
            if (read.name != name) return false;
            const auto scope = read.parent ? tree_.parent(tree_.data, reader) : reader;
            return seesProperty(element, scope, name, read.inherits);
          })) pending_.push_back(reader);
        }
      }
    }
    const auto watches = styleWatches_.find(name);
    if (watches != styleWatches_.end()) {
      const auto inherits = tree_.propertyInherits(tree_.data, name);
      for (const auto& key : watches->second)
        if (seesProperty(element, key.container, name, inherits)) updateWatch(key);
    }
  }
}

void ReactiveQueries::propertyRegistrationsChanged(std::span<const uint32_t> names) {
  for (auto name : names) {
    const auto readers = customReaders_.find(name);
    if (readers != customReaders_.end()) mark(readers->second);
    const auto declarations = registeredDeclarations_.find(name);
    if (declarations != registeredDeclarations_.end()) mark(declarations->second);
    const auto watches = styleWatches_.find(name);
    if (watches != styleWatches_.end())
      for (const auto& key : watches->second) updateWatch(key);
  }
}

ReactiveQueries::Reader* ReactiveQueries::findReader(QueryElement element) {
  if (!element) return nullptr;
  const auto slot = queryElementSlot(element);
  if (slot >= reads_.size()) return nullptr;
  auto& reader = reads_[slot];
  return reader.element == element ? &reader : nullptr;
}

ReactiveQueries::Reader& ReactiveQueries::ensureReader(QueryElement element) {
  const auto slot = queryElementSlot(element);
  if (slot >= reads_.size()) reads_.resize(size_t(slot) + 1);
  auto& reader = reads_[slot];
  if (reader.element && reader.element != element) {
    leaveValueWatch(reader.element, reader);
    removeReads(reader.element, reader.reads);
    reader = {};
  }
  reader.element = element;
  return reader;
}

void ReactiveQueries::leaveValueWatch(QueryElement element, Reader& reader) {
  const auto& values = reader.reads.values;
  if (!values) return;
  ValueWatch* watch = lastValueWatch_ && lastValueWatch_->values == values.get()
    ? lastValueWatch_ : nullptr;
  auto found = valueWatches_.end();
  if (!watch) {
    found = valueWatches_.find(values.get());
    watch = &found->second;
  }
  if (const auto moved = watch->elements.back(); moved != element) {
    watch->elements[reader.groupIndex] = moved;
    reads_[queryElementSlot(moved)].groupIndex = reader.groupIndex;
  }
  watch->elements.pop_back();
  if (!watch->elements.empty()) return;
  forInput(values->inputs, [&](auto bit) { valueInputWatches_[bit].erase(watch); });
  for (const auto& read : values->custom) unindex(customReaders_, read.name, watch);
  for (auto name : values->declarations) unindex(registeredDeclarations_, name, watch);
  if (lastValueWatch_ == watch) lastValueWatch_ = nullptr;
  if (found != valueWatches_.end()) valueWatches_.erase(found);
  else valueWatches_.erase(values.get());
}

void ReactiveQueries::joinValueWatch(QueryElement element, Reader& reader, const QueryValueReads& values) {
  ValueWatch* watch = lastValueWatch_ && lastValueWatch_->values == &values
    ? lastValueWatch_ : nullptr;
  if (!watch) {
    const auto [it, added] = valueWatches_.try_emplace(&values);
    watch = &it->second;
    if (added) {
      watch->values = &values;
      forInput(values.inputs, [&](auto bit) { valueInputWatches_[bit].insert(watch); });
      for (const auto& read : values.custom) customReaders_[read.name].insert(watch);
      for (auto name : values.declarations) registeredDeclarations_[name].insert(watch);
    }
    lastValueWatch_ = watch;
  }
  reader.groupIndex = watch->elements.size();
  watch->elements.push_back(element);
}

void ReactiveQueries::setReads(QueryElement element, QueryReads reads) {
  if (!reads.inputs && !reads.values && reads.containers.empty()) {
    if (auto* reader = findReader(element)) {
      leaveValueWatch(element, *reader);
      removeReads(element, reader->reads);
      *reader = {};
    }
    return;
  }
  auto& reader = ensureReader(element);
  auto& previous = reader.reads;
  if (previous.values != reads.values) {
    leaveValueWatch(element, reader);
    if (reads.values) joinValueWatch(element, reader, *reads.values);
    previous.values = std::move(reads.values);
  }
  if (previous.inputs == reads.inputs && previous.containers == reads.containers) return;
  removeReads(element, previous);
  if (reads.inputs) forInput(reads.inputs, [&](auto bit) { valueInputs_[bit].insert(element); });
  for (const auto& read : reads.containers) {
    selectionReaders_[containerName(read)].insert(element);
    const auto [it, inserted] = watches_.try_emplace(read);
    auto& watch = it->second;
    watch.readers.insert(element);
    if (!inserted || !read.container) continue;
    containerWatches_[read.container].insert(read);
    if (read.axis) continue;
    const auto& condition = conditions_.at(read.query);
    watch.matches = testContainer(read.container, condition);
    if (condition.query.program.inputs & QueryInput::rootFont) rootFontWatches_.insert(read);
    for (const auto name : condition.styleNames) styleWatches_[name].insert(read);
  }
  previous.inputs = reads.inputs;
  previous.containers = std::move(reads.containers);
}

// a pseudo-element shares its origin's invalidation until the next restyle
bool ReactiveQueries::addReads(QueryElement element, const QueryReads& extra) {
  const bool measure = std::ranges::any_of(extra.containers, [&](const auto& read) {
    return read.container && (read.axis || conditions_.at(read.query).query.program.axes) &&
        !readsContainerSize(read.container);
  });
  const auto* reader = findReader(element);
  auto reads = reader ? reader->reads : QueryReads{};
  const auto join = [](auto& into, const auto& from) {
    for (const auto& read : from)
      if (std::ranges::find(into, read) == into.end()) into.push_back(read);
  };
  reads.inputs |= extra.inputs;
  join(reads.containers, extra.containers);
  if (!reads.values) reads.values = extra.values;
  else if (extra.values && reads.values != extra.values) {
    auto values = *reads.values;
    values.inputs |= extra.values->inputs;
    join(values.custom, extra.values->custom);
    join(values.declarations, extra.values->declarations);
    if (values != *reads.values) reads.values = std::make_shared<const QueryValueReads>(std::move(values));
  }
  if (!reader || reads != reader->reads) setReads(element, std::move(reads));
  return measure;
}

void ReactiveQueries::removeReads(QueryElement element, const QueryReads& reads) {
  if (reads.inputs) forInput(reads.inputs, [&](auto bit) { valueInputs_[bit].erase(element); });
  if (reads.containers.empty()) return;
  for (const auto& read : reads.containers) {
    unindex(selectionReaders_, containerName(read), element);
    const auto found = watches_.find(read);
    if (found == watches_.end() || !found->second.readers.erase(element) || !found->second.readers.empty())
      continue;
    watches_.erase(found);
    if (!read.container) continue;
    unindex(containerWatches_, read.container, read);
    if (read.axis) continue;
    for (const auto name : conditions_.at(read.query).styleNames) unindex(styleWatches_, name, read);
    rootFontWatches_.erase(read);
  }
}

void ReactiveQueries::retire(QueryElement element) {
  if (auto* reader = findReader(element)) {
    leaveValueWatch(element, *reader);
    removeReads(element, reader->reads);
    *reader = {};
  }
  if (!containerWatches_.empty()) {
    const auto watches = containerWatches_.find(element);
    if (watches != containerWatches_.end()) {
      for (const auto& key : watches->second) {
        auto& watch = watches_.at(key);
        mark(watch.readers);
        watch.matches = false;
        if (!key.query) continue;
        for (auto name : conditions_.at(key.query).styleNames) unindex(styleWatches_, name, key);
        rootFontWatches_.erase(key);
      }
      containerWatches_.erase(watches);
    }
  }
  if (!containers_.empty()) containers_.erase(element);
  if (!pending_.empty()) std::erase(pending_, element);
}

void ReactiveQueries::mark(std::span<const QueryElement> readers) {
  pending_.insert(pending_.end(), readers.begin(), readers.end());
}

void ReactiveQueries::mark(const Elements& readers) {
  pending_.insert(pending_.end(), readers.begin(), readers.end());
}

void ReactiveQueries::mark(const ValueWatches& watches) {
  for (const auto* watch : watches) mark(watch->elements);
}

QueryChanges ReactiveQueries::takeChanges() {
  QueryChanges changes{std::exchange(pending_, {}), {flippedMedia_.begin(), flippedMedia_.end()}};
  flippedMedia_.clear();
  return changes;
}

}
