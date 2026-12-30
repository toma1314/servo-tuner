#pragma once

#include <cstddef>
#include <cstdint>

namespace imfw::detail {

void CopyRows(const std::uint8_t* src, std::size_t srcStride, std::uint8_t* dst, std::size_t dstPitch,
              std::size_t rowBytes, int rows) noexcept;

void ExpandGray8ToRgba8(const std::uint8_t* src, std::size_t srcStride, std::uint8_t* dst, std::size_t dstPitch,
                        int width, int rows) noexcept;

} // namespace imfw::detail
