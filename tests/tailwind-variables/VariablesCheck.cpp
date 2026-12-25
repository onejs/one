#include "../../source/packages/peach-engine/native/core/style/cascade/style_queries.h"
#include "../../source/packages/peach-engine/native/core/style/gradient_style.h"
#include "../../source/packages/peach-engine/native/text/text_record.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <iterator>
#include <sstream>
#include <string>
#include <vector>

// no element of these pages has a blended background or a variable font
std::optional<SkBlendMode> peach_style_store::backgroundBlendMode(std::string_view) { return std::nullopt; }
std::optional<peach_style_store::BackgroundPositionComponent>
peach_style_store::parseBackgroundPositionComponent(std::string_view) { return std::nullopt; }
std::vector<peach_font_axis> peach_text::fontVariationAxes(std::string_view) { return {}; }

namespace {

using namespace peach::css;

int failures = 0;

void check(bool passed, const std::string& what) {
  if (passed) return;
  std::fprintf(stderr, "failed: %s\n", what.c_str());
  ++failures;
}

std::string read(const std::string& path) {
  std::ifstream file(path, std::ios::binary);
  return {std::istreambuf_iterator<char>(file), {}};
}

struct Page {
  StyleDocument document;
  StyleQueries queries{document};
  ValueResolver resolver;
  StyleInputs inputs;
  uint32_t slots = 0;
  Node root = add("");
  std::vector<Node> rows;

  explicit Page(const std::string& sheet) {
    check(document.addSheet(1, 0, std::span(reinterpret_cast<const uint8_t*>(sheet.data()), sheet.size())),
          "the sheet loads");
    document.flushSheets();
    check(queries.synchronizeSheets(document.activeChunks()), "its @property rules are read");
  }

  Node add(std::string_view classes) {
    const Node node{slots++, 1};
    document.adopt(node, "div", true);
    document.identity(node, {}, classes);
    return node;
  }
  // a row with two children, which space and divide utilities style
  Node row(std::string_view classes) {
    const auto node = rows.emplace_back(add(classes));
    const Node children[]{add(""), add("")};
    document.children(node, children, false);
    return node;
  }
  void show() {
    document.children(root, rows, false);
    queries.restyle(resolver, {.root = root, .inputs = &inputs});
  }
  const std::shared_ptr<const ComputedStyle>& style(Node node) { return document.element(node)->computed; }
  const std::shared_ptr<const ComputedStyle>& child(Node node) { return style({document.element(node)->first, 1}); }
};

template <typename Value>
bool same(const std::shared_ptr<Value>& a, const std::shared_ptr<Value>& b) { return a == b || (a && b && *a == *b); }

bool sameRecords(const std::shared_ptr<const Records>& a, const std::shared_ptr<const Records>& b) {
  if (!a || !b) return a == b;
  return a->size() == b->size() && std::memcmp(a->data(), b->data(), a->size() * sizeof(Records::value_type)) == 0;
}

bool same(const ComputedStyle& a, const ComputedStyle& b) {
  Records changes;
  appendStyleChanges(&a, b, changes);
  return changes.empty() && a.text() == b.text() && same(a.shadows, b.shadows) && a.borderStrokes == b.borderStrokes &&
      a.outlineStroke == b.outlineStroke && a.touchAction == b.touchAction && a.scrollSnap == b.scrollSnap &&
      std::ranges::equal(a.transforms, b.transforms, sameRecords) &&
      std::ranges::equal(a.filters, b.filters, [](const auto& x, const auto& y) { return same(x, y); }) &&
      bool(a.generatedContent) == bool(b.generatedContent) && bool(a.transitions) == bool(b.transitions);
}

// the variables' first values, as @property gives them, style an element as the fallback for a
// browser without @property does, which sets each of them on every element
void firstValuesStyleTheSame(const std::string& work) {
  Page written(read(work + "/written.sheet")), fallback(read(work + "/fallback.sheet"));
  std::istringstream names(read(work + "/utilities.txt"));
  std::vector<std::string> utilities{std::istream_iterator<std::string>(names), {}};
  check(utilities.size() > 100, "the sheet has its utilities");
  for (const auto& utility : utilities) written.row(utility), fallback.row(utility);
  written.show();
  fallback.show();
  for (size_t at = 0; at < utilities.size(); ++at) {
    const auto a = written.rows[at], b = fallback.rows[at];
    check(same(*written.style(a), *fallback.style(b)), utilities[at] + " looks as with every variable set");
    check(same(*written.child(a), *fallback.child(b)), utilities[at] + " styles its children as with every variable set");
    for (const auto pseudo : {GeneratedPseudo::Before, GeneratedPseudo::After}) {
      const bool generates = written.document.needsGenerated(a, pseudo);
      check(generates == fallback.document.needsGenerated(b, pseudo), utilities[at] + " has the same ::before and ::after");
      if (generates)
        check(same(*written.queries.computePseudo(a, pseudo, {}, written.resolver, written.inputs),
                   *fallback.queries.computePseudo(b, pseudo, {}, fallback.resolver, fallback.inputs)),
              utilities[at] + " styles its ::before and ::after as with every variable set");
    }
  }
}

void elementsSetNoVariable(const std::string& work) {
  Page page(read(work + "/written.sheet"));
  const auto plain = page.row(""), bordered = page.row("border"), broken = page.row("hyphens-none");
  page.show();
  check(page.style(plain)->variableOverrides.empty(), "an element with no utility sets no variable");
  check(page.child(plain) == page.child(bordered), "elements alike below two rows share one style");
  check(!same(*page.style(plain), *page.style(broken)), "hyphens is read beside the name safari has for it");
}

}  // namespace

int main(int, char** arguments) {
  firstValuesStyleTheSame(arguments[1]);
  elementsSetNoVariable(arguments[1]);
  if (failures) return 1;
  std::puts("tailwind variables: every utility looks the same, and no element sets a variable");
}
