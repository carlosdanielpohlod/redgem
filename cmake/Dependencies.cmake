# Third-party dependencies, all pinned to exact release tags.
include(FetchContent)
include(ExternalProject)

set(REDGEM_RAYLIB_TAG  "5.5")
set(REDGEM_MRUBY_TAG   "4.1.1")
set(REDGEM_CGLTF_TAG   "v1.15")
set(REDGEM_JOLT_TAG    "v5.3.0")
set(REDGEM_DOCTEST_TAG "v2.4.11")
set(REDGEM_IMGUI_TAG   "v1.92.8-docking")
set(REDGEM_RLIMGUI_COMMIT  "1550009359ad975927f7f0e4a3f47e3f27123ea9")
set(REDGEM_IMGUIZMO_COMMIT "18cef5e031d8c6973d80284c67f60549fafd78c1")
set(REDGEM_JSON_VERSION "v3.12.0")
set(REDGEM_JSON_SHA256 "42f6e95cad6ec532fd372391373363b62a14af6d771056dbfc86160e6dfff7aa")
set(REDGEM_MBEDTLS_VERSION "3.6.7")
set(REDGEM_MBEDTLS_SHA256 "a7e8bcbec0e6f761b4af24f25677626b35f762f68eef79c08677a363212d11f6")
set(REDGEM_ZLIB_VERSION "1.3.2")
set(REDGEM_ZLIB_SHA256 "bb329a0a2cd0274d05519d61c667c062e06990d72e125ee2dfa8de64f0119d16")
# SQLite 3.50.4: the year it came out, and its version written in digits.
set(REDGEM_SQLITE_RELEASE "2025/sqlite-amalgamation-3500400")
set(REDGEM_SQLITE_SHA256 "1d3049dd0f830a025a53105fc79fd2ab9431aea99e137809d064d8ee8356b032")

# --- X11 headers extracted locally by tools/setup/fetch_x11_headers.sh -------
set(REDGEM_LOCAL_X11_INCLUDE "${CMAKE_SOURCE_DIR}/.deps/x11/usr/include")
if(NOT WIN32 AND NOT ANDROID AND NOT APPLE AND EXISTS "${REDGEM_LOCAL_X11_INCLUDE}/X11/extensions/Xrandr.h")
  message(STATUS "Using locally extracted X11 headers: ${REDGEM_LOCAL_X11_INCLUDE}")
  list(APPEND CMAKE_INCLUDE_PATH "${REDGEM_LOCAL_X11_INCLUDE}")
  include_directories(BEFORE SYSTEM "${REDGEM_LOCAL_X11_INCLUDE}")
endif()

# --- raylib ------------------------------------------------------------------
set(BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
set(BUILD_GAMES OFF CACHE BOOL "" FORCE)
if(ANDROID)
  # Phones and tablets: a native activity drawing with OpenGL ES 3.
  set(PLATFORM "Android" CACHE STRING "" FORCE)
  set(OPENGL_VERSION "ES 3.0" CACHE STRING "" FORCE)
else()
  set(PLATFORM "Desktop" CACHE STRING "" FORCE)
  set(OPENGL_VERSION "3.3" CACHE STRING "" FORCE)
endif()
# raylib bundles its own cgltf copy; the engine ships its own loader, so drop raylib's.
set(CUSTOMIZE_BUILD ON CACHE BOOL "" FORCE)
set(SUPPORT_FILEFORMAT_GLTF OFF CACHE BOOL "" FORCE)
# Scanned assets ship JPEG textures inside their .glb files.
set(SUPPORT_FILEFORMAT_JPG ON CACHE BOOL "" FORCE)
# HDRI skies (Radiance .hdr) for image based lighting.
set(SUPPORT_FILEFORMAT_HDR ON CACHE BOOL "" FORCE)
# FLAC sounds (.wav, .ogg and .mp3 are on already).
set(SUPPORT_FILEFORMAT_FLAC ON CACHE BOOL "" FORCE)
# Closing the audio device stops it before its lock goes (see the script). FLAC music streams as the
# 16 bits it is decoded to (see that script). A desktop window gets the newest OpenGL its driver has
# (see that script). On a Mac with no graphics card OpenGL can use, windows are drawn by Apple's
# software renderer (see that script).
set(REDGEM_RAYLIB_PATCH PATCH_COMMAND ${CMAKE_COMMAND} -P ${CMAKE_SOURCE_DIR}/cmake/PatchRaylibAudioClose.cmake
    COMMAND ${CMAKE_COMMAND} -P ${CMAKE_SOURCE_DIR}/cmake/PatchRaylibNewestGl.cmake
    COMMAND ${CMAKE_COMMAND} -P ${CMAKE_SOURCE_DIR}/cmake/PatchRaylibFlacMusic.cmake)
if(APPLE)
  list(APPEND REDGEM_RAYLIB_PATCH COMMAND ${CMAKE_COMMAND} -P ${CMAKE_SOURCE_DIR}/cmake/PatchGlfwForMac.cmake)
endif()
FetchContent_Declare(raylib
  GIT_REPOSITORY https://github.com/raysan5/raylib.git
  GIT_TAG ${REDGEM_RAYLIB_TAG}
  GIT_SHALLOW TRUE
  ${REDGEM_RAYLIB_PATCH})

# --- cgltf (header only) -------------------------------------------------------
FetchContent_Declare(cgltf
  GIT_REPOSITORY https://github.com/jkuhlmann/cgltf.git
  GIT_TAG ${REDGEM_CGLTF_TAG}
  GIT_SHALLOW TRUE)

# --- Jolt Physics ----------------------------------------------------------------
set(TARGET_UNIT_TESTS OFF CACHE BOOL "" FORCE)
set(TARGET_HELLO_WORLD OFF CACHE BOOL "" FORCE)
set(TARGET_PERFORMANCE_TEST OFF CACHE BOOL "" FORCE)
set(TARGET_SAMPLES OFF CACHE BOOL "" FORCE)
set(TARGET_VIEWER OFF CACHE BOOL "" FORCE)
set(ENABLE_OBJECT_STREAM OFF CACHE BOOL "" FORCE)
set(CROSS_PLATFORM_DETERMINISTIC ON CACHE BOOL "" FORCE)
set(INTERPROCEDURAL_OPTIMIZATION OFF CACHE BOOL "" FORCE)
set(DEBUG_RENDERER_IN_DEBUG_AND_RELEASE OFF CACHE BOOL "" FORCE)
set(PROFILER_IN_DEBUG_AND_RELEASE OFF CACHE BOOL "" FORCE)
set(CPP_RTTI_ENABLED ON CACHE BOOL "" FORCE)
set(CPP_EXCEPTIONS_ENABLED ON CACHE BOOL "" FORCE)
if(WIN32 OR ANDROID OR APPLE OR REDGEM_SANITIZERS)
  # Its warnings-as-errors trips on a newer compiler's notes (and on what a sanitized build makes
  # the compiler see); a dependency's warnings are not ours to fix.
  set(ENABLE_ALL_WARNINGS OFF CACHE BOOL "" FORCE)
endif()
FetchContent_Declare(JoltPhysics
  GIT_REPOSITORY https://github.com/jrouwe/JoltPhysics.git
  GIT_TAG ${REDGEM_JOLT_TAG}
  GIT_SHALLOW TRUE
  SOURCE_SUBDIR Build)

# --- doctest ------------------------------------------------------------------------
set(DOCTEST_NO_INSTALL ON CACHE BOOL "" FORCE)
FetchContent_Declare(doctest
  GIT_REPOSITORY https://github.com/doctest/doctest.git
  GIT_TAG ${REDGEM_DOCTEST_TAG}
  GIT_SHALLOW TRUE)

# --- mruby (built with its own rake build system) --------------------------------
FetchContent_Declare(mruby
  GIT_REPOSITORY https://github.com/mruby/mruby.git
  GIT_TAG ${REDGEM_MRUBY_TAG}
  GIT_SHALLOW TRUE
  # mruby-compiler carries the Prism parser as a submodule since 4.1; without it the
  # compiler does not build (the release tarballs carry it, a bare tag archive does not).
  GIT_SUBMODULES_RECURSE TRUE
  PATCH_COMMAND ${CMAKE_COMMAND} -P ${CMAKE_SOURCE_DIR}/cmake/PatchMrubyMingwSetjmp.cmake)

# --- Editor UI: Dear ImGui (docking), its raylib backend and ImGuizmo -----------------
FetchContent_Declare(imgui
  GIT_REPOSITORY https://github.com/ocornut/imgui.git
  GIT_TAG ${REDGEM_IMGUI_TAG}
  GIT_SHALLOW TRUE)
FetchContent_Declare(rlimgui
  GIT_REPOSITORY https://github.com/raylib-extras/rlImGui.git
  GIT_TAG ${REDGEM_RLIMGUI_COMMIT})
FetchContent_Declare(imguizmo
  GIT_REPOSITORY https://github.com/CedricGuillemet/ImGuizmo.git
  GIT_TAG ${REDGEM_IMGUIZMO_COMMIT})

# --- JSON (editor saves the glTF JSON chunk) --------------------------------------------
FetchContent_Declare(nlohmann_json
  URL https://github.com/nlohmann/json/releases/download/${REDGEM_JSON_VERSION}/json.tar.xz
  URL_HASH SHA256=${REDGEM_JSON_SHA256})

# --- Mbed TLS (HTTPS for the games' HTTP; its release archive, which needs no code generation) ----
set(ENABLE_PROGRAMS OFF CACHE BOOL "" FORCE)
set(ENABLE_TESTING OFF CACHE BOOL "" FORCE)
set(MBEDTLS_FATAL_WARNINGS OFF CACHE BOOL "" FORCE)
set(USE_SHARED_MBEDTLS_LIBRARY OFF CACHE BOOL "" FORCE)
set(USE_STATIC_MBEDTLS_LIBRARY ON CACHE BOOL "" FORCE)
# Requests run on threads of their own, several at once (see the configuration file).
set(LINK_WITH_PTHREAD ON CACHE BOOL "" FORCE)
set(MBEDTLS_USER_CONFIG_FILE "${CMAKE_SOURCE_DIR}/cmake/mbedtls_user_config.h" CACHE FILEPATH "" FORCE)
FetchContent_Declare(mbedtls
  URL https://github.com/Mbed-TLS/mbedtls/releases/download/mbedtls-${REDGEM_MBEDTLS_VERSION}/mbedtls-${REDGEM_MBEDTLS_VERSION}.tar.bz2
  URL_HASH SHA256=${REDGEM_MBEDTLS_SHA256})

# --- zlib (gzip and deflate answers to web requests, built games' archives; its release archive) ---
# Only its C files are built (below): its own CMake project would add a shared library and programs.
FetchContent_Declare(zlib
  URL https://github.com/madler/zlib/releases/download/v${REDGEM_ZLIB_VERSION}/zlib-${REDGEM_ZLIB_VERSION}.tar.gz
  URL_HASH SHA256=${REDGEM_ZLIB_SHA256})

# --- FreeType (game-supplied TrueType/OpenType fonts) -----------------------------
# The release commit and archive checksum are pinned together.
set(REDGEM_FREETYPE_COMMIT "0a0221a1347e2f1e07c395263540026e9a0aa7c7") # 2.14.3
set(REDGEM_FREETYPE_SHA256 "11cd478953fc1d382f20a233b8e2aed6c31b47cbf0568c4bdb3334bcc1550698")
foreach(optional ZLIB BZIP2 PNG HARFBUZZ BROTLI)
  set(FT_DISABLE_${optional} ON CACHE BOOL "" FORCE)
endforeach()
set(FT_ENABLE_ERROR_STRINGS OFF CACHE BOOL "" FORCE)
set(SKIP_INSTALL_ALL ON CACHE BOOL "" FORCE)
FetchContent_Declare(freetype
  URL https://codeload.github.com/freetype/freetype/tar.gz/${REDGEM_FREETYPE_COMMIT}
  URL_HASH SHA256=${REDGEM_FREETYPE_SHA256})

# --- SheenBidi (orders right-to-left text for the games' UI; Apache 2.0) -----------
# Only its single-file (unity) C source is built: its own CMake project adds tests and tools.
set(REDGEM_SHEENBIDI_COMMIT "83f77108a2873600283f6da4b326a2dca7a3a7a6") # v2.9.0
set(REDGEM_SHEENBIDI_SHA256 "821534a7a175a09b3d40d231ebf2800ffcdf23defc4fb2ca7582701cec8861ea")
FetchContent_Declare(sheenbidi
  URL https://codeload.github.com/Tehreer/SheenBidi/tar.gz/${REDGEM_SHEENBIDI_COMMIT}
  URL_HASH SHA256=${REDGEM_SHEENBIDI_SHA256})

# --- HarfBuzz (complex-script shaping for the games' UI text; Old MIT) ---------------------------
# Only its single-file (unity) C++ source is built, with no backend of its own (no FreeType,
# Graphite, Cairo or platform shaper): its OpenType shaper reads the faces' tables directly, and
# FreeType rasterizes the glyphs it asks for. The release archive also carries the fonts the
# shaping tests shape with (perf/fonts, test/subset/data/fonts).
set(REDGEM_HARFBUZZ_VERSION "15.2.0")
set(REDGEM_HARFBUZZ_SHA256 "e2ec49090744383cdbe7df808c1cedaafba06a97be8dc4211fe546ba585f12cb")
FetchContent_Declare(harfbuzz
  URL https://github.com/harfbuzz/harfbuzz/releases/download/${REDGEM_HARFBUZZ_VERSION}/harfbuzz-${REDGEM_HARFBUZZ_VERSION}.tar.xz
  URL_HASH SHA256=${REDGEM_HARFBUZZ_SHA256})

# --- WebP (static image decoding; no conversion tools or encoder linked) ----------
set(REDGEM_WEBP_COMMIT "4fa21912338357f89e4fd51cf2368325b59e9bd9") # 1.6.0
set(REDGEM_WEBP_SHA256 "923f3382a47a2af185c3240c954cf004428b237bd7317413a95146d01eb4b94b")
foreach(tool ANIM_UTILS CWEBP DWEBP GIF2WEBP IMG2WEBP VWEBP WEBPINFO LIBWEBPMUX WEBPMUX EXTRAS WEBP_JS FUZZTEST)
  set(WEBP_BUILD_${tool} OFF CACHE BOOL "" FORCE)
endforeach()
FetchContent_Declare(libwebp
  URL https://codeload.github.com/webmproject/libwebp/tar.gz/${REDGEM_WEBP_COMMIT}
  URL_HASH SHA256=${REDGEM_WEBP_SHA256})

# --- Basis Universal (KTX2 textures, KHR_texture_basisu): only its transcoder is built ---------
# Its encoder, tools, web demos and test pictures are deleted once the archive is unpacked: the
# engine never builds them, and the sources the build keeps stay small. Its Huffman decoding
# tree is padded to a whole pair of slots (see that script), so a made-up ETC1S picture cannot
# make the transcoder read past it.
set(REDGEM_BASISU_COMMIT "21fb6e242b1e425a7557c5655bb1b475f71933ca") # v2_0_3
set(REDGEM_BASISU_SHA256 "4109cc260a4ec07510478132174965d5d8c68fd53ad178f111222940e39f4cb9")
set(REDGEM_BASISU_UNUSED bin contrib encoder encoder_lib example example_capi example_transcoding OpenCL python
                         shader_deblocking test_files webgl)
FetchContent_Declare(basis_universal
  URL https://codeload.github.com/BinomialLLC/basis_universal/tar.gz/${REDGEM_BASISU_COMMIT}
  URL_HASH SHA256=${REDGEM_BASISU_SHA256}
  PATCH_COMMAND ${CMAKE_COMMAND} -E rm -rf ${REDGEM_BASISU_UNUSED}
    COMMAND ${CMAKE_COMMAND} -P ${CMAKE_SOURCE_DIR}/cmake/PatchBasisuHuffmanTree.cmake)

# --- meshoptimizer (levels of detail: a model's meshes simplified on import) --------------------
# Only its library is built: no demo, no tools, no glTF packer.
set(REDGEM_MESHOPT_COMMIT "6daea4695c48338363b08022d2fb15deaef6ac09") # v0.25
set(REDGEM_MESHOPT_SHA256 "2b82cd0a414cfe239ce59bfd1a5ec5769030ae736be8098f3a58c2b5ba6644ad")
FetchContent_Declare(meshoptimizer
  URL https://codeload.github.com/zeux/meshoptimizer/tar.gz/${REDGEM_MESHOPT_COMMIT}
  URL_HASH SHA256=${REDGEM_MESHOPT_SHA256})
set(MESHOPT_BUILD_DEMO OFF CACHE BOOL "" FORCE)
set(MESHOPT_BUILD_GLTFPACK OFF CACHE BOOL "" FORCE)
set(MESHOPT_BUILD_SHARED_LIBS OFF CACHE BOOL "" FORCE)
set(MESHOPT_INSTALL OFF CACHE BOOL "" FORCE)
FetchContent_MakeAvailable(meshoptimizer)
set_target_properties(meshoptimizer PROPERTIES POSITION_INDEPENDENT_CODE ON)

# --- whisper.cpp (speech to text for the editor's voice input; with ggml, MIT) ---------------------
# Only where REDGEM_VOICE is on (editor builds). Only its library and ggml's processor backend are
# built: no graphics card backends, no OpenMP (ggml's own threads), no examples, tests or server, all
# static. It is tuned for no machine in particular (GGML_NATIVE off), with the instructions every
# x86-64 processor of the last ten years has (AVX2, FMA, F16C); ARM processors use NEON.
set(REDGEM_WHISPER_COMMIT "96ec4d9823e9d0211944172da35f9f29134af990") # v1.9.6
set(REDGEM_WHISPER_SHA256 "4d46e659151f31535b3947e322a58b0c604d3cbe93dfb284294e989a19d25ad7")
if(REDGEM_VOICE)
  FetchContent_Declare(whisper
    URL https://codeload.github.com/ggml-org/whisper.cpp/tar.gz/${REDGEM_WHISPER_COMMIT}
    URL_HASH SHA256=${REDGEM_WHISPER_SHA256})
  set(BUILD_SHARED_LIBS OFF CACHE BOOL "" FORCE)
  foreach(off WHISPER_BUILD_TESTS WHISPER_BUILD_EXAMPLES WHISPER_BUILD_SERVER WHISPER_CURL WHISPER_SDL2
              WHISPER_ALL_WARNINGS GGML_NATIVE GGML_OPENMP GGML_METAL GGML_BLAS GGML_ACCELERATE GGML_CCACHE
              GGML_BACKEND_DL GGML_BUILD_TESTS GGML_BUILD_EXAMPLES GGML_ALL_WARNINGS)
    set(${off} OFF CACHE BOOL "" FORCE)
  endforeach()
  foreach(on GGML_SSE42 GGML_AVX GGML_AVX2 GGML_FMA GGML_F16C GGML_BMI2)
    set(${on} ON CACHE BOOL "" FORCE)
  endforeach()
  FetchContent_MakeAvailable(whisper)
  # (What the editor does not link stays out of `all`: parakeet, ggml's tools.)
  set_property(DIRECTORY "${whisper_SOURCE_DIR}" PROPERTY EXCLUDE_FROM_ALL TRUE)
endif()

# --- SQLite (where a dedicated server keeps its game's saves; one C file, in the public domain) ----
# Only where the server is built: a game on a phone keeps its saves in a file.
if(NOT ANDROID)
  FetchContent_Declare(sqlite
    URL https://www.sqlite.org/${REDGEM_SQLITE_RELEASE}.zip
    URL_HASH SHA256=${REDGEM_SQLITE_SHA256})
  FetchContent_MakeAvailable(sqlite)
  add_library(sqlite3 STATIC ${sqlite_SOURCE_DIR}/sqlite3.c)
  target_include_directories(sqlite3 SYSTEM PUBLIC ${sqlite_SOURCE_DIR})
  # Several rooms use the database from their own threads (one at a time: the server's store has a
  # lock); no extensions are loaded, so no library for loading them is linked.
  target_compile_definitions(sqlite3 PRIVATE SQLITE_THREADSAFE=1 SQLITE_OMIT_LOAD_EXTENSION SQLITE_DQS=0
                                             SQLITE_DEFAULT_MEMSTATUS=0)
  find_package(Threads REQUIRED)
  target_link_libraries(sqlite3 PUBLIC Threads::Threads)
endif()

FetchContent_MakeAvailable(raylib cgltf JoltPhysics doctest mruby nlohmann_json mbedtls freetype libwebp)
# Only the decoder is pulled in by the engine; unreferenced encoder/demux targets stay out of all.
set_property(DIRECTORY "${libwebp_SOURCE_DIR}" PROPERTY EXCLUDE_FROM_ALL TRUE)
target_include_directories(webpdecoder SYSTEM INTERFACE "$<BUILD_INTERFACE:${libwebp_SOURCE_DIR}/src>")
set_property(TARGET webpdecoder PROPERTY INTERFACE_SYSTEM_INCLUDE_DIRECTORIES
  "$<BUILD_INTERFACE:${libwebp_SOURCE_DIR}>;$<BUILD_INTERFACE:${libwebp_BINARY_DIR}>;$<BUILD_INTERFACE:${libwebp_SOURCE_DIR}/src>")
set_property(TARGET freetype PROPERTY INTERFACE_SYSTEM_INCLUDE_DIRECTORIES
  "${freetype_SOURCE_DIR}/include;${freetype_BINARY_DIR}/include")
# Their headers are included by the engine's own code, which is built with warnings as errors in
# the continuous integration (REDGEM_WARNINGS_AS_ERRORS): included as system headers, what the
# compiler finds in them is theirs to fix, and is not reported against the engine.
foreach(dep raylib Jolt doctest nlohmann_json mbedtls mbedx509 mbedcrypto whisper ggml ggml-base)
  if(TARGET ${dep})
    get_target_property(dep_includes ${dep} INTERFACE_INCLUDE_DIRECTORIES)
    if(dep_includes)
      set_property(TARGET ${dep} APPEND PROPERTY INTERFACE_SYSTEM_INCLUDE_DIRECTORIES ${dep_includes})
    endif()
  endif()
endforeach()
# Skinned meshes are deformed on the GPU: raylib then uploads bone ids / weights and bone matrices
# (off in customized builds unless asked for).
target_compile_definitions(raylib PRIVATE RL_SUPPORT_MESH_GPU_SKINNING)
# Raylib's audio module is compiled from src/audio/raylib_mixdown.c, which takes raudio.c in whole
# and adds a mix pulled with no device (a recording's sound): raylib's own raudio.c is left out.
set_source_files_properties(${raylib_SOURCE_DIR}/src/raudio.c TARGET_DIRECTORY raylib PROPERTIES HEADER_FILE_ONLY ON)
target_sources(raylib PRIVATE ${CMAKE_SOURCE_DIR}/src/audio/raylib_mixdown.c)
if(ANDROID)
  # raylib asks for OpenGL ES 3 but calls one of its functions by the old extension's name (and
  # links against ES 2: the engine's own target adds ES 3, see src/CMakeLists.txt).
  target_compile_definitions(raylib PRIVATE glDrawBuffersEXT=glDrawBuffers)
endif()
if(WIN32)
  # This Jolt release leans on <type_traits> arriving through other headers, which the Windows
  # toolchain's standard library no longer does.
  target_compile_options(Jolt PUBLIC "SHELL:-include type_traits")
endif()
# These ship no (usable) CMake project: only fetch their sources.
foreach(dep imgui rlimgui imguizmo zlib sheenbidi harfbuzz basis_universal)
  FetchContent_GetProperties(${dep})
  if(NOT ${dep}_POPULATED)
    FetchContent_Populate(${dep})
  endif()
endforeach()

# (Without imgui_demo.cpp: the editor shows none of the library's demonstration windows.)
add_library(imgui_stack STATIC
  ${imgui_SOURCE_DIR}/imgui.cpp
  ${imgui_SOURCE_DIR}/imgui_draw.cpp
  ${imgui_SOURCE_DIR}/imgui_tables.cpp
  ${imgui_SOURCE_DIR}/imgui_widgets.cpp
  ${imgui_SOURCE_DIR}/misc/cpp/imgui_stdlib.cpp
  ${rlimgui_SOURCE_DIR}/rlImGui.cpp
  ${imguizmo_SOURCE_DIR}/src/ImGuizmo.cpp)
target_include_directories(imgui_stack SYSTEM PUBLIC ${imgui_SOURCE_DIR} ${imgui_SOURCE_DIR}/misc/cpp ${rlimgui_SOURCE_DIR} ${imguizmo_SOURCE_DIR}/src)
target_compile_definitions(imgui_stack PUBLIC NO_FONT_AWESOME)
target_link_libraries(imgui_stack PUBLIC raylib)

# What decompresses the bodies of web answers, and compresses and decompresses the files of built
# games' archives (src/core/game_archive.hpp). Its names carry a
# z_ prefix (Z_PREFIX), so a system zlib another library brings into the process is never mixed up
# with it; what it reads is const (ZLIB_CONST).
add_library(redgem_zlib STATIC
  ${zlib_SOURCE_DIR}/adler32.c
  ${zlib_SOURCE_DIR}/crc32.c
  ${zlib_SOURCE_DIR}/deflate.c
  ${zlib_SOURCE_DIR}/inffast.c
  ${zlib_SOURCE_DIR}/inflate.c
  ${zlib_SOURCE_DIR}/inftrees.c
  ${zlib_SOURCE_DIR}/trees.c
  ${zlib_SOURCE_DIR}/zutil.c)
target_include_directories(redgem_zlib SYSTEM PUBLIC ${zlib_SOURCE_DIR})
target_compile_definitions(redgem_zlib PUBLIC Z_PREFIX ZLIB_CONST)

# The Unicode Bidirectional Algorithm, as one C file (SB_CONFIG_UNITY keeps its internals static).
add_library(redgem_sheenbidi STATIC ${sheenbidi_SOURCE_DIR}/Source/SheenBidi.c)
target_include_directories(redgem_sheenbidi SYSTEM PUBLIC ${sheenbidi_SOURCE_DIR}/Headers)
target_include_directories(redgem_sheenbidi PRIVATE ${sheenbidi_SOURCE_DIR}/Source)
target_compile_definitions(redgem_sheenbidi PRIVATE SB_CONFIG_UNITY)

# Complex-script shaping, as one C++ file (its backends stay out: no HAVE_* is defined for them).
add_library(redgem_harfbuzz STATIC ${harfbuzz_SOURCE_DIR}/src/harfbuzz.cc)
target_include_directories(redgem_harfbuzz SYSTEM PUBLIC ${harfbuzz_SOURCE_DIR}/src)

# What turns a KTX2 picture's Basis data into what the graphics card takes (see
# core/ktx2_image.hpp), with the Zstandard decoder its UASTC files are compressed with.
add_library(basisu_transcoder STATIC
  ${basis_universal_SOURCE_DIR}/transcoder/basisu_transcoder.cpp
  ${basis_universal_SOURCE_DIR}/zstd/zstddeclib.c)
target_include_directories(basisu_transcoder SYSTEM PUBLIC ${basis_universal_SOURCE_DIR}/transcoder)
target_compile_definitions(basisu_transcoder PUBLIC BASISD_SUPPORT_KTX2=1 BASISD_SUPPORT_KTX2_ZSTD=1)
# UASTC reads at arbitrary byte offsets. Use Basis's bytewise path with every compiler.
target_compile_definitions(basisu_transcoder PRIVATE BASISD_USE_UNALIGNED_WORD_READS=0)
# Its headers call std::terminate without including <exception>, which some standard libraries
# (the Windows toolchain's) do not bring in through others. Its own sources get it here; the one
# engine file that includes them (core/ktx2_image.cpp) includes <exception> first.
target_compile_options(basisu_transcoder PRIVATE "$<$<COMPILE_LANGUAGE:CXX>:SHELL:-include exception>")

add_library(cgltf_headers INTERFACE)
target_include_directories(cgltf_headers SYSTEM INTERFACE "${cgltf_SOURCE_DIR}")

# (On Windows, rake is a batch file beside a script of the same name that only Ruby can start.)
find_program(REDGEM_RAKE NAMES rake.bat rake REQUIRED)
set(REDGEM_MRUBY_CONFIG "${CMAKE_SOURCE_DIR}/cmake/mruby_build_config.rb")
set(REDGEM_MRUBY_BUILD_DIR "${CMAKE_BINARY_DIR}/mruby")
# Built for this machine ("host"); a Windows build also cross-compiles it (see the build config).
set(REDGEM_MRUBY_TARGET host)
set(REDGEM_MRUBY_ENV "")
if(WIN32)
  set(REDGEM_MRUBY_TARGET windows)
  get_filename_component(REDGEM_MINGW_BIN "${CMAKE_CXX_COMPILER}" DIRECTORY)
  set(REDGEM_MRUBY_ENV "REDGEM_MINGW_BIN=${REDGEM_MINGW_BIN}")
elseif(ANDROID)
  # One mruby per kind of processor (ANDROID_ABI), built with the NDK's compiler for it.
  set(REDGEM_MRUBY_TARGET android-${ANDROID_ABI})
  get_filename_component(REDGEM_NDK_BIN "${CMAKE_CXX_COMPILER}" DIRECTORY)
  set(REDGEM_MRUBY_ENV "REDGEM_NDK_BIN=${REDGEM_NDK_BIN}" "REDGEM_ANDROID_ABI=${ANDROID_ABI}"
                       "REDGEM_ANDROID_TARGET=${CMAKE_CXX_COMPILER_TARGET}")
endif()
set(REDGEM_MRUBY_LIB "${REDGEM_MRUBY_BUILD_DIR}/${REDGEM_MRUBY_TARGET}/lib/libmruby.a")
cmake_host_system_information(RESULT REDGEM_CPU_COUNT QUERY NUMBER_OF_LOGICAL_CORES)

add_custom_command(
  OUTPUT "${REDGEM_MRUBY_LIB}"
  COMMAND ${CMAKE_COMMAND} -E env
          "MRUBY_CONFIG=${REDGEM_MRUBY_CONFIG}"
          "MRUBY_BUILD_DIR=${REDGEM_MRUBY_BUILD_DIR}"
          ${REDGEM_MRUBY_ENV}
          ${REDGEM_RAKE} -j${REDGEM_CPU_COUNT} all
  WORKING_DIRECTORY "${mruby_SOURCE_DIR}"
  DEPENDS "${REDGEM_MRUBY_CONFIG}"
  COMMENT "Building mruby ${REDGEM_MRUBY_TAG}"
  VERBATIM)
add_custom_target(mruby_build DEPENDS "${REDGEM_MRUBY_LIB}")

# CMake checks an imported target's include paths exist when it generates, and mruby's build
# only makes this one when it runs, so make the empty directory for it now.
file(MAKE_DIRECTORY "${REDGEM_MRUBY_BUILD_DIR}/${REDGEM_MRUBY_TARGET}/include")
add_library(mruby_lib STATIC IMPORTED GLOBAL)
# (As mruby is built: see cmake/mruby_build_config.rb. Both change what mrb_state holds, so whatever
# includes mruby's headers must be compiled with them too.)
set_target_properties(mruby_lib PROPERTIES
  IMPORTED_LOCATION "${REDGEM_MRUBY_LIB}"
  # The build's own include first: since mruby 4.0 presym is always on, and its generated
  # mruby/presym/id.h (which the source headers include) lives there, not in the sources.
  INTERFACE_INCLUDE_DIRECTORIES "${REDGEM_MRUBY_BUILD_DIR}/${REDGEM_MRUBY_TARGET}/include;${mruby_SOURCE_DIR}/include"
  INTERFACE_COMPILE_DEFINITIONS "MRB_USE_CXX_EXCEPTION;MRB_USE_DEBUG_HOOK")
add_dependencies(mruby_lib mruby_build)
