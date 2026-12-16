#include <exception>
#include <iostream>

#include "arg_parser.h"
#include "storage.h"

int main(int argc, char* argv[]) {
  try {
    hamarc::Options options = hamarc::ParseArgs(argc, argv);
    hamarc::Run(options, std::cout);

    return 0;
  } catch (const std::ios_base::failure&) {
    std::cerr << "hamarc: Ошибка чтения или записи файла\n";

    return 1;
  } catch (const std::exception& error) {
    std::cerr << "hamarc: " << error.what() << '\n';

    return 1;
  }
}
