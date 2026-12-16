// Слой 0: внутренние функции lib/storage.cpp по отдельности. Файл лабы
// подключается целиком, поэтому видны помощники из анонимного пространства
// имён: WriteByte, ReadByte, WriteSize, WriteHeader, ReadHeader, CheckMagic,
// EncodeFile, DecodeFile, SkipData, CopyData, CheckName, PendingFile и прочие.

#include <cstdint>
#include <filesystem>
#include <limits>
#include <set>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

#include <gtest/gtest.h>

#include "support.h"

#include "storage.cpp"  // NOLINT

namespace {

struct Caught {
  bool threw = false;
  std::string message;
};

template <typename Call>
Caught Try(Call call) {
  Caught result;
  try {
    call();
  } catch (const std::exception& error) {
    result.threw = true;
    result.message = error.what();
  }
  return result;
}

ref::Bytes Written(const std::ostringstream& stream) {
  return ref::FromString(stream.str());
}

hamarc::Entry MakeEntry(const std::string& name, std::uint64_t size,
                        bool high_first) {
  hamarc::Entry entry;
  entry.name_ = name;
  entry.size_ = size;
  entry.high_first_ = high_first;
  return entry;
}

ref::Item MakeItem(const std::string& name, std::uint64_t size,
                   bool high_first) {
  ref::Item item;
  item.name = name;
  item.data = ref::Bytes(size, 0);
  item.high_first = high_first;
  return item;
}

std::string LongName(std::size_t length) {
  return std::string(length, 'n');
}

struct HeaderCase {
  std::string name;
  std::uint64_t size;
  bool high_first;
};

}  // namespace

class L0Storage_PendingFile : public support::TempTest {};
class L0Storage_OpenInput : public support::TempTest {};
class L0Storage_OpenOutput : public support::TempTest {};
class L0Storage_CheckDifferent : public support::TempTest {};

TEST(L0Storage_Constants, Values) {
  EXPECT_EQ(hamarc::kBufferSize, 8192)
      << "константа kBufferSize: размер буфера EncodeFile, DecodeFile, SkipData"
         " и CopyData; от неё зависит граница, на которой код переходит к"
         " следующей порции";
  EXPECT_EQ(hamarc::kMaxName, 255u)
      << "константа kMaxName: длина имени пишется одним байтом, больше 255"
         " символов записать нельзя";
  EXPECT_EQ(std::string(hamarc::kMagic), "HAF1")
      << "константа kMagic: архив начинается с этих четырёх байтов";
}

TEST(L0Storage_WriteByte, EveryValueGivesTwoWords) {
  for (int value = 0; value < 256; ++value) {
    std::ostringstream stream;
    hamarc::WriteByte(stream, static_cast<std::uint8_t>(value));
    const ref::Bytes expected = ref::CodeByte(static_cast<std::uint8_t>(value));
    ASSERT_TRUE(support::BytesEqual(Written(stream), expected))
        << "функция WriteByte(" << value
        << "): байт пишется двумя словами, первым слово младшего полубайта,"
           " вторым — старшего";
  }
}

TEST(L0Storage_WriteByte, LowNibbleGoesFirst) {
  std::ostringstream stream;
  hamarc::WriteByte(stream, 0x10);
  const ref::Bytes bytes = Written(stream);
  ASSERT_EQ(bytes.size(), 2u) << "функция WriteByte: ровно два слова на байт";
  EXPECT_TRUE(support::WordEqual(static_cast<std::uint8_t>(bytes[0]),
                                 ref::EncodeNibble(0x0),
                                 "функция WriteByte(0x10): первое слово — это"
                                 " младший полубайт 0x0"));
  EXPECT_TRUE(support::WordEqual(static_cast<std::uint8_t>(bytes[1]),
                                 ref::EncodeNibble(0x1),
                                 "функция WriteByte(0x10): второе слово — это"
                                 " старший полубайт 0x1"));
}

TEST(L0Storage_JoinWords, EveryByte) {
  for (int value = 0; value < 256; ++value) {
    const std::uint8_t low = ref::EncodeNibble(static_cast<std::uint8_t>(value) & 0x0F);
    const std::uint8_t high = ref::EncodeNibble(static_cast<std::uint8_t>(value) >> 4);
    for (int strict = 0; strict < 2; ++strict) {
      std::uint8_t got = 0;
      const Caught caught = Try([&got, low, high, strict]() {
        got = hamarc::JoinWords(low, high, strict != 0);
      });
      ASSERT_FALSE(caught.threw)
          << "функция JoinWords: целые слова байта " << value << " дали «"
          << caught.message << "»";
      ASSERT_EQ(static_cast<int>(got), value)
          << "функция JoinWords: первое слово — младший полубайт, второе —"
             " старший; из " << support::Bits(low) << " и "
          << support::Bits(high) << " должен получиться байт " << value;
    }
  }
}

TEST(L0Storage_JoinWords, SecondWordBecomesHighNibble) {
  EXPECT_EQ(static_cast<int>(
                hamarc::JoinWords(ref::EncodeNibble(0), ref::EncodeNibble(15), false)),
            0xF0)
      << "функция JoinWords: второе слово сдвигается на 4 бита влево";
  EXPECT_EQ(static_cast<int>(
                hamarc::JoinWords(ref::EncodeNibble(15), ref::EncodeNibble(0), false)),
            0x0F)
      << "функция JoinWords: первое слово остаётся в младшем полубайте";
}

TEST(L0Storage_JoinWords, ReportsBrokenWords) {
  const std::uint8_t clean = ref::EncodeNibble(5);
  const std::uint8_t two_errors = static_cast<std::uint8_t>(clean ^ 0x03);
  const Caught caught = Try([clean, two_errors]() {
    hamarc::JoinWords(two_errors, clean, false);
  });
  EXPECT_TRUE(caught.threw)
      << "функция JoinWords: двойная ошибка в первом слове обязана дойти наружу";
  EXPECT_EQ(caught.message, "Обнаружена двойная битовая ошибка")
      << "функция JoinWords: текст сообщения приходит из DecodeNibble";

  const Caught second = Try([clean, two_errors]() {
    hamarc::JoinWords(clean, two_errors, false);
  });
  EXPECT_TRUE(second.threw)
      << "функция JoinWords: второе слово тоже обязано проверяться";

  const std::uint8_t one_error = static_cast<std::uint8_t>(clean ^ 0x01);
  std::uint8_t got = 0;
  const Caught corrected = Try([&got, clean, one_error]() {
    got = hamarc::JoinWords(one_error, clean, false);
  });
  EXPECT_FALSE(corrected.threw)
      << "функция JoinWords: одиночная ошибка обязана исправляться, а не"
         " превращаться в «" << corrected.message << "»";
  EXPECT_EQ(static_cast<int>(got), 0x55)
      << "функция JoinWords: после исправления должен получиться байт 0x55";

  const Caught strict = Try([clean, one_error]() {
    hamarc::JoinWords(one_error, clean, true);
  });
  EXPECT_TRUE(strict.threw)
      << "функция JoinWords: флаг strict обязан доходить до обоих вызовов"
         " DecodeNibble";
}

TEST(L0Storage_ReadByte, EveryByte) {
  for (int value = 0; value < 256; ++value) {
    const ref::Bytes coded = ref::CodeByte(static_cast<std::uint8_t>(value));
    std::istringstream stream(ref::ToString(coded));
    std::uint8_t got = 0;
    const Caught caught =
        Try([&got, &stream]() { got = hamarc::ReadByte(stream, false); });
    ASSERT_FALSE(caught.threw)
        << "функция ReadByte: байт " << value << " дал «" << caught.message << "»";
    ASSERT_EQ(static_cast<int>(got), value)
        << "функция ReadByte: из двух слов должен получиться байт " << value;
  }
}

TEST(L0Storage_ReadByte, ConsumesExactlyTwoBytes) {
  ref::Bytes coded = ref::CodeByte(0x5A);
  coded.push_back('\x7F');
  std::istringstream stream(ref::ToString(coded));
  EXPECT_EQ(static_cast<int>(hamarc::ReadByte(stream, false)), 0x5A)
      << "функция ReadByte(0x5A)";
  EXPECT_EQ(stream.get(), 0x7F)
      << "функция ReadByte: обязана прочитать ровно два слова и не трогать"
         " следующий байт потока";
}

TEST(L0Storage_CheckName, AcceptsUsualNames) {
  const std::string good[] = {"a",
                              "a.txt",
                              "empty file",
                              "...",
                              "..a",
                              "a..",
                              "-",
                              "файл.txt",
                              LongName(255)};
  for (const std::string& name : good) {
    const Caught caught = Try([&name]() { hamarc::CheckName(name); });
    ASSERT_FALSE(caught.threw) << "функция CheckName(\"" << name
                               << "\"): это допустимое имя, а брошено «"
                               << caught.message << "»";
  }
}

TEST(L0Storage_CheckName, RejectsDangerousNames) {
  std::vector<std::string> bad = {"",   ".",   "..",       "a/b",
                                  "/a", "a\\b", "C:\\a",   "a:b",
                                  LongName(256)};
  bad.push_back(std::string("a\0b", 3));
  for (const std::string& name : bad) {
    const Caught caught = Try([&name]() { hamarc::CheckName(name); });
    ASSERT_TRUE(caught.threw)
        << "функция CheckName: имя длиной " << name.size()
        << " вида \"" << name << "\" обязано быть отвергнуто — иначе архив"
           " сможет писать файлы мимо текущей папки";
    ASSERT_EQ(caught.message, "Недопустимое имя файла в архиве")
        << "функция CheckName: текст сообщения";
  }
}

TEST(L0Storage_CheckName, BoundaryOfMaxName) {
  EXPECT_FALSE(Try([]() { hamarc::CheckName(LongName(255)); }).threw)
      << "функция CheckName: ровно kMaxName символов — ещё можно";
  EXPECT_TRUE(Try([]() { hamarc::CheckName(LongName(256)); }).threw)
      << "функция CheckName: kMaxName + 1 символ — уже нельзя, длина не влезет"
         " в один байт";
}

TEST(L0Storage_WriteSize, LittleEndianEightBytes) {
  const std::uint64_t values[] = {0u,
                                  1u,
                                  255u,
                                  256u,
                                  65535u,
                                  65536u,
                                  0x0102030405060708ull,
                                  0x00FF00FF00FF00FFull,
                                  std::numeric_limits<std::uint64_t>::max()};
  for (std::uint64_t value : values) {
    std::ostringstream stream;
    hamarc::WriteSize(stream, value);
    ASSERT_TRUE(support::BytesEqual(Written(stream), ref::CodeSize(value)))
        << "функция WriteSize(" << value
        << "): восемь байтов размера, младший первым, каждый байт — два слова"
           " (итого 16 слов)";
  }
}

TEST(L0Storage_WriteSize, LowestByteComesFirst) {
  std::ostringstream stream;
  hamarc::WriteSize(stream, 1);
  const ref::Bytes bytes = Written(stream);
  ASSERT_EQ(bytes.size(), 16u)
      << "функция WriteSize: ровно 8 байтов, то есть 16 слов";
  EXPECT_TRUE(support::WordEqual(static_cast<std::uint8_t>(bytes[0]),
                                 ref::EncodeNibble(1),
                                 "функция WriteSize(1): единица обязана попасть"
                                 " в самое первое слово (little-endian)"));
}

TEST(L0Storage_WriteHeader, MatchesReference) {
  const HeaderCase cases[] = {{"a.txt", 0, false},
                              {"a.txt", 2, false},
                              {"a.txt", 2, true},
                              {"empty file", 300, false},
                              {LongName(255), 1ull << 40, true}};
  for (const HeaderCase& item : cases) {
    std::ostringstream stream;
    hamarc::WriteHeader(stream, MakeEntry(item.name, item.size, item.high_first));
    ASSERT_TRUE(support::BytesEqual(
        Written(stream), ref::Header(item.name, item.size, item.high_first)))
        << "функция WriteHeader для имени \"" << item.name << "\", размера "
        << item.size << ", порядка " << (item.high_first ? "high" : "low")
        << ": заголовок это байт типа (1 или 2), длина имени, имя, размер";
  }
}

TEST(L0Storage_WriteHeader, TagTellsTheByteOrder) {
  std::ostringstream low;
  hamarc::WriteHeader(low, MakeEntry("a", 0, false));
  std::ostringstream high;
  hamarc::WriteHeader(high, MakeEntry("a", 0, true));
  EXPECT_TRUE(support::WordEqual(static_cast<std::uint8_t>(Written(low)[0]),
                                 ref::EncodeNibble(1),
                                 "функция WriteHeader: обычный порядок — тип 1"));
  EXPECT_TRUE(support::WordEqual(static_cast<std::uint8_t>(Written(high)[0]),
                                 ref::EncodeNibble(2),
                                 "функция WriteHeader: --order=high — тип 2"));
}

TEST(L0Storage_ReadHeader, ParsesWhatWriteHeaderWrote) {
  const HeaderCase cases[] = {{"a.txt", 0, false},
                              {"a.txt", 2, true},
                              {"empty file", 300, false},
                              {LongName(255), 1ull << 40, true}};
  for (const HeaderCase& item : cases) {
    ref::Bytes bytes = ref::Header(item.name, item.size, item.high_first);
    bytes.push_back('\x7F');
    std::istringstream stream(ref::ToString(bytes));
    hamarc::Entry entry;
    bool more = false;
    const Caught caught = Try([&more, &stream, &entry]() {
      more = hamarc::ReadHeader(stream, entry, false);
    });
    ASSERT_FALSE(caught.threw) << "функция ReadHeader на заголовке \""
                               << item.name << "\" дала «" << caught.message << "»";
    ASSERT_TRUE(more) << "функция ReadHeader: заголовок есть, обязана вернуть true";
    EXPECT_EQ(entry.name_, item.name) << "функция ReadHeader: имя записи";
    EXPECT_EQ(entry.size_, item.size)
        << "функция ReadHeader: размер записи, 8 байтов little-endian";
    EXPECT_EQ(entry.high_first_, item.high_first)
        << "функция ReadHeader: порядок полубайтов берётся из байта типа";
    EXPECT_EQ(stream.get(), 0x7F)
        << "функция ReadHeader: обязана остановиться сразу после размера, иначе"
           " данные файла прочитаются со сдвигом";
  }
}

TEST(L0Storage_ReadHeader, ZeroTagEndsTheArchive) {
  const ref::Bytes bytes = ref::Terminator();
  std::istringstream stream(ref::ToString(bytes));
  hamarc::Entry entry;
  bool more = true;
  const Caught caught = Try([&more, &stream, &entry]() {
    more = hamarc::ReadHeader(stream, entry, false);
  });
  EXPECT_FALSE(caught.threw) << "функция ReadHeader на нулевом байте конца"
                                " архива дала «" << caught.message << "»";
  EXPECT_FALSE(more)
      << "функция ReadHeader: нулевой байт типа означает конец архива, обязана"
         " вернуть false";
}

TEST(L0Storage_ReadHeader, RejectsBytesAfterTheEnd) {
  ref::Bytes bytes = ref::Terminator();
  bytes.push_back('\x01');
  std::istringstream stream(ref::ToString(bytes));
  hamarc::Entry entry;
  const Caught caught = Try([&stream, &entry]() {
    hamarc::ReadHeader(stream, entry, false);
  });
  EXPECT_TRUE(caught.threw)
      << "функция ReadHeader: после нулевого байта архив обязан кончаться,"
         " лишние байты — повод для ошибки";
  EXPECT_EQ(caught.message, "Лишние байты после конца архива")
      << "функция ReadHeader: текст сообщения о лишних байтах";
}

TEST(L0Storage_ReadHeader, RejectsUnknownTag) {
  for (int tag = 3; tag < 256; tag += 17) {
    ref::Bytes bytes = ref::CodeByte(static_cast<std::uint8_t>(tag));
    ref::Append(bytes, ref::CodeByte(1));
    ref::Append(bytes, ref::CodeString("a"));
    ref::Append(bytes, ref::CodeSize(0));
    std::istringstream stream(ref::ToString(bytes));
    hamarc::Entry entry;
    const Caught caught = Try([&stream, &entry]() {
      hamarc::ReadHeader(stream, entry, false);
    });
    ASSERT_TRUE(caught.threw)
        << "функция ReadHeader: байт типа " << tag
        << " не бывает, бывают только 0, 1 и 2";
    ASSERT_EQ(caught.message, "Недопустимый тип записи")
        << "функция ReadHeader: текст сообщения о типе записи";
  }
}

TEST(L0Storage_ReadHeader, ChecksTheNameFromTheArchive) {
  ref::Bytes bytes = ref::CodeByte(1);
  ref::Append(bytes, ref::CodeByte(3));
  ref::Append(bytes, ref::CodeString("../"));
  ref::Append(bytes, ref::CodeSize(0));
  std::istringstream stream(ref::ToString(bytes));
  hamarc::Entry entry;
  const Caught caught = Try([&stream, &entry]() {
    hamarc::ReadHeader(stream, entry, false);
  });
  EXPECT_TRUE(caught.threw)
      << "функция ReadHeader: имя из архива обязано проходить CheckName, иначе"
         " архив сможет писать файлы мимо текущей папки";
  EXPECT_EQ(caught.message, "Недопустимое имя файла в архиве")
      << "функция ReadHeader: текст сообщения приходит из CheckName";
}

TEST(L0Storage_ReadHeader, ReadsNameOfTheGivenLength) {
  ref::Bytes bytes = ref::CodeByte(1);
  ref::Append(bytes, ref::CodeByte(2));
  ref::Append(bytes, ref::CodeString("ab"));
  ref::Append(bytes, ref::CodeSize(7));
  std::istringstream stream(ref::ToString(bytes));
  hamarc::Entry entry;
  hamarc::ReadHeader(stream, entry, false);
  EXPECT_EQ(entry.name_, "ab")
      << "функция ReadHeader: читается ровно столько байтов имени, сколько"
         " сказано в байте длины";
  EXPECT_EQ(entry.size_, 7u) << "функция ReadHeader: размер после имени";
}

TEST(L0Storage_ReadHeader, ClearsTheNameOfTheOldEntry) {
  ref::Bytes bytes = ref::Header(MakeItem("b", 1, false));
  std::istringstream stream(ref::ToString(bytes));
  hamarc::Entry entry = MakeEntry("старое имя", 99, true);
  hamarc::ReadHeader(stream, entry, false);
  EXPECT_EQ(entry.name_, "b")
      << "функция ReadHeader: имя предыдущей записи обязано стираться, иначе"
         " имена файлов склеятся";
  EXPECT_EQ(entry.size_, 1u)
      << "функция ReadHeader: размер предыдущей записи обязан обнуляться перед"
         " сборкой нового";
}

TEST(L0Storage_CheckMagic, AcceptsTheRightMagic) {
  ref::Bytes bytes = ref::Magic();
  bytes.push_back('\x7F');
  std::istringstream stream(ref::ToString(bytes));
  const Caught caught =
      Try([&stream]() { hamarc::CheckMagic(stream, false); });
  EXPECT_FALSE(caught.threw) << "функция CheckMagic на правильной магии дала «"
                             << caught.message << "»";
  EXPECT_EQ(stream.get(), 0x7F)
      << "функция CheckMagic: обязана прочитать ровно четыре байта, то есть"
         " восемь слов";
}

TEST(L0Storage_CheckMagic, RejectsForeignMagic) {
  const char* foreign[] = {"HAF2", "XAF1", "haf1", "HAF", "ZZZZ"};
  for (const char* text : foreign) {
    std::string padded = text;
    while (padded.size() < 4) {
      padded += '\0';
    }
    std::istringstream stream(ref::ToString(ref::CodeString(padded)));
    const Caught caught =
        Try([&stream]() { hamarc::CheckMagic(stream, false); });
    ASSERT_TRUE(caught.threw) << "функция CheckMagic: магия \"" << text
                              << "\" не наша, обязана быть ошибка";
    ASSERT_EQ(caught.message, "Ожидался архив формата HAF1")
        << "функция CheckMagic: текст сообщения";
  }
}

TEST(L0Storage_EncodeFile, MatchesReference) {
  const std::uint64_t big = support::Scale(hamarc::kBufferSize * 2 + 5, 100);
  const std::uint64_t sizes[] = {0,
                                 1,
                                 2,
                                 255,
                                 256,
                                 support::Scale(hamarc::kBufferSize - 1, 7),
                                 support::Scale(hamarc::kBufferSize, 8),
                                 support::Scale(hamarc::kBufferSize + 1, 9),
                                 big};
  for (std::uint64_t size : sizes) {
    for (int high_first = 0; high_first < 2; ++high_first) {
      const ref::Bytes data = support::Pattern(size, 7);
      std::istringstream input(ref::ToString(data));
      std::ostringstream output;
      hamarc::EncodeFile(input, output,
                         MakeEntry("a", size, high_first != 0));
      ASSERT_TRUE(support::BytesEqual(Written(output),
                                      ref::CodePayload(data, high_first != 0)))
          << "функция EncodeFile: размер " << size << ", порядок "
          << (high_first != 0 ? "high" : "low")
          << "; каждый байт данных превращается в два слова, при --order=high"
             " первым идёт слово старшего полубайта";
    }
  }
}

TEST(L0Storage_EncodeFile, WritesExactlyTwiceTheSize) {
  const ref::Bytes data = support::Pattern(300, 1);
  std::istringstream input(ref::ToString(data));
  std::ostringstream output;
  hamarc::EncodeFile(input, output, MakeEntry("a", 200, false));
  EXPECT_EQ(Written(output).size(), 400u)
      << "функция EncodeFile: пишется ровно 2 * entry.size_ слов, даже если во"
         " входном потоке байтов больше";
}

TEST(L0Storage_DecodeFile, MatchesReference) {
  const std::uint64_t big = support::Scale(hamarc::kBufferSize * 2 + 5, 100);
  const std::uint64_t sizes[] = {0,
                                 1,
                                 2,
                                 255,
                                 support::Scale(hamarc::kBufferSize - 1, 7),
                                 support::Scale(hamarc::kBufferSize, 8),
                                 support::Scale(hamarc::kBufferSize + 1, 9),
                                 big};
  for (std::uint64_t size : sizes) {
    for (int high_first = 0; high_first < 2; ++high_first) {
      const ref::Bytes data = support::Pattern(size, 11);
      const ref::Bytes coded = ref::CodePayload(data, high_first != 0);
      std::istringstream input(ref::ToString(coded));
      std::ostringstream output;
      hamarc::DecodeFile(input, output, MakeEntry("a", size, high_first != 0),
                         false);
      ASSERT_TRUE(support::BytesEqual(Written(output), data))
          << "функция DecodeFile: размер " << size << ", порядок "
          << (high_first != 0 ? "high" : "low");
    }
  }
}

TEST(L0Storage_DecodeFile, CorrectsSingleErrorsAndReportsDouble) {
  const ref::Bytes data = support::Pattern(16, 3);
  ref::Bytes coded = ref::CodePayload(data, false);
  support::FlipBit(coded, 5);
  std::istringstream input(ref::ToString(coded));
  std::ostringstream output;
  const Caught caught = Try([&input, &output]() {
    hamarc::DecodeFile(input, output, MakeEntry("a", 16, false), false);
  });
  EXPECT_FALSE(caught.threw)
      << "функция DecodeFile: одна испорченная позиция в слове обязана"
         " исправляться, а не давать «" << caught.message << "»";
  EXPECT_TRUE(support::BytesEqual(Written(output), data))
      << "функция DecodeFile: после исправления данные обязаны совпасть";

  ref::Bytes broken = ref::CodePayload(data, false);
  support::FlipBit(broken, 5);
  support::FlipBit(broken, 6);
  std::istringstream bad_input(ref::ToString(broken));
  std::ostringstream bad_output;
  const Caught bad = Try([&bad_input, &bad_output]() {
    hamarc::DecodeFile(bad_input, bad_output, MakeEntry("a", 16, false), false);
  });
  EXPECT_TRUE(bad.threw)
      << "функция DecodeFile: две испорченные позиции одного слова обязаны"
         " стать ошибкой";
  EXPECT_EQ(bad.message, "Обнаружена двойная битовая ошибка")
      << "функция DecodeFile: текст сообщения приходит из DecodeNibble";
}

TEST(L0Storage_DecodeFile, PassesStrictDown) {
  const ref::Bytes data = support::Pattern(4, 3);
  ref::Bytes coded = ref::CodePayload(data, false);
  support::FlipBit(coded, 1);
  std::istringstream input(ref::ToString(coded));
  std::ostringstream output;
  const Caught caught = Try([&input, &output]() {
    hamarc::DecodeFile(input, output, MakeEntry("a", 4, false), true);
  });
  EXPECT_TRUE(caught.threw)
      << "функция DecodeFile: флаг strict обязан доходить до JoinWords";
  EXPECT_EQ(caught.message, "Обнаружена битовая ошибка в строгом режиме")
      << "функция DecodeFile: текст сообщения строгого режима";
}

TEST(L0Storage_SkipData, ConsumesTwiceTheSize) {
  const std::uint64_t sizes[] = {0,
                                 1,
                                 300,
                                 support::Scale(hamarc::kBufferSize - 1, 7),
                                 support::Scale(hamarc::kBufferSize, 8),
                                 support::Scale(hamarc::kBufferSize + 1, 9)};
  for (std::uint64_t size : sizes) {
    ref::Bytes bytes = support::Pattern(2 * size, 5);
    bytes.push_back('\x7F');
    std::istringstream stream(ref::ToString(bytes));
    const Caught caught =
        Try([&stream, size]() { hamarc::SkipData(stream, size); });
    ASSERT_FALSE(caught.threw) << "функция SkipData(" << size << ") дала «"
                               << caught.message << "»";
    ASSERT_EQ(stream.get(), 0x7F)
        << "функция SkipData(" << size
        << "): в архиве на каждый байт данных приходится два слова, пропустить"
           " нужно ровно 2 * size байтов";
  }
}

TEST(L0Storage_SkipData, RejectsImpossibleSize) {
  std::istringstream stream("");
  const Caught caught = Try([&stream]() {
    hamarc::SkipData(stream, std::numeric_limits<std::uint64_t>::max());
  });
  EXPECT_TRUE(caught.threw)
      << "функция SkipData: размер, который не влезает в смещение потока,"
         " обязан быть отвергнут до цикла — иначе битый архив зациклит программу";
  EXPECT_EQ(caught.message, "Недопустимый размер записи")
      << "функция SkipData: текст сообщения";
}

TEST(L0Storage_CopyData, CopiesTwiceTheSizeVerbatim) {
  const std::uint64_t sizes[] = {0,
                                 1,
                                 300,
                                 support::Scale(hamarc::kBufferSize - 1, 7),
                                 support::Scale(hamarc::kBufferSize, 8),
                                 support::Scale(hamarc::kBufferSize + 1, 9)};
  for (std::uint64_t size : sizes) {
    ref::Bytes bytes = support::Pattern(2 * size, 13);
    ref::Bytes tail = bytes;
    tail.push_back('\x7F');
    std::istringstream input(ref::ToString(tail));
    std::ostringstream output;
    hamarc::CopyData(input, output, size);
    ASSERT_TRUE(support::BytesEqual(Written(output), bytes))
        << "функция CopyData(" << size
        << "): слова копируются как есть, ровно 2 * size байтов";
    ASSERT_EQ(input.get(), 0x7F)
        << "функция CopyData(" << size << "): лишние байты читать нельзя";
  }
}

TEST(L0Storage_Remember, RejectsRepeatedNames) {
  std::set<std::string> names;
  EXPECT_FALSE(Try([&names]() { hamarc::Remember(names, "a.txt"); }).threw)
      << "функция Remember: первое имя обязано приниматься";
  const Caught caught =
      Try([&names]() { hamarc::Remember(names, "a.txt"); });
  EXPECT_TRUE(caught.threw)
      << "функция Remember: повтор имени обязан быть ошибкой — иначе в архиве"
         " окажутся два файла с одним именем";
  EXPECT_EQ(caught.message, "Файл повторяется: a.txt")
      << "функция Remember: текст сообщения обязан называть имя";
  EXPECT_FALSE(Try([&names]() { hamarc::Remember(names, "b.txt"); }).threw)
      << "функция Remember: другое имя обязано приниматься";
  EXPECT_EQ(names.size(), 2u)
      << "функция Remember: имя обязано попадать в множество";
}

TEST(L0Storage_CheckFound, ReportsTheFirstMissingName) {
  EXPECT_FALSE(Try([]() { hamarc::CheckFound(std::set<std::string>()); }).threw)
      << "функция CheckFound: пустое множество — все файлы найдены";
  const std::set<std::string> missing = {"b.txt", "a.txt"};
  const Caught caught =
      Try([&missing]() { hamarc::CheckFound(missing); });
  EXPECT_TRUE(caught.threw)
      << "функция CheckFound: непустое множество значит, что часть файлов в"
         " архиве не нашлась";
  EXPECT_EQ(caught.message, "Файл отсутствует в архиве: a.txt")
      << "функция CheckFound: текст сообщения обязан называть имя";
}

TEST_F(L0Storage_PendingFile, CreatesTemporaryDirectoryAndCommits) {
  const std::filesystem::path target = "result.bin";
  {
    hamarc::PendingFile pending(target);
    EXPECT_TRUE(std::filesystem::is_directory("result.bin.hamarc-tmp"))
        << "класс PendingFile: конструктор обязан создать папку <цель>.hamarc-tmp";
    EXPECT_EQ(pending.Path(),
              std::filesystem::path("result.bin.hamarc-tmp") / "data")
        << "класс PendingFile: файл пишется в <цель>.hamarc-tmp/data";
    support::WriteText(pending.Path(), "payload");
    pending.Commit();
    EXPECT_TRUE(std::filesystem::exists(target))
        << "класс PendingFile: Commit обязан переименовать временный файл в цель";
  }
  EXPECT_FALSE(std::filesystem::exists("result.bin.hamarc-tmp"))
      << "класс PendingFile: деструктор обязан убрать временную папку";
  EXPECT_EQ(ref::ToString(support::ReadFile(target)), "payload")
      << "класс PendingFile: Commit не должен портить содержимое";
}

TEST_F(L0Storage_PendingFile, RemovesEverythingWhenNoCommit) {
  {
    hamarc::PendingFile pending("result.bin");
    support::WriteText(pending.Path(), "payload");
  }
  EXPECT_FALSE(std::filesystem::exists("result.bin"))
      << "класс PendingFile: без Commit цель не должна появляться — на этом"
         " держится «при ошибке архив остаётся прежним»";
  EXPECT_FALSE(std::filesystem::exists("result.bin.hamarc-tmp"))
      << "класс PendingFile: деструктор обязан убрать и папку, и файл data";
}

TEST_F(L0Storage_PendingFile, RefusesExistingDirectory) {
  std::filesystem::create_directory("result.bin.hamarc-tmp");
  const Caught caught = Try([]() { hamarc::PendingFile pending("result.bin"); });
  EXPECT_TRUE(caught.threw)
      << "класс PendingFile: чужая временная папка значит, что рядом работает"
         " другой hamarc, затирать её нельзя";
  EXPECT_EQ(caught.message,
            std::string("Временная папка уже существует: result.bin.hamarc-tmp"))
      << "класс PendingFile: текст сообщения обязан называть папку";
  EXPECT_TRUE(std::filesystem::exists("result.bin.hamarc-tmp"))
      << "класс PendingFile: чужая папка не должна удаляться";
}

TEST_F(L0Storage_OpenInput, OpensAndThrows) {
  support::WriteText("a.txt", "x");
  std::ifstream input = hamarc::OpenInput("a.txt");
  EXPECT_TRUE(input.is_open()) << "функция OpenInput: файл обязан открыться";
  EXPECT_EQ(input.exceptions(), std::ios::badbit | std::ios::failbit)
      << "функция OpenInput: на потоке обязаны быть включены исключения, иначе"
         " обрезанный архив прочитается как мусор";
  const Caught caught = Try([]() { hamarc::OpenInput("missing.txt"); });
  EXPECT_TRUE(caught.threw)
      << "функция OpenInput: отсутствующий файл обязан быть ошибкой";
  EXPECT_EQ(caught.message, "Не удалось открыть: missing.txt")
      << "функция OpenInput: текст сообщения обязан называть путь";
}

TEST_F(L0Storage_OpenOutput, CreatesAndThrows) {
  std::ofstream output = hamarc::OpenOutput("a.txt");
  EXPECT_TRUE(output.is_open()) << "функция OpenOutput: файл обязан создаться";
  EXPECT_EQ(output.exceptions(), std::ios::badbit | std::ios::failbit)
      << "функция OpenOutput: на потоке обязаны быть включены исключения";
  output.close();
  const Caught caught =
      Try([]() { hamarc::OpenOutput("no-such-directory/a.txt"); });
  EXPECT_TRUE(caught.threw)
      << "функция OpenOutput: запись в несуществующую папку обязана быть ошибкой";
  EXPECT_EQ(caught.message, "Не удалось записать: no-such-directory/a.txt")
      << "функция OpenOutput: текст сообщения обязан называть путь";
}

TEST_F(L0Storage_CheckDifferent, CatchesTheSameFile) {
  support::WriteText("a.txt", "x");
  support::WriteText("b.txt", "y");
  const Caught same = Try([]() { hamarc::CheckDifferent("a.txt", "a.txt"); });
  EXPECT_TRUE(same.threw)
      << "функция CheckDifferent: класть файл сам в себя нельзя";
  EXPECT_EQ(same.message, "Исходный и целевой файлы совпадают: a.txt")
      << "функция CheckDifferent: текст сообщения обязан называть путь";

  const Caught aliased =
      Try([]() { hamarc::CheckDifferent("a.txt", "./a.txt"); });
  EXPECT_TRUE(aliased.threw)
      << "функция CheckDifferent: пути сравниваются через fs::equivalent, а не"
         " как строки, поэтому ./a.txt это тот же файл";

  EXPECT_FALSE(Try([]() { hamarc::CheckDifferent("a.txt", "b.txt"); }).threw)
      << "функция CheckDifferent: разные файлы — это нормально";
  EXPECT_FALSE(Try([]() { hamarc::CheckDifferent("missing", "a.txt"); }).threw)
      << "функция CheckDifferent: несуществующий файл проверять нечем, ошибки"
         " быть не должно";
}

// Сборка из помощников: AddFiles, CopyEntries и диспетчер Run. Они тоже лежат
// в анонимном пространстве имён, поэтому упавший тест называет их по имени.

class L0Storage_AddFiles : public support::TempTest {};
class L0Storage_CopyEntries : public support::TempTest {};
class L0Storage_Run : public support::TempTest {};

namespace {

hamarc::Options Task(hamarc::Action action, const std::string& archive,
                     const std::vector<std::string>& files,
                     bool high_first = false, bool strict = false) {
  hamarc::Options options;
  options.action_ = action;
  options.archive_ = archive;
  options.files_ = files;
  options.high_first_ = high_first;
  options.strict_ = strict;
  return options;
}

ref::Item MakeRefItem(const std::string& name, const ref::Bytes& data,
                      bool high_first) {
  ref::Item item;
  item.name = name;
  item.data = data;
  item.high_first = high_first;
  return item;
}

}  // namespace

TEST_F(L0Storage_AddFiles, WritesHeaderAndDataOfEveryFile) {
  const ref::Bytes first = support::Pattern(17, 1);
  const ref::Bytes second = ref::Bytes();
  support::WriteFile("one", first);
  support::WriteFile("two", second);

  std::ostringstream output;
  std::set<std::string> names;
  const Caught caught = Try([&output, &names]() {
    hamarc::AddFiles(Task(hamarc::Action::kCreate, "a.haf", {"one", "two"}),
                     output, names);
  });
  ASSERT_FALSE(caught.threw) << "функция AddFiles дала «" << caught.message << "»";

  ref::Bytes expected = ref::Header("one", first.size(), false);
  ref::Append(expected, ref::CodePayload(first, false));
  ref::Append(expected, ref::Header("two", second.size(), false));
  ref::Append(expected, ref::CodePayload(second, false));
  EXPECT_TRUE(support::BytesEqual(Written(output), expected))
      << "функция AddFiles: на каждый файл пишется заголовок, сразу за ним"
         " закодированные данные, в порядке имён из options.files_";
  EXPECT_EQ(names.size(), 2u)
      << "функция AddFiles: имена обязаны попадать в множество names, иначе"
         " повторы не будут замечены";
}

TEST_F(L0Storage_AddFiles, UsesTheOrderFromOptions) {
  const ref::Bytes data = support::Pattern(8, 2);
  support::WriteFile("one", data);
  std::ostringstream output;
  std::set<std::string> names;
  hamarc::AddFiles(Task(hamarc::Action::kCreate, "a.haf", {"one"}, true), output,
                   names);
  ref::Bytes expected = ref::Header("one", data.size(), true);
  ref::Append(expected, ref::CodePayload(data, true));
  EXPECT_TRUE(support::BytesEqual(Written(output), expected))
      << "функция AddFiles: options.high_first_ обязан попадать и в байт типа"
         " записи, и в порядок полубайтов данных";
}

TEST_F(L0Storage_AddFiles, TakesOnlyTheFileNameFromThePath) {
  std::filesystem::create_directory("sub");
  const ref::Bytes data = ref::FromString("deep");
  support::WriteFile("sub/a.txt", data);
  std::ostringstream output;
  std::set<std::string> names;
  hamarc::AddFiles(Task(hamarc::Action::kCreate, "a.haf", {"sub/a.txt"}), output,
                   names);
  ref::Bytes expected = ref::Header("a.txt", data.size(), false);
  ref::Append(expected, ref::CodePayload(data, false));
  EXPECT_TRUE(support::BytesEqual(Written(output), expected))
      << "функция AddFiles: в архив пишется path.filename(), иначе CheckName"
         " отверг бы имя со слэшем";
}

TEST_F(L0Storage_CopyEntries, CopiesEveryEntryAndRemembersNames) {
  const ref::Bytes first = support::Pattern(11, 1);
  const ref::Bytes second = support::Pattern(12, 2);
  std::vector<ref::Item> items = {MakeRefItem("one", first, false),
                                  MakeRefItem("two", second, true)};
  support::WriteFile("a.haf", ref::BuildArchive(items));

  std::ostringstream output;
  std::set<std::string> names;
  std::set<std::string> remove;
  const Caught caught = Try([&output, &names, &remove]() {
    hamarc::CopyEntries("a.haf", output, names, remove);
  });
  ASSERT_FALSE(caught.threw) << "функция CopyEntries дала «" << caught.message
                             << "»";

  ref::Bytes expected;
  for (const ref::Item& item : items) {
    ref::Append(expected, ref::Header(item));
    ref::Append(expected, ref::CodePayload(item.data, item.high_first));
  }
  EXPECT_TRUE(support::BytesEqual(Written(output), expected))
      << "функция CopyEntries: записи переносятся словами как есть, без"
         " перекодирования и без магии";
  EXPECT_EQ(names.size(), 2u)
      << "функция CopyEntries: имена обязаны попадать в names";
}

TEST_F(L0Storage_CopyEntries, SkipsNamesFromTheRemoveSet) {
  const ref::Bytes first = support::Pattern(13, 1);
  const ref::Bytes second = support::Pattern(14, 2);
  support::WriteFile("a.haf",
                     ref::BuildArchive({MakeRefItem("one", first, false),
                                        MakeRefItem("two", second, false)}));
  std::ostringstream output;
  std::set<std::string> names;
  std::set<std::string> remove = {"two"};
  hamarc::CopyEntries("a.haf", output, names, remove);

  ref::Bytes expected = ref::Header("one", first.size(), false);
  ref::Append(expected, ref::CodePayload(first, false));
  EXPECT_TRUE(support::BytesEqual(Written(output), expected))
      << "функция CopyEntries: запись из множества remove обязана пропускаться"
         " через SkipData, а не копироваться";
  EXPECT_TRUE(remove.empty())
      << "функция CopyEntries: найденное имя обязано исчезать из remove — по"
         " остатку CheckFound понимает, что удалять было нечего";
}

TEST_F(L0Storage_CopyEntries, ChecksTheMagicFirst) {
  ref::Bytes archive = ref::CodeString("HAF2");
  ref::Append(archive, ref::Terminator());
  support::WriteFile("a.haf", archive);
  std::ostringstream output;
  std::set<std::string> names;
  std::set<std::string> remove;
  const Caught caught = Try([&output, &names, &remove]() {
    hamarc::CopyEntries("a.haf", output, names, remove);
  });
  EXPECT_TRUE(caught.threw)
      << "функция CopyEntries: чужой архив обязан отсеиваться CheckMagic";
  EXPECT_EQ(caught.message, "Ожидался архив формата HAF1")
      << "функция CopyEntries: текст сообщения приходит из CheckMagic";
}

TEST_F(L0Storage_Run, ReadingOperationsDoNotTouchTheArchive) {
  support::WriteFile("one", support::Pattern(9, 1));
  std::ostringstream sink;
  hamarc::Run(Task(hamarc::Action::kCreate, "a.haf", {"one"}), sink);
  const ref::Bytes archive = support::ReadFile("a.haf");

  std::ostringstream listed;
  hamarc::Run(Task(hamarc::Action::kList, "a.haf", {}), listed);
  EXPECT_EQ(listed.str(), "one\n")
      << "функция Run: --list обязан уходить в ReadArchive и печатать имена";
  EXPECT_TRUE(support::BytesEqual(support::ReadFile("a.haf"), archive))
      << "функция Run: --list не должен перезаписывать архив; если условие"
         " диспетчера перепутано, список уйдёт в WriteArchive";

  std::filesystem::remove("one");
  std::ostringstream extracted;
  hamarc::Run(Task(hamarc::Action::kExtract, "a.haf", {}), extracted);
  EXPECT_TRUE(std::filesystem::exists("one"))
      << "функция Run: --extract обязан уходить в ReadArchive и доставать файлы";
  EXPECT_TRUE(support::BytesEqual(support::ReadFile("a.haf"), archive))
      << "функция Run: --extract не должен трогать архив";
}

TEST_F(L0Storage_Run, WritingOperationsRebuildTheArchive) {
  support::WriteFile("one", support::Pattern(9, 1));
  support::WriteFile("two", support::Pattern(10, 2));
  std::ostringstream sink;
  hamarc::Run(Task(hamarc::Action::kCreate, "a.haf", {"one"}), sink);
  ASSERT_TRUE(std::filesystem::exists("a.haf"))
      << "функция Run: --create обязан уходить в WriteArchive";
  hamarc::Run(Task(hamarc::Action::kAppend, "a.haf", {"two"}), sink);
  hamarc::Run(Task(hamarc::Action::kDelete, "a.haf", {"one"}), sink);
  EXPECT_TRUE(support::BytesEqual(
      support::ReadFile("a.haf"),
      ref::BuildArchive({MakeRefItem("two", support::Pattern(10, 2), false)})))
      << "функция Run: --append и --delete обязаны уходить в WriteArchive";
  EXPECT_EQ(sink.str(), "")
      << "функция Run: пишущие операции ничего не печатают в поток вывода";
}
