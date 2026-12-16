// Слой 3: разбор командной строки целиком, через публичный ParseArgs.

#include <stdexcept>
#include <string>
#include <vector>

#include <gtest/gtest.h>

#include "support.h"

#include "arg_parser.h"

namespace {

struct Parsed {
  bool threw = false;
  std::string message;
  hamarc::Options options;
};

Parsed Parse(std::vector<std::string> args) {
  args.insert(args.begin(), "hamarc");
  std::vector<char*> argv;
  for (std::size_t index = 0; index < args.size(); ++index) {
    argv.push_back(args[index].data());
  }
  argv.push_back(nullptr);
  Parsed result;
  try {
    result.options =
        hamarc::ParseArgs(static_cast<int>(args.size()), argv.data());
  } catch (const std::exception& error) {
    result.threw = true;
    result.message = error.what();
  }
  return result;
}

std::string Join(const std::vector<std::string>& args) {
  std::string text;
  for (std::size_t index = 0; index < args.size(); ++index) {
    text += (index == 0 ? "" : " ");
    text += args[index];
  }
  return text;
}

std::string Name(hamarc::Action action) {
  switch (action) {
    case hamarc::Action::kNone:
      return "kNone";
    case hamarc::Action::kCreate:
      return "kCreate";
    case hamarc::Action::kList:
      return "kList";
    case hamarc::Action::kExtract:
      return "kExtract";
    case hamarc::Action::kAppend:
      return "kAppend";
    case hamarc::Action::kDelete:
      return "kDelete";
    case hamarc::Action::kConcatenate:
      return "kConcatenate";
  }
  return "???";
}

}  // namespace

TEST(L3Args_Operations, EverySpellingReachesOptions) {
  struct Case {
    std::vector<std::string> args;
    hamarc::Action action;
  };
  const std::vector<Case> cases = {
      {{"-c", "-f", "a.haf", "x"}, hamarc::Action::kCreate},
      {{"--create", "-f", "a.haf", "x"}, hamarc::Action::kCreate},
      {{"-l", "-f", "a.haf"}, hamarc::Action::kList},
      {{"--list", "-f", "a.haf"}, hamarc::Action::kList},
      {{"-x", "-f", "a.haf"}, hamarc::Action::kExtract},
      {{"--extract", "-f", "a.haf"}, hamarc::Action::kExtract},
      {{"-a", "-f", "a.haf", "x"}, hamarc::Action::kAppend},
      {{"--append", "-f", "a.haf", "x"}, hamarc::Action::kAppend},
      {{"-d", "-f", "a.haf", "x"}, hamarc::Action::kDelete},
      {{"--delete", "-f", "a.haf", "x"}, hamarc::Action::kDelete},
      {{"-A", "-f", "a.haf", "x", "y"}, hamarc::Action::kConcatenate},
      {{"--concatenate", "-f", "a.haf", "x", "y"},
       hamarc::Action::kConcatenate},
  };
  for (const Case& item : cases) {
    const Parsed parsed = Parse(item.args);
    ASSERT_FALSE(parsed.threw) << "hamarc " << Join(item.args) << ": «"
                               << parsed.message << "»";
    ASSERT_EQ(Name(parsed.options.action_), Name(item.action))
        << "hamarc " << Join(item.args) << ": операция разобрана как "
        << Name(parsed.options.action_);
    ASSERT_EQ(parsed.options.archive_, "a.haf")
        << "hamarc " << Join(item.args) << ": имя архива";
  }
}

TEST(L3Args_File, AllThreeFormsAreEquivalent) {
  const std::vector<std::vector<std::string>> forms = {
      {"-l", "-f", "arch.haf"},
      {"-l", "--file", "arch.haf"},
      {"-l", "--file=arch.haf"},
      {"--file=arch.haf", "-l"},
  };
  for (const std::vector<std::string>& args : forms) {
    const Parsed parsed = Parse(args);
    ASSERT_FALSE(parsed.threw) << "hamarc " << Join(args) << ": «"
                               << parsed.message << "»";
    ASSERT_EQ(parsed.options.archive_, "arch.haf")
        << "hamarc " << Join(args) << ": имя архива должно браться и из -f, и"
           " из --file, и из --file=";
  }
}

TEST(L3Args_File, EmptyValueIsAnError) {
  EXPECT_EQ(Parse({"-l", "--file="}).message, "Не указано имя архива")
      << "hamarc -l --file= : пустое имя архива";
  EXPECT_EQ(Parse({"-l", "-f"}).message, "Не указано имя архива")
      << "hamarc -l -f : после -f нет значения, выходить за argv нельзя";
  EXPECT_EQ(Parse({"-l", "--file"}).message, "Не указано имя архива")
      << "hamarc -l --file : после --file нет значения";
}

TEST(L3Args_File, SecondArchiveIsAnError) {
  EXPECT_EQ(Parse({"-l", "-f", "a.haf", "--file=b.haf"}).message,
            "Имя архива указано несколько раз")
      << "два имени архива в одной команде";
}

TEST(L3Args_File, ValueAfterDashEffIsTakenLiterally) {
  const Parsed parsed = Parse({"-x", "-f", "-l"});
  ASSERT_FALSE(parsed.threw) << "hamarc -x -f -l : «" << parsed.message << "»";
  EXPECT_EQ(parsed.options.archive_, "-l")
      << "значение после -f берётся буквально, даже если похоже на опцию";
  EXPECT_EQ(Name(parsed.options.action_), Name(hamarc::Action::kExtract))
      << "после -f следующий аргумент не должен разбираться как операция";
}

TEST(L3Args_Files, FreeArgumentsKeepTheirOrder) {
  const Parsed parsed = Parse({"-c", "-f", "a.haf", "one", "two", "three"});
  ASSERT_FALSE(parsed.threw) << parsed.message;
  const std::vector<std::string> expected = {"one", "two", "three"};
  EXPECT_EQ(parsed.options.files_, expected)
      << "свободные аргументы обязаны попадать в files_ в исходном порядке";
}

TEST(L3Args_Files, FilesMayComeBeforeTheOperation) {
  const Parsed parsed = Parse({"one", "-c", "two", "-f", "a.haf", "three"});
  ASSERT_FALSE(parsed.threw) << parsed.message;
  const std::vector<std::string> expected = {"one", "two", "three"};
  EXPECT_EQ(parsed.options.files_, expected)
      << "имена файлов можно писать в любом месте командной строки";
}

TEST(L3Args_Files, DoubleDashTurnsEverythingIntoNames) {
  const Parsed parsed = Parse({"-c", "-f", "a.haf", "--", "-l", "--file=x"});
  ASSERT_FALSE(parsed.threw) << "hamarc -c -f a.haf -- -l --file=x : «"
                             << parsed.message << "»";
  const std::vector<std::string> expected = {"-l", "--file=x"};
  EXPECT_EQ(parsed.options.files_, expected)
      << "после -- всё остальное это имена файлов, а не опции";
  EXPECT_EQ(Name(parsed.options.action_), Name(hamarc::Action::kCreate))
      << "после -- операция не должна меняться";
  EXPECT_EQ(parsed.options.archive_, "a.haf")
      << "после -- имя архива не должно меняться";
}

TEST(L3Args_Files, EmptyArgumentIsAFileName) {
  const Parsed parsed = Parse({"-c", "-f", "a.haf", ""});
  ASSERT_FALSE(parsed.threw) << "пустой аргумент: «" << parsed.message << "»";
  ASSERT_EQ(parsed.options.files_.size(), 1u)
      << "пустой аргумент считается именем файла, а не опцией";
  EXPECT_EQ(parsed.options.files_[0], "")
      << "пустой аргумент попадает в files_ как есть";
}

TEST(L3Args_Order, HighAndLow) {
  const Parsed high = Parse({"-c", "-f", "a.haf", "--order=high", "x"});
  ASSERT_FALSE(high.threw) << high.message;
  EXPECT_TRUE(high.options.high_first_)
      << "--order=high обязан поднять high_first_";

  const Parsed low = Parse({"-c", "-f", "a.haf", "--order=low", "x"});
  ASSERT_FALSE(low.threw) << low.message;
  EXPECT_FALSE(low.options.high_first_)
      << "--order=low обязан оставить high_first_ опущенным";

  const Parsed none = Parse({"-c", "-f", "a.haf", "x"});
  ASSERT_FALSE(none.threw) << none.message;
  EXPECT_FALSE(none.options.high_first_)
      << "без --order порядок по умолчанию — младший полубайт первым";
}

TEST(L3Args_Order, TwiceIsAnError) {
  EXPECT_EQ(
      Parse({"-c", "-f", "a.haf", "--order=high", "--order=low", "x"}).message,
      "Порядок кодирования указан несколько раз")
      << "два --order в одной команде";
  EXPECT_EQ(
      Parse({"-c", "-f", "a.haf", "--order=high", "--order=high", "x"}).message,
      "Порядок кодирования указан несколько раз")
      << "два одинаковых --order — тоже ошибка";
}

TEST(L3Args_Order, UnknownValueIsAnError) {
  EXPECT_EQ(Parse({"-c", "-f", "a.haf", "--order=middle", "x"}).message,
            "Неизвестная команда: --order=middle")
      << "у --order ровно два значения, high и low";
  EXPECT_EQ(Parse({"-c", "-f", "a.haf", "--order", "high", "x"}).message,
            "Неизвестная команда: --order")
      << "значение пишется через знак равенства, пробел не поддерживается";
}

TEST(L3Args_Strict, FlagReachesOptions) {
  const Parsed parsed = Parse({"-x", "-f", "a.haf", "--strict"});
  ASSERT_FALSE(parsed.threw) << parsed.message;
  EXPECT_TRUE(parsed.options.strict_) << "--strict обязан поднять strict_";
  const Parsed without = Parse({"-x", "-f", "a.haf"});
  ASSERT_FALSE(without.threw) << without.message;
  EXPECT_FALSE(without.options.strict_)
      << "без --strict флаг обязан остаться опущенным";
}

TEST(L3Args_Errors, TwoOperationsAreAnError) {
  EXPECT_EQ(Parse({"-c", "-l", "-f", "a.haf", "x"}).message,
            "Можно указать только одну операцию")
      << "две операции в одной команде";
  EXPECT_EQ(Parse({"-c", "--create", "-f", "a.haf", "x"}).message,
            "Можно указать только одну операцию")
      << "одна и та же операция дважды — тоже ошибка";
}

TEST(L3Args_Errors, UnknownOptionIsAnError) {
  EXPECT_EQ(Parse({"-z", "-f", "a.haf"}).message, "Неизвестная команда: -z")
      << "неизвестная короткая опция";
  EXPECT_EQ(Parse({"--zip", "-f", "a.haf"}).message, "Неизвестная команда: --zip")
      << "неизвестная длинная опция";
  EXPECT_EQ(Parse({"-l", "-f", "a.haf", "--strictly"}).message,
            "Неизвестная команда: --strictly")
      << "опция, которая лишь начинается как известная";
}

TEST(L3Args_Errors, EmptyCommandLine) {
  EXPECT_EQ(Parse({}).message, "Укажите операцию и имя архива через -f")
      << "hamarc без аргументов обязан объяснить, чего не хватает";
}
