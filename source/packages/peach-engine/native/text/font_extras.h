#pragma once
#include "font_registry.h"
#include <functional>

namespace peach_text {
enum class ExtraFace { italic, variant, rounded, graded, compact, serif, mono, width };
constexpr size_t kExtraFaceCount = 8;
enum class FontLoadState { idle, loading, loaded, failed };
// the PingFang face iOS draws Chinese with beside a system font: its weight in hundreds, or 0
// beside any other font.
struct SystemTextFace {
  int weight = 0;
  bool display = false;
  // the set of faces a text needs travels as bits: 0 for none, 1 to 9 by weight, 10 for regular text.
  int style() const { return !weight ? 1 : weight == 400 && !display ? 1 << 10 : 1 << (weight / 100); }
};
SystemTextFace pingFangFamilyFace(std::string_view family);
class AndroidFontLoads {
 public:
  bool configureRoboto(bool registered, bool buffers) {
    states[0] = registered || buffers ? FontLoadState::loaded : FontLoadState::idle;
    return !registered && buffers;
  }
  unsigned requestEmoji(bool flags) {
    unsigned requested = 0;
    if (states[1] == FontLoadState::idle) { states[1] = FontLoadState::loading; requested |= 1; }
    if (flags && states[2] == FontLoadState::idle) { states[2] = FontLoadState::loading; requested |= 2; }
    return requested;
  }
  bool emojiReady(bool flags) const {
    return states[1] == FontLoadState::failed || (states[1] == FontLoadState::loaded &&
        (!flags || states[2] == FontLoadState::loaded || states[2] == FontLoadState::failed));
  }
  std::array<FontLoadState, 3> states{};
};
struct ExtraFaceInfo { std::string name, family, file; bool design; };
struct RunFontFeature { std::string name; uint32_t value; };
class SystemFontExtras {
 public:
  explicit SystemFontExtras(FontRegistry& registry) : registry_(registry) {}
  void configure(std::array<std::string, kExtraFaceCount> files);
  void reset();
  bool begin(ExtraFace face, bool configured);
  bool beginNamed(const std::string& name, bool configured);
  void complete(ExtraFace face, bool success);
  void completeNamed(const std::string& name, bool success);
  bool loaded(ExtraFace face) const;
  bool hasPendingLoads() const;
  ExtraFaceInfo info(ExtraFace face) const;
  bool italic(bool requested, const std::string& family, bool android,
      const std::function<void(ExtraFace)>& request, const std::function<void()>& pending) const;
  // imported paragraphs already carry resolved face names, including private system faces.
  std::optional<std::vector<RunFontFeature>> features(const std::string& family,
      std::optional<double> weight, std::optional<bool> italic, const std::vector<std::string>& variants,
      bool caseForms, bool disableKern, bool android, const std::function<void(ExtraFace)>& request,
      const std::function<void(size_t, bool)>& requestNamed, const std::function<void()>& pending) const;
  std::array<FontLoadState, kExtraFaceCount> states{};
  std::unordered_map<std::string, FontLoadState> namedStates;
 private:
  bool resolved(ExtraFace face, const std::function<void()>& pending) const;
  FontRegistry& registry_;
  std::array<std::string, kExtraFaceCount> files_;
};
// the one registry, app font state and companion faces every paragraph resolves through
FontRegistry& fontRegistry();
AppFontLoadState& appFonts();
SystemFontExtras& fontExtras();
bool hasPendingSystemFontLoads();
void requestSystemCompanion(ExtraFace face);
void requestSystemNamed(size_t index, bool android);
void notePendingSystemFont();
void notePendingRobotoFont(std::string_view family, bool android);
// requests the color emoji faces `text` draws with; true while the one it needs is loading
bool requestColorEmojiFonts(std::u16string_view text);
// a face every viewer bundles and loads on demand, so a picture names it rather than carries
// it: SF Pro either slant (italic through its companion), color emoji, an upright companion,
// or upright Roboto, android's base face
bool viewerLoadsFace(std::string_view family, bool italic);
// the companion that draws a face viewerLoadsFace admits, none for SF Pro upright or emoji
std::optional<ExtraFace> pictureCompanion(std::string_view family, bool italic);
// requests the bundled face a picture names, as viewerLoadsFace admits it; others are ignored
void requestPictureFace(std::string_view family, bool italic);
#ifdef PEACH_GUEST
std::vector<uint8_t> guestEmojiStrike(std::u16string_view text, int strike);
const char* guestEmojiFamily(std::u16string_view text, bool& regional);
void requestGuestMarkerImage(const std::string& source);
void requestGuestTextSymbol(uint32_t point, int slot);
#endif
}
