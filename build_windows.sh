#!/bin/bash
set -e

# Build the Docker image
echo "Building Docker image..."
docker build -t tetris-windows-builder .

# Run the build inside the container
echo "Running build in Docker container..."
docker run --rm -v "$(pwd):/app" tetris-windows-builder /bin/bash -c "
    mkdir -p build/windows
    cd build/windows
    cmake -DCMAKE_TOOLCHAIN_FILE=/app/Toolchain-mingw.cmake -DCMAKE_BUILD_TYPE=Release ../..
    make -j\$(nproc)
"
echo "Build complete. Check build/windows/bin for the executable."
