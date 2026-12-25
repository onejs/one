#include "../../source/packages/peach-engine/native/core/style/cascade/style_queries.h"
#include "../../source/packages/peach-engine/native/core/style/gradient_style.h"
#include "../../source/packages/peach-engine/native/text/text_record.h"

#include <cstdio>
#include <cstdlib>
#include <initializer_list>
#include <memory>
#include <new>
#include <string>
#include <vector>

// no element of these pages has a background image or a variable font
std::optional<SkBlendMode> peach_style_store::backgroundBlendMode(std::string_view) { return std::nullopt; }
std::optional<peach_style_store::BackgroundPositionComponent>
peach_style_store::parseBackgroundPositionComponent(std::string_view) { return std::nullopt; }
std::vector<peach_font_axis> peach_text::fontVariationAxes(std::string_view) { return {}; }

namespace {

size_t held = 0;

}  // namespace

void* operator new(size_t size) {
  auto* block = static_cast<size_t*>(std::malloc(size + 2 * sizeof(size_t)));
  if (!block) std::abort();
  block[0] = size;
  held += size;
  return block + 2;
}

void operator delete(void* memory) noexcept {
  if (!memory) return;
  auto* block = static_cast<size_t*>(memory) - 2;
  held -= block[0];
  std::free(block);
}

void operator delete(void* memory, size_t) noexcept { operator delete(memory); }

namespace {

using namespace peach::css;

constexpr size_t kLetters = 1000;
constexpr int kChanges = 2000;

std::string text(int turn) {
  auto letters = std::to_string(turn);
  letters.resize(kLetters, 'a');
  return letters;
}

void check(bool passed, const char* what) {
  if (passed) return;
  std::fprintf(stderr, "failed: %s\n", what);
  std::exit(1);
}

struct Page {
  StyleDocument document;
  uint32_t slots = 0;

  Node add(std::string_view tag, bool html = true) {
    const Node node{slots++, 1};
    document.adopt(node, tag, html);
    return node;
  }
  void set(Node node, std::string_view name, std::string_view value) {
    const AttributeChange change[]{{name, value}};
    document.attributes(node, change);
  }
  std::string_view label(Node node) const { return document.buttonLabel(*document.element(node)); }
  // a sheet of one rule, for the elements that have the class
  void style(std::string_view name) {
    const Atom atom = document.atoms().intern(name);
    auto sheet = std::make_unique<SheetChunk>();
    sheet->blocks.push_back({});
    sheet->code.push_back({SelectorOp::Class, atom, 0, 0, 0});
    sheet->selectors.push_back({{0, 1}, {SelectorOp::Class, atom}, {0, 1, 0}, {}});
    sheet->rules.push_back({});
    const auto id = ++sheets;
    document.addSheet(id, int32_t(id), std::move(sheet));
  }
  size_t rules(Node node) const {
    std::vector<MatchedBlock> matched;
    document.match(node, matched);
    return matched.size();
  }
  uint32_t sheets = 0;
};

// what the page holds more after many changes than after the first
template <typename Change>
size_t growth(Change change) {
  change(0);
  const size_t before = held;
  for (int turn = 1; turn < kChanges; ++turn) change(turn);
  return held > before ? held - before : 0;
}

size_t growth(Page& page, Node node, std::string_view name) {
  return growth([&](int turn) { page.set(node, name, text(turn)); });
}

void typedTextGoes() {
  Page page;
  const auto field = page.add("input");
  page.set(field, "type", "button");
  check(growth(page, field, "value") < 4 * kLetters, "a field holds its text, not each text it had");
  check(page.label(field) == text(kChanges - 1), "the text it holds is the last");
}

void drawnValuesGo() {
  Page page;
  const auto path = page.add("path", false);
  check(growth(page, path, "d") < 4 * kLetters, "a path holds its shape, not each shape it had");
  check(growth(page, path, "fill") < 4 * kLetters, "nor each color it was painted with");
}

void sameValueIsShared() {
  Page page;
  const auto value = text(0);
  const size_t before = held;
  std::vector<Node> fields;
  for (int each = 0; each < kChanges; ++each) page.set(fields.emplace_back(page.add("input")), "title", value);
  check(held - before < kChanges * kLetters / 2, "elements with one value share it");
  const size_t full = held;
  for (const auto field : fields) page.document.retire(field);
  page.set(page.add("input"), "title", text(1));
  check(held < full, "a value goes with the last element that has it");
}

// a style is kept for the next element like it, beside what it was made from
void keptStylesHoldTheirOwnTexts() {
  Page page;
  StyleQueries queries(page.document);
  ValueResolver resolver;
  StyleInputs inputs;
  const auto root = page.add("div");
  StyleRestyleContext context{.root = root, .data = &page, .inputs = &inputs};
  context.hints = [](void* data, const Element& element, StyleHints& hints) {
    hints.buttonLabel = static_cast<Page*>(data)->document.buttonLabel(element);
  };
  const auto show = [&](int turn) {
    const auto button = page.add("input");
    page.set(button, "type", "button");
    page.set(button, "value", text(turn));
    const Node children[]{button};
    page.document.children(root, children, false);
    queries.restyle(resolver, context);
    check(page.document.element(button)->computed != nullptr, "a button has a style");
    page.document.children(root, {}, false);
    queries.retire(button);
    page.document.retire(button);
  };
  for (int turn = 0; turn < 3; ++turn) show(turn);
  for (int turn = 0; turn < 3; ++turn) show(turn);
}

void namesGo() {
  Page page;
  const auto row = page.add("div");
  const auto named = [&](auto name) { return growth([&, name](int turn) { name(text(turn)); }); };
  check(named([&](const std::string& id) { page.document.identity(row, id, {}); }) < 4 * kLetters,
        "a row holds its id, not each id it had");
  check(named([&](const std::string& name) { page.document.identity(row, {}, name); }) < 4 * kLetters,
        "a row holds its class, not each class it had");
  check(named([&](const std::string& name) { page.document.identity(row, {}, "row " + name + " " + name); }) < 8 * kLetters,
        "nor each name it had beside another");
}

void namesStayApart() {
  Page page;
  const auto id = [](int each) { return "row-" + std::to_string(each); };
  std::vector<Node> rows;
  for (int each = 0; each < kChanges; ++each)
    page.document.identity(rows.emplace_back(page.add("div")), id(each), "row");
  for (int each = 0; each < kChanges; each += 3) page.document.retire(rows[each]);
  for (int each = 0; each < kChanges; ++each)
    if (each % 3) check(page.document.element(rows[each])->id == page.document.atoms().intern(id(each)),
                        "a row keeps its id while others go");

  const auto one = page.add("div"), other = page.add("div");
  page.document.identity(one, {}, "one both");
  page.document.identity(other, {}, "other both");
  page.style("one");
  check(page.rules(one) == 1 && page.rules(other) == 0, "a rule finds the class an element had before it came");
  page.document.identity(other, {}, "both");
  page.style("new");
  check(page.rules(other) == 0, "a rule finds no element by the number of a name that went");
  page.document.identity(one, {}, {});
  page.document.identity(other, {}, "new one");
  check(page.rules(one) == 0 && page.rules(other) == 2, "a rule finds its class again after its last element lost it");
}

// a sheet that tests an element's tag, as One's compiler writes it: magic, version, stamp and count of sections, each
// section's kind, offset and length, then the tag's text and the test
std::unique_ptr<SheetChunk> tagSheet(AtomTable& atoms, const std::string& tag) {
  std::vector<uint8_t> bytes;
  const auto words = [&](std::initializer_list<size_t> values) {
    for (const auto value : values)
      for (int byte = 0; byte < 4; ++byte) bytes.push_back(uint8_t(value >> (8 * byte)));
  };
  const size_t text = 4 + (tag.size() + 3) / 4 * 4, test = 20;
  words({0x53534350, 1, 0, 2, 1, 40, text, 5, 40 + text, test, tag.size()});
  bytes.insert(bytes.end(), tag.begin(), tag.end());
  while (bytes.size() % 4) bytes.push_back(0);
  words({size_t(SelectorOp::Tag), 1, 0, 0, 0});
  auto sheet = loadRuleSet(bytes, atoms);
  check(sheet && sheet->code.size() == 1 && atoms.text(sheet->code[0].a) == tag, "a sheet tests the tag it names");
  return sheet;
}

void aQuerysNamesGo() {
  Page page;
  auto& atoms = page.document.atoms();
  check(growth([&](int turn) { tagSheet(atoms, text(turn)); }) < 4 * kLetters,
        "the names of a sheet read once go with it");
  check(growth([&](int turn) { tagSheet(atoms, "Row-" + text(turn)); }) < 8 * kLetters,
        "and so does the lower case of each");

  const auto row = page.add("div");
  page.document.identity(row, "kept", {});
  const Atom kept = page.document.element(row)->id;
  page.document.addSheet(1, 0, tagSheet(atoms, "kept"));
  page.document.identity(row, {}, {});
  page.document.removeSheet(1);
  check(atoms.text(kept) == "kept", "a name stays when a sheet of the document goes");
}

}  // namespace

int main() {
  typedTextGoes();
  drawnValuesGo();
  sameValueIsShared();
  keptStylesHoldTheirOwnTexts();
  namesGo();
  namesStayApart();
  aQuerysNamesGo();
  std::puts("attribute values: 7 checks passed");
}
