#!/bin/sh
# Builds and runs the offline tests for the coach logic (needs any C++20 compiler).
set -e
cd "$(dirname "$0")"
CXX=${CXX:-c++}
SRC="test_core.cpp ../src/core/Core.cpp ../src/core/State.cpp ../src/core/Profile.cpp ../src/core/Analyze.cpp ../src/core/Plan.cpp ../src/core/Remix.cpp"
if ! $CXX -std=c++20 -O1 -g -Wall -Wextra -fsanitize=address,undefined -o /tmp/pcoach_tests $SRC 2>/dev/null; then
    echo "(sanitizers not available, building without them)"
    $CXX -std=c++20 -O2 -Wall -Wextra -o /tmp/pcoach_tests $SRC
fi
/tmp/pcoach_tests
