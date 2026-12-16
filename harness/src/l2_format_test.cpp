// Слой 2: байты архива на диске против независимого эталона. Сюда приходят
// ошибки в WriteArchive, WriteHeader, WriteSize, EncodeFile и WriteByte,
// которые round-trip не замечает.

#include <cstdint>
#include <filesystem>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

#include <gtest/gtest.h>

#include "support.h"

#include "arg_parser.h"
#include "storage.h"

namespace {

struct Caught {
  bool threw = false;
  std::string message;
};

Caught Execute(const hamarc::Options& options) {
  Caught result;
  std::ostringstream sink;
  try {
    hamarc::Run(options, sink);
  } catch (const std::exception& error) {
    result.threw = true;
    result.message = error.what();
  }
  return result;
}

::testing::AssertionResult Ran(const hamarc::Options& options) {
  const Caught caught = Execute(options);
  if (!caught.threw) {
    return ::testing::AssertionSuccess();
  }
  return ::testing::AssertionFailure()
         << "операция над архивом " << options.archive_
         << " завершилась ошибкой «" << caught.message
         << "», хотя должна была пройти";
}

hamarc::Options Task(hamarc::Action action, const std::string& archive,
                     const std::vector<std::string>& files,
                     bool high_first = false) {
  hamarc::Options options;
  options.action_ = action;
  options.archive_ = archive;
  options.files_ = files;
  options.high_first_ = high_first;
  return options;
}

ref::Item MakeItem(const std::string& name, const ref::Bytes& data,
                   bool high_first = false) {
  ref::Item item;
  item.name = name;
  item.data = data;
  item.high_first = high_first;
  return item;
}

}  // namespace

class L2Format : public support::TempTest {
 protected:
  void Put(const std::string& name, const ref::Bytes& data) {
    support::WriteFile(name, data);
  }

  ::testing::AssertionResult Archive(const std::string& archive,
                                     const std::vector<ref::Item>& items) {
    return support::ArchiveEqual(support::ReadFile(archive),
                                 ref::BuildArchive(items), items);
  }
};

TEST_F(L2Format, MagicComesFirst) {
  Put("a.txt", ref::FromString("x"));
  ASSERT_TRUE(Ran(Task(hamarc::Action::kCreate, "a.haf", {"a.txt"})));
  const ref::Bytes archive = support::ReadFile("a.haf");
  ASSERT_GE(archive.size(), 8u) << "архив короче своей магии";
  const ref::Bytes head(archive.begin(), archive.begin() + 8);
  EXPECT_TRUE(support::BytesEqual(head, ref::Magic()))
      << "WriteArchive: архив обязан начинаться с четырёх байтов HAF1, то есть"
         " с восьми слов; их проверяет CheckMagic при чтении";
}

TEST_F(L2Format, TerminatorIsOneZeroByte) {
  Put("a.txt", ref::FromString("x"));
  ASSERT_TRUE(Ran(Task(hamarc::Action::kCreate, "a.haf", {"a.txt"})));
  const ref::Bytes archive = support::ReadFile("a.haf");
  ASSERT_GE(archive.size(), 2u);
  const ref::Bytes tail(archive.end() - 2, archive.end());
  EXPECT_TRUE(support::BytesEqual(tail, ref::Terminator()))
      << "WriteArchive: архив обязан кончаться нулевым байтом типа (два нулевых"
         " слова), по нему ReadHeader понимает, что записей больше нет";
}

TEST_F(L2Format, SingleFileMatchesReference) {
  const ref::Bytes data = ref::FromString("Second\n");
  Put("b.txt", data);
  ASSERT_TRUE(Ran(Task(hamarc::Action::kCreate, "a.haf", {"b.txt"})));
  EXPECT_TRUE(Archive("a.haf", {MakeItem("b.txt", data)}));
}

TEST_F(L2Format, EmptyFileMatchesReference) {
  Put("empty file", ref::Bytes());
  ASSERT_TRUE(Ran(Task(hamarc::Action::kCreate, "a.haf", {"empty file"})));
  EXPECT_TRUE(Archive("a.haf", {MakeItem("empty file", ref::Bytes())}))
      << "пустой файл — это заголовок с нулевым размером и ни одного слова"
         " данных";
}

TEST_F(L2Format, AllByteValuesMatchReference) {
  const ref::Bytes data = support::AllByteValues();
  Put("bytes.bin", data);
  ASSERT_TRUE(Ran(Task(hamarc::Action::kCreate, "a.haf", {"bytes.bin"})));
  EXPECT_TRUE(Archive("a.haf", {MakeItem("bytes.bin", data)}))
      << "в файле лежат все 256 значений байта по одному разу";
}

TEST_F(L2Format, SeveralFilesKeepTheirOrder) {
  const ref::Bytes first = support::Pattern(40, 1);
  const ref::Bytes second = support::Pattern(7, 2);
  Put("one", first);
  Put("two", second);
  Put("three", ref::Bytes());
  ASSERT_TRUE(Ran(Task(hamarc::Action::kCreate, "a.haf", {"one", "two", "three"})));
  EXPECT_TRUE(Archive("a.haf", {MakeItem("one", first), MakeItem("two", second),
                                MakeItem("three", ref::Bytes())}))
      << "AddFiles: записи идут в том же порядке, в каком имена пришли в"
         " командной строке";
}

TEST_F(L2Format, HighOrderSwapsOnlyTheFileData) {
  const ref::Bytes data = support::Pattern(32, 4);
  Put("a.txt", data);
  ASSERT_TRUE(Ran(Task(hamarc::Action::kCreate, "a.haf", {"a.txt"}, true)));
  EXPECT_TRUE(Archive("a.haf", {MakeItem("a.txt", data, true)}))
      << "--order=high меняет порядок полубайтов только у данных файла;"
         " заголовок и магия всегда пишутся младшим полубайтом вперёд";
}

TEST_F(L2Format, SizeFieldIsLittleEndian) {
  const ref::Bytes data = support::Pattern(257, 5);
  Put("a.txt", data);
  ASSERT_TRUE(Ran(Task(hamarc::Action::kCreate, "a.haf", {"a.txt"})));
  const ref::Bytes archive = support::ReadFile("a.haf");
  // 8 слов магии + 2 слова типа + 2 слова длины имени + 2 * 5 слов имени.
  const std::uint64_t offset = 8 + 2 + 2 + 2 * 5;
  ASSERT_GE(archive.size(), offset + 16u);
  const ref::Bytes field(archive.begin() + static_cast<std::ptrdiff_t>(offset),
                         archive.begin() + static_cast<std::ptrdiff_t>(offset) + 16);
  EXPECT_TRUE(support::BytesEqual(field, ref::CodeSize(257)))
      << "WriteSize: размер 257 это байты 01 01 00 00 00 00 00 00, младший"
         " первым; каждый байт — два слова";
}

TEST_F(L2Format, FileLongerThanTheBuffer) {
  const ref::Bytes data = support::Pattern(support::Scale(8192 * 2 + 5, 300), 6);
  Put("big.bin", data);
  ASSERT_TRUE(Ran(Task(hamarc::Action::kCreate, "a.haf", {"big.bin"})));
  EXPECT_TRUE(Archive("a.haf", {MakeItem("big.bin", data)}))
      << "EncodeFile: файл длиннее kBufferSize читается несколькими порциями,"
         " на стыке порций байты теряться не должны";
}

TEST_F(L2Format, LongestAllowedName) {
  const std::string name(255, 'n');
  const ref::Bytes data = ref::FromString("x");
  Put(name, data);
  ASSERT_TRUE(Ran(Task(hamarc::Action::kCreate, "a.haf", {name})));
  EXPECT_TRUE(Archive("a.haf", {MakeItem(name, data)}))
      << "имя длиной ровно kMaxName символов обязано записываться целиком";
}

TEST_F(L2Format, AppendMatchesReference) {
  const ref::Bytes first = support::Pattern(20, 1);
  const ref::Bytes second = support::Pattern(21, 2);
  Put("one", first);
  Put("two", second);
  ASSERT_TRUE(Ran(Task(hamarc::Action::kCreate, "a.haf", {"one"})));
  ASSERT_TRUE(Ran(Task(hamarc::Action::kAppend, "a.haf", {"two"}, true)));
  EXPECT_TRUE(Archive("a.haf", {MakeItem("one", first),
                                MakeItem("two", second, true)}))
      << "CopyEntries: старые записи копируются как есть, новая дописывается в"
         " конец со своим байтом типа";
}

TEST_F(L2Format, AppendKeepsTheOrderOfOldEntries) {
  Put("one", support::Pattern(3, 1));
  Put("two", support::Pattern(4, 2));
  Put("three", support::Pattern(5, 3));
  ASSERT_TRUE(Ran(Task(hamarc::Action::kCreate, "a.haf", {"one", "two"})));
  ASSERT_TRUE(Ran(Task(hamarc::Action::kAppend, "a.haf", {"three"})));
  EXPECT_TRUE(Archive("a.haf", {MakeItem("one", support::Pattern(3, 1)),
                                MakeItem("two", support::Pattern(4, 2)),
                                MakeItem("three", support::Pattern(5, 3))}));
}

TEST_F(L2Format, DeleteRemovesExactlyOneEntry) {
  Put("one", support::Pattern(30, 1));
  Put("two", support::Pattern(31, 2));
  Put("three", support::Pattern(32, 3));
  ASSERT_TRUE(Ran(Task(hamarc::Action::kCreate, "a.haf", {"one", "two", "three"})));
  ASSERT_TRUE(Ran(Task(hamarc::Action::kDelete, "a.haf", {"two"})));
  EXPECT_TRUE(Archive("a.haf", {MakeItem("one", support::Pattern(30, 1)),
                                MakeItem("three", support::Pattern(32, 3))}))
      << "CopyEntries: удаляемая запись пропускается через SkipData, остальные"
         " копируются; если SkipData пропустит не столько слов, следующий"
         " заголовок прочитается со сдвигом";
}

TEST_F(L2Format, DeleteKeepsTheByteOrderOfKeptEntries) {
  const ref::Bytes data = support::Pattern(24, 9);
  Put("one", data);
  Put("two", ref::FromString("x"));
  ASSERT_TRUE(Ran(Task(hamarc::Action::kCreate, "a.haf", {"one", "two"}, true)));
  ASSERT_TRUE(Ran(Task(hamarc::Action::kDelete, "a.haf", {"two"})));
  EXPECT_TRUE(Archive("a.haf", {MakeItem("one", data, true)}))
      << "CopyEntries: данные оставленных записей копируются словами как есть,"
         " вместе с их байтом типа — перекодировать их нельзя";
}

TEST_F(L2Format, ConcatenateJoinsBothArchives) {
  const ref::Bytes first = support::Pattern(12, 1);
  const ref::Bytes second = support::Pattern(13, 2);
  Put("one", first);
  Put("two", second);
  ASSERT_TRUE(Ran(Task(hamarc::Action::kCreate, "one.haf", {"one"})));
  ASSERT_TRUE(Ran(Task(hamarc::Action::kCreate, "two.haf", {"two"}, true)));
  ASSERT_TRUE(Ran(Task(hamarc::Action::kConcatenate, "all.haf",
                       {"one.haf", "two.haf"})));
  EXPECT_TRUE(Archive("all.haf", {MakeItem("one", first),
                                  MakeItem("two", second, true)}))
      << "объединение склеивает записи обоих архивов, сохраняя их байты";
}

TEST_F(L2Format, ConcatenateKeepsTheOrderOfArchives) {
  Put("one", ref::FromString("1"));
  Put("two", ref::FromString("2"));
  ASSERT_TRUE(Ran(Task(hamarc::Action::kCreate, "one.haf", {"one"})));
  ASSERT_TRUE(Ran(Task(hamarc::Action::kCreate, "two.haf", {"two"})));
  ASSERT_TRUE(Ran(Task(hamarc::Action::kConcatenate, "all.haf",
                       {"two.haf", "one.haf"})));
  EXPECT_TRUE(Archive("all.haf", {MakeItem("two", ref::FromString("2")),
                                  MakeItem("one", ref::FromString("1"))}))
      << "архивы склеиваются в том порядке, в каком названы в командной строке";
}

TEST_F(L2Format, NameInTheArchiveHasNoDirectories) {
  std::filesystem::create_directory("sub");
  const ref::Bytes data = ref::FromString("deep");
  Put("sub/a.txt", data);
  ASSERT_TRUE(Ran(Task(hamarc::Action::kCreate, "a.haf", {"sub/a.txt"})));
  EXPECT_TRUE(Archive("a.haf", {MakeItem("a.txt", data)}))
      << "AddFiles: в архив попадает path.filename(), иначе CheckName отверг бы"
         " имя со слэшем";
}
