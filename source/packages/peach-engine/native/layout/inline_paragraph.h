#pragma once

#include "inline_layout.h"
#include "include/private/SkTArray.h"
#include "modules/skparagraph/include/Paragraph.h"
#include "modules/skparagraph/include/ParagraphBuilder.h"

#include <functional>
#include <optional>

namespace peach_inline {

using RangeBoxes = skia_private::STArray<2, skia::textlayout::TextBox>;

class InlineConstraints : public skia::textlayout::LineConstraints {
 public:
  virtual size_t nextFloat() const { return SIZE_MAX; }
};

struct TruncatedLine {
  double markerWidth = 0;
  std::vector<Glyphs> marker;
  std::vector<uint32_t> retained;
};

class InlineParagraph {
 public:
  virtual ~InlineParagraph() = default;
  virtual void layout(SkScalar width, InlineConstraints* constraints = nullptr) = 0;
  virtual size_t lineNumber() = 0;
  virtual SkScalar getLongestLine() = 0;
  virtual SkScalar getMinIntrinsicWidth() = 0;
  virtual SkScalar getMaxIntrinsicWidth() = 0;
  virtual void getLineMetrics(std::vector<skia::textlayout::LineMetrics>&) = 0;
  virtual RangeBoxes getRectsForRange(unsigned start, unsigned end) = 0;
  virtual std::vector<skia::textlayout::TextBox> getRectsForPlaceholders() = 0;
  virtual void visit(const skia::textlayout::Paragraph::Visitor&) = 0;
  virtual std::optional<TruncatedLine> truncate(size_t, size_t, double, bool) { return {}; }
  virtual std::unique_ptr<InlineParagraph> copyForLayout() { return {}; }
  virtual void detachLayoutForWorker(bool = false) {}
};

class InlineParagraphBuilder {
 public:
  virtual ~InlineParagraphBuilder() = default;
  virtual void addText(const skia::textlayout::TextStyle&, std::string) = 0;
  virtual void addPlaceholder(const skia::textlayout::PlaceholderStyle&) = 0;
  virtual std::unique_ptr<InlineParagraph> build() = 0;
};

using ParagraphFactory = std::unique_ptr<InlineParagraphBuilder>(
    const skia::textlayout::ParagraphStyle&, sk_sp<skia::textlayout::FontCollection>, sk_sp<SkUnicode>);

std::unique_ptr<Engine> make(Source& source, ParagraphFactory* factory);

#if defined(SK_BUILD_FOR_MAC) || defined(SK_BUILD_FOR_IOS)
ParagraphFactory makeCoreTextParagraph;

class CoreTextResolvedFonts {
 public:
  CoreTextResolvedFonts();
  ~CoreTextResolvedFonts();
  void resolve(const skia::textlayout::TextStyle&, skia::textlayout::FontCollection&);
  std::unique_ptr<InlineParagraphBuilder> builder(
      const skia::textlayout::ParagraphStyle&, sk_sp<SkUnicode>) const;
 private:
  struct Entry;
  std::vector<Entry> entries_;
};
struct CoreTextPreparation {
  InlineParagraph* paragraph;
  bool unwrapped;
  std::optional<SkScalar> width;
  size_t workerGroup = SIZE_MAX;
};
class CoreTextShapeCache {
 public:
  CoreTextShapeCache();
  ~CoreTextShapeCache();
  void prepare(size_t capacity, uint64_t fontGeneration,
               const std::function<bool(CoreTextPreparation&)>& next, bool independent = false,
               const std::function<void()>& ownerWork = {});
  void reuse(InlineParagraph& paragraph, uint64_t fontGeneration);
  void clear();

 private:
  struct Entries;
  std::unique_ptr<Entries> entries_;
};
#endif

}  // namespace peach_inline
