cmake_minimum_required(VERSION 3.24)
project(OnePhysics LANGUAGES CXX)

include(FetchContent)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)
set(CMAKE_CXX_VISIBILITY_PRESET hidden)
set(CMAKE_VISIBILITY_INLINES_HIDDEN ON)
set(CMAKE_CXX_FLAGS_RELEASE "-Oz -DNDEBUG")
set(OVERRIDE_CXX_FLAGS OFF CACHE BOOL "")
set(GENERATE_DEBUG_SYMBOLS OFF CACHE BOOL "")
set(ENABLE_ALL_WARNINGS OFF CACHE BOOL "")
set(ENABLE_INSTALL OFF CACHE BOOL "")
set(ENABLE_OBJECT_STREAM OFF CACHE BOOL "")
set(DEBUG_RENDERER_IN_DEBUG_AND_RELEASE OFF CACHE BOOL "")
set(PROFILER_IN_DEBUG_AND_RELEASE OFF CACHE BOOL "")
set(JPH_USE_DX12 OFF CACHE BOOL "")
set(JPH_USE_VK OFF CACHE BOOL "")
set(JPH_USE_MTL OFF CACHE BOOL "")
set(JPH_USE_CPU_COMPUTE OFF CACHE BOOL "")
FetchContent_Declare(Jolt
  URL https://codeload.github.com/jrouwe/JoltPhysics/tar.gz/refs/tags/v5.7.0
  URL_HASH SHA256=9a0a405f2375dc4bd9f72486c56e1cbc7794c6a62e42fc48fadea45dfc93dacc
  SOURCE_SUBDIR Build)
FetchContent_MakeAvailable(Jolt)
file(READ "${jolt_SOURCE_DIR}/LICENSE" JOLT_LICENSE)
file(CONFIGURE OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/jolt-license.h" CONTENT [=[
[[gnu::used, gnu::retain]] static const char joltLicense[] = R"Jolt(@JOLT_LICENSE@)Jolt";
]=] @ONLY)

if(EMSCRIPTEN)
  add_executable(OnePhysics physics.cpp)
  set_target_properties(OnePhysics PROPERTIES OUTPUT_NAME physics SUFFIX .wasm)
  target_compile_options(OnePhysics PRIVATE -flto)
  target_link_options(OnePhysics PRIVATE -flto --no-entry
    -sSTACK_SIZE=1048576 -sSTANDALONE_WASM=1 -sALLOW_MEMORY_GROWTH=1
    -sMALLOC=emmalloc -sFILESYSTEM=0)
  foreach(symbol malloc free one_physics_create one_physics_destroy one_physics_step
      one_physics_raycast one_physics_contacts one_physics_contact_count)
    target_link_options(OnePhysics PRIVATE "-Wl,--export=${symbol}")
  endforeach()
else()
  add_library(OnePhysics STATIC physics.cpp jsc.cpp)
endif()
target_compile_features(OnePhysics PRIVATE cxx_std_20)
target_compile_options(OnePhysics PRIVATE -fno-exceptions -fno-rtti)
target_include_directories(OnePhysics PRIVATE "${CMAKE_CURRENT_BINARY_DIR}")
target_link_libraries(OnePhysics PRIVATE Jolt)
