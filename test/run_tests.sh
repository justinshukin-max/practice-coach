#!/bin/sh
# Builds and runs the offline tests for the coach logic (needs any C++20 compiler).
set -e
cd "$(dirname "$0")"
CXX=${CXX:-c++}
if ! $CXX -std=c++20 -O1 -g -Wall -Wextra -fsanitize=address,undefined -o /tmp/pcoach_tests test_core.cpp ../src/core/Core.cpp 2>/dev/null; then
    echo "(sanitizers not available, building without them)"
    $CXX -std=c++20 -O2 -Wall -Wextra -o /tmp/pcoach_tests test_core.cpp ../src/core/Core.cpp
fi
/tmp/pcoach_tests
