#!/bin/zsh
set -e
cd "$(dirname "$0")"
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release -DCMAKE_POLICY_VERSION_MINIMUM=3.5 \
  -DCMAKE_CXX_FLAGS='-Wno-error=deprecated-literal-operator -Wno-error=deprecated-declarations'
cmake --build build --target aviactl -j4
exec python3 server.py
