# ΨView: the portable core with its tests, and the application for Linux. (The macOS application is built with Xcode,
# macos/project.yml, from the same core.)
cmake_minimum_required(VERSION 3.18)
project(PsiView VERSION 1.0.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
  set(CMAKE_BUILD_TYPE Release CACHE STRING "Build type" FORCE)
endif()

option(PSIVIEW_BUILD_APP "Build the Linux application (needs GTK 4 and libadwaita)" ON)
option(PSIVIEW_BUILD_TESTS "Build the tests" ON)
# address,undefined or thread: a separate build folder and RelWithDebInfo give readable reports
set(PSIVIEW_SANITIZE "" CACHE STRING "Sanitizers: empty, address,undefined or thread")

add_compile_options(-Wall -Wextra)
if(PSIVIEW_SANITIZE)
  add_compile_options(-fsanitize=${PSIVIEW_SANITIZE} -fno-omit-frame-pointer -fno-sanitize-recover=all)
  add_link_options(-fsanitize=${PSIVIEW_SANITIZE})
endif()

find_package(Threads REQUIRED)
find_package(ZLIB REQUIRED)

# ---- the core
file(GLOB PSIVIEW_CORE_SOURCES CONFIGURE_DEPENDS core/src/*.cpp)
add_library(psiview_core STATIC ${PSIVIEW_CORE_SOURCES})
target_include_directories(psiview_core PUBLIC core/include)
target_include_directories(psiview_core SYSTEM PRIVATE third_party)
target_link_libraries(psiview_core PUBLIC Threads::Threads PRIVATE ZLIB::ZLIB)
target_compile_definitions(psiview_core PRIVATE PSIVIEW_VERSION="${PROJECT_VERSION}")
set_target_properties(psiview_core PROPERTIES POSITION_INDEPENDENT_CODE ON)
# the loops over grid points and orbitals profit from vectorisation
target_compile_options(psiview_core PRIVATE $<$<CONFIG:Release>:-O3>)

if(PSIVIEW_BUILD_TESTS)
  enable_testing()
  add_subdirectory(core/tests)
endif()

if(PSIVIEW_BUILD_APP)
  if(APPLE)
    message(STATUS "The macOS application is built with Xcode (macos/project.yml); only the core is built here.")
  else()
    add_subdirectory(linux)
  endif()
endif()
