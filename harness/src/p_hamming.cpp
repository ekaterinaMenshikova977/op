// Слой 0: внутренние функции lib/hamming.cpp по отдельности.
// Файл лабы подключается целиком, поэтому видны помощники, которых нет в
// заголовке: упавший тест называет саму функцию, а не только файл.

#include <cstdint>
#include <stdexcept>
#include <string>
#include <vector>

#include <gtest/gtest.h>

#include "support.h"

#include "hamming.cpp"  // NOLINT

namespace {

// Независимое определение: бит позиции p — это бит (p - 1) байта.
bool ExpectHasBit(std::uint8_t number, int position) {
  return ((number >> (position - 1)) & 1u) != 0;
}

int ExpectSyndrome(std::uint8_t number) {
  int result = 0;
  for (int position = 1; position <= 7; ++position) {
    if (ExpectHasBit(number, position)) {
      result ^= position;
    }
  }
  return result;
}

int ExpectCountOnes(std::uint8_t number) {
  int count = 0;
  for (int position = 1; position <= 8; ++position) {
    if (ExpectHasBit(number, position)) {
      ++count;
    }
  }
  return count;
}

struct Decoded {
  bool threw = false;
  std::string message;
  std::uint8_t value = 0;
};

Decoded Decode(std::uint8_t word, bool strict) {
  Decoded result;
  try {
    result.value = hamarc::DecodeNibble(word, strict);
  } catch (const std::exception& error) {
    result.threw = true;
    result.message = error.what();
  }
  return result;
}

const char* kDoubleMessage = "Обнаружена двойная битовая ошибка";
const char* kStrictMessage = "Обнаружена битовая ошибка в строгом режиме";

}  // namespace

TEST(L0Hamming_Constants, DataPositions) {
  const std::vector<int> expected = ref::DataPositions();
  for (std::size_t index = 0; index < expected.size(); ++index) {
    EXPECT_EQ(hamarc::kDataPositions[index], expected[index])
        << "константа kDataPositions[" << index
        << "]: биты данных лежат в позициях 3, 5, 6, 7, потому что 1, 2 и 4 —"
           " контрольные биты Хэмминга, а 8 — общая чётность";
  }
}

TEST(L0Hamming_HasBit, EveryNumberAndPosition) {
  for (int number = 0; number < 256; ++number) {
    for (int position = 1; position <= 8; ++position) {
      const std::uint8_t word = static_cast<std::uint8_t>(number);
      ASSERT_EQ(hamarc::HasBit(word, position), ExpectHasBit(word, position))
          << "функция HasBit(" << support::Hex(static_cast<char>(word)) << " = "
          << support::Bits(word) << ", " << position << ") вернула "
          << (hamarc::HasBit(word, position) ? "true" : "false")
          << ", ожидалось " << (ExpectHasBit(word, position) ? "true" : "false")
          << "; позиция p — это бит (p - 1), позиция 1 самая младшая";
    }
  }
}

TEST(L0Hamming_HasBit, SingleBitNumbers) {
  for (int position = 1; position <= 8; ++position) {
    const std::uint8_t word = static_cast<std::uint8_t>(1u << (position - 1));
    for (int probe = 1; probe <= 8; ++probe) {
      ASSERT_EQ(hamarc::HasBit(word, probe), probe == position)
          << "функция HasBit: в числе " << support::Bits(word)
          << " поднята ровно позиция " << position << ", а функция про позицию "
          << probe << " ответила " << (hamarc::HasBit(word, probe) ? "да" : "нет");
    }
  }
}

TEST(L0Hamming_Syndrome, EveryWord) {
  for (int number = 0; number < 256; ++number) {
    const std::uint8_t word = static_cast<std::uint8_t>(number);
    ASSERT_EQ(hamarc::Syndrome(word), ExpectSyndrome(word))
        << "функция Syndrome(" << support::Hex(static_cast<char>(word)) << " = "
        << support::Bits(word)
        << "): это XOR номеров поднятых позиций от 1 до 7; позиция 8 (общая"
           " чётность) в синдром не входит";
  }
}

TEST(L0Hamming_Syndrome, SingleBitWordsGiveTheirPosition) {
  for (int position = 1; position <= 7; ++position) {
    const std::uint8_t word = static_cast<std::uint8_t>(1u << (position - 1));
    ASSERT_EQ(hamarc::Syndrome(word), position)
        << "функция Syndrome: в слове поднята одна позиция " << position
        << ", синдром обязан быть равен её номеру — на этом держится"
           " исправление ошибки";
  }
  EXPECT_EQ(hamarc::Syndrome(0x80), 0)
      << "функция Syndrome: позиция 8 это общая чётность, она в синдром не"
         " входит, значит для слова 10000000 синдром равен 0";
  EXPECT_EQ(hamarc::Syndrome(0), 0) << "функция Syndrome(0)";
}

TEST(L0Hamming_CountOnes, EveryWord) {
  for (int number = 0; number < 256; ++number) {
    const std::uint8_t word = static_cast<std::uint8_t>(number);
    ASSERT_EQ(hamarc::CountOnes(word), ExpectCountOnes(word))
        << "функция CountOnes(" << support::Hex(static_cast<char>(word)) << " = "
        << support::Bits(word)
        << "): считаются все восемь битов, включая старший (общая чётность)";
  }
}

TEST(L0Hamming_CountOnes, CountsTheHighestBitToo) {
  EXPECT_EQ(hamarc::CountOnes(0x80), 1)
      << "функция CountOnes: старший бит (позиция 8) тоже считается, иначе"
         " общая чётность перестанет работать";
  EXPECT_EQ(hamarc::CountOnes(0xFF), 8) << "функция CountOnes(0xFF)";
  EXPECT_EQ(hamarc::CountOnes(0), 0) << "функция CountOnes(0)";
}

TEST(L0Hamming_EncodeNibble, GoldenTable) {
  // Посчитано руками по схеме: данные в позициях 3, 5, 6, 7; контрольные биты
  // 1, 2, 4; старший бит доводит число единиц до чётного.
  const std::uint8_t expected[16] = {0x00, 0x87, 0x99, 0x1E, 0xAA, 0x2D,
                                     0x33, 0xB4, 0x4B, 0xCC, 0xD2, 0x55,
                                     0xE1, 0x66, 0x78, 0xFF};
  for (int value = 0; value < 16; ++value) {
    EXPECT_TRUE(support::WordEqual(
        hamarc::EncodeNibble(static_cast<std::uint8_t>(value)), expected[value],
        "функция EncodeNibble(" + std::to_string(value) + ")"));
  }
}

TEST(L0Hamming_EncodeNibble, MatchesReference) {
  for (int value = 0; value < 16; ++value) {
    const std::uint8_t word =
        hamarc::EncodeNibble(static_cast<std::uint8_t>(value));
    ASSERT_TRUE(support::WordEqual(
        word, ref::EncodeNibble(static_cast<std::uint8_t>(value)),
        "функция EncodeNibble(" + std::to_string(value) + ")"));
  }
}

TEST(L0Hamming_EncodeNibble, UsesOnlyFourLowBits) {
  for (int value = 0; value < 256; ++value) {
    const std::uint8_t word = hamarc::EncodeNibble(static_cast<std::uint8_t>(value));
    ASSERT_TRUE(support::WordEqual(
        word, ref::EncodeNibble(static_cast<std::uint8_t>(value & 0x0F)),
        "функция EncodeNibble(" + std::to_string(value) +
            "): кодируются только младшие 4 бита, старшие обязаны"
            " игнорироваться — WriteByte передаёт сюда целый байт"));
  }
}

TEST(L0Hamming_EncodeNibble, ResultHasZeroSyndromeAndEvenOnes) {
  for (int value = 0; value < 16; ++value) {
    const std::uint8_t word =
        hamarc::EncodeNibble(static_cast<std::uint8_t>(value));
    ASSERT_EQ(ExpectSyndrome(word), 0)
        << "функция EncodeNibble(" << value << ") вернула " << support::Bits(word)
        << ": у правильного слова синдром равен нулю, значит контрольные биты"
           " в позициях 1, 2, 4 расставлены неверно";
    ASSERT_EQ(ExpectCountOnes(word) % 2, 0)
        << "функция EncodeNibble(" << value << ") вернула " << support::Bits(word)
        << ": число единиц обязано быть чётным, за это отвечает старший бит";
  }
}

TEST(L0Hamming_EncodeNibble, DataBitsLieInTheirPositions) {
  const std::vector<int> positions = ref::DataPositions();
  for (int value = 0; value < 16; ++value) {
    const std::uint8_t word =
        hamarc::EncodeNibble(static_cast<std::uint8_t>(value));
    for (std::size_t index = 0; index < positions.size(); ++index) {
      const bool expected = ((value >> index) & 1) != 0;
      ASSERT_EQ(ExpectHasBit(word, positions[index]), expected)
          << "функция EncodeNibble(" << value << ") = " << support::Bits(word)
          << ": бит данных " << index << " обязан лежать в позиции "
          << positions[index] << " (смотри kDataPositions и цикл раскладки)";
    }
  }
}

TEST(L0Hamming_DecodeNibble, CleanWordsGiveTheirValue) {
  for (int value = 0; value < 16; ++value) {
    const std::uint8_t word =
        hamarc::EncodeNibble(static_cast<std::uint8_t>(value));
    for (int strict = 0; strict < 2; ++strict) {
      const Decoded decoded = Decode(word, strict != 0);
      ASSERT_FALSE(decoded.threw)
          << "функция DecodeNibble(" << support::Bits(word) << ", strict="
          << strict << ") бросила «" << decoded.message
          << "» на целом слове от EncodeNibble(" << value << ")";
      ASSERT_EQ(decoded.value, value)
          << "функция DecodeNibble(" << support::Bits(word) << ", strict="
          << strict << ") вернула " << static_cast<int>(decoded.value)
          << ", ожидалось " << value;
    }
  }
}

TEST(L0Hamming_DecodeNibble, EveryWordMatchesReference) {
  for (int number = 0; number < 256; ++number) {
    const std::uint8_t word = static_cast<std::uint8_t>(number);
    ref::Status status = ref::Status::kClean;
    const std::uint8_t expected = ref::DecodeNibble(word, status);

    const Decoded plain = Decode(word, false);
    const Decoded strict = Decode(word, true);

    if (status == ref::Status::kDouble) {
      ASSERT_TRUE(plain.threw)
          << "функция DecodeNibble(" << support::Bits(word)
          << ", strict=false): в слове двойная ошибка (чётное число единиц при"
             " ненулевом синдроме), она обязана быть замечена";
      ASSERT_EQ(plain.message, kDoubleMessage)
          << "функция DecodeNibble: текст сообщения о двойной ошибке";
      ASSERT_TRUE(strict.threw) << "функция DecodeNibble(" << support::Bits(word)
                                << ", strict=true): двойная ошибка";
      ASSERT_EQ(strict.message, kDoubleMessage)
          << "функция DecodeNibble: в строгом режиме двойная ошибка проверяется"
             " первой, текст должен быть про двойную ошибку";
      continue;
    }

    if (status == ref::Status::kCorrected) {
      ASSERT_FALSE(plain.threw)
          << "функция DecodeNibble(" << support::Bits(word)
          << ", strict=false): одиночная ошибка обязана быть исправлена, а не"
             " превращаться в исключение «" << plain.message << "»";
      ASSERT_EQ(plain.value, expected)
          << "функция DecodeNibble(" << support::Bits(word)
          << ", strict=false): одиночная ошибка исправлена не в ту сторону;"
             " смотри Syndrome и строку word = word ^ (1 << (position - 1))";
      ASSERT_TRUE(strict.threw)
          << "функция DecodeNibble(" << support::Bits(word)
          << ", strict=true): в строгом режиме любая исправимая ошибка обязана"
             " быть ошибкой";
      ASSERT_EQ(strict.message, kStrictMessage)
          << "функция DecodeNibble: текст сообщения строгого режима";
      continue;
    }

    ASSERT_FALSE(plain.threw) << "функция DecodeNibble(" << support::Bits(word)
                              << ", strict=false): слово целое, а брошено «"
                              << plain.message << "»";
    ASSERT_EQ(plain.value, expected)
        << "функция DecodeNibble(" << support::Bits(word) << ", strict=false)";
    ASSERT_FALSE(strict.threw)
        << "функция DecodeNibble(" << support::Bits(word)
        << ", strict=true): слово целое, строгий режим не должен мешать";
    ASSERT_EQ(strict.value, expected)
        << "функция DecodeNibble(" << support::Bits(word) << ", strict=true)";
  }
}

TEST(L0Hamming_DecodeNibble, EverySingleBitErrorIsCorrected) {
  for (int value = 0; value < 16; ++value) {
    const std::uint8_t word =
        hamarc::EncodeNibble(static_cast<std::uint8_t>(value));
    for (int position = 1; position <= 8; ++position) {
      const std::uint8_t damaged =
          static_cast<std::uint8_t>(word ^ (1u << (position - 1)));
      const Decoded decoded = Decode(damaged, false);
      ASSERT_FALSE(decoded.threw)
          << "функция DecodeNibble: слово от EncodeNibble(" << value
          << ") с испорченной позицией " << position << " ("
          << ref::PositionRole(position) << ") дало исключение «"
          << decoded.message << "», а одиночная ошибка обязана исправляться";
      ASSERT_EQ(decoded.value, value)
          << "функция DecodeNibble: испорчена позиция " << position << " ("
          << ref::PositionRole(position) << ") слова " << support::Bits(word)
          << ", вернулось " << static_cast<int>(decoded.value) << " вместо "
          << value;
    }
  }
}

TEST(L0Hamming_DecodeNibble, StrictRejectsEverySingleBitError) {
  for (int value = 0; value < 16; ++value) {
    const std::uint8_t word =
        hamarc::EncodeNibble(static_cast<std::uint8_t>(value));
    for (int position = 1; position <= 8; ++position) {
      const std::uint8_t damaged =
          static_cast<std::uint8_t>(word ^ (1u << (position - 1)));
      const Decoded decoded = Decode(damaged, true);
      ASSERT_TRUE(decoded.threw)
          << "функция DecodeNibble(strict=true): одиночная ошибка в позиции "
          << position << " должна быть исключением, а вернулось "
          << static_cast<int>(decoded.value);
      ASSERT_EQ(decoded.message, kStrictMessage)
          << "функция DecodeNibble(strict=true): текст сообщения";
    }
  }
}

TEST(L0Hamming_DecodeNibble, EveryDoubleBitErrorIsReported) {
  for (int value = 0; value < 16; ++value) {
    const std::uint8_t word =
        hamarc::EncodeNibble(static_cast<std::uint8_t>(value));
    for (int first = 1; first <= 8; ++first) {
      for (int second = first + 1; second <= 8; ++second) {
        const std::uint8_t damaged = static_cast<std::uint8_t>(
            word ^ (1u << (first - 1)) ^ (1u << (second - 1)));
        for (int strict = 0; strict < 2; ++strict) {
          const Decoded decoded = Decode(damaged, strict != 0);
          ASSERT_TRUE(decoded.threw)
              << "функция DecodeNibble: двойная ошибка в позициях " << first
              << " и " << second << " слова " << support::Bits(word)
              << " прошла молча и вернула " << static_cast<int>(decoded.value);
          ASSERT_EQ(decoded.message, kDoubleMessage)
              << "функция DecodeNibble: двойная ошибка в позициях " << first
              << " и " << second << ", strict=" << strict
              << "; проверка двойной ошибки обязана идти раньше проверки"
                 " строгого режима";
        }
      }
    }
  }
}
