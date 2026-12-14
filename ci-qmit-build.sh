#!/usr/bin/env bash
set -euo pipefail
export CC=clang CXX=clang++ CONAN_HOME="$PWD/.ci-conan"
export GIT_CONFIG_COUNT=1 GIT_CONFIG_KEY_0=safe.directory GIT_CONFIG_VALUE_0="$PWD"
pin=$(git rev-parse HEAD)
case "$pin" in
  1ef37de1ff87c237b3f1657e6a7f2d97d11b909d|5f17c293ab9a84bf7057388e1e1af7321a7593e3) ;;
  *) echo 'Unexpected source revision' >&2; exit 1 ;;
esac
test -z "$(git status --porcelain)"
mkdir -p evidence "$CONAN_HOME"
m=include/xrpl/protocol/detail/features.macro
cp "$m" evidence/original.macro
sed -i 's/Supported::No,/Supported::Yes,/g' "$m"
if grep -q 'Supported::No,' "$m"; then exit 1; fi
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
conan install . --profile:all ci --build=missing --options:host='&:tests=False' --options:host='&:xrpld=True' --settings:all build_type=Release --conf:all tools.build:jobs=3 --format=json >evidence/graph.json
cmake -S . -B build -G Ninja -DCMAKE_TOOLCHAIN_FILE=build/generators/conan_toolchain.cmake -DCMAKE_BUILD_TYPE=Release -Dxrpld=ON -Dtests=OFF -Dvalidator_keys=OFF
cmake --build build --target xrpld --parallel 3
sha256sum build/xrpld | tee evidence/SHA256SUMS
build/xrpld --version | tee evidence/version.txt
