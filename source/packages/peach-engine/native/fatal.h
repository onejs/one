#ifndef PEACH_FATAL_H_
#define PEACH_FATAL_H_

// a broken native invariant: it names itself on stderr, which the worker's
// console shows, before the abort that ends the module

#include <cstdio>
#include <cstdlib>

[[noreturn]] inline void peach_fatal(const char* what) {
    std::fputs("peach native: ", stderr);
    std::fputs(what, stderr);
    std::fputc('\n', stderr);
    std::abort();
}

#endif  // PEACH_FATAL_H_
