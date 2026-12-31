#pragma once

extern "C" const double* peach_backdrop_policy(int operation, int slot, double query);
extern "C" int peach_backdrop_group_sample(int slot, double* out);
