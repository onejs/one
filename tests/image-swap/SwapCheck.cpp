// what an <img> shows while the picture of its next src loads, by the core's own table of images

#include "../../source/packages/peach-engine/native/core/resources.h"
#include "../../source/packages/peach-engine/native/core/scene_import.h"
#include "../../source/packages/peach-engine/native/core/scene_publish.h"
#include "../../source/packages/peach-engine/native/image/image_geometry.h"
#include "../../source/packages/peach-engine/native/layout/layout.h"

#include <cstdio>
#include <cstdlib>
#include <map>
#include <set>
#include <string>
#include <utility>
#include <vector>

namespace {

using namespace peach::resources;

bool css = true;
std::map<int, std::pair<double, double>> naturalSizes;

void expect(bool holds, const char* what) {
  if (holds) return;
  std::fprintf(stderr, "failed: %s\n", what);
  std::exit(1);
}

}  // namespace

// the elements of the page, in place of the core's own tree
namespace peach_core_scene {
Table::Table(const Hooks& hooks) : hooks_(hooks) { slots_.resize(8); }
Table::~Table() = default;
}  // namespace peach_core_scene
// the parts of the core an image reads its box from
namespace peach_layout {
bool usesCssLayout(int32_t) { return css; }
bool setReplacedSize(int32_t slot, double width, double height) {
  return std::exchange(naturalSizes[slot], {width, height}) != std::pair{width, height};
}
const peach_block::InlineRect* replacedContent(int32_t) { return nullptr; }
}  // namespace peach_layout
namespace peach_style_store {
bool visualPixelatedImages(int) { return false; }
}  // namespace peach_style_store
extern "C" peach_status peach_txn_begin(peach_core*, peach_surface, peach_txn**) { return PEACH_E_STATE; }
extern "C" peach_status peach_txn_commit(peach_txn*) { return PEACH_E_STATE; }
extern "C" void peach_txn_abandon(peach_txn*) {}

namespace {

struct Page final : Host {
  Store* store = create();
  peach_core_scene::Table nodes{peach_core_scene::Hooks{}};
  std::vector<peach_resource> loading, dropped;
  std::vector<std::pair<int, peach_resource>> repainted;
  std::vector<uint32_t> events;

  ~Page() override { destroy(store); }

  peach_core_scene::Table& table() override { return nodes; }
  bool slotLive(int) override { return true; }
  bool slotOnActiveSurface(int) override { return true; }
  peach_surface slotSurface(int) override { return 1; }
  peach_surface activeSurface() override { return 1; }
  peach_device deviceFor(peach_surface) override { return {}; }
  double timeFor(peach_surface) override { return 0; }
  bool hasObjectFit(int, uint32_t&) override { return false; }
  bool hasLoader() override { return true; }
  void loadResource(peach_resource id, std::string_view) override { loading.push_back(id); }
  peach_status onDecoded(Resource&, const uint8_t*, size_t) override { return PEACH_OK; }
  peach_status onEncoded(Resource&, const uint8_t*, size_t) override { return PEACH_OK; }
  void onDropped(peach_resource id) override { dropped.push_back(id); }
  void onSettled(peach_resource) override {}
  void onNodeSettled(int slot, peach_surface, const Resource&, bool, bool) override {
    repainted.push_back({slot, shown(*store, slot)});
  }
  void onNodeFadeChanged(int) override {}
  void emitEvent(peach_surface, const peach_event& event) override { events.push_back(event.type); }
  void relayout(peach_surface) override {}
  peach_status failNoMemory(const char*) override { return PEACH_E_NO_MEMORY; }

  // as a commit gives an element its src: the element holds the picture, and react lets go of its own hold
  void src(int slot, const char* url) {
    peach_resource id = 0;
    if (url) expect(createResource(*store, *this, url, std::string_view(url).size(), &id) == PEACH_OK, "a picture is made");
    show(*store, *this, slot, id);
    if (id) releaseResource(*store, *this, id);
  }
  peach_resource named(const char* url) {
    peach_resource id = 0;
    createResource(*store, *this, url, std::string_view(url).size(), &id);
    releaseResource(*store, *this, id);
    return id;
  }
  void arrives(peach_resource id, uint32_t width, uint32_t height) {
    expect(sized(*store, *this, id, width, height, 1) == PEACH_OK, "a picture that loads takes its size");
  }
  bool draws(int slot, peach_resource id) { return id && shown(*store, slot) == id && find(*store, id)->state == Resource::loaded; }
};

void keepsItsPictureUntilTheNextIsAtHand() {
  Page page;
  page.src(3, "a.png");
  const auto a = page.loading.at(0);
  page.arrives(a, 40, 20);
  page.src(3, "b.png");
  const auto b = page.loading.at(1);
  expect(page.draws(3, a) && naturalSizes[3] == std::pair{40.0, 20.0}, "the first picture stays, at its own size, while the next one loads");
  expect(page.dropped.empty(), "the picture on screen is not let go");
  page.arrives(b, 30, 30);
  expect(page.draws(3, b) && naturalSizes[3] == std::pair{30.0, 30.0}, "the next picture takes its place once it is at hand");
  expect(page.repainted.back() == std::pair{3, b}, "the element is painted again with it");
  expect(page.dropped == std::vector{a}, "the first one is let go then");
}

void showsAPictureAtHandAtOnce() {
  Page page;
  page.src(3, "a.png");
  page.src(4, "b.png");
  page.arrives(page.loading.at(0), 40, 20);
  page.arrives(page.loading.at(1), 30, 30);
  page.src(3, "b.png");
  expect(page.draws(3, page.loading.at(1)) && naturalSizes[3] == std::pair{30.0, 30.0}, "a picture another element shows already takes its place at once");
}

void waitsForTheLastOneAskedFor() {
  Page page;
  page.src(3, "a.png");
  const auto a = page.loading.at(0);
  page.arrives(a, 40, 20);
  page.src(3, "b.png");
  const auto b = page.loading.at(1);
  page.src(3, "c.png");
  const auto c = page.loading.at(2);
  expect(page.dropped == std::vector{b}, "a picture nobody waits for any more is let go before it has loaded");
  page.arrives(c, 10, 10);
  expect(page.draws(3, c), "the last one asked for is shown");
}

void goesBackToThePictureItShows() {
  Page page;
  page.src(3, "a.png");
  const auto a = page.loading.at(0);
  page.arrives(a, 40, 20);
  page.src(3, "b.png");
  page.events.clear();
  page.src(3, "a.png");
  expect(page.draws(3, a) && page.loading.size() == 2, "the picture on screen is not loaded again");
  expect(page.events == std::vector<uint32_t>{PEACH_EVENT_RESOURCE_LOADED}, "its load is reported again");
  page.src(3, nullptr);
  expect(!shown(*page.store, 3) && page.dropped.size() == 2, "an element without a src shows nothing, and both are let go");
}

void showsNothingOnceTheNextFails() {
  Page page;
  page.src(3, "a.png");
  page.arrives(page.loading.at(0), 40, 20);
  page.src(3, "missing.png");
  page.arrives(page.loading.at(1), 0, 0);
  expect(!page.draws(3, page.loading.at(0)) && naturalSizes[3] == std::pair{0.0, 0.0}, "a picture that cannot be loaded leaves none on screen");
}

void aRowOfAnotherItemWaitsForNone() {
  Page page;
  page.src(3, "a.png");
  const auto a = page.loading.at(0);
  page.arrives(a, 40, 20);
  recycle(*page.store, 3);
  page.src(3, "b.png");
  expect(!page.draws(3, a), "a list's row that takes another item shows nothing of the last one");
}

void anElementThatGoesLetsBothGo() {
  Page page;
  page.src(3, "a.png");
  page.arrives(page.loading.at(0), 40, 20);
  page.src(3, "b.png");
  retireNode(*page.store, page, 3);
  expect(page.dropped.size() == 2, "an element that goes lets go of its picture and of the one it waits for");
}

// react native's Image fades each picture in from nothing
void onlyADomImageWaits() {
  css = false;
  Page page;
  page.src(3, "a.png");
  const auto a = page.loading.at(0);
  page.arrives(a, 40, 20);
  page.src(3, "b.png");
  expect(!page.draws(3, a), "an image outside css shows nothing until its next picture");
  css = true;
}

}  // namespace

int main() {
  const std::pair<const char*, void (*)()> checks[] = {
    {"an element keeps its picture until the next one is at hand", keepsItsPictureUntilTheNextIsAtHand},
    {"a picture at hand is shown at once", showsAPictureAtHandAtOnce},
    {"an element waits for the last picture it is given", waitsForTheLastOneAskedFor},
    {"an element goes back to the picture it shows", goesBackToThePictureItShows},
    {"a picture that fails leaves none", showsNothingOnceTheNextFails},
    {"a row of another item shows nothing of the last", aRowOfAnotherItemWaitsForNone},
    {"an element that goes lets both pictures go", anElementThatGoesLetsBothGo},
    {"an image outside css waits for none", onlyADomImageWaits},
  };
  for (const auto& [name, check] : checks) {
    naturalSizes.clear();
    check();
    std::printf("ok: %s\n", name);
  }
  std::printf("%zu checks passed\n", std::size(checks));
}
