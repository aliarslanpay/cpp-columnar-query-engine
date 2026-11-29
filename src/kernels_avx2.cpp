#include "kernels_avx2.hpp"

#include <cstddef>
#include <cstdint>
#include <immintrin.h>

namespace cqe {
namespace {

// kLanes[m] lists the lanes whose bit is set in the 4-bit match mask m, in ascending order; the
// unused trailing entries are 0 and get overwritten by the next store or ignored.
alignas(16) constexpr std::uint32_t kLanes[16][4] = {
    {0, 0, 0, 0}, {0, 0, 0, 0}, {1, 0, 0, 0}, {0, 1, 0, 0},
    {2, 0, 0, 0}, {0, 2, 0, 0}, {1, 2, 0, 0}, {0, 1, 2, 0},
    {3, 0, 0, 0}, {0, 3, 0, 0}, {1, 3, 0, 0}, {0, 1, 3, 0},
    {2, 3, 0, 0}, {0, 2, 3, 0}, {1, 2, 3, 0}, {0, 1, 2, 3},
};

void compact(unsigned mask, std::size_t base, std::uint32_t* out, std::size_t& k) noexcept {
  const __m128i lanes = _mm_load_si128(reinterpret_cast<const __m128i*>(kLanes[mask]));
  const __m128i offsets = _mm_add_epi32(_mm_set1_epi32(static_cast<std::int32_t>(base)), lanes);
  // k <= base, the number of lanes already processed. This group has four more
  // rows, so k + 3 <= base + 3 < size, including for the high nibble of equality.
  _mm_storeu_si128(reinterpret_cast<__m128i*>(out + k), offsets);
  k += static_cast<std::size_t>(__builtin_popcount(mask));
}

}  // namespace

std::size_t select_range_avx2_raw(const std::int64_t* column, std::size_t size, std::int64_t lo,
                                  std::int64_t hi, std::uint32_t* out) noexcept {
  const __m256i lower = _mm256_set1_epi64x(lo);
  const __m256i upper = _mm256_set1_epi64x(hi);
  std::size_t k = 0;
  std::size_t i = 0;
  for (; size - i >= 4; i += 4) {
    const __m256i values = _mm256_loadu_si256(reinterpret_cast<const __m256i*>(column + i));
    const __m256i outside =
        _mm256_or_si256(_mm256_cmpgt_epi64(lower, values), _mm256_cmpgt_epi64(values, upper));
    const unsigned mask = ~static_cast<unsigned>(_mm256_movemask_pd(_mm256_castsi256_pd(outside)));
    compact(mask & 0xFU, i, out, k);
  }
  for (; i < size; ++i) {
    if (lo <= column[i] && column[i] <= hi) {
      out[k++] = static_cast<std::uint32_t>(i);
    }
  }
  return k;
}

std::size_t select_equals_avx2_raw(const std::int32_t* column, std::size_t size,
                                   std::int32_t value, std::uint32_t* out) noexcept {
  const __m256i target = _mm256_set1_epi32(value);
  std::size_t k = 0;
  std::size_t i = 0;
  for (; size - i >= 8; i += 8) {
    const __m256i values = _mm256_loadu_si256(reinterpret_cast<const __m256i*>(column + i));
    const __m256i matches = _mm256_cmpeq_epi32(values, target);
    const unsigned mask = static_cast<unsigned>(_mm256_movemask_ps(_mm256_castsi256_ps(matches)));
    compact(mask & 0xFU, i, out, k);
    compact(mask >> 4, i + 4, out, k);
  }
  for (; i < size; ++i) {
    if (column[i] == value) {
      out[k++] = static_cast<std::uint32_t>(i);
    }
  }
  return k;
}

}  // namespace cqe
