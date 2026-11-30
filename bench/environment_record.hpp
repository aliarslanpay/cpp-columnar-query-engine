#pragma once

#include <iosfwd>
#include <optional>
#include <span>
#include <string_view>

namespace cqe::bench {

// A benchmark supplies its argv to also record the invocation and the raw OMP_DYNAMIC setting.
void write_environment(std::ostream& out, std::optional<std::string_view> git_commit,
                       std::optional<bool> git_dirty, std::span<char* const> argv = {});

}  // namespace cqe::bench
