#include "environment_record.hpp"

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

void write_string(std::ostream& out, std::string_view value) {
  constexpr char kHex[] = "0123456789abcdef";
  out << '"';
  for (const char ch : value) {
    const auto byte = static_cast<unsigned char>(ch);
    if (ch == '"' || ch == '\\') {
      out << '\\' << ch;
    } else if (byte < 0x20) {
      out << "\\u00" << kHex[byte >> 4] << kHex[byte & 0xF];
    } else {
      out << ch;
    }
  }
  out << '"';
}

void write_optional_string(std::ostream& out, std::optional<std::string_view> value) {
  if (value) {
    write_string(out, *value);
  } else {
    out << "null";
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

void write_openmp(std::ostream& out) {
#ifdef _OPENMP
  out << "{\"built\": true, \"max_threads\": " << omp_get_max_threads();
#else
  out << "{\"built\": false, \"max_threads\": null";
#endif
  for (const char* name : {"OMP_NUM_THREADS", "OMP_PROC_BIND", "OMP_PLACES"}) {
    out << ", ";
    write_string(out, name);
    out << ": ";
    const char* setting = std::getenv(name);
    write_optional_string(out, setting ? std::optional<std::string_view>{setting} : std::nullopt);
  }
  out << '}';
}

}  // namespace

namespace cqe::bench {

void write_environment(std::ostream& out, std::optional<std::string_view> git_commit,
                       std::optional<bool> git_dirty, std::span<char* const> argv) {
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

  out << std::boolalpha << "{\n  \"compiler\": {\"id\": ";
  write_string(out, kCompilerId);
  out << ", \"version\": ";
  write_string(out, kCompilerVersion);
  out << "},\n  \"build_type\": ";
  write_string(out, CQE_ENV_BUILD_TYPE);
  out << ",\n  \"cxx_flags\": ";
  write_string(out, CQE_ENV_CXX_FLAGS);
  out << ",\n  \"cxx_flags_note\": ";
  write_optional_string(out, avx2_built ? std::optional{kAvx2FlagNote} : std::nullopt);
  out << ",\n  \"lto\": " << (CQE_ENV_LTO != 0) << ",\n  \"cpu_model\": ";
  write_optional_string(out, cpu_model);
  out << ",\n  \"logical_cores\": " << std::thread::hardware_concurrency()
            << ",\n  \"mem_total_kib\": ";
  if (memory >> total_kib) {
    out << total_kib;
  } else {
    out << "null";
  }
  out << ",\n  \"kernel_release\": ";
  write_optional_string(out, kernel_release);
  out << ",\n  \"wsl2\": " << wsl2 << ",\n  \"openmp\": ";
  write_openmp(out);
  out << ",\n  \"avx2_compiled\": " << avx2_built
            << ",\n  \"avx2_supported\": " << cqe::avx2_supported() << ",\n  \"git_commit\": ";
  write_optional_string(out, git_commit);
  out << ",\n  \"git_dirty\": ";
  if (git_dirty) {
    out << *git_dirty;
  } else {
    out << "null";
  }
  if (!argv.empty()) {
    out << ",\n  \"command_line\": [";
    for (std::size_t i = 0; i < argv.size(); ++i) {
      if (i != 0) {
        out << ", ";
      }
      write_string(out, argv[i]);
    }
    out << "],\n  \"omp_dynamic\": ";
    const char* dynamic = std::getenv("OMP_DYNAMIC");
    write_optional_string(out, dynamic ? std::optional<std::string_view>{dynamic} : std::nullopt);
  }
  out << "\n}\n";
}

}  // namespace cqe::bench
