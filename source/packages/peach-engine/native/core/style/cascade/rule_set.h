#pragma once

#include "property_registrations.h"
#include "query_wire.h"

#include <array>
#include <cstdint>
#include <deque>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <vector>

namespace peach::css {

using Atom = uint32_t;
using Slot = uint32_t;
constexpr Slot noSlot = UINT32_MAX;
constexpr uint16_t customProperty = UINT16_MAX;

class AtomTable {
public:
  AtomTable() = default;
  AtomTable(const AtomTable&) = delete;
  AtomTable& operator=(const AtomTable&) = delete;
  // the number a name keeps for good, as each name in a sheet of the document does
  Atom intern(std::string_view text);
  void keep(Atom atom) { holds_[atom] = kForGood; }
  // the number a name keeps until each hold is released, after which another name may take it
  Atom hold(std::string_view text);
  void release(Atom atom);
  Atom lower(Atom atom);
  Atom folded(Atom atom) const { return lowercase_[atom]; }
  std::string_view text(Atom atom) const { return strings_[atom]; }

private:
  struct Bucket {
    uint32_t hash = 0;
    Atom atom = 0;
  };
  static constexpr uint32_t kForGood = UINT32_MAX;

  void growTable();
  size_t slotOf(uint32_t hash, std::string_view text) const;
  Atom place(std::string_view text);

  std::deque<std::string> strings_{""};
  std::vector<Bucket> buckets_;
  std::vector<Atom> lowercase_{0};
  std::vector<uint32_t> holds_{kForGood};
  std::vector<Atom> released_;
};

class HeldAtom {
public:
  HeldAtom() = default;
  HeldAtom(AtomTable& atoms, std::string_view text) : atoms_(&atoms), atom_(atoms.hold(text)) {}
  HeldAtom(HeldAtom&& other) noexcept { *this = std::move(other); }
  HeldAtom& operator=(HeldAtom&& other) noexcept {
    std::swap(atoms_, other.atoms_);
    std::swap(atom_, other.atom_);
    return *this;
  }
  ~HeldAtom() { if (atoms_) atoms_->release(atom_); }
  operator Atom() const { return atom_; }

private:
  AtomTable* atoms_ = nullptr;
  Atom atom_ = 0;
};

// the names of one sheet by their numbers in it, the first of which is of none
class HeldAtoms {
public:
  HeldAtoms() = default;
  HeldAtoms(const HeldAtoms&) = delete;
  HeldAtoms& operator=(const HeldAtoms&) = delete;
  ~HeldAtoms() { for (const Atom atom : list_) atoms_->release(atom); }
  void hold(AtomTable& atoms, std::span<const std::string_view> texts);
  // the names stay in the table once the sheet has gone
  void keep();
  std::span<const Atom> list() const { return list_; }

private:
  AtomTable* atoms_ = nullptr;
  std::vector<Atom> list_;
};

enum class TokenKind : uint8_t {
  Ident = 1, Function, Hash, String, Url, Delim, Number, Percentage, Dimension,
  Whitespace, Comma, Colon, Semicolon, OpenSquare, CloseSquare, OpenRound,
  CloseRound, OpenCurly, CloseCurly, AtKeyword, UnicodeRange, Bad,
};

enum DeclarationFlag : uint8_t {
  Important = 1, Substitution = 2, Relative = 4, Appearance = 8, CurrentColor = 16,
};

enum TokenFlag : uint8_t { Integer = 1, InlineNumber = 2 };

struct Token {
  TokenKind kind;
  uint8_t flags;
  Atom atom;
  double number;
  Atom spelling = 0;
};

struct Range {
  uint32_t first = 0;
  uint32_t count = 0;

  template<class T> std::span<const T> in(const std::vector<T>& values) const {
    return std::span(values).subspan(first, count);
  }
};

struct Declaration {
  uint16_t property;
  uint8_t flags;
  Atom name;
  Range tokens;
};

enum class SelectorOp : uint8_t {
  Tag = 1, Class, Id, Attribute, State, Root, Empty, Edges, Nth, Logical,
  Parent, Ancestor, Previous, Preceding, Has, PseudoElement, Scope,
  Child, Descendant, Next, Following, Lang,
};

enum class GeneratedPseudo : uint8_t { None, Before, After, Marker, Placeholder, Selection, FirstLetter, SliderThumb, SliderTrack, Count };

// the boxes inside a range input
constexpr bool isSliderPart(GeneratedPseudo pseudo) {
  return pseudo == GeneratedPseudo::SliderThumb || pseudo == GeneratedPseudo::SliderTrack;
}

// one past the highest pseudo-class bit of State in document.h
constexpr uint32_t kStateEnd = 1u << 19;

struct Feature {
  SelectorOp op{};
  uint32_t atom = 0;

  bool operator==(const Feature&) const = default;
  explicit operator bool() const { return op != SelectorOp{}; }
};

struct FeatureHash {
  size_t operator()(Feature feature) const {
    return (uint64_t(feature.atom) << 5) | uint8_t(feature.op);
  }
};

struct Instruction {
  SelectorOp op;
  uint32_t a, b, c, d;
};

struct Selector {
  Range code;
  Feature key;
  std::array<uint32_t, 3> specificity;
  std::array<Feature, 4> ancestors;
  GeneratedPseudo generated = GeneratedPseudo::None;
};

struct Layer {
  uint32_t parent;
  Atom name;
};

struct Rule {
  uint32_t selector, block, layer, media, container, order;
  bool important, starting;
};

enum class ConditionKind : uint8_t { Media = 1, Container };

struct Condition {
  ConditionKind kind;
  uint32_t parent;
  Range prelude;
  uint32_t dependencies;
  Range program;
};

struct Keyframes {
  Atom name;
  uint32_t layer, media;
  Range frames;
};

struct Frame {
  double offset;
  uint32_t block;
};

struct Registration {
  Atom name, syntax;
  bool inherits, hasInitial;
  Range initial;
  std::vector<RegistrationAlternative> alternatives;
};

struct FontFace {
  Atom family;
  Range source;
};

struct SheetChunk {
  uint64_t identity = 0;
  HeldAtoms names;
  std::vector<Token> tokens;
  std::vector<Declaration> declarations;
  std::vector<Range> blocks;
  std::vector<Instruction> code;
  std::vector<Selector> selectors;
  std::vector<uint32_t> selectorLists;
  std::vector<Layer> layers;
  std::vector<Rule> rules;
  std::vector<Condition> conditions;
  std::vector<uint8_t> programs;
  std::vector<RuleQuery> queries;
  std::vector<Keyframes> keyframes;
  std::vector<Frame> frames;
  std::vector<Registration> registrations;
  std::vector<FontFace> fonts;
  std::shared_ptr<const std::vector<uint8_t>> fontData;
};

// a sheet names its properties, so the style schema it was compiled against (word 2)
// does not change how it reads
std::unique_ptr<SheetChunk> loadRuleSet(std::span<const uint8_t> bytes, AtomTable& atoms);

enum class CascadeOrigin : uint8_t { UserAgent, User, Author };

struct CascadePosition {
  uint32_t layer = UINT32_MAX;
  CascadeOrigin origin = CascadeOrigin::Author;
  bool important = false;
  bool elementAttached = false;
  bool operator==(const CascadePosition&) const = default;
};

inline bool cascadeReverts(const CascadePosition& prior, const CascadePosition& place, bool origin) {
  if (origin) return place.origin >= prior.origin;
  if (prior.elementAttached) return place.elementAttached;
  if (place.origin != prior.origin) return prior.important && place.origin > prior.origin;
  if (place.elementAttached) return prior.important && !place.important;
  return prior.important ? place.layer >= prior.layer : place.layer == prior.layer;
}

struct MatchedBlock {
  const SheetChunk* chunk;
  uint32_t index;
  uint32_t media = 0, container = 0;
  bool starting = false;
  CascadePosition position;

  std::span<const Declaration> declarations() const {
    return chunk->blocks[index].in(chunk->declarations);
  }

  bool operator==(const MatchedBlock&) const = default;
};

}
