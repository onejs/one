#pragma once

#include "../../native/paint/svg_image.h"
#include "include/core/SkCanvas.h"
#include "include/core/SkPictureRecorder.h"
#include "include/core/SkStream.h"
#include "modules/svg/include/SkSVGDOM.h"
#include "modules/svg/include/SkSVGMask.h"
#include "modules/svg/include/SkSVGRenderContext.h"
#include "modules/svg/include/SkSVGSVG.h"
#include "src/xml/SkXMLWriter.h"
#include <array>
#include <charconv>
#include <cmath>
#include <cstring>
#include <memory>
#include <mutex>
#include <string>
#include <string_view>

namespace peach_core_impl {

class ImageSvg final : public peach_paint::SvgImage {
 public:
  static std::shared_ptr<ImageSvg> decode(const uint8_t* bytes, size_t length, std::string_view url) {
    SkMemoryStream stream(bytes, length);
    auto dom = SkSVGDOM::MakeFromStream(stream);
    if (!dom) return {};
    auto image = std::make_shared<ImageSvg>(std::move(dom));
    const size_t hash = url.find('#');
    if (hash != std::string_view::npos && hash + 1 < url.size()) {
      image->maskId_ = decodeFragment(url.substr(hash + 1));
      const auto* node = image->document_->findNodeById(image->maskId_.c_str());
      if (node && *node && (*node)->tag() == SkSVGTag::kMask) {
        const auto* mask = static_cast<const SkSVGMask*>(node->get());
        stream.rewind();
        image->loadMask(stream, *mask);
      }
    }
    return image;
  }

  explicit ImageSvg(sk_sp<SkSVGDOM> document)
      : document_(std::move(document)),
        width_(document_->getRoot()->getWidth()), height_(document_->getRoot()->getHeight()),
        viewBox_(document_->getRoot()->getViewBox()) {
    using Axis = SkSVGLengthContext::LengthType;
    const SkSVGLengthContext context(SkSize::Make(0, 0), 96);
    if (width_.unit() != SkSVGLength::Unit::kPercentage) intrinsic.width = context.resolve(width_, Axis::kHorizontal);
    if (height_.unit() != SkSVGLength::Unit::kPercentage) intrinsic.height = context.resolve(height_, Axis::kVertical);
    // chromium suppresses intrinsic sizing for a missing dimension with preserveAspectRatio="none".
    if ((!intrinsic.width || !intrinsic.height) &&
        document_->getRoot()->getPreserveAspectRatio().fAlign == SkSVGPreserveAspectRatio::kNone) {
      intrinsic = {};
      return;
    }
    if (intrinsic.width.value_or(0) > 0 && intrinsic.height.value_or(0) > 0)
      intrinsic.ratio = *intrinsic.width / *intrinsic.height;
    else if (viewBox_ && !viewBox_->isEmpty()) intrinsic.ratio = viewBox_->width() / viewBox_->height();
  }

  sk_sp<SkPicture> picture(SkSize viewport) override {
    if (viewport.isEmpty() || !std::isfinite(viewport.width()) || !std::isfinite(viewport.height()))
      return {};
    std::lock_guard<std::mutex> guard(pictureLock_);
    SkSVGSVG* root = document_->getRoot();
    if (recorded_ && viewport == viewport_) return recorded_;
    if (!viewBox_) {
      using Axis = SkSVGLengthContext::LengthType;
      const SkSVGLengthContext context(viewport, 96);
      root->setViewBox(SkRect::MakeWH(context.resolve(width_, Axis::kHorizontal),
                                     context.resolve(height_, Axis::kVertical)));
      root->setPreserveAspectRatio(SkSVGPreserveAspectRatio{SkSVGPreserveAspectRatio::kNone});
    }
    root->setWidth(SkSVGLength(viewport.width()));
    root->setHeight(SkSVGLength(viewport.height()));
    document_->setContainerSize(viewport);
    SkPictureRecorder recorder;
    auto* canvas = recorder.beginRecording(SkRect::MakeSize(viewport));
    canvas->clipRect(SkRect::MakeSize(viewport));
    document_->render(canvas);
    viewport_ = viewport;
    recorded_ = recorder.finishRecordingAsPicture();
    return recorded_;
  }

  sk_sp<SkPicture> maskPicture(SkSize viewport) override {
    if (!maskDocument_ || viewport.isEmpty() ||
        !std::isfinite(viewport.width() + viewport.height())) return {};
    std::lock_guard<std::mutex> guard(pictureLock_);
    if (maskRecorded_ && viewport == maskViewport_) return maskRecorded_;
    const SkSize unit = SkSize::Make(1, 1);
    const SkSVGLengthContext lengths(maskObjectUnits_ ? unit : viewport, 96);
    auto bounds = lengths.resolveRect(maskRegion_[0], maskRegion_[1], maskRegion_[2], maskRegion_[3]);
    if (maskObjectUnits_) bounds = SkMatrix::Scale(viewport.width(), viewport.height()).mapRect(bounds);
    if (bounds.isEmpty() || !bounds.isFinite()) return {};
    SkPictureRecorder recorder;
    auto* canvas = recorder.beginRecording(bounds);
    canvas->clipRect(bounds);
    if (maskObjectContent_) canvas->scale(viewport.width(), viewport.height());
    maskDocument_->setContainerSize(maskObjectContent_ ? unit : viewport);
    SkSVGPresentationContext presentation;
    maskDocument_->renderNode(canvas, presentation, maskId_.c_str());
    maskViewport_ = viewport;
    maskRecorded_ = recorder.finishRecordingAsPicture();
    return maskRecorded_;
  }

 private:
  static std::string decodeFragment(std::string_view fragment) {
    std::string decoded;
    for (size_t i = 0; i < fragment.size(); ++i) {
      if (fragment[i] == '%' && i + 2 < fragment.size()) {
        unsigned int value = 0;
        const char* end = fragment.data() + i + 3;
        const auto hex = std::from_chars(fragment.data() + i + 1, end, value, 16);
        if (hex.ec == std::errc() && hex.ptr == end) {
          if (!value) return {};
          decoded += static_cast<char>(value);
          i += 2;
          continue;
        }
      }
      decoded += fragment[i];
    }
    return decoded;
  }

  void loadMask(SkMemoryStream& stream, const SkSVGMask& mask) {
    SkDOM xml;
    const auto* root = xml.build(stream);
    if (!root) return;
    SkDynamicMemoryWStream output;
    SkXMLStreamWriter writer(&output, SkXMLStreamWriter::kNoPretty_Flag);
    const auto write = [&](auto&& self, const SkDOM::Node* node, unsigned depth) -> void {
      if (depth >= 128) return;
      const auto* name = xml.getName(node);
      if (xml.getType(node) == SkDOM::kText_Type) {
        std::string text;
        for (const char c : std::string_view(name)) {
          if (c == '&') text += "&amp;";
          else if (c == '<') text += "&lt;";
          else if (c == '>') text += "&gt;";
          else text += c;
        }
        writer.addText(text.data(), text.size());
        return;
      }
      const bool selected = std::strcmp(name, "mask") == 0 && xml.hasAttr(node, "id", maskId_.c_str());
      if (selected) alphaMaskSource = xml.hasAttr(node, "mask-type", "alpha");
      // renderNode skips non-rendering mask containers. expose only the selected mask's artwork.
      writer.startElement(selected ? "g" : name);
      const char* key;
      const char* value;
      SkDOM::AttrIter attrs(xml, node);
      while ((key = attrs.next(&value))) {
        const std::string_view attr(key);
        if (node == root && (attr == "viewBox" || attr == "width" || attr == "height")) continue;
        writer.addAttribute(key, value);
      }
      for (auto* child = xml.getFirstChild(node); child; child = xml.getNextSibling(child))
        self(self, child, depth + 1);
      writer.endElement();
    };
    write(write, root, 0);
    writer.flush();
    SkMemoryStream maskStream(output.detachAsData());
    maskDocument_ = SkSVGDOM::MakeFromStream(maskStream);
    hasMaskSource = true;
    using Type = SkSVGObjectBoundingBoxUnits::Type;
    maskObjectUnits_ = mask.getMaskUnits().type() == Type::kObjectBoundingBox;
    maskObjectContent_ = mask.getMaskContentUnits().type() == Type::kObjectBoundingBox;
    maskRegion_ = {mask.getX(), mask.getY(), mask.getWidth(), mask.getHeight()};
  }

  std::mutex pictureLock_;
  sk_sp<SkSVGDOM> document_;
  const SkSVGLength width_, height_;
  const std::optional<SkRect> viewBox_;
  SkSize viewport_ = {};
  sk_sp<SkPicture> recorded_;
  std::string maskId_;
  sk_sp<SkSVGDOM> maskDocument_;
  std::array<SkSVGLength, 4> maskRegion_{};
  bool maskObjectUnits_ = false, maskObjectContent_ = false;
  SkSize maskViewport_{};
  sk_sp<SkPicture> maskRecorded_;
};

}  // namespace peach_core_impl
