// Prints one JSON object describing the build and the machine: compiler, build flags, CPU,
// memory, kernel, OpenMP settings and AVX2 support. The git commit and dirty state are passed
// on the command line, because a value fixed at configure time would go stale.
#include <iostream>

#include "environment_record.hpp"

namespace {

int usage() {
  std::cerr << "Usage: cqe_environment [--git-commit <hash>] [--git-dirty <true|false>]\n";
  return 2;
}

}  // namespace

int main(int argc, char* argv[]) {
  std::optional<std::string_view> git_commit;
  std::optional<bool> git_dirty;
  for (int i = 1; i < argc; i += 2) {
    if (i + 1 == argc) {
      return usage();
    }
    const std::string_view arg(argv[i]);
    const std::string_view value(argv[i + 1]);
    if (arg == "--git-commit" && !git_commit) {
      git_commit = value;
    } else if (arg == "--git-dirty" && !git_dirty && (value == "true" || value == "false")) {
      git_dirty = value == "true";
    } else {
      return usage();
    }
  }

  cqe::bench::write_environment(std::cout, git_commit, git_dirty);
}
