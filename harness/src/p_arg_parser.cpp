// Слой 0: внутренние функции lib/arg_parser.cpp по отдельности.
// Файл лабы подключается целиком, поэтому видны GetAction, CheckOptions и
// SetArchive, которых нет в заголовке.

#include <stdexcept>
#include <string>
#include <vector>

#include <gtest/gtest.h>

#include "support.h"

#include "arg_parser.cpp"  // NOLINT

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

hamarc::Options Make(hamarc::Action action, const std::string& archive,
                     const std::vector<std::string>& files) {
  hamarc::Options options;
  options.action_ = action;
  options.archive_ = archive;
  options.files_ = files;
  return options;
}

// Набор имён файлов, при котором операция сама по себе правильная: иначе
// CheckOptions пожалуется не на то, что проверяет тест.
std::vector<std::string> FilesFor(hamarc::Action action) {
  if (action == hamarc::Action::kList || action == hamarc::Action::kExtract) {
    return {};
  }
  if (action == hamarc::Action::kConcatenate) {
    return {"x", "y"};
  }
  return {"x"};
}

Caught Check(const hamarc::Options& options, bool has_order) {
  return Try([&options, has_order]() { hamarc::CheckOptions(options, has_order); });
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

TEST(L0Args_GetAction, EverySpelling) {
  struct Case {
    const char* text;
    hamarc::Action action;
  };
  const Case cases[] = {
      {"-c", hamarc::Action::kCreate},
      {"--create", hamarc::Action::kCreate},
      {"-l", hamarc::Action::kList},
      {"--list", hamarc::Action::kList},
      {"-x", hamarc::Action::kExtract},
      {"--extract", hamarc::Action::kExtract},
      {"-a", hamarc::Action::kAppend},
      {"--append", hamarc::Action::kAppend},
      {"-d", hamarc::Action::kDelete},
      {"--delete", hamarc::Action::kDelete},
      {"-A", hamarc::Action::kConcatenate},
      {"--concatenate", hamarc::Action::kConcatenate},
  };
  for (const Case& item : cases) {
    hamarc::Action got = hamarc::Action::kNone;
    const Caught caught =
        Try([&got, &item]() { got = hamarc::GetAction(item.text); });
    ASSERT_FALSE(caught.threw) << "функция GetAction(\"" << item.text
                               << "\") бросила «" << caught.message << "»";
    ASSERT_EQ(Name(got), Name(item.action))
        << "функция GetAction(\"" << item.text << "\") вернула " << Name(got)
        << ", ожидалось " << Name(item.action);
  }
}

TEST(L0Args_GetAction, ShortFormsAreCaseSensitive) {
  hamarc::Action got = hamarc::Action::kNone;
  Try([&got]() { got = hamarc::GetAction("-A"); });
  EXPECT_EQ(Name(got), Name(hamarc::Action::kConcatenate))
      << "функция GetAction(\"-A\"): заглавная A это объединение архивов";
  Try([&got]() { got = hamarc::GetAction("-a"); });
  EXPECT_EQ(Name(got), Name(hamarc::Action::kAppend))
      << "функция GetAction(\"-a\"): строчная a это добавление файла";
}

TEST(L0Args_GetAction, UnknownIsAnError) {
  const char* unknown[] = {"-z", "--zip", "", "-", "--", "create", "-cl",
                           "--Create", "--file", "--order=high"};
  for (const char* text : unknown) {
    const Caught caught = Try([text]() { hamarc::GetAction(text); });
    ASSERT_TRUE(caught.threw) << "функция GetAction(\"" << text
                              << "\"): неизвестная команда обязана быть ошибкой";
    ASSERT_EQ(caught.message, std::string("Неизвестная команда: ") + text)
        << "функция GetAction: текст сообщения обязан называть сам аргумент";
  }
}

TEST(L0Args_SetArchive, SetsThePath) {
  hamarc::Options options;
  const Caught caught =
      Try([&options]() { hamarc::SetArchive(options, "a.haf"); });
  EXPECT_FALSE(caught.threw) << "функция SetArchive бросила «" << caught.message
                             << "» на пустых настройках";
  EXPECT_EQ(options.archive_, "a.haf")
      << "функция SetArchive: имя архива обязано попасть в options.archive_";
}

TEST(L0Args_SetArchive, RefusesSecondArchive) {
  hamarc::Options options;
  hamarc::SetArchive(options, "a.haf");
  const Caught caught =
      Try([&options]() { hamarc::SetArchive(options, "b.haf"); });
  EXPECT_TRUE(caught.threw)
      << "функция SetArchive: второе имя архива обязано быть ошибкой";
  EXPECT_EQ(caught.message, "Имя архива указано несколько раз")
      << "функция SetArchive: текст сообщения";
  EXPECT_EQ(options.archive_, "a.haf")
      << "функция SetArchive: при ошибке первое имя не должно затираться";
}

TEST(L0Args_SetArchive, RefusesEmptyName) {
  hamarc::Options options;
  const Caught caught = Try([&options]() { hamarc::SetArchive(options, ""); });
  EXPECT_TRUE(caught.threw)
      << "функция SetArchive: пустое имя архива (--file=) обязано быть ошибкой";
  EXPECT_EQ(caught.message, "Не указано имя архива")
      << "функция SetArchive: текст сообщения о пустом имени";
}

TEST(L0Args_CheckOptions, AcceptsCorrectCombinations) {
  struct Case {
    hamarc::Action action;
    std::vector<std::string> files;
    bool has_order;
    bool strict;
    const char* why;
  };
  const Case cases[] = {
      {hamarc::Action::kCreate, {"a"}, false, false, "создание одного файла"},
      {hamarc::Action::kCreate, {"a", "b"}, true, false, "создание с --order"},
      {hamarc::Action::kAppend, {"a"}, true, false, "добавление с --order"},
      {hamarc::Action::kDelete, {"a"}, false, false, "удаление одного файла"},
      {hamarc::Action::kList, {}, false, false, "список без имён"},
      {hamarc::Action::kExtract, {}, false, false, "извлечение всего"},
      {hamarc::Action::kExtract, {"a", "b"}, false, false, "извлечение по именам"},
      {hamarc::Action::kExtract, {}, false, true, "извлечение с --strict"},
      {hamarc::Action::kConcatenate, {"a", "b"}, false, false, "объединение двух"},
  };
  for (const Case& item : cases) {
    hamarc::Options options = Make(item.action, "arch.haf", item.files);
    options.strict_ = item.strict;
    const Caught caught = Check(options, item.has_order);
    ASSERT_FALSE(caught.threw)
        << "функция CheckOptions: " << item.why << " (" << Name(item.action)
        << ") — это правильная команда, а брошено «" << caught.message << "»";
  }
}

TEST(L0Args_CheckOptions, RequiresArchiveAndAction) {
  const Caught no_archive = Check(Make(hamarc::Action::kList, "", {}), false);
  EXPECT_TRUE(no_archive.threw)
      << "функция CheckOptions: без -f работать нельзя";
  EXPECT_EQ(no_archive.message, "Укажите операцию и имя архива через -f")
      << "функция CheckOptions: текст сообщения об отсутствии архива";

  const Caught no_action = Check(Make(hamarc::Action::kNone, "a.haf", {}), false);
  EXPECT_TRUE(no_action.threw)
      << "функция CheckOptions: без операции работать нельзя";
  EXPECT_EQ(no_action.message, "Укажите операцию и имя архива через -f")
      << "функция CheckOptions: текст сообщения об отсутствии операции";
}

TEST(L0Args_CheckOptions, ListTakesNoFiles) {
  const Caught caught = Check(Make(hamarc::Action::kList, "a.haf", {"x"}), false);
  EXPECT_TRUE(caught.threw)
      << "функция CheckOptions: -l с именами файлов обязано быть ошибкой";
  EXPECT_EQ(caught.message, "Для списка не нужно указывать имена файлов")
      << "функция CheckOptions: текст сообщения про список";
}

TEST(L0Args_CheckOptions, ConcatenateNeedsTwoArchives) {
  EXPECT_EQ(Check(Make(hamarc::Action::kConcatenate, "a.haf", {}), false).message,
            "Для объединения нужны хотя бы два архива")
      << "функция CheckOptions: -A без аргументов";
  EXPECT_EQ(Check(Make(hamarc::Action::kConcatenate, "a.haf", {"x"}), false).message,
            "Для объединения нужны хотя бы два архива")
      << "функция CheckOptions: -A с одним архивом — всё ещё ошибка, нужно два";
  EXPECT_FALSE(
      Check(Make(hamarc::Action::kConcatenate, "a.haf", {"x", "y"}), false).threw)
      << "функция CheckOptions: -A ровно с двумя архивами обязано проходить";
}

TEST(L0Args_CheckOptions, CreateAppendDeleteNeedFiles) {
  const hamarc::Action actions[] = {hamarc::Action::kCreate,
                                    hamarc::Action::kAppend,
                                    hamarc::Action::kDelete};
  for (hamarc::Action action : actions) {
    const Caught caught = Check(Make(action, "a.haf", {}), false);
    ASSERT_TRUE(caught.threw) << "функция CheckOptions: " << Name(action)
                              << " без имён файлов обязано быть ошибкой";
    ASSERT_EQ(caught.message, "Укажите хотя бы один файл")
        << "функция CheckOptions: текст сообщения для " << Name(action);
  }
  EXPECT_FALSE(Check(Make(hamarc::Action::kList, "a.haf", {}), false).threw)
      << "функция CheckOptions: -l без имён файлов — это нормально";
  EXPECT_FALSE(Check(Make(hamarc::Action::kExtract, "a.haf", {}), false).threw)
      << "функция CheckOptions: -x без имён извлекает всё, это нормально";
}

TEST(L0Args_CheckOptions, OrderOnlyForCreateAndAppend) {
  const hamarc::Action bad[] = {hamarc::Action::kList, hamarc::Action::kExtract,
                                hamarc::Action::kDelete,
                                hamarc::Action::kConcatenate};
  for (hamarc::Action action : bad) {
    hamarc::Options options = Make(action, "a.haf", FilesFor(action));
    const Caught caught = Check(options, true);
    ASSERT_TRUE(caught.threw) << "функция CheckOptions: --order при "
                              << Name(action) << " обязано быть ошибкой";
    ASSERT_EQ(caught.message,
              "--order допускается только при создании и добавлении")
        << "функция CheckOptions: текст сообщения про --order";
  }
  EXPECT_FALSE(Check(Make(hamarc::Action::kCreate, "a.haf", {"x"}), true).threw)
      << "функция CheckOptions: --order при создании разрешён";
  EXPECT_FALSE(Check(Make(hamarc::Action::kAppend, "a.haf", {"x"}), true).threw)
      << "функция CheckOptions: --order при добавлении разрешён";
}

TEST(L0Args_CheckOptions, StrictOnlyForExtract) {
  const hamarc::Action bad[] = {hamarc::Action::kList, hamarc::Action::kCreate,
                                hamarc::Action::kAppend, hamarc::Action::kDelete,
                                hamarc::Action::kConcatenate};
  for (hamarc::Action action : bad) {
    hamarc::Options options = Make(action, "a.haf", FilesFor(action));
    options.strict_ = true;
    const Caught caught = Check(options, false);
    ASSERT_TRUE(caught.threw) << "функция CheckOptions: --strict при "
                              << Name(action) << " обязано быть ошибкой";
    ASSERT_EQ(caught.message, "--strict допускается только при извлечении")
        << "функция CheckOptions: текст сообщения про --strict";
  }
  hamarc::Options extract = Make(hamarc::Action::kExtract, "a.haf", {});
  extract.strict_ = true;
  EXPECT_FALSE(Check(extract, false).threw)
      << "функция CheckOptions: --strict при извлечении разрешён";
}

TEST(L0Args_CheckOptions, ChecksGoInTheDocumentedOrder) {
  hamarc::Options options = Make(hamarc::Action::kList, "", {"x"});
  options.strict_ = true;
  EXPECT_EQ(Check(options, true).message, "Укажите операцию и имя архива через -f")
      << "функция CheckOptions: проверка архива и операции обязана идти первой,"
         " иначе пользователь получит сообщение про --order вместо главного";
}
