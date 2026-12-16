// Слой 5: сам бинарник hamarc. Проверяются коды возврата, тексты в stderr и
// формат вывода --list; сюда приходят ошибки bin/main.cpp.

#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

#include <gtest/gtest.h>

#include "support.h"

#ifndef HAMARC_EXE
#define HAMARC_EXE "hamarc"
#endif

namespace {

std::vector<std::string> Command(const std::vector<std::string>& args) {
  std::vector<std::string> result;
  result.push_back(HAMARC_EXE);
  for (std::size_t index = 0; index < args.size(); ++index) {
    result.push_back(args[index]);
  }
  return result;
}

std::string Join(const std::vector<std::string>& args) {
  std::string text = "hamarc";
  for (std::size_t index = 0; index < args.size(); ++index) {
    text += " " + args[index];
  }
  return text;
}

}  // namespace

class L5Cli : public support::TempTest {
 protected:
  support::RunResult Call(const std::vector<std::string>& args) {
    return support::Run(Command(args), dir_);
  }

  ::testing::AssertionResult Ok(const std::vector<std::string>& args) {
    const support::RunResult result = Call(args);
    if (result.exited_normally && result.code == 0 && result.err.empty()) {
      return ::testing::AssertionSuccess();
    }
    return ::testing::AssertionFailure()
           << Join(args) << ": код возврата " << result.code
           << ", stderr «" << result.err << "», stdout «" << result.out << "»";
  }

  ::testing::AssertionResult Fails(const std::vector<std::string>& args,
                                   const std::string& message) {
    const support::RunResult result = Call(args);
    if (!result.exited_normally) {
      return ::testing::AssertionFailure()
             << Join(args) << ": программа упала, а должна была вернуть 1 и"
                              " напечатать «hamarc: " << message << "»";
    }
    if (result.code != 1) {
      return ::testing::AssertionFailure()
             << Join(args) << ": код возврата " << result.code
             << ", ожидался 1; stderr «" << result.err << "»";
    }
    if (result.err != "hamarc: " + message + "\n") {
      return ::testing::AssertionFailure()
             << Join(args) << ": stderr «" << result.err
             << "», ожидалось «hamarc: " << message << "»; main обязан писать"
                " сообщение исключения в stderr с приставкой «hamarc: »";
    }
    return ::testing::AssertionSuccess();
  }

  void Put(const std::string& name, const ref::Bytes& data) {
    support::WriteFile(name, data);
  }
};

TEST_F(L5Cli, NoArgumentsSaysWhatIsMissing) {
  EXPECT_TRUE(Fails({}, "Укажите операцию и имя архива через -f"));
}

TEST_F(L5Cli, UnknownOptionGoesToStderr) {
  EXPECT_TRUE(Fails({"-z", "-f", "a.haf"}, "Неизвестная команда: -z"));
  EXPECT_TRUE(Fails({"-c", "-l", "-f", "a.haf", "x"},
                    "Можно указать только одну операцию"));
  EXPECT_TRUE(Fails({"-l", "-f", "a.haf", "x"},
                    "Для списка не нужно указывать имена файлов"));
}

TEST_F(L5Cli, MissingArchiveGoesToStderr) {
  EXPECT_TRUE(Fails({"-l", "-f", "missing.haf"}, "Не удалось открыть: missing.haf"));
}

TEST_F(L5Cli, SuccessIsSilentAndReturnsZero) {
  Put("a.txt", ref::FromString("First\n"));
  const support::RunResult result = Call({"-c", "-f", "one.haf", "a.txt"});
  EXPECT_EQ(result.code, 0) << "успешное создание архива обязано вернуть 0";
  EXPECT_EQ(result.err, "") << "при успехе в stderr писать нечего";
  EXPECT_EQ(result.out, "") << "при создании архива в stdout писать нечего";
  EXPECT_TRUE(std::filesystem::exists(dir_ / "one.haf"))
      << "архив обязан появиться на диске";
}

TEST_F(L5Cli, ListPrintsNamesToStdout) {
  Put("a.txt", ref::FromString("First\n"));
  Put("b.txt", ref::FromString("Second\n"));
  ASSERT_TRUE(Ok({"-c", "-f", "one.haf", "a.txt", "b.txt"}));
  const support::RunResult result = Call({"-l", "-f", "one.haf"});
  EXPECT_EQ(result.code, 0) << "--list обязан вернуть 0";
  EXPECT_EQ(result.out, "a.txt\nb.txt\n")
      << "--list печатает имена в stdout, по одному в строке";
  EXPECT_EQ(result.err, "") << "--list не должен ничего писать в stderr";
}

TEST_F(L5Cli, TeacherScenario) {
  Put("a.txt", ref::FromString("First\n"));
  Put("b.txt", ref::FromString("Second\n"));
  Put("empty file", ref::Bytes());
  std::filesystem::create_directory(dir_ / "out");

  ASSERT_TRUE(Ok({"-c", "-f", "one.haf", "a.txt"}));
  ASSERT_TRUE(Ok({"-a", "--order=high", "-f", "one.haf", "b.txt"}));
  ASSERT_TRUE(Ok({"-c", "--file=two.haf", "empty file"}));
  ASSERT_TRUE(Ok({"--concatenate", "one.haf", "two.haf", "-f", "all.haf"}));
  ASSERT_TRUE(Ok({"-d", "-f", "all.haf", "a.txt"}));

  const support::RunResult listed = Call({"-l", "-f", "all.haf"});
  EXPECT_EQ(listed.out, "b.txt\nempty file\n")
      << "сценарий create -> append -> concatenate -> delete -> list";

  const support::RunResult selective = support::Run(
      Command({"-x", "--strict", "-f", "../all.haf", "b.txt"}), dir_ / "out");
  EXPECT_EQ(selective.code, 0)
      << "выборочное извлечение в строгом режиме: stderr «" << selective.err << "»";
  EXPECT_EQ(ref::ToString(support::ReadFile(dir_ / "out" / "b.txt")), "Second\n")
      << "b.txt обязан восстановиться байт в байт";
  EXPECT_FALSE(std::filesystem::exists(dir_ / "out" / "empty file"))
      << "при выборочном извлечении лишние файлы появляться не должны";

  const support::RunResult all =
      support::Run(Command({"-x", "-f", "../all.haf"}), dir_ / "out");
  EXPECT_EQ(all.code, 0) << "извлечение всего: stderr «" << all.err << "»";
  EXPECT_TRUE(std::filesystem::exists(dir_ / "out" / "empty file"))
      << "пустой файл обязан извлечься";
  EXPECT_EQ(std::filesystem::file_size(dir_ / "out" / "empty file"), 0u)
      << "пустой файл обязан остаться пустым";
}

TEST_F(L5Cli, DeletingAMissingFileFailsAndKeepsTheArchive) {
  Put("a.txt", ref::FromString("First\n"));
  ASSERT_TRUE(Ok({"-c", "-f", "one.haf", "a.txt"}));
  const ref::Bytes before = support::ReadFile(dir_ / "one.haf");
  EXPECT_TRUE(Fails({"-d", "-f", "one.haf", "missing"},
                    "Файл отсутствует в архиве: missing"));
  EXPECT_TRUE(support::BytesEqual(support::ReadFile(dir_ / "one.haf"), before))
      << "после неудачного удаления архив обязан остаться прежним";
}

TEST_F(L5Cli, DoubleBitErrorIsReportedToTheUser) {
  Put("a.txt", ref::FromString("First\n"));
  ASSERT_TRUE(Ok({"-c", "-f", "one.haf", "a.txt"}));
  ref::Bytes archive = support::ReadFile(dir_ / "one.haf");
  support::FlipBit(archive, 0);
  support::FlipBit(archive, 1);
  support::WriteFile(dir_ / "one.haf", archive);
  EXPECT_TRUE(Fails({"-l", "-f", "one.haf"}, "Обнаружена двойная битовая ошибка"));
}

TEST_F(L5Cli, SingleBitErrorIsRepairedSilently) {
  const ref::Bytes data = ref::FromString("First\n");
  Put("a.txt", data);
  ASSERT_TRUE(Ok({"-c", "-f", "one.haf", "a.txt"}));
  ref::Bytes archive = support::ReadFile(dir_ / "one.haf");
  support::FlipBit(archive, 3);
  support::WriteFile(dir_ / "one.haf", archive);
  std::filesystem::create_directory(dir_ / "out");
  const support::RunResult result =
      support::Run(Command({"-x", "-f", "../one.haf"}), dir_ / "out");
  EXPECT_EQ(result.code, 0)
      << "одиночная ошибка обязана чиниться молча: stderr «" << result.err << "»";
  EXPECT_TRUE(support::BytesEqual(support::ReadFile(dir_ / "out" / "a.txt"), data))
      << "файл обязан восстановиться байт в байт";
}

TEST_F(L5Cli, StrictModeReportsTheError) {
  Put("a.txt", ref::FromString("First\n"));
  ASSERT_TRUE(Ok({"-c", "-f", "one.haf", "a.txt"}));
  ref::Bytes archive = support::ReadFile(dir_ / "one.haf");
  support::FlipBit(archive, 3);
  support::WriteFile(dir_ / "one.haf", archive);
  std::filesystem::create_directory(dir_ / "out");
  const support::RunResult result = support::Run(
      Command({"-x", "--strict", "-f", "../one.haf"}), dir_ / "out");
  EXPECT_EQ(result.code, 1) << "--strict обязан отказаться от битого архива";
  EXPECT_EQ(result.err, "hamarc: Обнаружена битовая ошибка в строгом режиме\n")
      << "--strict: текст сообщения в stderr";
}

TEST_F(L5Cli, TruncatedArchiveIsAnIoError) {
  Put("a.txt", support::Pattern(40, 1));
  ASSERT_TRUE(Ok({"-c", "-f", "one.haf", "a.txt"}));
  ref::Bytes archive = support::ReadFile(dir_ / "one.haf");
  archive.resize(archive.size() / 2);
  support::WriteFile(dir_ / "one.haf", archive);
  EXPECT_TRUE(Fails({"-l", "-f", "one.haf"}, "Ошибка чтения или записи файла"))
      << "обрезанный архив доходит до main как std::ios_base::failure, у него"
         " свой текст сообщения";
}

TEST_F(L5Cli, ConcatenateNeedsTwoArchives) {
  Put("a.txt", ref::FromString("First\n"));
  ASSERT_TRUE(Ok({"-c", "-f", "one.haf", "a.txt"}));
  EXPECT_TRUE(Fails({"-A", "-f", "all.haf", "one.haf"},
                    "Для объединения нужны хотя бы два архива"));
}

TEST_F(L5Cli, OrderIsRejectedForReadingOperations) {
  EXPECT_TRUE(Fails({"-l", "--order=high", "-f", "a.haf"},
                    "--order допускается только при создании и добавлении"));
  EXPECT_TRUE(Fails({"-x", "--order=low", "-f", "a.haf"},
                    "--order допускается только при создании и добавлении"));
}

TEST_F(L5Cli, StrictIsRejectedForWritingOperations) {
  EXPECT_TRUE(Fails({"-c", "--strict", "-f", "a.haf", "x"},
                    "--strict допускается только при извлечении"));
}
