#pragma once

#include <cstdint>

// Minimal PNG writer: 8-bit RGBA, zlib "stored" blocks (no compression).
// Enough for engine screenshots and it keeps the project dependency-free.
bool png_write_rgba(const char* path, int width, int height, const unsigned char* rgba);
