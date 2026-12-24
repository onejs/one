#include "reanimated_store.h"
#include <utility>

namespace peach_reanimated_program {
bool readCommand(const double* words, size_t length, Command& out) {
  if (!words || length < 8 || !std::isfinite(words[0]) || words[0] < 1 || words[0] > 9007199254740991. || std::floor(words[0]) != words[0]) return false;
  out.revision=words[0]; ++words; --length;
  for (int i=0;i<6;++i) if (!std::isfinite(words[i]) || std::floor(words[i]) != words[i] || words[i] < (i < 3 ? 0 : -1) || words[i] > INT32_MAX) return false;
  if (words[0] > 2 || !std::isfinite(words[6])) return false;
  out.action=words[0]; out.slot=words[1]; out.version=words[2]; out.velocity=words[3];
  out.finished=words[4]; out.timestamp=words[5]; out.from=words[6];
  if (out.action != 0) return length == 7;
  return read(words+7,length-7,out.animation);
}
void Store::apply(uint64_t owner, Command command, bool sceneOwned) {
  auto found=records_.find(command.slot);
  if (found == records_.end()) {
    Record record;
    record.owner=owner;
    record.animation->current=command.from;
    found=records_.emplace(command.slot,std::move(record)).first;
  }
  Record& record=found->second;
  record.sceneOwned |= sceneOwned;
  if (record.owner != owner) {
    const bool held=record.sceneOwned;
    const int readers=record.readers;
    record=Record(); record.owner=owner; record.animation->current=command.from; record.sceneOwned=held; record.readers=readers;
  }
  if (command.revision <= record.revision) return;
  record.revision=command.revision;
  record.pending.push_back(std::move(command));
  record.publish=true;
  record.epoch=NAN;
}
void Store::retain(const std::vector<int>& before, const std::vector<int>& after) {
  for (const int slot : before) { const auto it=records_.find(slot); if (it!=records_.end() && it->second.readers > 0) --it->second.readers; }
  for (const int slot : after) { const auto it=records_.find(slot); if (it!=records_.end()) ++it->second.readers; }
  for (auto it=records_.begin();it!=records_.end();) {
    if (!it->second.sceneOwned && it->second.readers <= 0) it=records_.erase(it);
    else ++it;
  }
}
void Store::retire(uint64_t owner) {
  if (records_.empty()) return;
  for (auto it=records_.begin();it!=records_.end();) {
    auto& record=it->second;
    if (record.owner != owner) { ++it; continue; }
    if (record.readers <= 0) { it=records_.erase(it); continue; }
    record.sceneOwned=false; record.hasAnimation=false; record.animation->finished=true;
    record.pending.clear(); ++it;
  }
}
void Store::reset() {
  for (auto it=records_.begin();it!=records_.end();) {
    const int readers=it->second.readers;
    if (!readers) { it=records_.erase(it); continue; }
    it->second=Record(); it->second.readers=readers;
    it->second.animation->finished=true; it->second.publish=false; ++it;
  }
}
void Store::step(double now) {
  if (!std::isfinite(now)) return;
  for (auto& [slot,record] : records_) {
    if (record.epoch == now) continue;
    record.epoch=now;
    for (Command& command : record.pending) {
      if (command.action == 0) {
        auto next=std::make_shared<Animation>(std::move(command.animation));
        next->start(record.animation->current,now,record.hasAnimation ? record.animation : nullptr);
        record.hasAnimation=true;
        record.animation=std::move(next);
      } else {
        if (command.action == 2) record.animation->current=command.from;
        record.animation->finished=true;
        record.hasAnimation=false;
      }
      record.command=std::move(command);
      if (!record.animation->finished) record.animation->frame(now);
    }
    const bool started = !record.pending.empty();
    record.pending.clear();
    if (!started && !record.animation->finished) {
      record.animation->frame(now);
      record.publish=true;
    }
  }
}
bool Store::running() {
  for (const auto& [slot,record] : records_) if (!record.pending.empty() || !record.animation->finished) return true;
  return false;
}
double Store::value(int slot) {
  const auto it=records_.find(slot);
  return it == records_.end() ? 0 : it->second.animation->current;
}
void Store::publish(std::vector<double>& out) {
  if (out.empty()) out.push_back(0);
  for (auto& [slot,record] : records_) {
    if (!record.publish || !record.pending.empty()) continue;
    const Command& c=record.command;
    const Animation& a=*record.animation;
    out[0]+=1;
    const size_t count=out.size()+1;
    out.insert(out.end(),{double(c.version),1,double(c.slot),a.current});
    const auto append=[&](int slot,double value) { if (slot >= 0) { out[count]+=1; out.insert(out.end(),{double(slot),value}); } };
    append(c.velocity,a.velocity); append(c.finished,a.finished); append(c.timestamp,record.epoch);
    record.publish=!a.finished;
  }
}
Store& realmStore() { static Store store; return store; }
void apply(uint64_t owner, Command command) { realmStore().apply(owner,std::move(command),true); }
void retire(uint64_t owner) { realmStore().retire(owner); }
bool hasAny() { return realmStore().hasAny(); }
void reset() { realmStore().reset(); }
void step(double now) { realmStore().step(now); }
bool running() { return realmStore().running(); }
double value(int slot) { return realmStore().value(slot); }
void publish(std::vector<double>& out) { realmStore().publish(out); }
}
