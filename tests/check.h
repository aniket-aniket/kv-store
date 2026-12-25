#pragma once

#include <cstdlib>
#include <iostream>

// Unlike assert(), this still runs in release builds.
#define CHECK(condition)                                               \
  do {                                                                 \
    if (!(condition)) {                                                \
      std::cerr << __FILE__ << ":" << __LINE__                         \
                << ": check failed: " #condition << std::endl;         \
      std::exit(1);                                                    \
    }                                                                  \
  } while (false)
