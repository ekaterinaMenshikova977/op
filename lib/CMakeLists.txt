add_library(hamarc_lib arg_parser.cpp hamming.cpp storage.cpp)
target_include_directories(hamarc_lib PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
