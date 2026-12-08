#ifndef PEACH_REANIMATED_STORE_H_
#define PEACH_REANIMATED_STORE_H_
#include "reanimated_program.h"
#include <cstdint>
#include <map>
namespace peach_reanimated_program {
struct Command {
  int action = 0, slot = 0, version = 0, velocity = -1, finished = -1, timestamp = -1;
  double from = 0, revision = 0;
  Config animation;
};
class Store {
  struct Record {
    uint64_t owner = 0;
    Command command;
    std::shared_ptr<Animation> animation = std::make_shared<Animation>();
    std::vector<Command> pending;
    int readers = 0;
    bool publish = true, hasAnimation = false, sceneOwned = false;
    double epoch = NAN, revision = 0;
  };
  std::map<int,Record> records_;
 public:
  void apply(uint64_t owner, Command command, bool sceneOwned = false);
  void retain(const std::vector<int>& before, const std::vector<int>& after);
  void retire(uint64_t owner);
  bool hasAny() const { return !records_.empty(); }
  void reset();
  void step(double now);
  bool running();
  double value(int slot);
  void publish(std::vector<double>& out);
};
Store& realmStore();
bool readCommand(const double* words, size_t length, Command& out);
void apply(uint64_t owner, Command command);
void retire(uint64_t owner);
bool hasAny();
void reset();
void step(double now);
bool running();
double value(int slot);
void publish(std::vector<double>& out);
}
#endif
