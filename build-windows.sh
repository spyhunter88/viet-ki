#!/usr/bin/env sh
set -eu

cd "$(dirname "$0")"

if [ -d build ]; then
  echo "Removing existing build/..."
  rm -rf build
fi

echo "Configuring Windows x64 Release build..."
cmake -B build -S . -A x64

echo "Building VietKi..."
cmake --build build --config Release

echo "Done: build/Release/VietKi.exe"
