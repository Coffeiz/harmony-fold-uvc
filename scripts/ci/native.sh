#!/usr/bin/env bash
set -euo pipefail

for project in packages/uvc-core packages/gl-shaders apps/uvc-probe-cli; do
  output="build/${project##*/}"
  cmake -S "$project" -B "$output" -DCMAKE_BUILD_TYPE=Release
  cmake --build "$output" --parallel
  if [[ "$project" == apps/* ]]; then
    "$output/uvc_probe_cli" --self-test
  else
    ctest --test-dir "$output" --no-tests=error --output-on-failure
  fi
done

clang++ -std=c++17 -O1 -g -pthread -fsanitize=address,undefined \
  -Ipackages/uvc-core/include packages/uvc-core/src/*.cpp packages/uvc-core/tests/*.cpp \
  -o build/uvc-sanitized
UBSAN_OPTIONS=halt_on_error=1 build/uvc-sanitized | tee build/sanitizer.log
grep -Eq '^([2][2-9]|[3-9][0-9]|[1-9][0-9]{2,}) tests run, 0 failed$' build/sanitizer.log
