#!/bin/sh
# Builds gRPC (with its bundled protobuf, abseil, c-ares, re2, zlib and
# BoringSSL) from source and installs it into a prefix, /opt/grpc by default.
# gtstore/cmake/grpc.cmake looks in /opt/grpc, so nothing else needs setting.
#
#   sudo ./install-grpc.sh            # into /opt/grpc
#   ./install-grpc.sh "$HOME/grpc"    # any prefix; then build gtstore with
#                                     #   cmake -S . -B build -DCMAKE_PREFIX_PATH="$HOME/grpc"
#
# Needs the packages in apt-packages.txt (a C++17 compiler, cmake, git).
# Keep GRPC_VERSION equal to GTSTORE_GRPC_VERSION in gtstore/cmake/grpc.cmake.
set -eu

GRPC_VERSION=1.85.1
PREFIX=${1:-/opt/grpc}
JOBS=${JOBS:-$(getconf _NPROCESSORS_ONLN)}

if grep -qs "PACKAGE_VERSION \"$GRPC_VERSION\"" "$PREFIX/lib/cmake/grpc/gRPCConfigVersion.cmake"; then
    echo "gRPC $GRPC_VERSION is already installed in $PREFIX"
    exit 0
fi

WORK=$(mktemp -d)
trap 'rm -rf "$WORK"' EXIT

git clone --quiet --depth 1 --branch "v$GRPC_VERSION" \
    --recurse-submodules --shallow-submodules \
    https://github.com/grpc/grpc "$WORK/src"

cmake -S "$WORK/src" -B "$WORK/build" \
    -DCMAKE_BUILD_TYPE=Release \
    -DCMAKE_INSTALL_PREFIX="$PREFIX" \
    -DCMAKE_CXX_STANDARD=17 \
    -DgRPC_INSTALL=ON \
    -DgRPC_BUILD_TESTS=OFF \
    -DgRPC_BUILD_CSHARP_EXT=OFF \
    -DgRPC_BUILD_GRPC_CSHARP_PLUGIN=OFF \
    -DgRPC_BUILD_GRPC_NODE_PLUGIN=OFF \
    -DgRPC_BUILD_GRPC_OBJECTIVE_C_PLUGIN=OFF \
    -DgRPC_BUILD_GRPC_PHP_PLUGIN=OFF \
    -DgRPC_BUILD_GRPC_PYTHON_PLUGIN=OFF \
    -DgRPC_BUILD_GRPC_RUBY_PLUGIN=OFF
cmake --build "$WORK/build" -j "$JOBS"
cmake --install "$WORK/build"

echo "gRPC $GRPC_VERSION installed in $PREFIX"
