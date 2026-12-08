#ifndef PEACH_CORE_STYLE_CASCADE_VALUE_BACKGROUND_H_
#define PEACH_CORE_STYLE_CASCADE_VALUE_BACKGROUND_H_

#include "value_properties.h"
#include "../border_values.h"
#include "../gradient_style.h"

namespace peach::css {

struct BorderImageValues {
  std::string source;
  std::array<double, 4> slices{-1, -1, -1, -1};
  std::array<peach_style_store::border::ImageWidth, 4> widths;
  std::array<peach_style_store::border::ImageOutset, 4> outsets;
  std::array<peach_style_store::border::ImageRepeat, 2> repeat{};
  bool fill = false;
};

struct ComputedPaint {
  enum Background { Size, Position, Repeat, Origin, Clip, Attachment, PositionX, PositionY, BackgroundCount };
  enum Mask { MaskImage, MaskSize, MaskPosition, MaskRepeat, MaskOrigin, MaskClip, MaskMode,
              MaskComposite, MaskCount };

  using Layers = std::vector<std::string>;
  std::array<Layers, BackgroundCount> background;
  Layers backgroundBlends;
  std::array<Layers, MaskCount> mask;
  std::optional<std::vector<size_t>> visibleLayers;
  size_t backgroundLayers = 1;
  std::optional<BorderImageValues> borderImage;

  std::string_view fragmentMask() const {
    const auto& images = mask[MaskImage];
    return images.size() == 1 && images.front().starts_with("@#")
        ? std::string_view(images.front()).substr(1) : std::string_view{};
  }
};

struct BackgroundImage {
  Records records;
  std::optional<Color> color;
  ValueView colorSource;
};

using BackgroundPositionAxis = std::vector<peach_style_store::BackgroundPositionComponent>;
BackgroundPositionAxis backgroundPositionAxis(const ComputedPaint* frame, const ComputedPaint* base, size_t axis);
Records backgroundPositionRecords(const std::array<BackgroundPositionAxis, 2>&);
BackgroundPositionAxis maskPositionAxis(const ComputedPaint* frame, const ComputedPaint& base, size_t axis);
Records maskPositionRecords(const ComputedPaint&, const std::array<BackgroundPositionAxis, 2>&);
bool applyBackgroundLonghand(ComputedPaint&, std::string_view name, ValueView,
                             const ComputedPaint* parent, const LengthContext&, uint32_t&);
std::optional<BackgroundImage> applyBackgroundImage(ComputedPaint&, bool shorthand, ValueView,
                                                    const LengthContext&, uint32_t&, const Color&, bool dark);
std::vector<Records> backgroundRecords(const ComputedPaint&);
bool applyBorderImage(ComputedPaint&, std::string_view name, ValueView, const ComputedPaint* parent,
                      const LengthContext&, uint32_t&, const Color&, bool dark);
std::optional<Records> borderImageRecords(const BorderImageValues&);
bool applyMask(ComputedPaint&, std::string_view name, ValueView, const ComputedPaint* parent,
               const LengthContext&, uint32_t&, const Color&, bool dark, bool substituted);
std::optional<Records> maskRecords(const ComputedPaint&, std::span<const std::string> positions = {});
std::optional<bool> maskAlpha(ValueView);

}  // namespace peach::css

#endif
