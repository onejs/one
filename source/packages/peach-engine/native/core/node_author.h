#ifndef PEACH_CORE_NODE_AUTHOR_H_
#define PEACH_CORE_NODE_AUTHOR_H_
#include "peach_core.h"
#include <array>
#include <cstdint>
#include <vector>
namespace peach_node_author {
constexpr int kStride=26;
enum Column { kHost=5,kParent,kChildren,kDriveInputs=13,kDriveQueued,kProps,kReactProps,
  kResolvedProps,kFabricProps,kRawStyle,kRoots,kMountParent,kNodeChildrenCount=24,kNodeChildrenData };
// 0 rows, 1 edges, 2 changed, 3 row count, 4 names, 5 name bytes, 6 input, 7 result,
// 8 command, 9 stride, 10 heads, 11 head count, 12 creation field groups;
// addresses as double(uintptr_t)
extern std::array<double,13> descriptor;
extern std::array<double,12> command;
extern std::array<double,5> result;
double* row(peach_node node);
void list(peach_node node,int column,const std::vector<uint32_t>& values);
void children(peach_node node,const std::vector<peach_node>& values);
void consumers(uint32_t input,const std::vector<uint32_t>& values);
void drop(peach_node node);
bool hasAny();
void reset();
void configure(const char* names,size_t bytes,int* input,const int* creationFields);
void execute(peach_node node,const double* command);
}
#endif
