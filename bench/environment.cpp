// Prints one JSON object describing the build and the machine: compiler, build flags, CPU,
// memory, kernel, OpenMP settings and AVX2 support. The git commit and dirty state are passed
// on the command line, because a value fixed at configure time would go stale.
#include <cstdint>
#include <cstdlib>
#include <fstream>
#include <initializer_list>
#include <iostream>
#include <optional>
#include <sstream>
#include <string>
#include <string_view>
#include <thread>

#include <sys/utsname.h>

#ifdef _OPENMP
#include <omp.h>
#endif

#include "cqe/kernels.hpp"

namespace {

#if defined(__clang__)
constexpr std::string_view kCompilerId = "Clang";
constexpr std::string_view kCompilerVersion = __clang_version__;
#elif defined(__GNUC__)
constexpr std::string_view kCompilerId = "GNU";
constexpr std::string_view kCompilerVersion = __VERSION__;
#endif
constexpr std::string_view kAvx2FlagNote = "-mavx2 applies only to src/kernels_avx2.cpp";

void write_string(std::string_view value) {
  constexpr char kHex[] = "0123456789abcdef";
  std::cout << '"';
  for (const char ch : value) {
    const auto byte = static_cast<unsigned char>(ch);
    if (ch == '"' || ch == '\\') {
      std::cout << '\\' << ch;
    } else if (byte < 0x20) {
      std::cout << "\\u00" << kHex[byte >> 4] << kHex[byte & 0xF];
    } else {
      std::cout << ch;
    }
  }
  std::cout << '"';
}

void write_optional_string(std::optional<std::string_view> value) {
  if (value) {
    write_string(*value);
  } else {
    std::cout << "null";
  }
}

std::string_view trim(std::string_view value) {
  const auto first = value.find_first_not_of(" \t");
  if (first == std::string_view::npos) {
    return {};
  }
  const auto last = value.find_last_not_of(" \t");
  return value.substr(first, last - first + 1);
}

std::optional<std::string> proc_value(const char* path, std::string_view key) {
  std::ifstream input(path);
  for (std::string line; std::getline(input, line);) {
    const auto colon = line.find(':');
    const std::string_view view(line);
    if (colon != std::string::npos && trim(view.substr(0, colon)) == key) {
      return std::string(trim(view.substr(colon + 1)));
    }
  }
  return std::nullopt;
}

void write_openmp() {
#ifdef _OPENMP
  std::cout << "{\"built\": true, \"max_threads\": " << omp_get_max_threads();
#else
  std::cout << "{\"built\": false, \"max_threads\": null";
#endif
  for (const char* name : {"OMP_NUM_THREADS", "OMP_PROC_BIND", "OMP_PLACES"}) {
    std::cout << ", ";
    write_string(name);
    std::cout << ": ";
    const char* setting = std::getenv(name);
    write_optional_string(setting ? std::optional<std::string_view>{setting} : std::nullopt);
  }
  std::cout << '}';
}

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

  const auto cpu_model = proc_value("/proc/cpuinfo", "model name");
  const auto mem_total = proc_value("/proc/meminfo", "MemTotal");
  std::istringstream memory(mem_total.value_or(""));
  std::uint64_t total_kib = 0;
  utsname kernel{};
  const std::optional<std::string_view> kernel_release =
      uname(&kernel) == 0 ? std::optional<std::string_view>{kernel.release} : std::nullopt;
  const auto release = kernel_release.value_or("");
  const bool wsl2 = release.find("microsoft") != std::string_view::npos ||
                    release.find("WSL2") != std::string_view::npos;
  const bool avx2_built = cqe::avx2_compiled();

  std::cout << std::boolalpha << "{\n  \"compiler\": {\"id\": ";
  write_string(kCompilerId);
  std::cout << ", \"version\": ";
  write_string(kCompilerVersion);
  std::cout << "},\n  \"build_type\": ";
  write_string(CQE_ENV_BUILD_TYPE);
  std::cout << ",\n  \"cxx_flags\": ";
  write_string(CQE_ENV_CXX_FLAGS);
  std::cout << ",\n  \"cxx_flags_note\": ";
  write_optional_string(avx2_built ? std::optional{kAvx2FlagNote} : std::nullopt);
  std::cout << ",\n  \"lto\": " << (CQE_ENV_LTO != 0) << ",\n  \"cpu_model\": ";
  write_optional_string(cpu_model);
  std::cout << ",\n  \"logical_cores\": " << std::thread::hardware_concurrency()
            << ",\n  \"mem_total_kib\": ";
  if (memory >> total_kib) {
    std::cout << total_kib;
  } else {
    std::cout << "null";
  }
  std::cout << ",\n  \"kernel_release\": ";
  write_optional_string(kernel_release);
  std::cout << ",\n  \"wsl2\": " << wsl2 << ",\n  \"openmp\": ";
  write_openmp();
  std::cout << ",\n  \"avx2_compiled\": " << avx2_built
            << ",\n  \"avx2_supported\": " << cqe::avx2_supported() << ",\n  \"git_commit\": ";
  write_optional_string(git_commit);
  std::cout << ",\n  \"git_dirty\": ";
  if (git_dirty) {
    std::cout << *git_dirty;
  } else {
    std::cout << "null";
  }
  std::cout << "\n}\n";
}
