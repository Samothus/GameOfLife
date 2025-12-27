#include <cuda_runtime.h>
#include "device_launch_parameters.h"
#include <iostream>

__global__ void updateKernel(bool* world, bool* nextWorld, int width, int height) {
    int x = blockIdx.x * blockDim.x + threadIdx.x;
    int y = blockIdx.y * blockDim.y + threadIdx.y;

    if (x >= width || y >= height) return;

    int neighbors = 0;
    for (int dy = -1; dy <= 1; dy++)
        for (int dx = -1; dx <= 1; dx++)
            if (dx != 0 || dy != 0) {
                int nx = x + dx;
                int ny = y + dy;
                if (nx >= 0 && nx < width && ny >= 0 && ny < height)
                    neighbors += world[ny * width + nx];
            }

    bool alive = world[y * width + x];
    nextWorld[y * width + x] = (alive && (neighbors == 2 || neighbors == 3)) || (!alive && neighbors == 3);
}

// Host-Funktion, die im .cpp aufgerufen wird
extern "C" void runKernel(bool* d_world, bool* d_nextWorld, int width, int height) {
    dim3 block(16, 16);
    dim3 grid((width + block.x - 1) / block.x, (height + block.y - 1) / block.y);
    updateKernel << <grid, block >> > (d_world, d_nextWorld, width, height);
    cudaDeviceSynchronize();
}