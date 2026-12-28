#include "rule_set.h"

#include "computed_style.h"

#include <algorithm>
#include <bit>
#include <cmath>

namespace peach::css {
namespace {

constexpr uint32_t magic = 0x53534350;
constexpr uint32_t version = 1;
enum Section : uint32_t {
  Atoms = 1, Tokens, Declarations, Blocks, Instructions, Selectors, SelectorLists,
  Layers, Rules, Conditions, Programs, KeyframeRules, Frames, Properties, Supports, SupportsGuards,
  FontFaces, FontData,
};

uint32_t word(std::span<const uint8_t> bytes, size_t at) {
  return uint32_t(bytes[at]) | (uint32_t(bytes[at + 1]) << 8) |
    (uint32_t(bytes[at + 2]) << 16) | (uint32_t(bytes[at + 3]) << 24);
}

double number(std::span<const uint8_t> bytes, size_t at) {
  return std::bit_cast<double>(uint64_t(word(bytes, at)) | (uint64_t(word(bytes, at + 4)) << 32));
}

bool within(Range range, size_t size) {
  return range.first <= size && range.count <= size - range.first;
}

bool atomFeature(SelectorOp op) {
  return op == SelectorOp::Tag || op == SelectorOp::Class ||
    op == SelectorOp::Id || op == SelectorOp::Attribute;
}

bool keyValid(Feature feature, size_t atoms, bool state) {
  if (!feature) return feature.atom == 0;
  if (atomFeature(feature.op)) return feature.atom > 0 && feature.atom < atoms;
  return state && feature.op == SelectorOp::State &&
    std::has_single_bit(feature.atom) && feature.atom < kStateEnd;
}

}

static uint32_t hashAtomText(std::string_view text) {
  uint32_t hash = 2166136261u;
  for (const unsigned char byte : text) {
    hash ^= byte;
    hash *= 16777619u;
  }
  return hash;
}

void AtomTable::growTable() {
  const size_t nextSize = buckets_.empty() ? 256 : buckets_.size() * 2;
  std::vector<Bucket> next(nextSize);
  const size_t mask = nextSize - 1;
  for (const auto& bucket : buckets_) {
    if (!bucket.atom) continue;
    size_t slot = bucket.hash & mask;
    while (next[slot].atom) slot = (slot + 1) & mask;
    next[slot] = bucket;
  }
  buckets_ = std::move(next);
}

// the bucket the text is in, or the empty one it goes into
size_t AtomTable::slotOf(uint32_t hash, std::string_view text) const {
  const size_t mask = buckets_.size() - 1;
  size_t slot = hash & mask;
  while (const Atom existing = buckets_[slot].atom) {
    if (buckets_[slot].hash == hash && strings_[existing] == text) break;
    slot = (slot + 1) & mask;
  }
  return slot;
}

Atom AtomTable::place(std::string_view text) {
  if (buckets_.empty() || (strings_.size() - 1 - released_.size()) * 2 >= buckets_.size()) growTable();
  const uint32_t hash = hashAtomText(text);
  auto& bucket = buckets_[slotOf(hash, text)];
  if (bucket.atom) return bucket.atom;
  if (released_.empty()) {
    bucket = {hash, static_cast<Atom>(strings_.size())};
    strings_.emplace_back(text);
    lowercase_.push_back(0);
    holds_.push_back(0);
  } else {
    bucket = {hash, released_.back()};
    released_.pop_back();
    strings_[bucket.atom] = text;
  }
  return bucket.atom;
}

Atom AtomTable::intern(std::string_view text) {
  const Atom atom = place(text);
  keep(atom);
  return atom;
}

Atom AtomTable::hold(std::string_view text) {
  const Atom atom = place(text);
  if (holds_[atom] != kForGood) ++holds_[atom];
  return atom;
}

void AtomTable::release(Atom atom) {
  if (holds_[atom] == kForGood || --holds_[atom]) return;
  const size_t mask = buckets_.size() - 1;
  size_t gap = slotOf(hashAtomText(strings_[atom]), strings_[atom]);
  // a search ends at an empty bucket, so each entry the gap would cut off from its own bucket moves into it
  for (size_t slot = (gap + 1) & mask; buckets_[slot].atom; slot = (slot + 1) & mask) {
    if (((slot - buckets_[slot].hash) & mask) < ((slot - gap) & mask)) continue;
    buckets_[gap] = buckets_[slot];
    gap = slot;
  }
  buckets_[gap] = {};
  std::string().swap(strings_[atom]);
  const Atom lowered = std::exchange(lowercase_[atom], 0);
  released_.push_back(atom);
  if (lowered != atom) release(lowered);
}

Atom AtomTable::lower(Atom atom) {
  if (!atom || lowercase_[atom]) return lowercase_[atom];
  const auto original = text(atom);
  const auto capital = [](char value) { return value >= 'A' && value <= 'Z'; };
  if (std::ranges::none_of(original, capital)) {
    lowercase_[atom] = atom;
    return atom;
  }
  std::string folded(original);
  for (auto& value : folded)
    if (capital(value)) value += 'a' - 'A';
  const Atom result = hold(folded);
  lowercase_[atom] = result;
  return result;
}

void HeldAtoms::hold(AtomTable& atoms, std::span<const std::string_view> texts) {
  atoms_ = &atoms;
  list_.reserve(texts.size());
  for (const auto text : texts) list_.push_back(list_.empty() ? 0 : atoms.hold(text));
}

void HeldAtoms::keep() {
  for (const Atom atom : list_) atoms_->keep(atom);
  std::vector<Atom>().swap(list_);
}

std::unique_ptr<SheetChunk> loadRuleSet(std::span<const uint8_t> bytes, AtomTable& atoms) {
  if (bytes.size() < 16 || word(bytes, 0) != magic || word(bytes, 4) != version) return {};
  const uint32_t sectionCount = word(bytes, 12);
  size_t next = 16 + sectionCount * size_t(12);
  if (sectionCount > FontData || next > bytes.size()) return {};
  std::array<std::span<const uint8_t>, FontData + 1> sections;
  for (uint32_t i = 0; i < sectionCount; ++i) {
    const size_t at = 16 + i * size_t(12);
    const uint32_t kind = word(bytes, at), offset = word(bytes, at + 4), length = word(bytes, at + 8);
    if (!kind || kind > FontData || !sections[kind].empty() || offset != next ||
        !length || length % 4 || length > bytes.size() - next) return {};
    sections[kind] = bytes.subspan(offset, length);
    next += length;
  }
  if (next != bytes.size()) return {};

  constexpr std::array<uint8_t, FontData + 1> widths{
    1, 1, 20, 16, 8, 20, 64, 4, 8, 28, 28, 1, 20, 12, 20, 4, 12, 12, 1,
  };
  for (size_t kind = 1; kind < sections.size(); ++kind)
    if (sections[kind].size() % widths[kind]) return {};

  auto result = std::make_unique<SheetChunk>();
  auto& sheet = *result;
  std::vector<std::string_view> strings{""};
  const auto atomBytes = sections[Atoms];
  for (size_t at = 0; at < atomBytes.size();) {
    const uint32_t length = word(atomBytes, at);
    at += 4;
    const size_t padded = (size_t(length) + 3) & ~size_t(3);
    if (padded > atomBytes.size() - at) return {};
    strings.emplace_back(reinterpret_cast<const char*>(atomBytes.data() + at), length);
    at += padded;
  }
  const auto atomValid = [&](Atom atom) { return atom > 0 && atom < strings.size(); };
  const auto read = [&](Section kind, auto&& consume) {
    const auto data = sections[kind];
    for (size_t at = 0; at < data.size(); at += widths[kind])
      if (!consume(data.subspan(at, widths[kind]))) return false;
    return true;
  };
  const auto sectionCountOf = [&](Section kind) { return sections[kind].size() / widths[kind]; };

  sheet.tokens.reserve(sectionCountOf(Tokens));
  if (!read(Tokens, [&](auto bytes) {
    const uint32_t kind = word(bytes, 0), atom = word(bytes, 4);
    if (!(kind & 0xff) || (kind & 0xff) > uint8_t(TokenKind::Bad) ||
        kind >> 9 || atom >= strings.size() || word(bytes, 16) >= strings.size()) return false;
    sheet.tokens.push_back({TokenKind(kind & 0xff), uint8_t(kind >> 8), atom, number(bytes, 8), word(bytes, 16)});
    return true;
  })) return {};
  sheet.declarations.reserve(sectionCountOf(Declarations));
  if (!read(Declarations, [&](auto bytes) {
    const uint32_t flags = word(bytes, 0);
    const Atom name = word(bytes, 4);
    const Range range{word(bytes, 8), word(bytes, 12)};
    if (flags >> 21 || !atomValid(name) || !within(range, sheet.tokens.size())) return false;
    sheet.declarations.push_back({uint16_t(flags), uint8_t(flags >> 16), name, range});
    return true;
  })) return {};
  sheet.blocks.reserve(sectionCountOf(Blocks));
  if (!read(Blocks, [&](auto bytes) {
    const Range block{word(bytes, 0), word(bytes, 4)};
    if (!within(block, sheet.declarations.size())) return false;
    sheet.blocks.push_back(block);
    return true;
  })) return {};
  sheet.code.reserve(sectionCountOf(Instructions));
  if (!read(Instructions, [&](auto bytes) {
    const uint32_t opcode = word(bytes, 0);
    if (!opcode || opcode > uint8_t(SelectorOp::Lang)) return false;
    const Instruction instruction{SelectorOp(opcode), word(bytes, 4), word(bytes, 8),
                                  word(bytes, 12), word(bytes, 16)};
    if (atomFeature(instruction.op) && !atomValid(instruction.a)) return false;
    if (instruction.op == SelectorOp::Attribute &&
        (!atomValid(instruction.b) || instruction.c > 6 || instruction.d > 2)) return false;
    if (instruction.op == SelectorOp::State &&
        (!instruction.a || instruction.a >= kStateEnd)) return false;
    if (instruction.op == SelectorOp::Lang && !atomValid(instruction.a)) return false;
    if (instruction.op == SelectorOp::Edges &&
        (!instruction.a || instruction.a > 3)) return false;
    sheet.code.push_back(instruction);
    return true;
  })) return {};
  const size_t selectorCount = sectionCountOf(Selectors);
  sheet.selectorLists.reserve(sectionCountOf(SelectorLists));
  if (!read(SelectorLists, [&](auto bytes) {
    const uint32_t id = word(bytes, 0);
    if (id >= selectorCount) return false;
    sheet.selectorLists.push_back(id);
    return true;
  })) return {};
  std::vector<uint32_t> depths;
  depths.reserve(selectorCount);
  sheet.selectors.reserve(selectorCount);
  if (!read(Selectors, [&](auto bytes) {
    if (word(bytes, 8) > uint8_t(SelectorOp::Scope)) return false;
    Selector selector{{word(bytes, 0), word(bytes, 4)},
      {SelectorOp(word(bytes, 8)), word(bytes, 12)},
      {word(bytes, 16), word(bytes, 20), word(bytes, 24)}, {}};
    if (!within(selector.code, sheet.code.size()) || selector.code.count > 4096 ||
        !keyValid(selector.key, strings.size(), true)) return false;
    const auto code = selector.code.in(sheet.code);
    if (!code.empty() && code.front().op == SelectorOp::PseudoElement) {
      const auto part = code.front().b;
      const auto target = part ? part : code.front().a;
      if (target < uint8_t(GeneratedPseudo::Before) || target >= uint8_t(GeneratedPseudo::Count))
        return false;
      selector.generated = GeneratedPseudo(target);
      if (part) {
        // the tag after it is there for a core without the parts, which reads a ::before that matches nothing
        if (code.size() < 2) return false;
        sheet.code[selector.code.first + 1] = code.front();
        ++selector.code.first;
        --selector.code.count;
      }
    }
    uint32_t depth = 1;
    for (const auto& instruction : selector.code.in(sheet.code)) {
      Range list;
      if (instruction.op == SelectorOp::Logical || instruction.op == SelectorOp::Has) {
        if (!instruction.b || instruction.c > (instruction.op == SelectorOp::Logical ? 1 : 0))
          return false;
        list = {instruction.a, instruction.b};
      } else if (instruction.op == SelectorOp::Nth) {
        list = {instruction.c, instruction.d >> 2};
      } else {
        continue;
      }
      if (!within(list, sheet.selectorLists.size())) return false;
      for (const uint32_t id : list.in(sheet.selectorLists)) {
        if (id >= depths.size()) return false;
        depth = std::max(depth, depths[id] + 1);
      }
    }
    if (depth > 128) return false;
    for (size_t i = 0; i < selector.ancestors.size(); ++i) {
      const auto op = word(bytes, 32 + i * 8);
      if (op > uint8_t(SelectorOp::Scope)) return false;
      auto& feature = selector.ancestors[i];
      feature = {SelectorOp(op), word(bytes, 36 + i * 8)};
      if (!keyValid(feature, strings.size(), false)) return false;
    }
    depths.push_back(depth);
    sheet.selectors.push_back(selector);
    return true;
  })) return {};
  sheet.layers.reserve(sectionCountOf(Layers));
  if (!read(Layers, [&](auto bytes) {
    const Layer layer{word(bytes, 0), word(bytes, 4)};
    if (layer.parent > sheet.layers.size() || layer.name >= strings.size()) return false;
    sheet.layers.push_back(layer);
    return true;
  })) return {};

  sheet.programs.assign(sections[Programs].begin(), sections[Programs].end());
  sheet.conditions.reserve(sectionCountOf(Conditions));
  if (!read(Conditions, [&](auto bytes) {
    const uint32_t kind = word(bytes, 0), parent = word(bytes, 4);
    const Range prelude{word(bytes, 8), word(bytes, 12)}, program{word(bytes, 20), word(bytes, 24)};
    if (kind < 1 || kind > 2 || parent > sheet.conditions.size() ||
        (parent && sheet.conditions[parent - 1].kind != ConditionKind(kind)) ||
        !within(prelude, sheet.tokens.size()) || !within(program, sheet.programs.size())) return false;
    sheet.conditions.push_back({ConditionKind(kind), parent, prelude, word(bytes, 16), program});
    return true;
  })) return {};
  const auto conditionValid = [&](uint32_t id, ConditionKind kind) {
    return !id || (id <= sheet.conditions.size() && sheet.conditions[id - 1].kind == kind);
  };
  sheet.rules.reserve(sectionCountOf(Rules));
  if (!read(Rules, [&](auto bytes) {
    const auto flags = word(bytes, 24);
    const Rule rule{word(bytes, 0), word(bytes, 4), word(bytes, 8), word(bytes, 12),
      word(bytes, 16), word(bytes, 20), bool(flags & 1), bool(flags & 2)};
    if (rule.selector >= selectorCount || rule.block >= sheet.blocks.size() ||
        rule.layer > sheet.layers.size() || !conditionValid(rule.media, ConditionKind::Media) ||
        !conditionValid(rule.container, ConditionKind::Container) || flags > 3) return false;
    sheet.rules.push_back(rule);
    return true;
  })) return {};
  sheet.frames.reserve(sectionCountOf(Frames));
  if (!read(Frames, [&](auto bytes) {
    const Frame frame{number(bytes, 0), word(bytes, 8)};
    if (!(frame.offset >= 0 && frame.offset <= 1) || frame.block >= sheet.blocks.size()) return false;
    sheet.frames.push_back(frame);
    return true;
  })) return {};
  sheet.keyframes.reserve(sectionCountOf(KeyframeRules));
  if (!read(KeyframeRules, [&](auto bytes) {
    const Keyframes keyframes{word(bytes, 0), word(bytes, 4), word(bytes, 8),
      {word(bytes, 12), word(bytes, 16)}};
    if (!atomValid(keyframes.name) || keyframes.layer > sheet.layers.size() ||
        !conditionValid(keyframes.media, ConditionKind::Media) ||
        !within(keyframes.frames, sheet.frames.size())) return false;
    sheet.keyframes.push_back(keyframes);
    return true;
  })) return {};
  sheet.registrations.reserve(sectionCountOf(Properties));
  if (!read(Properties, [&](auto bytes) {
    const auto flags = word(bytes, 8);
    const Registration property{word(bytes, 0), word(bytes, 4), (flags & 1) != 0, (flags & 2) != 0,
      {word(bytes, 12), word(bytes, 16)}, {}};
    if (!atomValid(property.name) || !atomValid(property.syntax) || flags > 3 ||
        (!property.hasInitial && property.initial.count) || !within(property.initial, sheet.tokens.size())) return false;
    sheet.registrations.push_back(property);
    return true;
  })) return {};

  sheet.fonts.reserve(sectionCountOf(FontFaces));
  if (!read(FontFaces, [&](auto bytes) {
    const Atom family = word(bytes, 0);
    const Range source{word(bytes, 4), word(bytes, 8)};
    if (!atomValid(family) || !source.count || !within(source, sections[FontData].size())) return false;
    sheet.fonts.push_back({family, source});
    return true;
  })) return {};
  if (!sheet.fonts.empty())
    sheet.fontData = std::make_shared<const std::vector<uint8_t>>(sections[FontData].begin(), sections[FontData].end());

  sheet.names.hold(atoms, strings);
  const auto names = sheet.names.list();
  sheet.queries.reserve(sheet.conditions.size());
  for (auto& condition : sheet.conditions) {
    auto decoded = decodeCSSQueries(condition.program.in(sheet.programs), names);
    const auto domain = condition.kind == ConditionKind::Media ? QueryDomain::Media : QueryDomain::Container;
    if (!decoded || decoded->size() != 1 || decoded->front().parent ||
        decoded->front().program.domain != domain) return {};
    auto& query = decoded->front();
    query.parent = condition.parent;
    condition.dependencies = query.program.inputs;
    sheet.queries.push_back(std::move(query));
  }
  const auto remap = [&](Atom& atom) { atom = names[atom]; };
  for (auto& font : sheet.fonts) remap(font.family);
  const auto remapFeature = [&](Feature& feature) {
    if (!atomFeature(feature.op)) return;
    remap(feature.atom);
    if (feature.op == SelectorOp::Tag || feature.op == SelectorOp::Attribute)
      feature.atom = atoms.lower(feature.atom);
  };
  for (auto& token : sheet.tokens) {
    remap(token.atom);
    remap(token.spelling);
  }
  for (auto& declaration : sheet.declarations) remap(declaration.name);
  if (!sections[Supports].empty() || !sections[SupportsGuards].empty()) {
    auto instructions = sections[Supports];
    std::vector<bool> results{true};
    std::unordered_map<uint32_t, bool> declarations;
    std::vector<bool> stack;
    while (!instructions.empty()) {
      const size_t count = word(instructions, 0);
      instructions = instructions.subspan(4);
      if (!count || count > instructions.size() / 8) return {};
      stack.clear();
      for (size_t i = 0; i < count; ++i) {
        const auto op = word(instructions, i * 8);
        const auto operand = word(instructions, i * 8 + 4);
        switch (op) {
          case unsigned(QueryFeature::True):
            if (operand >= results.size()) return {};
            stack.push_back(results[operand]);
            break;
          case unsigned(QueryFeature::Unknown):
          case unsigned(QueryFeature::False):
            if (operand) return {};
            stack.push_back(false);
            break;
          case unsigned(QueryFeature::Style): {
            if (operand >= sheet.blocks.size() || sheet.blocks[operand].count != 1) return {};
            const auto [cached, insert] = declarations.try_emplace(operand, false);
            if (insert) {
              const auto& decl = sheet.declarations[sheet.blocks[operand].first];
              const auto value = valueFromRuleTokens(decl.tokens.in(sheet.tokens), atoms);
              cached->second = value && supportsDeclaration(atoms.text(decl.name), *value);
            }
            stack.push_back(cached->second);
            break;
          }
          case unsigned(QueryFeature::Not):
            if (operand || stack.empty()) return {};
            stack.back() = !stack.back();
            break;
          case unsigned(QueryFeature::And):
          case unsigned(QueryFeature::Or): {
            if (operand || stack.size() < 2) return {};
            const bool right = stack.back();
            stack.pop_back();
            stack.back() = op == unsigned(QueryFeature::And) ? stack.back() && right : stack.back() || right;
            break;
          }
          default: return {};
        }
      }
      if (stack.size() != 1) return {};
      results.push_back(stack.back());
      instructions = instructions.subspan(count * 8);
    }

    std::vector<bool> rules(sheet.rules.size()),
        keyframes(sheet.keyframes.size()), properties(sheet.registrations.size());
    if (!read(SupportsGuards, [&](auto bytes) {
      const auto index = word(bytes, 4), condition = word(bytes, 8);
      std::vector<bool>* disabled;
      switch (word(bytes, 0)) {
        case Rules: disabled = &rules; break;
        case KeyframeRules: disabled = &keyframes; break;
        case Properties: disabled = &properties; break;
        default: return false;
      }
      if (!condition || condition >= results.size() || index >= disabled->size()) return false;
      (*disabled)[index] = (*disabled)[index] || !results[condition];
      return true;
    })) return {};

    const auto filter = [](auto& entries, const auto& disabled) {
      size_t next = 0;
      for (size_t i = 0; i < entries.size(); ++i) {
        if (disabled[i]) continue;
        if (next != i) entries[next] = std::move(entries[i]);
        ++next;
      }
      entries.resize(next);
    };
    filter(sheet.rules, rules);
    filter(sheet.keyframes, keyframes);
    filter(sheet.registrations, properties);
  }
  for (auto& layer : sheet.layers) remap(layer.name);
  for (auto& instruction : sheet.code) {
    if (atomFeature(instruction.op) || instruction.op == SelectorOp::Lang) remap(instruction.a);
    if (instruction.op == SelectorOp::Tag || instruction.op == SelectorOp::Attribute)
      atoms.lower(instruction.a);
    if (instruction.op == SelectorOp::Attribute) remap(instruction.b);
  }
  for (auto& selector : sheet.selectors) {
    remapFeature(selector.key);
    for (auto& ancestor : selector.ancestors) remapFeature(ancestor);
  }
  for (auto& keyframes : sheet.keyframes) remap(keyframes.name);
  for (auto& property : sheet.registrations) {
    remap(property.name);
    remap(property.syntax);
    auto syntax = decodePropertySyntax(atoms.text(property.syntax));
    if (!syntax) return {};
    property.alternatives = std::move(*syntax);
  }
  return result;
}

}
