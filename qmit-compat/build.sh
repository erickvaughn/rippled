#!/usr/bin/env bash
set -euo pipefail
export CC=clang CXX=clang++ CONAN_HOME="$PWD/.ci-conan"
export GIT_CONFIG_COUNT=1 GIT_CONFIG_KEY_0=safe.directory GIT_CONFIG_VALUE_0="$PWD"
pin=$(git rev-parse HEAD)
case "$pin" in
  5f17c293ab9a84bf7057388e1e1af7321a7593e3) ;;
  *) echo 'Unexpected source revision' >&2; exit 1 ;;
esac
test -z "$(git status --porcelain)"
cp /tmp/ValidatorRoster_test.cpp src/test/app/
git apply /tmp/compat.patch
clang-format --dry-run --Werror src/test/app/ValidatorRoster_test.cpp
mkdir -p evidence "$CONAN_HOME"
m=include/xrpl/protocol/detail/features.macro
cp "$m" evidence/original.macro
: # Test the stock rules.
cp "$m" evidence/supported.macro
git diff -- "$m" >evidence/support.patch
{
  echo "$pin"
  uname -m
  clang++ --version
  cmake --version
  ninja --version
  conan --version
  rustc --version
  cargo --version
  sha256sum conan.lock "$m"
} | tee evidence/toolchain.txt
./conan/init.sh
conan export external/lether
conan profile show --profile:all ci > evidence/profile.txt
conan install . --profile:all ci --build=missing --options:host='&:tests=True' --options:host='&:xrpld=True' --settings:all build_type=Release --conf:all tools.build:jobs=3 --format=json >evidence/graph.json
cmake -S . -B build -G Ninja -DCMAKE_TOOLCHAIN_FILE=build/generators/conan_toolchain.cmake -DCMAKE_BUILD_TYPE=Release -Dxrpld=ON -Dtests=ON -Dvalidator_keys=OFF
ninja -C build -j3 CMakeFiles/xrpld.dir/src/test/app/ValidatorRoster_test.cpp.o
cmake --build build --target xrpld --parallel 3
sha256sum build/xrpld | tee evidence/SHA256SUMS
build/xrpld --version | tee evidence/version.txt
cat /proc/cpuinfo | head -n 20 > evidence/cpu.txt || true
grep -E 'MemTotal' /proc/meminfo >>evidence/cpu.txt
nproc >>evidence/cpu.txt
status=0
for suite in ValidatorRoster; do
    build/xrpld --unittest="xrpl.app.$suite" --unittest-jobs=1 2>&1 | tee "evidence/$suite.log" || status=1
    grep -E '1 suite, [1-9][0-9]* cases, [1-9][0-9]* tests total, 0 failures' "evidence/$suite.log" || status=1
done
grep -F '1 suite, 4 cases,' evidence/ValidatorRoster.log || status=1
exit "$status"
