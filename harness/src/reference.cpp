#include "reference.h"

#include <cstdint>
#include <string>
#include <vector>

namespace ref {

namespace {

const int kWordBits = 8;
const int kParityBit = 8;

// Биты слова как массив флагов, индекс — позиция от 1 до 8.
std::vector<int> Spread(std::uint8_t word) {
  std::vector<int> bits(kWordBits + 1, 0);
  for (int position = 1; position <= kWordBits; ++position) {
    bits[position] = (word >> (position - 1)) & 1;
  }
  return bits;
}

std::uint8_t Gather(const std::vector<int>& bits) {
  std::uint8_t word = 0;
  for (int position = 1; position <= kWordBits; ++position) {
    if (bits[position] != 0) {
      word = static_cast<std::uint8_t>(word | (1u << (position - 1)));
    }
  }
  return word;
}

// Контрольный бит в позиции 2^index покрывает все позиции 1..7, у номера
// которых поднят бит index.
bool Covers(int parity_index, int position) {
  return ((position >> parity_index) & 1) != 0;
}

int SyndromeOf(const std::vector<int>& bits) {
  int syndrome = 0;
  for (int parity_index = 0; parity_index < 3; ++parity_index) {
    int sum = 0;
    for (int position = 1; position <= 7; ++position) {
      if (Covers(parity_index, position)) {
        sum += bits[position];
      }
    }
    if (sum % 2 != 0) {
      syndrome |= 1 << parity_index;
    }
  }
  return syndrome;
}

bool OddOnes(const std::vector<int>& bits) {
  int sum = 0;
  for (int position = 1; position <= kWordBits; ++position) {
    sum += bits[position];
  }
  return sum % 2 != 0;
}

}  // namespace

std::vector<int> DataPositions() {
  return std::vector<int>{3, 5, 6, 7};
}

std::vector<int> ParityPositions() {
  return std::vector<int>{1, 2, 4};
}

std::string PositionRole(int position) {
  if (position == kParityBit) {
    return "общая чётность";
  }
  const std::vector<int> data = DataPositions();
  for (std::size_t index = 0; index < data.size(); ++index) {
    if (data[index] == position) {
      return "данные, бит " + std::to_string(index);
    }
  }
  return "контрольный бит Хэмминга";
}

std::uint8_t EncodeNibble(std::uint8_t value) {
  std::vector<int> bits(kWordBits + 1, 0);
  const std::vector<int> data = DataPositions();
  for (std::size_t index = 0; index < data.size(); ++index) {
    bits[data[index]] = (value >> index) & 1;
  }
  for (int parity_index = 0; parity_index < 3; ++parity_index) {
    const int parity_position = 1 << parity_index;
    int sum = 0;
    for (int position = 1; position <= 7; ++position) {
      if (position != parity_position && Covers(parity_index, position)) {
        sum += bits[position];
      }
    }
    bits[parity_position] = sum % 2;
  }
  int total = 0;
  for (int position = 1; position <= 7; ++position) {
    total += bits[position];
  }
  bits[kParityBit] = total % 2;
  return Gather(bits);
}

std::uint8_t DecodeNibble(std::uint8_t word, Status& status) {
  std::vector<int> bits = Spread(word);
  const int syndrome = SyndromeOf(bits);
  const bool odd = OddOnes(bits);

  status = Status::kClean;
  if (!odd && syndrome != 0) {
    status = Status::kDouble;
    return 0;
  }
  if (odd) {
    status = Status::kCorrected;
    if (syndrome != 0) {
      bits[syndrome] ^= 1;
    }
  }

  std::uint8_t value = 0;
  const std::vector<int> data = DataPositions();
  for (std::size_t index = 0; index < data.size(); ++index) {
    if (bits[data[index]] != 0) {
      value = static_cast<std::uint8_t>(value | (1u << index));
    }
  }
  return value;
}

Bytes CodeByte(std::uint8_t value) {
  return CodeByte(value, false);
}

Bytes CodeByte(std::uint8_t value, bool high_first) {
  const char low = static_cast<char>(EncodeNibble(value & 0x0Fu));
  const char high = static_cast<char>(EncodeNibble(value >> 4));
  Bytes result;
  if (high_first) {
    result.push_back(high);
    result.push_back(low);
  } else {
    result.push_back(low);
    result.push_back(high);
  }
  return result;
}

Bytes CodeBytes(const Bytes& plain) {
  return CodePayload(plain, false);
}

Bytes CodeString(const std::string& text) {
  Bytes result;
  for (std::size_t index = 0; index < text.size(); ++index) {
    Append(result, CodeByte(static_cast<std::uint8_t>(text[index])));
  }
  return result;
}

Bytes CodeSize(std::uint64_t size) {
  Bytes result;
  for (int index = 0; index < 8; ++index) {
    Append(result, CodeByte(static_cast<std::uint8_t>((size >> (8 * index)) & 0xFFu)));
  }
  return result;
}

Bytes CodePayload(const Bytes& data, bool high_first) {
  Bytes result;
  for (std::size_t index = 0; index < data.size(); ++index) {
    Append(result,
           CodeByte(static_cast<std::uint8_t>(data[index]), high_first));
  }
  return result;
}

Bytes PlainBytes(const Bytes& coded, bool high_first, Status& status) {
  Bytes result;
  status = Status::kClean;
  for (std::size_t index = 0; index + 1 < coded.size(); index += 2) {
    const std::uint8_t first = static_cast<std::uint8_t>(coded[index]);
    const std::uint8_t second = static_cast<std::uint8_t>(coded[index + 1]);
    Status low_status = Status::kClean;
    Status high_status = Status::kClean;
    const std::uint8_t low =
        DecodeNibble(high_first ? second : first, low_status);
    const std::uint8_t high =
        DecodeNibble(high_first ? first : second, high_status);
    status = Worse(status, Worse(low_status, high_status));
    result.push_back(static_cast<char>((high << 4) | low));
  }
  return result;
}

Bytes Magic() {
  return CodeString("HAF1");
}

Bytes Header(const std::string& name, std::uint64_t size, bool high_first) {
  Bytes result;
  Append(result, CodeByte(high_first ? 2 : 1));
  Append(result, CodeByte(static_cast<std::uint8_t>(name.size())));
  Append(result, CodeString(name));
  Append(result, CodeSize(size));
  return result;
}

Bytes Header(const Item& item) {
  return Header(item.name, item.data.size(), item.high_first);
}

Bytes Terminator() {
  return CodeByte(0);
}

Bytes BuildArchive(const std::vector<Item>& items) {
  Bytes result = Magic();
  for (std::size_t index = 0; index < items.size(); ++index) {
    Append(result, Header(items[index]));
    Append(result, CodePayload(items[index].data, items[index].high_first));
  }
  Append(result, Terminator());
  return result;
}

std::vector<Region> ArchiveRegions(const std::vector<Item>& items) {
  std::vector<Region> regions;
  std::uint64_t offset = 0;
  const auto add = [&regions, &offset](std::uint64_t size,
                                       const std::string& name) {
    Region region;
    region.offset = offset;
    region.size = size;
    region.name = name;
    regions.push_back(region);
    offset += size;
  };
  add(8, "магия HAF1 (WriteArchive, CheckMagic)");
  for (std::size_t index = 0; index < items.size(); ++index) {
    const std::string tag = "запись " + std::to_string(index) + " (" +
                            items[index].name + ")";
    add(2, tag + ": байт типа, 1 или 2 (WriteHeader)");
    add(2, tag + ": длина имени (WriteHeader)");
    add(2 * items[index].name.size(), tag + ": имя (WriteHeader)");
    add(16, tag + ": размер, 8 байт little-endian (WriteSize)");
    add(2 * items[index].data.size(), tag + ": данные файла (EncodeFile)");
  }
  add(2, "нулевой байт конца архива (WriteArchive)");
  return regions;
}

std::string RegionAt(const std::vector<Region>& regions, std::uint64_t offset) {
  for (std::size_t index = 0; index < regions.size(); ++index) {
    if (offset >= regions[index].offset &&
        offset < regions[index].offset + regions[index].size) {
      const std::uint64_t inside = offset - regions[index].offset;
      return regions[index].name + ", слово " + std::to_string(inside) +
             " этой части";
    }
  }
  return "за концом эталонного архива";
}

Bytes FromString(const std::string& text) {
  return Bytes(text.begin(), text.end());
}

std::string ToString(const Bytes& bytes) {
  return std::string(bytes.begin(), bytes.end());
}

void Append(Bytes& target, const Bytes& tail) {
  target.insert(target.end(), tail.begin(), tail.end());
}

Status Worse(Status left, Status right) {
  if (left == Status::kDouble || right == Status::kDouble) {
    return Status::kDouble;
  }
  if (left == Status::kCorrected || right == Status::kCorrected) {
    return Status::kCorrected;
  }
  return Status::kClean;
}

}  // namespace ref
