#include "png.hpp"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

namespace {

uint32_t crc32_of(const unsigned char* data, size_t len, uint32_t crc = 0xFFFFFFFFu) {
    static uint32_t table[256];
    static bool ready = false;
    if (!ready) {
        for (uint32_t n = 0; n < 256; ++n) {
            uint32_t c = n;
            for (int k = 0; k < 8; ++k) c = (c & 1) ? (0xEDB88320u ^ (c >> 1)) : (c >> 1);
            table[n] = c;
        }
        ready = true;
    }
    for (size_t i = 0; i < len; ++i) crc = table[(crc ^ data[i]) & 0xFF] ^ (crc >> 8);
    return crc;
}

void put_u32(std::vector<unsigned char>& v, uint32_t x) {
    v.push_back(static_cast<unsigned char>((x >> 24) & 0xFF));
    v.push_back(static_cast<unsigned char>((x >> 16) & 0xFF));
    v.push_back(static_cast<unsigned char>((x >> 8) & 0xFF));
    v.push_back(static_cast<unsigned char>(x & 0xFF));
}

void write_chunk(FILE* f, const char type[4], const std::vector<unsigned char>& data) {
    std::vector<unsigned char> crc_input;
    crc_input.reserve(4 + data.size());
    crc_input.insert(crc_input.end(), type, type + 4);
    crc_input.insert(crc_input.end(), data.begin(), data.end());
    const uint32_t crc = crc32_of(crc_input.data(), crc_input.size()) ^ 0xFFFFFFFFu;

    std::vector<unsigned char> len;
    put_u32(len, static_cast<uint32_t>(data.size()));
    std::fwrite(len.data(), 1, len.size(), f);
    std::fwrite(type, 1, 4, f);
    if (!data.empty()) std::fwrite(data.data(), 1, data.size(), f);
    std::vector<unsigned char> crc_bytes;
    put_u32(crc_bytes, crc);
    std::fwrite(crc_bytes.data(), 1, crc_bytes.size(), f);
}

}  // namespace

bool png_write_rgba(const char* path, int width, int height, const unsigned char* rgba) {
    if (width <= 0 || height <= 0) return false;

    // raw scanlines with filter byte 0
    const size_t stride = static_cast<size_t>(width) * 4;
    std::vector<unsigned char> raw;
    raw.reserve((stride + 1) * static_cast<size_t>(height));
    for (int y = 0; y < height; ++y) {
        raw.push_back(0);
        raw.insert(raw.end(), rgba + static_cast<size_t>(y) * stride,
                   rgba + static_cast<size_t>(y + 1) * stride);
    }

    // adler32 of the raw data
    uint32_t a = 1, b = 0;
    for (unsigned char c : raw) {
        a = (a + c) % 65521u;
        b = (b + a) % 65521u;
    }
    const uint32_t adler = (b << 16) | a;

    // zlib stream with stored deflate blocks
    std::vector<unsigned char> z;
    z.push_back(0x78);
    z.push_back(0x01);
    size_t pos = 0;
    while (pos < raw.size()) {
        const size_t chunk = std::min<size_t>(65535, raw.size() - pos);
        const bool last = (pos + chunk) >= raw.size();
        z.push_back(last ? 0x01 : 0x00);
        z.push_back(static_cast<unsigned char>(chunk & 0xFF));
        z.push_back(static_cast<unsigned char>((chunk >> 8) & 0xFF));
        const unsigned short nlen = static_cast<unsigned short>(~chunk & 0xFFFF);
        z.push_back(static_cast<unsigned char>(nlen & 0xFF));
        z.push_back(static_cast<unsigned char>((nlen >> 8) & 0xFF));
        z.insert(z.end(), raw.begin() + pos, raw.begin() + pos + chunk);
        pos += chunk;
    }
    put_u32(z, adler);

    FILE* f = std::fopen(path, "wb");
    if (!f) return false;
    static const unsigned char sig[8] = {0x89, 'P', 'N', 'G', 0x0D, 0x0A, 0x1A, 0x0A};
    std::fwrite(sig, 1, 8, f);

    std::vector<unsigned char> ihdr;
    put_u32(ihdr, static_cast<uint32_t>(width));
    put_u32(ihdr, static_cast<uint32_t>(height));
    ihdr.push_back(8);  // bit depth
    ihdr.push_back(6);  // colour type: RGBA
    ihdr.push_back(0);  // deflate
    ihdr.push_back(0);  // adaptive filtering
    ihdr.push_back(0);  // no interlace
    write_chunk(f, "IHDR", ihdr);
    write_chunk(f, "IDAT", z);
    write_chunk(f, "IEND", {});

    std::fclose(f);
    return true;
}
