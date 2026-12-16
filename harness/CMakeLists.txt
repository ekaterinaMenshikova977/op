# Самодостаточный набор тестов для лабы. Подключается только lib/ и bin/ лабы,
# корневой CMakeLists.txt не используется: иначе подтянулись бы собственные
# тесты лабы и ctest смешал бы их с нашими.

cmake_minimum_required(VERSION 3.22)

project(hamarc_harness LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# Путь к лабе. По умолчанию — папка выше: harness/ лежит внутри репозитория.
# Мутационному скрипту нужна возможность подсунуть копию в другом месте.
set(HAMARC_DIR "${CMAKE_CURRENT_SOURCE_DIR}/.."
    CACHE PATH "Путь к репозиторию лабораторной работы")
get_filename_component(HAMARC_DIR_ABS "${HAMARC_DIR}" ABSOLUTE
                       BASE_DIR "${CMAKE_SOURCE_DIR}")
if(NOT EXISTS "${HAMARC_DIR_ABS}/lib/CMakeLists.txt")
  message(FATAL_ERROR
          "Не нашёл lib/CMakeLists.txt в HAMARC_DIR=${HAMARC_DIR_ABS}")
endif()

add_subdirectory("${HAMARC_DIR_ABS}/lib" hamarc_lib_build)
add_subdirectory("${HAMARC_DIR_ABS}/bin" hamarc_bin_build)

include(FetchContent)
FetchContent_Declare(
  googletest
  URL https://github.com/google/googletest/releases/download/v1.16.0/googletest-1.16.0.tar.gz
  DOWNLOAD_EXTRACT_TIMESTAMP ON
  FIND_PACKAGE_ARGS NAMES GTest
)
set(gtest_force_shared_crt ON CACHE BOOL "" FORCE)
FetchContent_MakeAvailable(googletest)

set(HARNESS_COMMON src/test_main.cpp src/reference.cpp src/support.cpp)

# Слои L1-L4: линкуют библиотеку лабы и работают через её публичные заголовки.
add_executable(
  hamarc_unit
  ${HARNESS_COMMON}
  src/l1_hamming_test.cpp
  src/l2_format_test.cpp
  src/l3_args_test.cpp
  src/l4_storage_test.cpp
)
target_include_directories(hamarc_unit PRIVATE src)
target_link_libraries(hamarc_unit PRIVATE GTest::gtest hamarc_lib)

# Слой L5: только запускает собранный бинарник, библиотеку не линкует. Если
# преподаватель поменяет сигнатуру функции и hamarc_unit перестанет
# собираться, этот слой всё равно работает.
add_executable(hamarc_cli ${HARNESS_COMMON} src/l5_cli_test.cpp)
target_include_directories(hamarc_cli PRIVATE src)
target_link_libraries(hamarc_cli PRIVATE GTest::gtest)
target_compile_definitions(hamarc_cli PRIVATE HAMARC_EXE="$<TARGET_FILE:hamarc>")
add_dependencies(hamarc_cli hamarc)

# Слой L0: тесты внутренних функций. Файл лабы подключается в тестовую единицу
# трансляции директивой #include, поэтому видны помощники из анонимного
# пространства имён. Каждая такая программа отдельная: два подключённых файла
# лабы в одной единице трансляции столкнулись бы именами. Библиотеку лабы
# линковать нельзя — получились бы дублирующиеся символы, поэтому остальные
# файлы лабы добавляются как обычные исходники.
function(add_probe name probe_source)
  add_executable(${name} src/${probe_source} ${HARNESS_COMMON} ${ARGN})
  target_include_directories(${name} PRIVATE src "${HAMARC_DIR_ABS}/lib")
  target_link_libraries(${name} PRIVATE GTest::gtest)
endfunction()

add_probe(probe_hamming p_hamming.cpp)
add_probe(probe_args p_arg_parser.cpp)
add_probe(probe_storage p_storage.cpp
          "${HAMARC_DIR_ABS}/lib/hamming.cpp"
          "${HAMARC_DIR_ABS}/lib/arg_parser.cpp")

enable_testing()
include(GoogleTest)
# PRE_TEST: список тестов собирается в момент ctest, а не на сборке; иначе
# сборка под санитайзерами ломается на запуске бинарника из процесса cmake.
# Порядок вызовов задаёт порядок тестов в ctest: сначала отдельные функции
# (слой L0), потом сборка из них. Вместе с --stop-on-failure это и значит
# «остановиться на самом нижнем сломанном уровне».
gtest_discover_tests(probe_hamming DISCOVERY_MODE PRE_TEST
                     PROPERTIES TIMEOUT 900 LABELS "L0;hamming")
gtest_discover_tests(probe_args DISCOVERY_MODE PRE_TEST
                     PROPERTIES TIMEOUT 900 LABELS "L0;args")
gtest_discover_tests(probe_storage DISCOVERY_MODE PRE_TEST
                     PROPERTIES TIMEOUT 900 LABELS "L0;storage")
gtest_discover_tests(hamarc_unit DISCOVERY_MODE PRE_TEST
                     PROPERTIES TIMEOUT 900 LABELS "unit")
gtest_discover_tests(hamarc_cli DISCOVERY_MODE PRE_TEST
                     PROPERTIES TIMEOUT 900 LABELS "cli")
