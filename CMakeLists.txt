cmake_minimum_required(VERSION 3.24)

project(
  PathoCore
  VERSION 0.1.0
  DESCRIPTION "A native digital pathology runtime and benchmark suite"
  LANGUAGES C CXX
)

if(NOT CMAKE_CONFIGURATION_TYPES AND NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE RelWithDebInfo CACHE STRING "Build type" FORCE)
  set_property(CACHE CMAKE_BUILD_TYPE PROPERTY STRINGS Debug Release RelWithDebInfo MinSizeRel)
endif()

option(PATHOCORE_BUILD_VIEWER "Build the native viewer executable." ON)
option(PATHOCORE_BUILD_TESTS "Build C++ tests." ON)
option(PATHOCORE_ENABLE_OPENSLIDE "Enable OpenSlide slide decoding when headers and library exist." ON)
option(PATHOCORE_ENABLE_DICOM "Enable direct DICOM WSI decoding when headers and libraries exist." ON)
option(PATHOCORE_ENABLE_ONNXRUNTIME "Enable ONNX Runtime model execution when headers and library exist." ON)
option(PATHOCORE_ENABLE_PROFILING "Enable lightweight profiling capture." ON)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

if(APPLE)
  enable_language(OBJCXX)
endif()

find_package(Threads REQUIRED)
find_program(CARGO_EXECUTABLE cargo REQUIRED)
include(GNUInstallDirs)

if(WIN32)
  set(PATHOCORE_RUST_STATICLIB_NAME "pathocore_planner.lib")
else()
  set(PATHOCORE_RUST_STATICLIB_NAME "libpathocore_planner.a")
endif()

if(CMAKE_BUILD_TYPE STREQUAL "Debug")
  set(PATHOCORE_CARGO_FLAGS "")
  set(PATHOCORE_CARGO_PROFILE "debug")
else()
  set(PATHOCORE_CARGO_FLAGS "--release")
  set(PATHOCORE_CARGO_PROFILE "release")
endif()
set(PATHOCORE_RUST_LIBRARY "${PROJECT_SOURCE_DIR}/target/${PATHOCORE_CARGO_PROFILE}/${PATHOCORE_RUST_STATICLIB_NAME}")

add_custom_command(
  OUTPUT "${PATHOCORE_RUST_LIBRARY}"
  COMMAND "${CARGO_EXECUTABLE}" build -p pathocore-planner ${PATHOCORE_CARGO_FLAGS}
  WORKING_DIRECTORY "${PROJECT_SOURCE_DIR}"
  DEPENDS
    "${PROJECT_SOURCE_DIR}/Cargo.toml"
    "${PROJECT_SOURCE_DIR}/crates/pathocore-planner/Cargo.toml"
    "${PROJECT_SOURCE_DIR}/crates/pathocore-planner/src/lib.rs"
  VERBATIM
)
add_custom_target(pathocore_rust_runtime DEPENDS "${PATHOCORE_RUST_LIBRARY}")
add_library(pathocore_planner STATIC IMPORTED GLOBAL)
set_target_properties(pathocore_planner PROPERTIES IMPORTED_LOCATION "${PATHOCORE_RUST_LIBRARY}")
if(WIN32)
  set_target_properties(pathocore_planner PROPERTIES
    INTERFACE_LINK_LIBRARIES "Advapi32;Bcrypt;Ntdll;Userenv;Ws2_32"
  )
endif()
add_dependencies(pathocore_planner pathocore_rust_runtime)

set(PATHOCORE_OPTIONAL_LIBS "")
set(PATHOCORE_OPTIONAL_INCLUDES "")
set(PATHOCORE_DEFINES
  PATHOCORE_HAS_PROFILING_RUNTIME=$<IF:$<BOOL:${PATHOCORE_ENABLE_PROFILING}>,1,0>
)

if(PATHOCORE_ENABLE_OPENSLIDE)
  find_path(PATHOCORE_OPENSLIDE_INCLUDE_DIR openslide/openslide.h
    HINTS /opt/homebrew/include /usr/local/include
  )
  find_library(PATHOCORE_OPENSLIDE_LIBRARY openslide
    HINTS /opt/homebrew/lib /usr/local/lib
  )
  if(PATHOCORE_OPENSLIDE_INCLUDE_DIR AND PATHOCORE_OPENSLIDE_LIBRARY)
    list(APPEND PATHOCORE_OPTIONAL_INCLUDES "${PATHOCORE_OPENSLIDE_INCLUDE_DIR}")
    list(APPEND PATHOCORE_OPTIONAL_LIBS "${PATHOCORE_OPENSLIDE_LIBRARY}")
    list(APPEND PATHOCORE_DEFINES PATHOCORE_HAS_OPENSLIDE=1)
  else()
    list(APPEND PATHOCORE_DEFINES PATHOCORE_HAS_OPENSLIDE=0)
    message(STATUS "OpenSlide not found; building demo slide backend only.")
  endif()
else()
  list(APPEND PATHOCORE_DEFINES PATHOCORE_HAS_OPENSLIDE=0)
endif()

if(PATHOCORE_ENABLE_DICOM)
  find_path(PATHOCORE_DICOM_INCLUDE_DIR dicom/dicom.h
    HINTS /opt/homebrew/include /usr/local/include
  )
  find_library(PATHOCORE_DICOM_LIBRARY dicom
    HINTS /opt/homebrew/lib /usr/local/lib
  )
  find_path(PATHOCORE_TURBOJPEG_INCLUDE_DIR turbojpeg.h
    HINTS /opt/homebrew/include /usr/local/include
  )
  find_library(PATHOCORE_TURBOJPEG_LIBRARY turbojpeg
    HINTS /opt/homebrew/lib /usr/local/lib
  )
  find_path(PATHOCORE_OPENJPEG_INCLUDE_DIR openjpeg.h
    HINTS /opt/homebrew/include/openjpeg-2.5 /usr/local/include/openjpeg-2.5
          /opt/homebrew/include/openjpeg-2.4 /usr/local/include/openjpeg-2.4
  )
  find_library(PATHOCORE_OPENJPEG_LIBRARY openjp2
    HINTS /opt/homebrew/lib /usr/local/lib
  )
  if(PATHOCORE_DICOM_INCLUDE_DIR AND PATHOCORE_DICOM_LIBRARY AND
     PATHOCORE_TURBOJPEG_INCLUDE_DIR AND PATHOCORE_TURBOJPEG_LIBRARY AND
     PATHOCORE_OPENJPEG_INCLUDE_DIR AND PATHOCORE_OPENJPEG_LIBRARY)
    list(APPEND PATHOCORE_OPTIONAL_INCLUDES
      "${PATHOCORE_DICOM_INCLUDE_DIR}"
      "${PATHOCORE_TURBOJPEG_INCLUDE_DIR}"
      "${PATHOCORE_OPENJPEG_INCLUDE_DIR}"
    )
    list(APPEND PATHOCORE_OPTIONAL_LIBS
      "${PATHOCORE_DICOM_LIBRARY}"
      "${PATHOCORE_TURBOJPEG_LIBRARY}"
      "${PATHOCORE_OPENJPEG_LIBRARY}"
    )
    list(APPEND PATHOCORE_DEFINES PATHOCORE_HAS_DICOM=1)
  else()
    list(APPEND PATHOCORE_DEFINES PATHOCORE_HAS_DICOM=0)
    message(STATUS "DICOM WSI dependencies not found; building without direct DICOM backend.")
  endif()
else()
  list(APPEND PATHOCORE_DEFINES PATHOCORE_HAS_DICOM=0)
endif()

if(PATHOCORE_ENABLE_ONNXRUNTIME)
  find_package(onnxruntime CONFIG QUIET)
  find_path(PATHOCORE_ONNXRUNTIME_INCLUDE_DIR onnxruntime_cxx_api.h
    HINTS /opt/homebrew/include/onnxruntime /usr/local/include/onnxruntime
  )
  find_library(PATHOCORE_ONNXRUNTIME_LIBRARY onnxruntime
    HINTS /opt/homebrew/lib /usr/local/lib
  )
  if(TARGET onnxruntime::onnxruntime)
    list(APPEND PATHOCORE_OPTIONAL_LIBS onnxruntime::onnxruntime)
    list(APPEND PATHOCORE_DEFINES PATHOCORE_HAS_ONNXRUNTIME=1)
  elseif(PATHOCORE_ONNXRUNTIME_INCLUDE_DIR AND PATHOCORE_ONNXRUNTIME_LIBRARY)
    list(APPEND PATHOCORE_OPTIONAL_INCLUDES "${PATHOCORE_ONNXRUNTIME_INCLUDE_DIR}")
    list(APPEND PATHOCORE_OPTIONAL_LIBS "${PATHOCORE_ONNXRUNTIME_LIBRARY}")
    list(APPEND PATHOCORE_DEFINES PATHOCORE_HAS_ONNXRUNTIME=1)
  else()
    list(APPEND PATHOCORE_DEFINES PATHOCORE_HAS_ONNXRUNTIME=0)
    message(STATUS "ONNX Runtime not found; building manifest-only model backend.")
  endif()
else()
  list(APPEND PATHOCORE_DEFINES PATHOCORE_HAS_ONNXRUNTIME=0)
endif()

file(GLOB_RECURSE PATHOCORE_SOURCES CONFIGURE_DEPENDS
  "${PROJECT_SOURCE_DIR}/src/*.cpp"
)

if(APPLE)
  file(GLOB_RECURSE PATHOCORE_OBJCXX CONFIGURE_DEPENDS
    "${PROJECT_SOURCE_DIR}/src/*.mm"
  )
  list(APPEND PATHOCORE_SOURCES ${PATHOCORE_OBJCXX})
else()
  file(GLOB_RECURSE PATHOCORE_OBJCXX CONFIGURE_DEPENDS
    "${PROJECT_SOURCE_DIR}/src/*.mm"
  )
  list(REMOVE_ITEM PATHOCORE_SOURCES ${PATHOCORE_OBJCXX})
endif()

add_library(pathocore STATIC ${PATHOCORE_SOURCES})
add_library(pathocore::pathocore ALIAS pathocore)
target_include_directories(pathocore PUBLIC
  $<BUILD_INTERFACE:${PROJECT_SOURCE_DIR}/include>
  $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>
)
target_include_directories(pathocore PRIVATE ${PATHOCORE_OPTIONAL_INCLUDES})
target_compile_definitions(pathocore PUBLIC ${PATHOCORE_DEFINES})
target_link_libraries(pathocore PUBLIC Threads::Threads pathocore_planner ${PATHOCORE_OPTIONAL_LIBS})
if(APPLE)
  target_link_libraries(pathocore PUBLIC
    "-framework Cocoa"
    "-framework CoreGraphics"
    "-framework QuartzCore"
  )
endif()
if(MSVC)
  target_compile_options(pathocore PRIVATE /W4 /permissive-)
else()
  target_compile_options(pathocore PRIVATE -Wall -Wextra -Wpedantic)
endif()

add_executable(pcore apps/pcore/main.cpp)
target_link_libraries(pcore PRIVATE pathocore::pathocore)
set_target_properties(pcore PROPERTIES OUTPUT_NAME pcore)

if(PATHOCORE_BUILD_TESTS)
  enable_testing()
  add_executable(pathocore_cpp_tests
    tests/cpp/cache_tests.cpp
    tests/cpp/model_tests.cpp
    tests/cpp/slide_tests.cpp
    tests/cpp/test_main.cpp
  )
  target_link_libraries(pathocore_cpp_tests PRIVATE pathocore::pathocore)
  target_compile_definitions(pathocore_cpp_tests PRIVATE
    PATHOCORE_TEST_SOURCE_DIR="${PROJECT_SOURCE_DIR}"
  )
  add_test(NAME pathocore_cpp_tests COMMAND pathocore_cpp_tests)
endif()

install(TARGETS pathocore pcore
  EXPORT PathoCoreTargets
  RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
  LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}
  ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR}
)
install(DIRECTORY include/pathocore DESTINATION ${CMAKE_INSTALL_INCLUDEDIR})
