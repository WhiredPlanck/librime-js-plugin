cmake_minimum_required(VERSION 3.10)
project(rime-quickjs)

set(CMAKE_MODULE_PATH "${CMAKE_CURRENT_SOURCE_DIR}/cmake" ${CMAKE_MODULE_PATH})

include_directories(${CMAKE_CURRENT_SOURCE_DIR}/include)

option(QJS_ENABLE_INSTALL "Enable quickjs-ng installation" OFF)
option(QJS_BUILD_LIBC "Build std/os/bjson modules into libqjs" ON)

# quickjs-ng's CMakeLists always creates the qjs/qjsc CLI and its test
# executables and has no option to turn them off. EXCLUDE_FROM_ALL keeps the
# qjs library (the plugin depends on it) while dropping everything else from
# the default build.
#
# Also bundle libqjs statically and PIC into the plugin: quickjs-ng derives the
# library type from BUILD_SHARED_LIBS, which Rime sets to ON, and its
# cmake_minimum_required predates CMP0077, so the policy default is needed for
# the local override to be honored.
set(CMAKE_POLICY_DEFAULT_CMP0077 NEW)
set(BUILD_SHARED_LIBS OFF)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)
add_subdirectory(deps/quickjs-ng EXCLUDE_FROM_ALL)
unset(BUILD_SHARED_LIBS)

aux_source_directory(src quickjs_src)
aux_source_directory(src/lib quickjs_lib)
aux_source_directory(src/gear quickjs_gear)
aux_source_directory(src/extend quickjs_extend)
aux_source_directory(src/registry quickjs_registry)

add_library(rime-quickjs-objs OBJECT ${quickjs_src} ${quickjs_lib} ${quickjs_gear} ${quickjs_extend} ${quickjs_registry})
target_link_libraries(rime-quickjs-objs PRIVATE qjs)
target_include_directories(rime-quickjs-objs PRIVATE
  $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/src>
)
if(BUILD_SHARED_LIBS)
  set_target_properties(rime-quickjs-objs
    PROPERTIES
    POSITION_INDEPENDENT_CODE ON)
endif()

add_library(rime-quickjs-deps INTERFACE)
target_link_libraries(rime-quickjs-deps INTERFACE qjs)

# Tests join the ctest run of the host project, which provides gtest and its
# own testing setup when BUILD_TEST is on.
if(BUILD_TEST)
  if(TARGET GTest::gtest_main)
    add_subdirectory(test)
  else()
    message(STATUS "Skipping rime-quickjs tests: GTest::gtest_main not found")
  endif()
endif()

set(plugin_name rime-quickjs PARENT_SCOPE)
set(plugin_objs $<TARGET_OBJECTS:rime-quickjs-objs> PARENT_SCOPE)
set(plugin_deps ${rime_library} rime-quickjs-deps PARENT_SCOPE)
set(plugin_modules "quickjs" PARENT_SCOPE)
