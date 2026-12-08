#pragma once

#include "host_markdown.h"
#include "../css/css_host.h"
#include "../resources.h"
#include "../services/service_value.h"
#include "../style/animated_color.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <memory>
#include <string>
#include <unordered_map>

namespace peach::markdown {

class Appearance {
 public:
  enum class ImageLayout { inlineImage, floating, gallery, block };
  struct ImageWatch {
    peach_node node, block;
    ImageLayout layout;
    bool sized;
  };

  explicit Appearance(services::Value style)
      : storage_(std::make_shared<services::Value>(std::move(style))), style_(*storage_),
        html_(field(style_, "html").truthy()) {
    if (!html_) {
      completeImageDeclarations(storage_->field("images"));
      buildBlockVariants(*storage_);
      completeInlineDeclarations(storage_->field("formats"));
    }
    auto& scaling = storage_->field("fontScaling");
    auto declarations = services::Value::object();
    static constexpr const char* scalingNames[]{"-peach-allow-font-scaling", "-peach-dynamic-type-ramp",
                                               "-peach-max-font-size-multiplier"};
    for (size_t index = 0; index < std::size(scalingNames); ++index) {
      const auto& value = scaling[index];
      if (index == 0 && value.kind == PEACH_SERVICE_BOOLEAN)
        declarations.set(scalingNames[index], value.number);
      else if (value.kind == PEACH_SERVICE_TEXT ||
               (value.kind == PEACH_SERVICE_NUMBER && std::isfinite(value.number)))
        declarations.set(scalingNames[index], value);
    }
    scaling = std::move(declarations);
    resolveColors(*storage_);
  }

  peach_status stage(peach_txn* txn, const HostUpdate::Block& block,
                     std::vector<ImageWatch>& images) {
    const auto& record = block.record;
    if (!record.node || html_) return PEACH_OK;
    const auto& style = blockStyle(record.kind, record.detail, record.container);
    const bool top = record.depth == 0 && !field(style_, "allowTrailingMargin").truthy();
    begin();
    writer_.append(field(style, top ? "flow" : "block"));
    if (!field(style_, "selectable").truthy()) writer_.text("user-select", "none");
    if (top) {
      double margin = 0;
      if (record.preceding.kind != UINT32_MAX) {
        const auto& previous = blockStyle(record.preceding.kind, record.preceding.detail,
                                          PEACH_MARKDOWN_PARAGRAPH);
        margin = number(field(style, "marginTop")) + number(field(previous, "marginBottom"));
      }
      writer_.number("margin-top", margin);
      writer_.number("margin-bottom", 0);
    }
    // the document's side inset: a table's scroll keeps the full width and pads its track instead
    const auto& inset = field(style_, "inset");
    const double left = number(field(inset, "left")), right = number(field(inset, "right"));
    const bool insets = record.depth == 0 && std::isfinite(left) && std::isfinite(right);
    if (insets && !record.track) {
      const double authored = number(field(field(style, top ? "flow" : "block"), "margin-left"));
      writer_.number("margin-left", left + (std::isnan(authored) ? 0 : authored));
      writer_.number("margin-right", right);
    }
    if (auto status = write(txn, record.node)) return status;
    if (record.track) {
      begin();
      writer_.number("padding-left", insets ? left : 0);
      writer_.number("padding-right", insets ? right : 0);
      if (auto status = write(txn, record.track)) return status;
    }

    if (record.content) {
      begin();
      if (record.kind == PEACH_MARKDOWN_CODE) {
        writer_.append(field(style_, "codeContent"));
      } else {
        writer_.append(field(style, "content"));
        const auto align = record.detail & 0xff;
        writer_.text("text-align", align == 3 ? "right" : align == 2 ? "center" : "left");
      }
      if (auto status = write(txn, record.content)) return status;
    }
    if (record.marker && record.kind == PEACH_MARKDOWN_ITEM) {
      begin();
      writer_.append(field(style_, "marker"));
      if (record.detail) {
        const bool task = record.detail >= 0xfffffffe;
        writer_.number("min-width", task ? 22 : 20);
        writer_.number("padding-right", task ? 4 : 6);
      } else {
        writer_.number("width", number(field(style_, "markerWidth")));
      }
      if (auto status = write(txn, record.marker)) return status;
    }
    const bool wraps = record.kind == PEACH_MARKDOWN_PARAGRAPH &&
        std::ranges::any_of(block.runs, [](const auto& run) { return run.record.align != 0; });
    for (const auto& run : block.runs) {
      begin();
      if (run.record.image) {
        const auto layout = wraps && run.record.align ? ImageLayout::floating
            : record.kind != PEACH_MARKDOWN_IMAGE ? ImageLayout::inlineImage
            : block.runs.size() > 1 ? ImageLayout::gallery : ImageLayout::block;
        const bool sized = run.imageSize && run.imageSize->height > 0;
        const double ratio = sized ? run.imageSize->width / run.imageSize->height : 0;
        image(writer_, field(style_, "images"), layout, ratio);
        if (run.record.target_len)
          images.push_back({run.record.node, layout == ImageLayout::block ? record.node : 0, layout, sized});
      } else {
        text(record.kind, run.record, style, wraps);
      }
      if (auto status = write(txn, run.record.node)) return status;
    }
    return PEACH_OK;
  }

  // html mode: the element each markdown node is, with no style of its own; stylesheets style it.
  // the context is the document's appearance slot, which a later configuration replaces
  static peach_status element(void* context, peach_txn* txn, peach_node node, const peach_markdown_element* e) {
    return (*static_cast<std::shared_ptr<Appearance>*>(context))->writeElement(txn, node, *e);
  }

  void watchImages(peach_core* core, const std::vector<ImageWatch>& watches) {
    const auto& images = field(style_, "images");
    for (const auto watch : watches) {
      if (watch.sized) {
        peach_core_impl::watchImageAppearance(core, watch.node, false, {});
        continue;
      }
      const bool resize = watch.layout == ImageLayout::floating ||
          (watch.layout == ImageLayout::block && field(images, "fitted").defined());
      peach_core_impl::watchImageAppearance(core, watch.node, resize,
          [style = storage_, watch](peach_txn* txn, const peach::resources::Resource& resource) {
        peach_core_impl::CssInlineElementRecord writer;
        writer.begin("#rn");
        writer.append(field(*style, "fontScaling"));
        const bool failed = resource.state == peach::resources::Resource::failed;
        if (failed)
          writer.text("display", "none");
        else
          image(writer, field(*style, "images"), watch.layout, resource.width / resource.height);
        const auto bytes = writer.finish();
        const auto status = peach_txn_css_element(txn, watch.node, bytes.data(), bytes.size());
        return status == PEACH_OK && failed && watch.block
            ? peach_txn_css_element(txn, watch.block, bytes.data(), bytes.size())
            : status;
      });
    }
  }

 private:
  peach_status writeElement(peach_txn* txn, peach_node node, const peach_markdown_element& e) {
    static constexpr const char* tags[]{"#text", "p", "h", "blockquote", "ul", "ol", "li", "input", "pre", "code",
        "span", "span", "hr", "div", "table", "thead", "tbody", "tr", "th", "td", "div", "span", "img", "a",
        "strong", "em", "del", "code"};
    static constexpr const char* scopes[]{"plain", "keyword", "string", "number", "comment", "function", "type",
        "property", "tag", "attribute", "operator", "punctuation", "inserted", "deleted"};
    if (e.kind >= std::size(tags)) return PEACH_E_INVALID;
    const std::string_view text(e.text, e.text_len);
    std::string tag = tags[e.kind], classes;
    switch (e.kind) {
      case PEACH_MARKDOWN_ELEMENT_HEADING:
        if (e.detail < 1 || e.detail > 6) return PEACH_E_INVALID;
        tag += char('0' + e.detail);
        break;
      case PEACH_MARKDOWN_ELEMENT_CODE_BLOCK:
        if (!text.empty()) classes = "language-" + std::string(text);
        break;
      case PEACH_MARKDOWN_ELEMENT_TOKEN:
        if (e.detail >= std::size(scopes)) return PEACH_E_INVALID;
        classes = std::string("one-md-tok-") + scopes[e.detail];
        break;
      case PEACH_MARKDOWN_ELEMENT_TABLE_SCROLL: classes = "one-markdown-table"; break;
      case PEACH_MARKDOWN_ELEMENT_IMAGES: classes = "one-markdown-images"; break;
      case PEACH_MARKDOWN_ELEMENT_IMAGE_FRAME: classes = "one-markdown-image"; break;
    }
    if (e.kind == PEACH_MARKDOWN_ELEMENT_TASK && e.detail)
      writer_.begin(tag, {}, {{"type", "checkbox"}, {"checked", ""}, {"disabled", ""}});
    else if (e.kind == PEACH_MARKDOWN_ELEMENT_TASK)
      writer_.begin(tag, {}, {{"type", "checkbox"}, {"disabled", ""}});
    else if (e.kind == PEACH_MARKDOWN_ELEMENT_A)
      writer_.begin(tag, {}, {{"href", text}});
    else if (e.kind == PEACH_MARKDOWN_ELEMENT_IMG)
      writer_.begin(tag, {}, {{"alt", text}});
    else
      writer_.begin(tag, classes);
    writer_.append(field(style_, "fontScaling"));
    if (!field(style_, "selectable").truthy()) writer_.text("user-select", "none");
    if (e.kind == PEACH_MARKDOWN_ELEMENT_OL && e.detail != 1)
      writer_.text("counter-reset", "list-item " + std::to_string(int64_t(e.detail) - 1));
    if ((e.kind == PEACH_MARKDOWN_ELEMENT_TH || e.kind == PEACH_MARKDOWN_ELEMENT_TD) && e.detail)
      writer_.text("text-align", e.detail == 3 ? "right" : e.detail == 2 ? "center" : "left");
    // an html image with align floats beside its paragraph at its authored width
    if (e.kind == PEACH_MARKDOWN_ELEMENT_IMAGE_FRAME && e.detail) {
      writer_.text("float", e.detail == PEACH_MARKDOWN_FLOAT_RIGHT ? "right" : "left");
      if (e.width_unit == PEACH_STYLE_PERCENT) writer_.text("width", std::to_string(e.width) + "%");
      else writer_.number("width", e.width_unit == PEACH_STYLE_POINT ? e.width : 120);
    }
    return write(txn, node);
  }

  static void completeImageDeclarations(services::Value& options) {
    const auto& inlineSize = field(options, "inlineSize");
    const auto& height = field(options, "height");
    const auto& maxHeight = field(options, "maxHeight");
    const auto& aspectRatio = field(options, "aspectRatio");
    const auto& resizeMode = field(options, "resizeMode");
    auto framed = services::record(
        {{"border-radius", field(options, "borderRadius")}, {"resize-mode", "cover"}});
    auto gallery = framed;
    gallery.set("height", height);
    auto block = framed;
    if (resizeMode.truthy()) block.set("resize-mode", resizeMode);
    auto images = services::Value::object();
    images.set("inline", services::record({{"width", inlineSize}, {"height", inlineSize}}));
    images.set("float", std::move(framed));
    images.set("gallery", std::move(gallery));
    if (aspectRatio.truthy()) {
      block.set("aspect-ratio", aspectRatio);
    } else {
      if (maxHeight.truthy()) {
        auto fitted = block;
        fitted.set("max-height", maxHeight);
        images.set("fitted", std::move(fitted));
      }
      block.set("height", maxHeight.truthy() ? maxHeight : height);
    }
    images.set("block", std::move(block));
    options = std::move(images);
  }

  static void applyDeclarations(services::Value& destination, const services::Value& source) {
    for (size_t index = 0; index < source.keys.size(); ++index) {
      const auto& value = source.items[index];
      if (value.kind == PEACH_SERVICE_NUMBER || value.kind == PEACH_SERVICE_TEXT)
        destination.set(source.keys[index], value);
    }
  }

  enum TextField : uint32_t {
    fontSize = 1u << 0, fontFamily = 1u << 1, fontWeight = 1u << 2,
    fontStyle = 1u << 3, lineHeight = 1u << 4, textColor = 1u << 5,
  };

  [[gnu::noinline]] static services::Value textDeclarations(const services::Value& authored,
      uint32_t mask = UINT32_MAX, bool allowEmpty = false) {
    static constexpr const char* names[]{"font-size", "font-family", "font-weight", "font-style",
                                         "line-height", "color", "margin-top", "margin-bottom",
                                         "margin-left", "text-align"};
    auto declarations = services::Value::object();
    for (size_t index = 0; index < std::size(names); ++index) {
      if (!(mask & (1u << index))) continue;
      const auto& value = authored[index];
      if ((value.kind == PEACH_SERVICE_TEXT && (allowEmpty || !value.text.empty())) ||
          (value.kind == PEACH_SERVICE_NUMBER && std::isfinite(value.number)))
        declarations.set(names[index], value);
    }
    return declarations;
  }

  static void completeInlineDeclarations(services::Value& formats) {
    for (auto& format : formats.items) {
      const auto& authored = field(format, "text");
      if (!authored.defined()) continue;
      auto declarations = textDeclarations(authored);
      auto color = field(declarations, "color");
      if (color.defined()) declarations.set("color", {});
      auto& extra = format.field("declarations");
      applyDeclarations(declarations, extra);
      extra = std::move(declarations);
      format.set("text", {});
      if (!format.has("color") && color.defined())
        format.set("color", services::record({{"color", std::move(color)}}));
    }
  }

  [[gnu::noinline]] static void buildBlockVariants(services::Value& style) {
    auto sources = std::move(style.field("blockSources"));
    const auto options = std::move(style.field("blockOptions"));
    const auto paragraphColor = field(field(style, "paragraphColor"), "color");
    auto marker = services::record({{"user-select", "none"}});
    applyDeclarations(marker, textDeclarations(field(field(sources, "list"), "text"),
        fontSize | fontFamily | lineHeight | textColor, true));
    marker.set("flex-shrink", 0);
    style.set("marker", std::move(marker));
    style.set("floatingFont", textDeclarations(field(field(sources, "paragraph"), "text"),
        fontSize | fontFamily | fontWeight | fontStyle | lineHeight, true));
    for (auto& source : sources.items) {
      auto& text = source.field("text");
      text = textDeclarations(text);
    }
    auto blocks = services::Value::array();
    blocks.items.resize(PEACH_MARKDOWN_CODE_LINE + 1);
    const auto prepare = [&](const char* name, const services::Value& overrides = {},
                             bool zeroMargins = false, bool cell = false) {
      const auto& source = field(sources, name);
      auto declarations = field(source, "text");
      if (!declarations.defined()) declarations = services::Value::object();
      if (cell && declarations.has("color")) declarations.set("color", {});
      applyDeclarations(declarations, overrides);
      return completeBlock(std::move(declarations), paragraphColor,
                           zeroMargins ? services::Value(0) : field(source, "marginTop"),
                           zeroMargins ? services::Value(0) : field(source, "marginBottom"), cell);
    };
    auto zeroMargins = services::record({{"margin-top", 0}, {"margin-bottom", 0}});
    for (const auto kind : {PEACH_MARKDOWN_ITEM, PEACH_MARKDOWN_TABLE_SECTION, PEACH_MARKDOWN_TABLE_ROW})
      blocks.items[kind] = prepare("", zeroMargins, true);
    blocks.items[PEACH_MARKDOWN_PARAGRAPH] = prepare("paragraph");
    blocks.items[PEACH_MARKDOWN_QUOTE] = prepare("blockquote", field(options, "quote"));
    blocks.items[PEACH_MARKDOWN_LIST] = prepare("list", field(options, "list"));
    blocks.items[PEACH_MARKDOWN_CODE] = prepare("codeBlock", field(options, "code"));
    blocks.items[PEACH_MARKDOWN_IMAGE] = prepare("image", field(options, "image"));
    auto rule = field(options, "rule");
    rule.set("opacity", 1);
    blocks.items[PEACH_MARKDOWN_RULE] = prepare("thematicBreak", rule);
    auto codeLine = zeroMargins;
    codeLine.set("align-self", "flex-start");
    codeLine.set("white-space", "pre");
    blocks.items[PEACH_MARKDOWN_CODE_LINE] = prepare("codeBlock", codeLine, true);
    zeroMargins.set("margin-left", 0);
    style.set("listParagraph", prepare("list", zeroMargins, true));
    style.set("quoteParagraph", prepare("blockquote", zeroMargins, true));
    auto nested = field(options, "list");
    applyDeclarations(nested, zeroMargins);
    style.set("nestedList", prepare("list", nested, true));

    const auto& tableOptions = field(options, "table");
    const auto& border = field(tableOptions, "border-width");
    const auto& color = field(tableOptions, "border-color");
    const auto table = services::record({{"border-top-width", border}, {"border-left-width", border},
                                         {"border-color", color}, {"border-radius", field(tableOptions, "border-radius")}});
    blocks.items[PEACH_MARKDOWN_TABLE] = prepare("table", table);
    auto cell = field(options, "cellPadding");
    cell.set("min-width", 60);
    const auto padding = number(field(options, "cellPaddingWidth"));
    if (std::isfinite(padding)) cell.set("max-width", 300 + 2 * padding);
    cell.set("border-right-width", border);
    cell.set("border-bottom-width", border);
    cell.set("border-color", color);
    cell.set("margin-top", 0);
    cell.set("margin-bottom", 0);
    auto header = cell;
    applyDeclarations(header, field(options, "header"));
    applyDeclarations(cell, field(options, "cellBody"));
    auto odd = cell;
    applyDeclarations(cell, field(options, "even"));
    applyDeclarations(odd, field(options, "odd"));
    auto cells = services::Value::array();
    for (const auto* row : {&cell, &header, &odd})
      cells.items.push_back(prepare("table", *row, true, true));
    auto headings = services::Value::array();
    for (const auto* name : {"h1", "h2", "h3", "h4", "h5", "h6"})
      headings.items.push_back(prepare(name));
    style.set("blocks", std::move(blocks));
    style.set("headings", std::move(headings));
    style.set("cells", std::move(cells));
  }

  static services::Value completeBlock(services::Value declarations, const services::Value& paragraphColor,
                                       services::Value marginTop, services::Value marginBottom, bool cell) {
    auto flow = services::Value::object();
    for (size_t index = 0; index < declarations.keys.size(); ++index) {
      const auto& name = declarations.keys[index];
      if (name != "margin-top" && name != "margin-bottom")
        flow.set(name, declarations.items[index]);
    }
    auto content = services::Value::object();
    if (cell) {
      for (const auto* name : {"font-size", "font-family", "font-weight", "font-style", "line-height",
                               "color", "margin-top", "margin-bottom", "margin-left"}) {
        const auto& value = field(declarations, name);
        if (value.defined() && (value.kind != PEACH_SERVICE_TEXT || !value.text.empty()))
          content.set(name, value);
      }
    }
    const auto& authoredColor = field(declarations, "color");
    auto color = authoredColor.defined() ? authoredColor : paragraphColor;
    auto style = services::Value::object();
    style.set("block", std::move(declarations));
    style.set("flow", std::move(flow));
    style.set("marginTop", std::move(marginTop));
    style.set("marginBottom", std::move(marginBottom));
    if (color.defined()) style.set("color", services::record({{"color", std::move(color)}}));
    if (cell) style.set("content", std::move(content));
    return style;
  }

  static void resolveColors(services::Value& value) {
    for (size_t index = 0; index < value.items.size(); ++index) {
      auto& item = value.items[index];
      const double color = item.number;
      if (item.kind == PEACH_SERVICE_NUMBER && index < value.keys.size() &&
          (value.keys[index] == "color" || value.keys[index].ends_with("-color")) &&
          color >= 0 && color <= UINT32_MAX && color == std::trunc(color))
        item = peach_style_policy::translucentColor(std::rotl(uint32_t(color), 8));
      else
        resolveColors(item);
    }
  }

  [[gnu::noinline]] static const services::Value& field(const services::Value& value, const char* key) {
    return value.get(key);
  }

  static double number(const services::Value& value) {
    return value.kind == PEACH_SERVICE_NUMBER ? value.number : NAN;
  }

  const services::Value& blockStyle(uint32_t kind, uint32_t detail, uint32_t container) const {
    if (kind == PEACH_MARKDOWN_HEADING) return field(style_, "headings")[size_t(detail - 1)];
    if (kind == PEACH_MARKDOWN_TABLE_CELL)
      return field(style_, "cells")[size_t(detail & 0x100 ? 1 : detail & 0x200 ? 2 : 0)];
    if (kind == PEACH_MARKDOWN_PARAGRAPH && container != PEACH_MARKDOWN_PARAGRAPH)
      return field(style_, container == PEACH_MARKDOWN_LIST ? "listParagraph" : "quoteParagraph");
    if (kind == PEACH_MARKDOWN_LIST && container == PEACH_MARKDOWN_LIST)
      return field(style_, "nestedList");
    return field(style_, "blocks")[size_t(kind)];
  }

  struct InlineFormat {
    services::Value declarations = services::Value::object();
    const services::Value* color = nullptr;
  };

  const InlineFormat& inlineFormat(uint32_t mask) {
    const auto [entry, added] = inlineFormats_.try_emplace(mask);
    auto& combined = entry->second;
    if (!added) return combined;
    const auto& formats = field(style_, "formats");
    for (; mask; mask &= mask - 1) {
      const auto& format = formats[size_t(std::countr_zero(mask))];
      applyDeclarations(combined.declarations, field(format, "declarations"));
      const auto& color = field(format, "color");
      if (color.defined()) combined.color = &color;
    }
    return combined;
  }

  void text(uint32_t kind, const peach_markdown_run& run, const services::Value& style, bool wraps) {
    const bool codeLine = kind == PEACH_MARKDOWN_CODE_LINE;
    const auto mask = codeLine ? run.format & ~PEACH_MARKDOWN_INLINE_CODE : run.format;
    const auto& syntax = field(style_, "syntax")[size_t(run.token)];
    const auto* color = &field(style, "color");
    if (wraps) writer_.append(field(style_, "floatingFont"));
    if (mask) {
      const auto& format = inlineFormat(mask);
      writer_.append(format.declarations);
      if (format.color) color = format.color;
    }
    if (codeLine && run.token && !(run.format & PEACH_MARKDOWN_LINK) && syntax.kind == PEACH_SERVICE_OBJECT)
      writer_.append(syntax);
    else
      writer_.append(*color);
  }

  static void image(peach_core_impl::CssInlineElementRecord& writer, const services::Value& images,
                    ImageLayout layout, double ratio) {
    switch (layout) {
      case ImageLayout::floating:
        writer.append(field(images, "float"));
        writer.number("aspect-ratio", ratio > 0 ? ratio : 1);
        break;
      case ImageLayout::inlineImage:
        writer.append(field(images, "inline"));
        break;
      case ImageLayout::gallery:
        writer.append(field(images, "gallery"));
        break;
      case ImageLayout::block:
        if (ratio > 0 && field(images, "fitted").defined()) {
          writer.append(field(images, "fitted"));
          writer.number("aspect-ratio", ratio);
        } else {
          writer.append(field(images, "block"));
        }
        break;
    }
  }

  void begin() {
    writer_.begin("#rn");
    writer_.append(field(style_, "fontScaling"));
  }

  peach_status write(peach_txn* txn, peach_node node) {
    const auto record = writer_.finish();
    return peach_txn_css_element(txn, node, record.data(), record.size());
  }

  std::shared_ptr<services::Value> storage_;
  const services::Value& style_;
  const bool html_;
  std::unordered_map<uint32_t, InlineFormat> inlineFormats_;
  peach_core_impl::CssInlineElementRecord writer_;
};

}  // namespace peach::markdown
