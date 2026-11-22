#include "hamming.h"

#include <stdexcept>

namespace hamarc {

const int kDataPositions[4] = {3, 5, 6, 7};

bool HasBit(std::uint8_t number, int position) {
  return (number & (1 << (position - 1))) != 0;
}

int Syndrome(std::uint8_t number) {
  int result = 0;

  for (int position = 1; position <= 7; position++) {
    if (HasBit(number, position)) {
      result = result ^ position;
    }
  }

  return result;
}

int CountOnes(std::uint8_t number) {
  int count = 0;

  for (int i = 0; i < 8; i++) {
    if (HasBit(number, i + 1)) {
      count++;
    }
  }

  return count;
}

std::uint8_t EncodeNibble(std::uint8_t value) {
  std::uint8_t word = 0;

  for (int i = 0; i < 4; i++) {
    if ((value & (1 << i)) != 0) {
      word = word | (1 << (kDataPositions[i] - 1));
    }
  }

  int checks = Syndrome(word);
  const int kCheckPositions[3] = {1, 2, 4};

  for (int i = 0; i < 3; i++) {
    int position = kCheckPositions[i];

    if ((checks & position) != 0) {
      word = word | (1 << (position - 1));
    }
  }

  if (CountOnes(word) % 2 != 0) {
    word = word | (1 << 7);
  }

  return word;
}

std::uint8_t DecodeNibble(std::uint8_t word, bool strict) {
  int position = Syndrome(word);
  bool odd = CountOnes(word) % 2 != 0;

  if (!odd && position != 0) {
    throw std::runtime_error("Обнаружена двойная битовая ошибка");
  }

  if (odd && strict) {
    throw std::runtime_error("Обнаружена битовая ошибка в строгом режиме");
  }

  if (odd && position != 0) {
    word = word ^ (1 << (position - 1));
  }

  std::uint8_t value = 0;

  for (int i = 0; i < 4; i++) {
    if (HasBit(word, kDataPositions[i])) {
      value = value | (1 << i);
    }
  }

  return value;
}

}  // namespace hamarc
