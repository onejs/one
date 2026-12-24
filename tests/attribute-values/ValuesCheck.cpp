#include "../../source/packages/peach-engine/native/core/style/cascade/style_queries.h"
#include "../../source/packages/peach-engine/native/core/style/gradient_style.h"
#include "../../source/packages/peach-engine/native/text/text_record.h"

#include <cstdio>
#include <cstdlib>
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
};

// what the page holds more after many changes than after the first
size_t growth(Page& page, Node node, std::string_view name) {
  page.set(node, name, text(0));
  const size_t before = held;
  for (int turn = 1; turn < kChanges; ++turn) page.set(node, name, text(turn));
  return held > before ? held - before : 0;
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

}  // namespace

int main() {
  typedTextGoes();
  drawnValuesGo();
  sameValueIsShared();
  keptStylesHoldTheirOwnTexts();
  std::puts("attribute values: 4 checks passed");
}
