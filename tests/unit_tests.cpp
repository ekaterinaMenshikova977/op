#include <cstdint>

#include <gtest/gtest.h>
#include <stdexcept>

#include "hamming.h"

namespace {

TEST(Hamming, AllCleanWords) {
  for (int value = 0; value < 16; ++value) {
    auto word = hamarc::EncodeNibble(value);
    EXPECT_EQ(hamarc::DecodeNibble(word, true), value);
  }
}

TEST(Hamming, AllSingleBitErrors) {
  for (int value = 0; value < 16; ++value) {
    for (int bit = 0; bit < 8; ++bit) {
      auto damaged =
          static_cast<std::uint8_t>(hamarc::EncodeNibble(value) ^ (1 << bit));
      EXPECT_EQ(hamarc::DecodeNibble(damaged, false), value);
      EXPECT_THROW(hamarc::DecodeNibble(damaged, true), std::runtime_error);
    }
  }
}

TEST(Hamming, AllDoubleBitErrors) {
  for (int value = 0; value < 16; ++value) {
    for (int i = 0; i < 8; ++i) {
      for (int j = i + 1; j < 8; ++j) {
        auto damaged = static_cast<std::uint8_t>(hamarc::EncodeNibble(value) ^
                                                 (1 << i) ^ (1 << j));
        EXPECT_THROW(hamarc::DecodeNibble(damaged, false), std::runtime_error);
      }
    }
  }
}

}  // namespace
