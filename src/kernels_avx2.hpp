#pragma once

#include <cstddef>
#include <cstdint>

namespace cqe {

// Interface of kernels_avx2.cpp, the only file compiled with -mavx2. It takes raw pointers so that
// the file instantiates no std::span or other inline library code: the linker may keep any copy of
// an inline function, and an AVX2-encoded copy would then also run on the scalar path.
// `column` points to `size` values and `out` to at least `size` offsets. Same contract as the
// scalar kernels in cqe/kernels.hpp.
std::size_t select_range_avx2_raw(const std::int64_t* column, std::size_t size, std::int64_t lo,
                                  std::int64_t hi, std::uint32_t* out) noexcept;
std::size_t select_equals_avx2_raw(const std::int32_t* column, std::size_t size,
                                   std::int32_t value, std::uint32_t* out) noexcept;

}  // namespace cqe
