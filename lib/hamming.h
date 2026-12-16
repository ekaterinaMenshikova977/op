#pragma once

#include <cstdint>

namespace hamarc {

// Кодирует младшие 4 бита значения в байт с контрольными битами.
std::uint8_t EncodeNibble(std::uint8_t value);

// Возвращает 4 бита данных или выбрасывает исключение
// при неисправимой ошибке либо ошибке в строгом режиме.
std::uint8_t DecodeNibble(std::uint8_t word, bool strict);

}  // namespace hamarc
