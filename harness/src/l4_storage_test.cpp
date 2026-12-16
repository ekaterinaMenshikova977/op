// Слой 4: операции целиком через публичный Run. Проверяются список, извлечение,
// добавление, удаление, объединение, восстановление после порчи архива и
// поведение при ошибках.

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
  std::string out;
};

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

Caught Execute(const hamarc::Options& options) {
  Caught result;
  std::ostringstream output;
  try {
    hamarc::Run(options, output);
  } catch (const std::exception& error) {
    result.threw = true;
    result.message = error.what();
  }
  result.out = output.str();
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

ref::Item MakeItem(const std::string& name, const ref::Bytes& data,
                   bool high_first = false) {
  ref::Item item;
  item.name = name;
  item.data = data;
  item.high_first = high_first;
  return item;
}

bool HasTemporaryLeftovers() {
  for (const std::filesystem::directory_entry& entry :
       std::filesystem::directory_iterator(".")) {
    if (entry.path().string().find(".hamarc-tmp") != std::string::npos) {
      return true;
    }
  }
  return false;
}

}  // namespace

class L4Storage : public support::TempTest {
 protected:
  void Put(const std::string& name, const ref::Bytes& data) {
    support::WriteFile(name, data);
  }
};

TEST_F(L4Storage, ListPrintsNamesOnePerLine) {
  Put("one", support::Pattern(10, 1));
  Put("two", ref::Bytes());
  Put("three", support::Pattern(3, 2));
  ASSERT_TRUE(Ran(Task(hamarc::Action::kCreate, "a.haf", {"one", "two", "three"})));
  const Caught listed = Execute(Task(hamarc::Action::kList, "a.haf", {}));
  ASSERT_FALSE(listed.threw) << listed.message;
  EXPECT_EQ(listed.out, "one\ntwo\nthree\n")
      << "ReadArchive: --list печатает имена в порядке записей, по одному в"
         " строке, с переводом строки после каждого";
}

TEST_F(L4Storage, ListSkipsDataAndCreatesNothing) {
  Put("one", support::Pattern(support::Scale(8192 * 2 + 3, 200), 1));
  Put("two", support::Pattern(5, 2));
  ASSERT_TRUE(Ran(Task(hamarc::Action::kCreate, "a.haf", {"one", "two"})));
  std::filesystem::remove("one");
  std::filesystem::remove("two");
  const Caught listed = Execute(Task(hamarc::Action::kList, "a.haf", {}));
  ASSERT_FALSE(listed.threw) << listed.message;
  EXPECT_EQ(listed.out, "one\ntwo\n")
      << "SkipData: данные длинного файла нужно пропустить ровно, иначе второй"
         " заголовок прочитается со сдвигом";
  EXPECT_FALSE(std::filesystem::exists("one"))
      << "--list не должен ничего извлекать";
}

TEST_F(L4Storage, ListOfAnArchiveWithoutEntries) {
  support::WriteFile("a.haf", ref::BuildArchive({}));
  const Caught listed = Execute(Task(hamarc::Action::kList, "a.haf", {}));
  ASSERT_FALSE(listed.threw) << "архив без записей — это магия и нулевой байт, «"
                             << listed.message << "»";
  EXPECT_EQ(listed.out, "") << "в архиве нет записей, печатать нечего";
}

TEST_F(L4Storage, ExtractAllRestoresEveryFile) {
  const ref::Bytes first = support::AllByteValues();
  const ref::Bytes second = ref::Bytes();
  const ref::Bytes third = support::Pattern(support::Scale(8192 + 7, 90), 3);
  Put("one", first);
  Put("empty file", second);
  Put("three", third);
  ASSERT_TRUE(Ran(Task(hamarc::Action::kCreate, "a.haf",
                       {"one", "empty file", "three"})));
  std::filesystem::create_directory("out");
  std::filesystem::current_path("out");
  ASSERT_TRUE(Ran(Task(hamarc::Action::kExtract, "../a.haf", {})));
  EXPECT_TRUE(support::BytesEqual(support::ReadFile("one"), first))
      << "DecodeFile: файл one восстановлен неверно";
  EXPECT_TRUE(std::filesystem::exists("empty file"))
      << "пустой файл тоже обязан появиться";
  EXPECT_EQ(std::filesystem::file_size("empty file"), 0u)
      << "пустой файл обязан остаться пустым";
  EXPECT_TRUE(support::BytesEqual(support::ReadFile("three"), third))
      << "DecodeFile: файл длиннее буфера восстановлен неверно";
  EXPECT_FALSE(HasTemporaryLeftovers())
      << "PendingFile: после извлечения временных папок остаться не должно";
}

TEST_F(L4Storage, ExtractTakesOnlyTheNamedFiles) {
  Put("one", support::Pattern(9, 1));
  Put("two", support::Pattern(8, 2));
  ASSERT_TRUE(Ran(Task(hamarc::Action::kCreate, "a.haf", {"one", "two"})));
  std::filesystem::create_directory("out");
  std::filesystem::current_path("out");
  ASSERT_TRUE(Ran(Task(hamarc::Action::kExtract, "../a.haf", {"two"})));
  EXPECT_TRUE(support::BytesEqual(support::ReadFile("two"),
                                  support::Pattern(8, 2)))
      << "названный файл обязан извлечься";
  EXPECT_FALSE(std::filesystem::exists("one"))
      << "ReadArchive: не названный файл обязан пропускаться через SkipData, а"
         " не извлекаться";
}

TEST_F(L4Storage, ExtractHighOrderEntry) {
  const ref::Bytes data = support::AllByteValues();
  Put("a.bin", data);
  ASSERT_TRUE(Ran(Task(hamarc::Action::kCreate, "a.haf", {"a.bin"}, true)));
  std::filesystem::create_directory("out");
  std::filesystem::current_path("out");
  ASSERT_TRUE(Ran(Task(hamarc::Action::kExtract, "../a.haf", {})));
  EXPECT_TRUE(support::BytesEqual(support::ReadFile("a.bin"), data))
      << "DecodeFile: для записи с байтом типа 2 полубайты обязаны"
         " переставляться обратно";
}

TEST_F(L4Storage, ExtractOfAMissingNameIsAnError) {
  Put("one", support::Pattern(4, 1));
  ASSERT_TRUE(Ran(Task(hamarc::Action::kCreate, "a.haf", {"one"})));
  const Caught caught = Execute(Task(hamarc::Action::kExtract, "a.haf", {"two"}));
  EXPECT_TRUE(caught.threw)
      << "CheckFound: имя, которого в архиве нет, обязано быть ошибкой";
  EXPECT_EQ(caught.message, "Файл отсутствует в архиве: two")
      << "CheckFound: текст сообщения обязан называть имя";
}

TEST_F(L4Storage, ExtractOverwritesAnExistingFile) {
  const ref::Bytes data = ref::FromString("new");
  Put("one", data);
  ASSERT_TRUE(Ran(Task(hamarc::Action::kCreate, "a.haf", {"one"})));
  Put("one", ref::FromString("старое содержимое"));
  ASSERT_TRUE(Ran(Task(hamarc::Action::kExtract, "a.haf", {"one"})));
  EXPECT_TRUE(support::BytesEqual(support::ReadFile("one"), data))
      << "PendingFile::Commit: fs::rename обязан заменить существующий файл";
}

TEST_F(L4Storage, CreateRefusesTwoFilesWithTheSameName) {
  std::filesystem::create_directory("sub");
  Put("a.txt", ref::FromString("1"));
  Put("sub/a.txt", ref::FromString("2"));
  const Caught caught =
      Execute(Task(hamarc::Action::kCreate, "a.haf", {"a.txt", "sub/a.txt"}));
  EXPECT_TRUE(caught.threw)
      << "Remember: в архиве окажутся два файла с именем a.txt, это ошибка";
  EXPECT_EQ(caught.message, "Файл повторяется: a.txt")
      << "Remember: текст сообщения";
  EXPECT_FALSE(std::filesystem::exists("a.haf"))
      << "PendingFile: сорвавшееся создание не должно оставлять архив";
  EXPECT_FALSE(HasTemporaryLeftovers())
      << "PendingFile: деструктор обязан убрать временную папку и при ошибке";
}

TEST_F(L4Storage, CreateRefusesToPackTheArchiveItself) {
  Put("one", ref::FromString("1"));
  ASSERT_TRUE(Ran(Task(hamarc::Action::kCreate, "a.haf", {"one"})));
  const Caught caught =
      Execute(Task(hamarc::Action::kCreate, "a.haf", {"a.haf"}));
  EXPECT_TRUE(caught.threw)
      << "CheckDifferent: класть архив в самого себя нельзя";
  EXPECT_EQ(caught.message, "Исходный и целевой файлы совпадают: a.haf")
      << "CheckDifferent: текст сообщения";
}

TEST_F(L4Storage, AppendRefusesAnExistingName) {
  Put("one", ref::FromString("1"));
  ASSERT_TRUE(Ran(Task(hamarc::Action::kCreate, "a.haf", {"one"})));
  const ref::Bytes before = support::ReadFile("a.haf");
  const Caught caught = Execute(Task(hamarc::Action::kAppend, "a.haf", {"one"}));
  EXPECT_TRUE(caught.threw)
      << "Remember: имя one уже есть в архиве, добавлять второе нельзя";
  EXPECT_EQ(caught.message, "Файл повторяется: one")
      << "Remember: текст сообщения";
  EXPECT_TRUE(support::BytesEqual(support::ReadFile("a.haf"), before))
      << "PendingFile: сорвавшееся добавление обязано оставить архив прежним";
}

TEST_F(L4Storage, DeleteOfAMissingNameKeepsTheArchive) {
  Put("one", support::Pattern(16, 1));
  ASSERT_TRUE(Ran(Task(hamarc::Action::kCreate, "a.haf", {"one"})));
  const ref::Bytes before = support::ReadFile("a.haf");
  const Caught caught = Execute(Task(hamarc::Action::kDelete, "a.haf", {"two"}));
  EXPECT_TRUE(caught.threw)
      << "CheckFound: удалять нечего, это ошибка";
  EXPECT_EQ(caught.message, "Файл отсутствует в архиве: two")
      << "CheckFound: текст сообщения";
  EXPECT_TRUE(support::BytesEqual(support::ReadFile("a.haf"), before))
      << "PendingFile: сорвавшееся удаление обязано оставить архив прежним —"
         " новый архив пишется во временную папку и переименовывается только"
         " после успеха";
  EXPECT_FALSE(HasTemporaryLeftovers())
      << "PendingFile: временная папка обязана убираться и при ошибке";
}

TEST_F(L4Storage, DeleteOfEveryEntryLeavesAnEmptyArchive) {
  Put("one", support::Pattern(5, 1));
  Put("two", support::Pattern(6, 2));
  ASSERT_TRUE(Ran(Task(hamarc::Action::kCreate, "a.haf", {"one", "two"})));
  ASSERT_TRUE(Ran(Task(hamarc::Action::kDelete, "a.haf", {"one", "two"})));
  EXPECT_TRUE(support::BytesEqual(support::ReadFile("a.haf"),
                                  ref::BuildArchive({})))
      << "после удаления всех записей остаются магия и нулевой байт конца";
  const Caught listed = Execute(Task(hamarc::Action::kList, "a.haf", {}));
  EXPECT_FALSE(listed.threw) << "пустой архив обязан читаться: «"
                             << listed.message << "»";
  EXPECT_EQ(listed.out, "");
}

TEST_F(L4Storage, ConcatenateRefusesRepeatedNames) {
  Put("one", ref::FromString("1"));
  ASSERT_TRUE(Ran(Task(hamarc::Action::kCreate, "first.haf", {"one"})));
  ASSERT_TRUE(Ran(Task(hamarc::Action::kCreate, "second.haf", {"one"})));
  const Caught caught = Execute(Task(hamarc::Action::kConcatenate, "all.haf",
                                     {"first.haf", "second.haf"}));
  EXPECT_TRUE(caught.threw)
      << "Remember: в обоих архивах есть запись one, склеивать нельзя";
  EXPECT_EQ(caught.message, "Файл повторяется: one")
      << "Remember: текст сообщения";
  EXPECT_FALSE(std::filesystem::exists("all.haf"))
      << "PendingFile: сорвавшееся объединение не должно оставлять архив";
}

TEST_F(L4Storage, ConcatenateRefusesTheTargetAsSource) {
  Put("one", ref::FromString("1"));
  Put("two", ref::FromString("2"));
  ASSERT_TRUE(Ran(Task(hamarc::Action::kCreate, "first.haf", {"one"})));
  ASSERT_TRUE(Ran(Task(hamarc::Action::kCreate, "second.haf", {"two"})));
  const Caught caught = Execute(Task(hamarc::Action::kConcatenate, "first.haf",
                                     {"first.haf", "second.haf"}));
  EXPECT_TRUE(caught.threw)
      << "CheckDifferent: целевой архив не может быть одним из исходных";
  EXPECT_EQ(caught.message, "Исходный и целевой файлы совпадают: first.haf")
      << "CheckDifferent: текст сообщения";
}

TEST_F(L4Storage, EverySingleBitErrorInTheArchiveIsRepaired) {
  const ref::Bytes data = support::Pattern(6, 7);
  Put("a.txt", data);
  ASSERT_TRUE(Ran(Task(hamarc::Action::kCreate, "a.haf", {"a.txt"})));
  const ref::Bytes clean = support::ReadFile("a.haf");
  const std::vector<std::uint64_t> bits =
      support::Sweep(clean.size() * 8, 48);
  for (std::uint64_t bit : bits) {
    ref::Bytes damaged = clean;
    support::FlipBit(damaged, bit);
    support::WriteFile("a.haf", damaged);
    std::filesystem::remove("a.txt");
    const Caught caught = Execute(Task(hamarc::Action::kExtract, "a.haf", {}));
    ASSERT_FALSE(caught.threw)
        << "порча одного бита " << bit << " (байт " << bit / 8 << ", позиция "
        << bit % 8 + 1 << " — " << ref::PositionRole(static_cast<int>(bit % 8) + 1)
        << ") сломала извлечение: «" << caught.message
        << "». Одиночная ошибка в любом слове архива обязана исправляться";
    ASSERT_TRUE(support::BytesEqual(support::ReadFile("a.txt"), data))
        << "после порчи бита " << bit << " файл восстановлен неверно";
  }
}

TEST_F(L4Storage, StrictModeRefusesAnySingleBitError) {
  const ref::Bytes data = support::Pattern(4, 7);
  Put("a.txt", data);
  ASSERT_TRUE(Ran(Task(hamarc::Action::kCreate, "a.haf", {"a.txt"})));
  const ref::Bytes clean = support::ReadFile("a.haf");
  const std::vector<std::uint64_t> bits = support::Sweep(clean.size() * 8, 32);
  for (std::uint64_t bit : bits) {
    ref::Bytes damaged = clean;
    support::FlipBit(damaged, bit);
    support::WriteFile("a.haf", damaged);
    const Caught caught =
        Execute(Task(hamarc::Action::kExtract, "a.haf", {}, false, true));
    ASSERT_TRUE(caught.threw)
        << "строгий режим обязан отказаться извлекать архив с испорченным"
           " битом " << bit << " (байт " << bit / 8 << ", позиция "
        << bit % 8 + 1 << ")";
    ASSERT_EQ(caught.message, "Обнаружена битовая ошибка в строгом режиме")
        << "строгий режим: текст сообщения для испорченного бита " << bit;
  }
  support::WriteFile("a.haf", clean);
  EXPECT_TRUE(Ran(Task(hamarc::Action::kExtract, "a.haf", {}, false, true)))
      << "целый архив строгий режим обязан пропускать";
}

TEST_F(L4Storage, DoubleBitErrorInOneWordIsReported) {
  const ref::Bytes data = support::Pattern(8, 7);
  Put("a.txt", data);
  ASSERT_TRUE(Ran(Task(hamarc::Action::kCreate, "a.haf", {"a.txt"})));
  const ref::Bytes clean = support::ReadFile("a.haf");
  for (std::uint64_t byte = 0; byte < clean.size(); ++byte) {
    for (int first = 0; first < 8; ++first) {
      for (int second = first + 1; second < 8; ++second) {
        if (support::FastMode() && (byte % 7 != 0 || first != 0)) {
          continue;
        }
        ref::Bytes damaged = clean;
        support::FlipBit(damaged, byte * 8 + first);
        support::FlipBit(damaged, byte * 8 + second);
        support::WriteFile("a.haf", damaged);
        // Именно извлечение: --list пропускает данные файла через SkipData и
        // не декодирует их, так что порчу в данных он не увидит.
        const Caught caught = Execute(Task(hamarc::Action::kExtract, "a.haf", {}));
        ASSERT_TRUE(caught.threw)
            << "две ошибки в слове " << byte << " (позиции " << first + 1
            << " и " << second + 1
            << ") прошли молча: декодер обязан сообщить, что восстановить"
               " нельзя";
        ASSERT_EQ(caught.message, "Обнаружена двойная битовая ошибка")
            << "две ошибки в слове " << byte << ": текст сообщения";
      }
    }
  }
}

TEST_F(L4Storage, ForeignMagicIsAnError) {
  ref::Bytes archive = ref::CodeString("HAF2");
  ref::Append(archive, ref::Terminator());
  support::WriteFile("a.haf", archive);
  const Caught caught = Execute(Task(hamarc::Action::kList, "a.haf", {}));
  EXPECT_TRUE(caught.threw) << "CheckMagic: это не архив HamArc";
  EXPECT_EQ(caught.message, "Ожидался архив формата HAF1")
      << "CheckMagic: текст сообщения";
}

TEST_F(L4Storage, BytesAfterTheEndAreAnError) {
  Put("one", ref::FromString("1"));
  ASSERT_TRUE(Ran(Task(hamarc::Action::kCreate, "a.haf", {"one"})));
  ref::Bytes archive = support::ReadFile("a.haf");
  ref::Append(archive, ref::CodeByte(1));
  support::WriteFile("a.haf", archive);
  const Caught caught = Execute(Task(hamarc::Action::kList, "a.haf", {}));
  EXPECT_TRUE(caught.threw)
      << "ReadHeader: после нулевого байта архив обязан кончаться";
  EXPECT_EQ(caught.message, "Лишние байты после конца архива")
      << "ReadHeader: текст сообщения";
}

TEST_F(L4Storage, ForbiddenNameInTheArchiveIsAnError) {
  ref::Bytes archive = ref::Magic();
  ref::Append(archive, ref::Header("../x", 0, false));
  ref::Append(archive, ref::Terminator());
  support::WriteFile("a.haf", archive);
  const Caught caught = Execute(Task(hamarc::Action::kExtract, "a.haf", {}));
  EXPECT_TRUE(caught.threw)
      << "CheckName: имя со слэшем позволило бы писать файлы мимо текущей папки";
  EXPECT_EQ(caught.message, "Недопустимое имя файла в архиве")
      << "CheckName: текст сообщения";
  EXPECT_FALSE(std::filesystem::exists("../x"))
      << "файл мимо текущей папки появиться не должен";
}

TEST_F(L4Storage, TruncatedArchiveIsAnError) {
  Put("one", support::Pattern(40, 1));
  ASSERT_TRUE(Ran(Task(hamarc::Action::kCreate, "a.haf", {"one"})));
  const ref::Bytes clean = support::ReadFile("a.haf");
  const std::vector<std::uint64_t> cuts =
      support::Pick(clean.size(), 24, 5);
  for (std::uint64_t cut : cuts) {
    if (cut == 0) {
      continue;
    }
    support::WriteFile(
        "a.haf", ref::Bytes(clean.begin(),
                            clean.begin() + static_cast<std::ptrdiff_t>(cut)));
    const Caught caught = Execute(Task(hamarc::Action::kList, "a.haf", {}));
    ASSERT_TRUE(caught.threw)
        << "обрезанный до " << cut << " байтов архив обязан быть ошибкой, а не"
           " молча прочитанным мусором: на потоках OpenInput включены"
           " исключения";
  }
}

TEST_F(L4Storage, MissingArchiveIsAnError) {
  const Caught caught = Execute(Task(hamarc::Action::kList, "missing.haf", {}));
  EXPECT_TRUE(caught.threw) << "OpenInput: архива нет";
  EXPECT_EQ(caught.message, "Не удалось открыть: missing.haf")
      << "OpenInput: текст сообщения обязан называть путь";
}

TEST_F(L4Storage, MissingInputFileIsAnError) {
  const Caught caught =
      Execute(Task(hamarc::Action::kCreate, "a.haf", {"missing.txt"}));
  EXPECT_TRUE(caught.threw) << "файла для упаковки нет";
  EXPECT_FALSE(std::filesystem::exists("a.haf"))
      << "PendingFile: сорвавшееся создание не должно оставлять архив";
  EXPECT_FALSE(HasTemporaryLeftovers())
      << "PendingFile: временная папка обязана убираться";
}

TEST_F(L4Storage, FullScenario) {
  Put("a.txt", ref::FromString("First\n"));
  Put("b.txt", ref::FromString("Second\n"));
  Put("empty file", ref::Bytes());
  ASSERT_TRUE(Ran(Task(hamarc::Action::kCreate, "one.haf", {"a.txt"})));
  ASSERT_TRUE(Ran(Task(hamarc::Action::kAppend, "one.haf", {"b.txt"}, true)));
  ASSERT_TRUE(Ran(Task(hamarc::Action::kCreate, "two.haf", {"empty file"})));
  ASSERT_TRUE(Ran(Task(hamarc::Action::kConcatenate, "all.haf",
                       {"one.haf", "two.haf"})));
  ASSERT_TRUE(Ran(Task(hamarc::Action::kDelete, "all.haf", {"a.txt"})));
  const Caught listed = Execute(Task(hamarc::Action::kList, "all.haf", {}));
  ASSERT_FALSE(listed.threw) << listed.message;
  EXPECT_EQ(listed.out, "b.txt\nempty file\n")
      << "после create, append, concatenate и delete в архиве остаются b.txt и"
         " empty file именно в этом порядке";
  std::filesystem::create_directory("out");
  std::filesystem::current_path("out");
  ASSERT_TRUE(Ran(Task(hamarc::Action::kExtract, "../all.haf", {})));
  EXPECT_EQ(ref::ToString(support::ReadFile("b.txt")), "Second\n")
      << "b.txt прошёл через append с --order=high, concatenate и delete";
  EXPECT_TRUE(std::filesystem::exists("empty file"))
      << "пустой файл обязан дойти до конца сценария";
}
