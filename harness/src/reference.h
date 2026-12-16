#pragma once

// Независимая эталонная реализация кода Хэмминга (SECDED на 8 бит) и формата
// архива HAF1. Написана отдельно от кода лабы, не включает её заголовки и
// устроена иначе: биты лежат в массиве флагов, а каждый контрольный бит
// считается отдельным проходом по покрываемым позициям.
//
// Тесты сравнивают байты лабы с байтами эталона, а не гоняют round-trip:
// парный баг кодера и декодера round-trip не ловит.

#include <cstdint>
#include <string>
#include <vector>

namespace ref {

using Bytes = std::vector<char>;

enum class Status { kClean, kCorrected, kDouble };

// Позиции битов нумеруются от 1 до 8, позиция p — это бит (p - 1) байта.
// 1, 2, 4 — контрольные биты Хэмминга, 3, 5, 6, 7 — данные, 8 — общая чётность.
std::vector<int> DataPositions();
std::vector<int> ParityPositions();
std::string PositionRole(int position);

std::uint8_t EncodeNibble(std::uint8_t value);
std::uint8_t DecodeNibble(std::uint8_t word, Status& status);

// Байт в архиве: два слова, слово младшего полубайта первым, если только это не
// полезные данные записи с обратным порядком.
Bytes CodeByte(std::uint8_t value);
Bytes CodeByte(std::uint8_t value, bool high_first);
Bytes CodeBytes(const Bytes& plain);
Bytes CodeString(const std::string& text);
Bytes CodeSize(std::uint64_t size);
Bytes CodePayload(const Bytes& data, bool high_first);

// Разбор пары слов обратно в байт; status получает худший вердикт.
Bytes PlainBytes(const Bytes& coded, bool high_first, Status& status);

struct Item {
  std::string name;
  Bytes data;
  bool high_first = false;
};

Bytes Magic();
Bytes Header(const std::string& name, std::uint64_t size, bool high_first);
Bytes Header(const Item& item);
Bytes Terminator();
Bytes BuildArchive(const std::vector<Item>& items);

// Карта архива: по смещению байта можно назвать, какая это часть формата.
struct Region {
  std::uint64_t offset = 0;
  std::uint64_t size = 0;
  std::string name;
};

std::vector<Region> ArchiveRegions(const std::vector<Item>& items);
std::string RegionAt(const std::vector<Region>& regions, std::uint64_t offset);

Bytes FromString(const std::string& text);
std::string ToString(const Bytes& bytes);
void Append(Bytes& target, const Bytes& tail);
Status Worse(Status left, Status right);

}  // namespace ref
