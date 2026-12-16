#pragma once

#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

#include <gtest/gtest.h>

#include "reference.h"

namespace support {

// Где искать баг, если упал тест из этого набора. Пустая строка — набор
// неизвестен.
std::string HintFor(const std::string& test_suite_name);

// HAMARC_TEST_BUDGET=fast прореживает переборы: тот же набор тестов и ассерций,
// но меньше точек. Нужен мутационному скрипту, человеку нужен полный режим.
bool FastMode();

// Позиции для перебора: в полном режиме все, в быстром — равномерная выборка.
std::vector<std::uint64_t> Sweep(std::uint64_t total, std::uint64_t fast_samples);

// То же, но и в полном режиме берётся не больше full_samples точек.
std::vector<std::uint64_t> Pick(std::uint64_t total, std::uint64_t full_samples,
                                std::uint64_t fast_samples);

std::uint64_t Scale(std::uint64_t full_value, std::uint64_t fast_value);

ref::Bytes Pattern(std::uint64_t size, std::uint32_t seed);
ref::Bytes Repeat(unsigned char byte, std::uint64_t size);
ref::Bytes AllByteValues();

void FlipBit(ref::Bytes& bytes, std::uint64_t bit_index);
void FlipBitInFile(const std::filesystem::path& path, std::uint64_t bit_index);
std::uint64_t FileBits(const std::filesystem::path& path);

void WriteFile(const std::filesystem::path& path, const ref::Bytes& bytes);
void WriteText(const std::filesystem::path& path, const std::string& text);
ref::Bytes ReadFile(const std::filesystem::path& path);
bool FilesEqual(const std::filesystem::path& left,
                const std::filesystem::path& right);

std::string Hex(char byte);
std::string Describe(const ref::Bytes& bytes, std::uint64_t limit);
std::string Bits(std::uint8_t word);

// Сравнение байтов: называет первое расхождение и показывает окрестность.
::testing::AssertionResult BytesEqual(const ref::Bytes& actual,
                                      const ref::Bytes& expected);

// То же, но ещё и говорит, в какой части формата архива расхождение.
::testing::AssertionResult ArchiveEqual(const ref::Bytes& actual,
                                        const ref::Bytes& expected,
                                        const std::vector<ref::Item>& items);

// Одно слово кодека: называет разошедшиеся позиции и их роль.
::testing::AssertionResult WordEqual(std::uint8_t actual, std::uint8_t expected,
                                     const std::string& what);

struct RunResult {
  bool exited_normally = false;
  int code = -1;
  std::string out;
  std::string err;
  std::string command;
};

RunResult Run(const std::vector<std::string>& args,
              const std::filesystem::path& work_dir);

// Своя пустая временная папка на каждый тест; на время теста она же рабочая.
class TempTest : public ::testing::Test {
 protected:
  void SetUp() override;
  void TearDown() override;

  std::filesystem::path dir_;

 private:
  std::filesystem::path previous_;
};

}  // namespace support
