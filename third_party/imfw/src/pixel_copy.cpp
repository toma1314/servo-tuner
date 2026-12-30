#include "detail/pixel_copy.h"

#include <algorithm>
#include <cstring>

namespace imfw::detail {

void CopyRows(const std::uint8_t* src, std::size_t srcStride, std::uint8_t* dst, std::size_t dstPitch,
              std::size_t rowBytes, int rows) noexcept {
    if (src == nullptr || dst == nullptr || rowBytes == 0 || rows <= 0) {
        return;
    }
    const std::size_t copyBytes = std::min({rowBytes, srcStride, dstPitch});
    for (int y = 0; y < rows; ++y) {
        std::memcpy(dst + static_cast<std::size_t>(y) * dstPitch, src + static_cast<std::size_t>(y) * srcStride,
                    copyBytes);
    }
}

void ExpandGray8ToRgba8(const std::uint8_t* src, std::size_t srcStride, std::uint8_t* dst, std::size_t dstPitch,
                        int width, int rows) noexcept {
    if (src == nullptr || dst == nullptr || width <= 0 || rows <= 0) {
        return;
    }
    const std::size_t w = static_cast<std::size_t>(width);
    if (srcStride < w || dstPitch < w * 4u) {
        return;
    }
    for (int y = 0; y < rows; ++y) {
        const std::uint8_t* sRow = src + static_cast<std::size_t>(y) * srcStride;
        std::uint8_t*       dRow = dst + static_cast<std::size_t>(y) * dstPitch;
        for (std::size_t x = 0; x < w; ++x) {
            const std::uint8_t v = sRow[x];
            dRow[x * 4u + 0u]    = v;
            dRow[x * 4u + 1u]    = v;
            dRow[x * 4u + 2u]    = v;
            dRow[x * 4u + 3u]    = 255u;
        }
    }
}

} // namespace imfw::detail
