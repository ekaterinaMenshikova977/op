#include "support.h"

#include <algorithm>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <ios>
#include <string>
#include <vector>

#ifndef _WIN32
#include <sys/wait.h>
#include <unistd.h>
#endif

namespace support {

namespace {

struct Hint {
  const char* prefix;
  const char* text;
};

// Порядок важен: более длинные префиксы идут первыми.
const Hint kHints[] = {
    {"L0Hamming", "lib/hamming.cpp, сломанная функция названа выше"},
    {"L0Args", "lib/arg_parser.cpp, сломанная функция названа выше"},
    {"L0Storage", "lib/storage.cpp, сломанная функция названа выше"},
    {"L1Hamming", "lib/hamming.cpp (кодек целиком: EncodeNibble, DecodeNibble)"},
    {"L2Format",
     "lib/storage.cpp (байты архива: WriteArchive, WriteHeader, WriteSize, "
     "EncodeFile, WriteByte)"},
    {"L3Args", "lib/arg_parser.cpp (ParseArgs, GetAction, CheckOptions, SetArchive)"},
    {"L4Storage",
     "lib/storage.cpp (операции: Run, WriteArchive, ReadArchive, CopyEntries, "
     "AddFiles, SkipData, CopyData)"},
    {"L5Cli", "bin/main.cpp (коды возврата и тексты в stderr)"},
};

std::string ReadWholeFile(const std::filesystem::path& path) {
  std::ifstream input(path, std::ios::binary);
  std::string text;
  char buffer[4096];
  while (input.read(buffer, sizeof(buffer)) || input.gcount() > 0) {
    text.append(buffer, static_cast<std::uint64_t>(input.gcount()));
  }
  return text;
}

std::string Quote(const std::string& text) {
  return "\"" + text + "\"";
}

std::uint64_t GetPid() {
#ifdef _WIN32
  return 0;
#else
  return static_cast<std::uint64_t>(getpid());
#endif
}

}  // namespace

std::string HintFor(const std::string& test_suite_name) {
  for (std::uint64_t index = 0; index < sizeof(kHints) / sizeof(kHints[0]);
       ++index) {
    const std::string prefix = kHints[index].prefix;
    if (test_suite_name.compare(0, prefix.size(), prefix) == 0) {
      return kHints[index].text;
    }
  }
  return "";
}

bool FastMode() {
  const char* value = std::getenv("HAMARC_TEST_BUDGET");
  return value != nullptr && std::string(value) == "fast";
}

std::vector<std::uint64_t> Sweep(std::uint64_t total,
                                 std::uint64_t fast_samples) {
  std::vector<std::uint64_t> result;
  if (total == 0) {
    return result;
  }
  if (!FastMode() || total <= fast_samples) {
    for (std::uint64_t index = 0; index < total; ++index) {
      result.push_back(index);
    }
    return result;
  }
  for (std::uint64_t index = 0; index < fast_samples; ++index) {
    result.push_back(index * total / fast_samples);
  }
  return result;
}

std::vector<std::uint64_t> Pick(std::uint64_t total, std::uint64_t full_samples,
                                std::uint64_t fast_samples) {
  const std::uint64_t samples = FastMode() ? fast_samples : full_samples;
  std::vector<std::uint64_t> result;
  if (total == 0 || samples == 0) {
    return result;
  }
  if (total <= samples) {
    for (std::uint64_t index = 0; index < total; ++index) {
      result.push_back(index);
    }
    return result;
  }
  for (std::uint64_t index = 0; index < samples; ++index) {
    result.push_back(index * total / samples);
  }
  return result;
}

std::uint64_t Scale(std::uint64_t full_value, std::uint64_t fast_value) {
  return FastMode() ? fast_value : full_value;
}

ref::Bytes Pattern(std::uint64_t size, std::uint32_t seed) {
  ref::Bytes bytes(size, 0);
  std::uint32_t state = seed * 2654435761u + 1013904223u;
  for (std::uint64_t index = 0; index < size; ++index) {
    state = state * 1664525u + 1013904223u;
    bytes[index] = static_cast<char>((state >> 16) & 0xFFu);
  }
  return bytes;
}

ref::Bytes Repeat(unsigned char byte, std::uint64_t size) {
  return ref::Bytes(size, static_cast<char>(byte));
}

ref::Bytes AllByteValues() {
  ref::Bytes bytes(256, 0);
  for (std::uint64_t index = 0; index < 256; ++index) {
    bytes[index] = static_cast<char>(index);
  }
  return bytes;
}

void FlipBit(ref::Bytes& bytes, std::uint64_t bit_index) {
  unsigned char byte = static_cast<unsigned char>(bytes[bit_index / 8]);
  byte ^= static_cast<unsigned char>(1u << (bit_index % 8));
  bytes[bit_index / 8] = static_cast<char>(byte);
}

void FlipBitInFile(const std::filesystem::path& path, std::uint64_t bit_index) {
  ref::Bytes bytes = ReadFile(path);
  FlipBit(bytes, bit_index);
  WriteFile(path, bytes);
}

std::uint64_t FileBits(const std::filesystem::path& path) {
  return std::filesystem::file_size(path) * 8;
}

void WriteFile(const std::filesystem::path& path, const ref::Bytes& bytes) {
  std::ofstream output(path, std::ios::binary | std::ios::trunc);
  if (!bytes.empty()) {
    output.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
  }
}

void WriteText(const std::filesystem::path& path, const std::string& text) {
  WriteFile(path, ref::FromString(text));
}

ref::Bytes ReadFile(const std::filesystem::path& path) {
  std::ifstream input(path, std::ios::binary);
  ref::Bytes bytes;
  char buffer[4096];
  while (input.read(buffer, sizeof(buffer)) || input.gcount() > 0) {
    bytes.insert(bytes.end(), buffer, buffer + input.gcount());
  }
  return bytes;
}

bool FilesEqual(const std::filesystem::path& left,
                const std::filesystem::path& right) {
  if (!std::filesystem::exists(left) || !std::filesystem::exists(right)) {
    return false;
  }
  return ReadFile(left) == ReadFile(right);
}

std::string Hex(char byte) {
  const char* digits = "0123456789abcdef";
  const unsigned char value = static_cast<unsigned char>(byte);
  std::string text = "0x";
  text += digits[value >> 4];
  text += digits[value & 0x0Fu];
  return text;
}

std::string Describe(const ref::Bytes& bytes, std::uint64_t limit) {
  const char* digits = "0123456789abcdef";
  std::string text;
  for (std::uint64_t index = 0; index < bytes.size() && index < limit; ++index) {
    const unsigned char byte = static_cast<unsigned char>(bytes[index]);
    text += digits[byte >> 4];
    text += digits[byte & 0x0Fu];
    text += ' ';
  }
  if (bytes.size() > limit) {
    text += "...";
  }
  return text;
}

std::string Bits(std::uint8_t word) {
  std::string text;
  for (int position = 8; position >= 1; --position) {
    text += (((word >> (position - 1)) & 1u) != 0) ? '1' : '0';
  }
  return text;
}

namespace {

std::uint64_t FirstDifference(const ref::Bytes& actual,
                              const ref::Bytes& expected) {
  std::uint64_t index = 0;
  while (index < actual.size() && index < expected.size() &&
         actual[index] == expected[index]) {
    ++index;
  }
  return index;
}

void AddNeighbourhood(::testing::AssertionResult& failure,
                      const ref::Bytes& actual, const ref::Bytes& expected,
                      std::uint64_t first) {
  const std::uint64_t from = first > 8 ? first - 8 : 0;
  ref::Bytes actual_tail(
      actual.begin() + static_cast<std::ptrdiff_t>(std::min<std::uint64_t>(
                           from, actual.size())),
      actual.end());
  ref::Bytes expected_tail(
      expected.begin() + static_cast<std::ptrdiff_t>(std::min<std::uint64_t>(
                             from, expected.size())),
      expected.end());
  failure << "\n  получено : " << Describe(actual_tail, 24)
          << "\n  ожидалось: " << Describe(expected_tail, 24);
}

}  // namespace

::testing::AssertionResult BytesEqual(const ref::Bytes& actual,
                                      const ref::Bytes& expected) {
  if (actual == expected) {
    return ::testing::AssertionSuccess();
  }
  ::testing::AssertionResult failure = ::testing::AssertionFailure();
  if (actual.size() != expected.size()) {
    failure << "размер " << actual.size() << ", ожидался " << expected.size()
            << "; ";
  }
  const std::uint64_t first = FirstDifference(actual, expected);
  failure << "первое расхождение в байте " << first;
  if (first < actual.size() && first < expected.size()) {
    failure << ": получено " << Hex(actual[first]) << ", ожидалось "
            << Hex(expected[first]);
  }
  AddNeighbourhood(failure, actual, expected, first);
  return failure;
}

::testing::AssertionResult ArchiveEqual(const ref::Bytes& actual,
                                        const ref::Bytes& expected,
                                        const std::vector<ref::Item>& items) {
  if (actual == expected) {
    return ::testing::AssertionSuccess();
  }
  ::testing::AssertionResult failure = ::testing::AssertionFailure();
  failure << "байты архива не совпали с эталоном";
  if (actual.size() != expected.size()) {
    failure << "; размер " << actual.size() << ", ожидался " << expected.size();
  }
  const std::uint64_t first = FirstDifference(actual, expected);
  const std::vector<ref::Region> regions = ref::ArchiveRegions(items);
  failure << "\n  первое расхождение в байте " << first << " — это "
          << ref::RegionAt(regions, first);
  if (first < actual.size() && first < expected.size()) {
    failure << "\n  получено слово " << Hex(actual[first]) << " ("
            << Bits(static_cast<std::uint8_t>(actual[first]))
            << "), ожидалось " << Hex(expected[first]) << " ("
            << Bits(static_cast<std::uint8_t>(expected[first])) << ")";
  }
  AddNeighbourhood(failure, actual, expected, first);
  return failure;
}

::testing::AssertionResult WordEqual(std::uint8_t actual, std::uint8_t expected,
                                     const std::string& what) {
  if (actual == expected) {
    return ::testing::AssertionSuccess();
  }
  ::testing::AssertionResult failure = ::testing::AssertionFailure();
  failure << what << ": получено слово " << Hex(static_cast<char>(actual))
          << " (" << Bits(actual) << "), ожидалось "
          << Hex(static_cast<char>(expected)) << " (" << Bits(expected) << ")";
  const std::uint8_t wrong = static_cast<std::uint8_t>(actual ^ expected);
  failure << "\n  позиции битов нумеруются от 1 (младший) до 8 (старший);"
             " разошлись:";
  for (int position = 1; position <= 8; ++position) {
    if (((wrong >> (position - 1)) & 1u) != 0) {
      failure << "\n    позиция " << position << " — "
              << ref::PositionRole(position);
    }
  }
  return failure;
}

RunResult Run(const std::vector<std::string>& args,
              const std::filesystem::path& work_dir) {
  RunResult result;
  const std::filesystem::path out_path = work_dir / ".stdout";
  const std::filesystem::path err_path = work_dir / ".stderr";
  std::string command = "cd " + Quote(work_dir.string());
  for (std::uint64_t index = 0; index < args.size(); ++index) {
    command += (index == 0 ? " && " : " ");
    command += Quote(args[index]);
  }
  command += " >" + Quote(out_path.string()) + " 2>" + Quote(err_path.string());
  result.command = command;
  const int status = std::system(command.c_str());
#ifdef _WIN32
  result.exited_normally = status >= 0 && status < 256;
  result.code = status;
#else
  result.exited_normally = WIFEXITED(status);
  result.code = result.exited_normally ? WEXITSTATUS(status) : -1;
#endif
  result.out = ReadWholeFile(out_path);
  result.err = ReadWholeFile(err_path);
  std::error_code ignored;
  std::filesystem::remove(out_path, ignored);
  std::filesystem::remove(err_path, ignored);
  return result;
}

void TempTest::SetUp() {
  const ::testing::TestInfo* info =
      ::testing::UnitTest::GetInstance()->current_test_info();
  // В имени есть pid: несколько прогонов набора могут идти параллельно
  // (ctest -j, мутационный скрипт), и делить временные папки им нельзя.
  dir_ = std::filesystem::temp_directory_path() /
         (std::string("hamarc_t_") + std::to_string(GetPid()) + "_" +
          info->test_suite_name() + "_" + info->name());
  std::error_code ignored;
  std::filesystem::remove_all(dir_, ignored);
  std::filesystem::create_directories(dir_);
  previous_ = std::filesystem::current_path();
  std::filesystem::current_path(dir_);
}

void TempTest::TearDown() {
  std::error_code ignored;
  std::filesystem::current_path(previous_, ignored);
  std::filesystem::remove_all(dir_, ignored);
}

}  // namespace support
