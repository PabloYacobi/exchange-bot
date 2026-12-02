cmake_minimum_required(VERSION 3.20)
project(cp1_exchange C)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)

# Strict C11 hides POSIX (sockets, sigaction, nanosleep). Ask for it back.
if(APPLE)
  add_compile_definitions(_DARWIN_C_SOURCE)
else()
  add_compile_definitions(_DEFAULT_SOURCE)
endif()

# Warnings are free bug reports. The final build must have none.
add_compile_options(-Wall -Wextra)

# address = ASan + UBSan (default: memory bugs and leaks)
# thread  = TSan (data races; cannot be combined with ASan, so use a second build dir)
set(CP1_SANITIZE "address" CACHE STRING "Sanitizer: address, thread or none")
set_property(CACHE CP1_SANITIZE PROPERTY STRINGS address thread none)
if(CP1_SANITIZE STREQUAL "address")
  add_compile_options(-fsanitize=address,undefined -fno-sanitize-recover=undefined -fno-omit-frame-pointer -g)
  add_link_options(-fsanitize=address,undefined)
elseif(CP1_SANITIZE STREQUAL "thread")
  add_compile_options(-fsanitize=thread -g)
  add_link_options(-fsanitize=thread)
endif()

find_package(Threads REQUIRED)

# The library: everything the exchange and the bot share. Add your files here.
add_library(exchange_core
  src/book.c
  src/protocol.c
  src/net.c
  src/queue.c
)
target_include_directories(exchange_core PUBLIC include)
target_link_libraries(exchange_core PUBLIC Threads::Threads)

add_executable(exchange src/exchange/main.c)
target_link_libraries(exchange PRIVATE exchange_core)

add_executable(bot src/bot/main.c)
target_link_libraries(bot PRIVATE exchange_core)

enable_testing()
set(PUBLIC_TESTS book protocol net queue)   # add your own test files to this list
foreach(t IN LISTS PUBLIC_TESTS)
  add_executable(test_${t} tests/test_${t}.c)
  target_link_libraries(test_${t} PRIVATE exchange_core)
  target_include_directories(test_${t} PRIVATE tests)
  add_test(NAME ${t} COMMAND test_${t})
endforeach()
