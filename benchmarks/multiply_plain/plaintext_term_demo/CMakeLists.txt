cmake_minimum_required(VERSION 3.20)

project(seal_bfv_plaintext_term_demo LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
if(NOT DEFINED SEAL_DIR)
    message(FATAL_ERROR "Please set -DSEAL_DIR=/path/to/SEAL/build/cmake")
endif()

find_package(SEAL REQUIRED CONFIG PATHS "${SEAL_DIR}" NO_DEFAULT_PATH)

add_executable(plaintext_term_demo main.cpp)
target_link_libraries(plaintext_term_demo SEAL::seal)
