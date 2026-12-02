cmake_minimum_required(VERSION 3.20)

project(csolve VERSION 1.0.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
  set(CMAKE_BUILD_TYPE Release CACHE STRING "Build type" FORCE)
endif()

option(CSOLVE_BUILD_TESTS "Build csolve tests" ON)
option(CSOLVE_FETCH_EIGEN "Download Eigen if it is not installed" ON)

# --- Eigen ---------------------------------------------------------------
find_package(Eigen3 3.3 QUIET NO_MODULE)
if(NOT Eigen3_FOUND)
  if(NOT CSOLVE_FETCH_EIGEN)
    message(FATAL_ERROR "Eigen3 not found. Install it or enable CSOLVE_FETCH_EIGEN")
  endif()
  include(FetchContent)
  if(POLICY CMP0135)
    cmake_policy(SET CMP0135 NEW)
  endif()
  FetchContent_Declare(
    eigen
    URL https://gitlab.com/libeigen/eigen/-/archive/3.4.0/eigen-3.4.0.tar.gz
    SOURCE_SUBDIR cmake/do-not-configure
  )
  FetchContent_MakeAvailable(eigen)
  add_library(Eigen3::Eigen INTERFACE IMPORTED)
  set_target_properties(Eigen3::Eigen PROPERTIES
    INTERFACE_INCLUDE_DIRECTORIES "${eigen_SOURCE_DIR}")
endif()

# --- core library --------------------------------------------------------
add_library(csolve_core
  src/common.cpp
  src/spline.cpp
  src/linalg.cpp
  src/basis.cpp
  src/monotone.cpp
  src/tables.cpp
  src/kernels.cpp
  src/design.cpp
  src/inverse.cpp
  src/ensemble.cpp
  src/smoothing.cpp
  src/stats.cpp
  src/depol.cpp
  src/spectra.cpp
  src/mixture.cpp
  src/prepare.cpp
  src/plot.cpp
  src/batch.cpp
  src/profile.cpp
  src/json.cpp
  src/args.cpp
  src/console.cpp
  src/report.cpp
  src/run.cpp
)
target_include_directories(csolve_core PUBLIC src)
target_link_libraries(csolve_core PUBLIC Eigen3::Eigen)
target_compile_features(csolve_core PUBLIC cxx_std_23)
target_compile_definitions(csolve_core PRIVATE CSOLVE_VERSION="${PROJECT_VERSION}")

if(MSVC)
  target_compile_options(csolve_core PRIVATE /W4 /permissive-)
else()
  target_compile_options(csolve_core PRIVATE -Wall -Wextra -Wpedantic)
endif()

# --- binary --------------------------------------------------------------
add_executable(csolve src/main.cpp)
target_link_libraries(csolve PRIVATE csolve_core)

# --- tests ---------------------------------------------------------------
if(CSOLVE_BUILD_TESTS)
  enable_testing()
  add_executable(csolve_tests
    tests/test_main.cpp
    tests/test_numeric.cpp
    tests/test_pipeline.cpp
  )
  target_link_libraries(csolve_tests PRIVATE csolve_core)
  target_include_directories(csolve_tests PRIVATE tests)
  add_test(NAME csolve_tests COMMAND csolve_tests)
  set_tests_properties(csolve_tests PROPERTIES
    ENVIRONMENT "CSOLVE_BASES=${CMAKE_SOURCE_DIR}/bases")
endif()
