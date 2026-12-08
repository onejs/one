#include "PeachAdaptive.h"
#include "../native/JscApiLock.h"
#include "HybridOneAdaptiveSpec.hpp"
#include <NitroModules/HybridObjectRegistry.hpp>
#include <cmath>
#include <map>
#include <numbers>

namespace {
using namespace margelo::nitro::one;
using margelo::nitro::Promise;

SizeClass sizeClass(double width, double height) {
  using Class = UserInterfaceSizeClass;
  return SizeClass(width < 600 ? Class::COMPACT : Class::REGULAR,
      height < 480 ? Class::COMPACT : Class::REGULAR);
}

HingeState hingeState(float degrees) {
  return HingeState(degrees == 0 ? HingeStatus::CLOSED : HingeStatus::UNKNOWN,
      std::isfinite(degrees) ? degrees * std::numbers::pi / 180 : 0);
}

template<class T>
using Listeners = std::map<size_t, std::function<void(const T&)>>;

struct State : std::enable_shared_from_this<State> {
  JSGlobalContextRef context;
  SizeClass size;
  std::optional<HingeState> hinge;
  size_t nextListener = 0;
  Listeners<SizeClass> sizes;
  Listeners<std::optional<HingeState>> hinges;

  State(JSGlobalContextRef context, SizeClass size, std::optional<HingeState> hinge)
      : context(context), size(size), hinge(hinge) {}

  template<class T>
  std::function<void()> add(Listeners<T> State::* channel, const std::function<void(const T&)>& listener) {
    const auto id = ++nextListener;
    (this->*channel).emplace(id, listener);
    return [weak = weak_from_this(), channel, id] {
      if (auto owner = weak.lock()) (owner.get()->*channel).erase(id);
    };
  }

  template<class T>
  void emit(T& previous, T next, const Listeners<T>& channel) {
    if (previous == next) return;
    previous = next;
    peach::JscApiLock lock(context);
    const auto snapshot = channel;
    for (const auto& [id, callback] : snapshot)
      if (channel.contains(id)) callback(next);
  }
};

class Adaptive final : public HybridOneAdaptiveSpec {
  std::shared_ptr<State> state_;
public:
  explicit Adaptive(std::shared_ptr<State> state)
      : HybridObject(TAG), state_(std::move(state)) {}

  SizeClass getInitialSizeClass() override { return state_->size; }
  std::optional<HingeState> getInitialHinge() override { return state_->hinge; }

  std::shared_ptr<Promise<SizeClass>> getSizeClass() override {
    return Promise<SizeClass>::resolved(getInitialSizeClass());
  }

  std::shared_ptr<Promise<std::optional<HingeState>>> getHinge() override {
    return Promise<std::optional<HingeState>>::resolved(getInitialHinge());
  }

  std::function<void()> addSizeClassListener(const std::function<void(const SizeClass&)>& listener) override {
    return state_->add(&State::sizes, listener);
  }

  std::function<void()> addHingeListener(const std::function<void(const std::optional<HingeState>&)>& listener) override {
    return state_->add(&State::hinges, listener);
  }
};

std::weak_ptr<State> adaptive;
}

namespace peach {
void registerAndroidAdaptive(JSGlobalContextRef context, double width, double height,
    bool hasHingeSensor, float hingeAngle) {
  auto state = std::make_shared<State>(context, sizeClass(width, height),
      hasHingeSensor ? std::optional(hingeState(hingeAngle)) : std::nullopt);
  adaptive = state;
  margelo::nitro::HybridObjectRegistry::registerHybridObjectConstructor("OneAdaptive",
      [state = std::move(state)] { return std::make_shared<Adaptive>(state); });
}

void updateAndroidAdaptiveWindow(double width, double height) {
  if (auto state = adaptive.lock()) state->emit(state->size, sizeClass(width, height), state->sizes);
}

void updateAndroidAdaptiveHinge(float angle) {
  if (auto state = adaptive.lock()) state->emit(state->hinge, std::optional(hingeState(angle)), state->hinges);
}
}
