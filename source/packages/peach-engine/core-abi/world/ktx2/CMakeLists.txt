cmake_minimum_required(VERSION 3.24)
project(OneKtx2 LANGUAGES C CXX)

include(FetchContent)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)
set(CMAKE_C_VISIBILITY_PRESET hidden)
set(CMAKE_CXX_VISIBILITY_PRESET hidden)
set(CMAKE_VISIBILITY_INLINES_HIDDEN ON)
set(CMAKE_C_FLAGS_RELEASE "-Oz -DNDEBUG")
set(CMAKE_CXX_FLAGS_RELEASE "-Oz -DNDEBUG")
# only the transcoder is built, so its own CMakeLists stays out
FetchContent_Declare(Basis
  URL https://codeload.github.com/BinomialLLC/basis_universal/tar.gz/refs/tags/v1_60_snapshot_final
  URL_HASH SHA256=311e67b6940de569cd8807ec5fa54cbfa68555f06965cc06289416debb472800
  SOURCE_SUBDIR transcoder)
FetchContent_MakeAvailable(Basis)
file(READ "${basis_SOURCE_DIR}/LICENSE" BASIS_LICENSE)
file(READ "${basis_SOURCE_DIR}/zstd/LICENSE" ZSTD_LICENSE)
file(CONFIGURE OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/ktx2-licenses.h" CONTENT [=[
[[gnu::used, gnu::retain]] static const char ktx2Licenses[] = R"Basis(@BASIS_LICENSE@)Basis" R"Zstd(@ZSTD_LICENSE@)Zstd";
]=] @ONLY)

set(sources ktx2.cpp "${basis_SOURCE_DIR}/transcoder/basisu_transcoder.cpp" "${basis_SOURCE_DIR}/zstd/zstddeclib.c")
if(EMSCRIPTEN)
  add_executable(OneKtx2 ${sources})
  set_target_properties(OneKtx2 PROPERTIES OUTPUT_NAME ktx2 SUFFIX .wasm)
  target_compile_options(OneKtx2 PRIVATE -flto)
  target_link_options(OneKtx2 PRIVATE -flto --no-entry
    -sSTACK_SIZE=131072 -sSTANDALONE_WASM=1 -sALLOW_MEMORY_GROWTH=1
    -sMALLOC=emmalloc -sFILESYSTEM=0)
  foreach(symbol malloc free ktx2_open ktx2_level ktx2_close)
    target_link_options(OneKtx2 PRIVATE "-Wl,--export=${symbol}")
  endforeach()
else()
  add_library(OneKtx2 STATIC ${sources} jsc.cpp)
endif()
target_compile_features(OneKtx2 PRIVATE cxx_std_20)
target_compile_options(OneKtx2 PRIVATE $<$<COMPILE_LANGUAGE:CXX>:-fno-exceptions -fno-rtti -fno-strict-aliasing>)
target_include_directories(OneKtx2 PRIVATE "${basis_SOURCE_DIR}/transcoder" "${CMAKE_CURRENT_BINARY_DIR}")
# every WebGPU device reads BC7 or ASTC, and phones always read ASTC
foreach(format DXT1 DXT5A PVRTC1 ETC2_EAC_A8 ATC ETC2_EAC_RG11 FXT1 PVRTC2 UASTC_HDR)
  target_compile_definitions(OneKtx2 PRIVATE BASISD_SUPPORT_${format}=0)
endforeach()
if(NOT EMSCRIPTEN AND NOT CMAKE_SYSTEM_NAME STREQUAL "Darwin")
  target_compile_definitions(OneKtx2 PRIVATE BASISD_SUPPORT_BC7=0 BASISD_SUPPORT_BC7_MODE5=0)
endif()
