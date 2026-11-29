#include "cqe/kernels.hpp"

#include <cassert>
#include <cstdlib>

#ifdef CQE_HAVE_AVX2
#include "kernels_avx2.hpp"
#endif

namespace cqe {

// Both selection kernels write the current offset unconditionally and advance the output
// position by the match result, so the source has no data-dependent branch. This describes the
// source only; the generated machine code has not been inspected.

std::size_t select_range(std::span<const std::int64_t> column, std::int64_t lo, std::int64_t hi,
                         std::span<RowOffset> out) noexcept {
  assert(column.size() <= kMaxSelectableRows);
  assert(out.size() >= column.size());
  std::size_t k = 0;
  for (std::size_t i = 0; i < column.size(); ++i) {
    const std::int64_t v = column[i];
    out[k] = static_cast<RowOffset>(i);  // k <= i < column.size() <= out.size()
    k += static_cast<std::size_t>((lo <= v) & (v <= hi));
  }
  return k;
}

std::size_t select_equals(std::span<const std::int32_t> column, std::int32_t value,
                          std::span<RowOffset> out) noexcept {
  assert(column.size() <= kMaxSelectableRows);
  assert(out.size() >= column.size());
  std::size_t k = 0;
  for (std::size_t i = 0; i < column.size(); ++i) {
    out[k] = static_cast<RowOffset>(i);
    k += static_cast<std::size_t>(column[i] == value);
  }
  return k;
}

bool avx2_compiled() noexcept {
#ifdef CQE_HAVE_AVX2
  return true;
#else
  return false;
#endif
}

bool avx2_supported() noexcept {
#ifdef CQE_HAVE_AVX2
  static const bool supported = __builtin_cpu_supports("avx2");
  return supported;
#else
  return false;
#endif
}

#ifdef CQE_HAVE_AVX2
std::size_t select_range_avx2(std::span<const std::int64_t> column, std::int64_t lo,
                              std::int64_t hi, std::span<RowOffset> out) noexcept {
  assert(column.size() <= kMaxSelectableRows);
  assert(out.size() >= column.size());
  return select_range_avx2_raw(column.data(), column.size(), lo, hi, out.data());
}

std::size_t select_equals_avx2(std::span<const std::int32_t> column, std::int32_t value,
                               std::span<RowOffset> out) noexcept {
  assert(column.size() <= kMaxSelectableRows);
  assert(out.size() >= column.size());
  return select_equals_avx2_raw(column.data(), column.size(), value, out.data());
}
#else
std::size_t select_range_avx2(std::span<const std::int64_t>, std::int64_t, std::int64_t,
                              std::span<RowOffset>) noexcept {
  std::abort();
}

std::size_t select_equals_avx2(std::span<const std::int32_t>, std::int32_t,
                               std::span<RowOffset>) noexcept {
  std::abort();
}
#endif

std::size_t select_range(KernelSet set, std::span<const std::int64_t> column, std::int64_t lo,
                         std::int64_t hi, std::span<RowOffset> out) noexcept {
  return set == KernelSet::Avx2 ? select_range_avx2(column, lo, hi, out)
                                : select_range(column, lo, hi, out);
}

std::size_t select_equals(KernelSet set, std::span<const std::int32_t> column, std::int32_t value,
                          std::span<RowOffset> out) noexcept {
  return set == KernelSet::Avx2 ? select_equals_avx2(column, value, out)
                                : select_equals(column, value, out);
}

std::int64_t sum_selected(std::span<const std::int64_t> column,
                          std::span<const RowOffset> selection) noexcept {
  std::int64_t sum = 0;
  for (const RowOffset s : selection) {
    assert(s < column.size());
    sum += column[s];
  }
  return sum;
}

}  // namespace cqe
