#include "node_author.h"
#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <unordered_map>
namespace peach_node_author {
std::array<double,13> descriptor{};
std::array<double,12> command{};
std::array<double,5> result{};
namespace {
struct Link {
  uint32_t value=0, next=0;
  double serial=0;
};
static_assert(sizeof(Link)==16 && offsetof(Link,next)==4 && offsetof(Link,serial)==8);
std::vector<double> rows;
std::vector<Link> edges(1);
std::vector<uint32_t> heads,free;
double serial=0;
double pointer(const void* value) { return double(reinterpret_cast<uintptr_t>(value)); }
void publish() {
  descriptor[0]=pointer(rows.data()); descriptor[1]=pointer(edges.data());
  descriptor[7]=pointer(result.data()); descriptor[8]=pointer(command.data());
  descriptor[3]=rows.size()/kStride; descriptor[9]=kStride;
  descriptor[10]=pointer(heads.data()); descriptor[11]=heads.size();
}
uint32_t allocate() {
  if (free.empty()) { const uint32_t at=edges.size(); edges.emplace_back(); return at; }
  const uint32_t at=free.back(); free.pop_back(); return at;
}
uint32_t replace(uint32_t root,const std::vector<uint32_t>& values) {
  if (!root || root >= edges.size()) { root=allocate(); edges[root]={}; }
  std::unordered_map<uint32_t,std::vector<uint32_t>> previous;
  const size_t limit = edges.size();
  size_t steps = 0;
  for (uint32_t at=edges[root].value;at && at<edges.size() && steps<limit;at=edges[at].next,++steps)
    previous[edges[at].value].push_back(at);
  uint32_t first=0,last=0;
  for (uint32_t value : values) {
    uint32_t at;
    auto& held=previous[value];
    if (held.empty()) { at=allocate(); edges[at]={value,0,++serial}; }
    else { at=held.front(); held.erase(held.begin()); }
    edges[at].next=0;
    if (last) edges[last].next=at; else first=at;
    last=at;
  }
  for (const auto& [value,held] : previous) for (uint32_t at : held) free.push_back(at);
  edges[root]={first,0,++serial};
  publish(); return root;
}
void release(uint32_t root) {
  if (!root || root >= edges.size()) return;
  const size_t limit = edges.size();
  size_t steps = 0;
  for (uint32_t at=edges[root].value;at && at<edges.size() && steps<limit;++steps) {
    const uint32_t next=edges[at].next;
    free.push_back(at);
    at=next;
  }
  free.push_back(root);
}
}
double* row(peach_node node) {
  const size_t at=static_cast<uint32_t>(node)*kStride;
  if (rows.size()<at+kStride) { rows.resize(std::max(rows.size()*2,at+kStride)); publish(); }
  return rows.data()+at;
}
void list(peach_node node,int column,const std::vector<uint32_t>& values) {
  if (column < 0 || column >= kStride) return;
  const double rawRoot = row(node)[column];
  const uint32_t root = (std::isfinite(rawRoot) && rawRoot > 0 && rawRoot < edges.size())
      ? static_cast<uint32_t>(rawRoot) : 0u;
  if (values.empty()) {
    release(root);
    row(node)[column] = 0;
  } else {
    const auto next = replace(root, values);
    row(node)[column] = next;
  }
}
void children(peach_node node,const std::vector<peach_node>& values) {
  double* valuesRow=row(node);
  valuesRow[kNodeChildrenCount]=values.size();
  valuesRow[kNodeChildrenData]=pointer(values.data());
}
void consumers(uint32_t input,const std::vector<uint32_t>& values) {
  if (heads.size()<=input) heads.resize(input+1);
  if (values.empty()) { release(heads[input]); heads[input]=0; }
  else heads[input]=replace(heads[input],values);
  while (!heads.empty() && !heads.back()) heads.pop_back();
  publish();
}
void drop(peach_node node) {
  const size_t at = static_cast<uint32_t>(node) * kStride;
  if (at + kStride > rows.size()) return;
  double* valuesRow = rows.data() + at;
  if (std::isfinite(valuesRow[kDriveInputs]) && valuesRow[kDriveInputs] > 0 && valuesRow[kDriveInputs] < edges.size())
    release(static_cast<uint32_t>(valuesRow[kDriveInputs]));
  if (std::isfinite(valuesRow[kRoots]) && valuesRow[kRoots] > 0 && valuesRow[kRoots] < edges.size())
    release(static_cast<uint32_t>(valuesRow[kRoots]));
  std::fill_n(valuesRow, kStride, 0);
}
bool hasAny() { return !rows.empty(); }
void reset() { rows.clear(); edges.assign(1,{}); heads.clear(); free.clear(); serial=0; publish(); }
void configure(const char* names,size_t bytes,int* input,const int* creationFields) {
  descriptor[4]=pointer(names); descriptor[5]=bytes; descriptor[6]=pointer(input);
  descriptor[12]=pointer(creationFields);
  publish();
}
}
