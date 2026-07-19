cmake_minimum_required(VERSION 3.16)
project(livox_avia_cfg LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# SDK v2 is the SDK generation that supports Avia.
add_subdirectory(${CMAKE_CURRENT_LIST_DIR}/../third_party/Livox-SDK
                 ${CMAKE_BINARY_DIR}/livox-sdk)

add_executable(aviactl src/aviactl.cpp)
target_link_libraries(aviactl PRIVATE livox_sdk_static)
target_compile_options(aviactl PRIVATE
  $<$<CXX_COMPILER_ID:AppleClang>:-Wno-error=deprecated-literal-operator -Wno-error=deprecated-declarations>)
