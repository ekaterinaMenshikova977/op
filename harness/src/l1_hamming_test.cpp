// Слой 1: кодек целиком, через публичный заголовок лабы. Сравнивается с
// независимым эталоном из reference.cpp, а не гоняется round-trip: парный баг
// кодера и декодера round-trip не ловит.

#include <cstdint>
#include <stdexcept>
#include <string>

#include <gtest/gtest.h>

#include "support.h"

#include "hamming.h"

namespace {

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

}  // namespace

TEST(L1Hamming_Reference, GoldenVectors) {
  // Эталон закреплён руками: иначе ошибка в самом эталоне сделала бы зелёными
  // все остальные тесты кодека.
  const std::uint8_t expected[16] = {0x00, 0x87, 0x99, 0x1E, 0xAA, 0x2D,
                                     0x33, 0xB4, 0x4B, 0xCC, 0xD2, 0x55,
                                     0xE1, 0x66, 0x78, 0xFF};
  for (int value = 0; value < 16; ++value) {
    ASSERT_EQ(ref::EncodeNibble(static_cast<std::uint8_t>(value)),
              expected[value])
        << "сломан сам эталон тестов (reference.cpp), а не лаба: слово для"
           " значения " << value;
  }
}

TEST(L1Hamming_Codec, EncodeMatchesReference) {
  for (int value = 0; value < 16; ++value) {
    const std::uint8_t word =
        hamarc::EncodeNibble(static_cast<std::uint8_t>(value));
    ASSERT_TRUE(support::WordEqual(
        word, ref::EncodeNibble(static_cast<std::uint8_t>(value)),
        "EncodeNibble(" + std::to_string(value) + ")"));
  }
}

TEST(L1Hamming_Codec, EveryWordDecodesLikeReference) {
  for (int number = 0; number < 256; ++number) {
    const std::uint8_t word = static_cast<std::uint8_t>(number);
    ref::Status status = ref::Status::kClean;
    const std::uint8_t expected = ref::DecodeNibble(word, status);
    const Decoded decoded = Decode(word, false);
    if (status == ref::Status::kDouble) {
      ASSERT_TRUE(decoded.threw)
          << "DecodeNibble(" << support::Bits(word)
          << "): в слове двойная ошибка, декодер обязан сообщить, что"
             " восстановить нельзя";
      continue;
    }
    ASSERT_FALSE(decoded.threw)
        << "DecodeNibble(" << support::Bits(word) << ") бросил «"
        << decoded.message << "», хотя слово восстановимо";
    ASSERT_EQ(decoded.value, expected)
        << "DecodeNibble(" << support::Bits(word) << ")";
  }
}

TEST(L1Hamming_Codec, RoundTripOnCleanWords) {
  for (int value = 0; value < 16; ++value) {
    const std::uint8_t word =
        hamarc::EncodeNibble(static_cast<std::uint8_t>(value));
    ASSERT_EQ(Decode(word, true).value, value)
        << "EncodeNibble(" << value << ") -> DecodeNibble: целое слово обязано"
           " пройти даже в строгом режиме";
  }
}

TEST(L1Hamming_Codec, SingleBitErrorsAreCorrected) {
  for (int value = 0; value < 16; ++value) {
    const std::uint8_t word =
        hamarc::EncodeNibble(static_cast<std::uint8_t>(value));
    for (int position = 1; position <= 8; ++position) {
      const std::uint8_t damaged =
          static_cast<std::uint8_t>(word ^ (1u << (position - 1)));
      const Decoded plain = Decode(damaged, false);
      ASSERT_FALSE(plain.threw)
          << "одна ошибка в позиции " << position << " ("
          << ref::PositionRole(position) << ") слова " << support::Bits(word)
          << " дала «" << plain.message << "», а должна исправляться";
      ASSERT_EQ(plain.value, value)
          << "одна ошибка в позиции " << position << " ("
          << ref::PositionRole(position) << ") исправлена неверно";
      ASSERT_TRUE(Decode(damaged, true).threw)
          << "строгий режим обязан отказаться от слова с ошибкой в позиции "
          << position;
    }
  }
}

TEST(L1Hamming_Codec, DoubleBitErrorsAreReported) {
  for (int value = 0; value < 16; ++value) {
    const std::uint8_t word =
        hamarc::EncodeNibble(static_cast<std::uint8_t>(value));
    for (int first = 1; first <= 8; ++first) {
      for (int second = first + 1; second <= 8; ++second) {
        const std::uint8_t damaged = static_cast<std::uint8_t>(
            word ^ (1u << (first - 1)) ^ (1u << (second - 1)));
        ASSERT_TRUE(Decode(damaged, false).threw)
            << "две ошибки в позициях " << first << " и " << second
            << " слова " << support::Bits(word)
            << " прошли молча: декодер обязан сообщить, что восстановить нельзя";
      }
    }
  }
}

TEST(L1Hamming_Codec, MessagesAreExact) {
  const std::uint8_t clean = hamarc::EncodeNibble(5);
  EXPECT_EQ(Decode(static_cast<std::uint8_t>(clean ^ 0x03), false).message,
            "Обнаружена двойная битовая ошибка")
      << "текст сообщения о двойной ошибке виден пользователю через main";
  EXPECT_EQ(Decode(static_cast<std::uint8_t>(clean ^ 0x01), true).message,
            "Обнаружена битовая ошибка в строгом режиме")
      << "текст сообщения строгого режима виден пользователю через main";
}
