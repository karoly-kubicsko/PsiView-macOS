#include <zlib.h>

#include <array>
#include <cstdlib>
#include <stdexcept>

#include "psiview/writers.h"

namespace psiview {

namespace {

void put(std::string& out, std::uint32_t x) {
    for (int shift = 24; shift >= 0; shift -= 8) out += static_cast<char>(x >> shift & 255);
}

void chunk(std::string& out, const std::string& name, const std::string& data) {
    put(out, static_cast<std::uint32_t>(data.size()));
    const std::string content = name + data;
    out += content;
    put(out, static_cast<std::uint32_t>(crc32(0, reinterpret_cast<const Bytef*>(content.data()), static_cast<uInt>(content.size()))));
}

}  // namespace

std::string deflated(const std::string& data) {
    uLongf size = compressBound(static_cast<uLong>(data.size()));
    std::string out(size, '\0');
    if (compress2(reinterpret_cast<Bytef*>(out.data()), &size, reinterpret_cast<const Bytef*>(data.data()), static_cast<uLong>(data.size()), 6) != Z_OK) throw std::bad_alloc();
    out.resize(size);
    return out;
}

std::string base64(const std::string& data) {
    static const char digits[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    std::string out;
    out.reserve(data.size() / 3 * 4 + 4);
    for (std::size_t i = 0; i < data.size(); i += 3) {
        unsigned bits = 0;
        for (std::size_t k = 0; k < 3; ++k) bits = bits << 8 | (i + k < data.size() ? static_cast<unsigned char>(data[i + k]) : 0u);
        for (std::size_t k = 0; k < 4; ++k) out += i + k > data.size() ? '=' : digits[bits >> (18 - 6 * k) & 63];
    }
    return out;
}

std::string write_png(const Image& im, double dots_per_inch) {
    const std::size_t width = static_cast<std::size_t>(im.width), height = static_cast<std::size_t>(im.height);
    bool opaque = true;
    for (std::size_t k = 3; k < im.rgba.size() && opaque; k += 4) opaque = im.rgba[k] == 255;
    const std::size_t n = opaque ? 3 : 4, row = n * width;
    // every row as the difference to the pixels beside or above it, whichever is smallest
    std::string data;
    data.reserve((row + 1) * height);
    std::vector<std::uint8_t> before(row, 0), now(row);
    std::array<std::string, 5> filtered;
    for (std::size_t y = 0; y < height; ++y) {
        const std::uint8_t* p = &im.rgba[4 * y * width];
        for (std::size_t x = 0; x < width; ++x)
            for (std::size_t c = 0; c < n; ++c) now[n * x + c] = p[4 * x + c];
        std::size_t best = 0;
        long least = -1;
        for (std::size_t f = 0; f < 5; ++f) {
            std::string& s = filtered[f];
            s.assign(1, static_cast<char>(f));
            long sum = 0;
            for (std::size_t k = 0; k < row; ++k) {
                const int a = k >= n ? now[k - n] : 0, b = before[k], c = k >= n ? before[k - n] : 0;
                const int pa = std::abs(b - c), pb = std::abs(a - c), pc = std::abs(a + b - 2 * c);
                const int guess = f == 0 ? 0 : (f == 1 ? a : (f == 2 ? b : (f == 3 ? (a + b) / 2 : (pa <= pb && pa <= pc ? a : (pb <= pc ? b : c)))));
                const std::uint8_t d = static_cast<std::uint8_t>(now[k] - guess);
                s += static_cast<char>(d);
                sum += std::min<int>(d, 256 - d);
            }
            if (least < 0 || sum < least) {
                least = sum;
                best = f;
            }
        }
        data += filtered[best];
        std::swap(before, now);
    }
    std::string out = "\x89PNG\r\n\x1a\n", header, density;
    put(header, static_cast<std::uint32_t>(im.width));
    put(header, static_cast<std::uint32_t>(im.height));
    header += {8, static_cast<char>(opaque ? 2 : 6), 0, 0, 0};
    chunk(out, "IHDR", header);
    chunk(out, "sRGB", std::string(1, '\0'));
    const std::uint32_t per_metre = static_cast<std::uint32_t>(dots_per_inch / 0.0254 + 0.5);
    put(density, per_metre);
    put(density, per_metre);
    chunk(out, "pHYs", density + '\1');
    chunk(out, "tEXt", std::string("Software\0PsiView " PSIVIEW_VERSION, sizeof("Software\0PsiView " PSIVIEW_VERSION) - 1));
    chunk(out, "IDAT", deflated(data));
    chunk(out, "IEND", "");
    return out;
}

}  // namespace psiview
