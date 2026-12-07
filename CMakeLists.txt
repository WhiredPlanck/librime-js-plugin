cmake_minimum_required(VERSION 3.10)
project(rime-js)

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

aux_source_directory(src js_src)
aux_source_directory(src/lib/js js_lib_src)
aux_source_directory(src/bindings js_bindings_src)
aux_source_directory(src/gear js_gear_src)

add_library(rime-js-objs OBJECT
  ${js_src} ${js_lib_src} ${js_bindings_src} ${js_gear_src})
target_link_libraries(rime-js-objs PRIVATE qjs)
target_include_directories(rime-js-objs PRIVATE
  $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/src>
)
if(BUILD_SHARED_LIBS)
  set_target_properties(rime-js-objs
    PROPERTIES
    POSITION_INDEPENDENT_CODE ON)
endif()

add_library(rime-js-deps INTERFACE)
target_link_libraries(rime-js-deps INTERFACE qjs)

# Tests join the ctest run of the host project, which provides gtest and its
# own testing setup when BUILD_TEST is on.
if(BUILD_TEST)
  if(TARGET GTest::gtest_main)
    # The tests link the plugin's classes, which are not exported from a shared
    # rime. They therefore carry their own copy of the sources, compiled as an
    # importer of rime: on Windows a class marked RIME_DLL in a header also
    # exports its inline members from the DLL, so a copy compiled without
    # RIME_IMPORTS defines them again and the link reports LNK2005.
    add_library(rime-js-test-objs OBJECT
      ${js_src} ${js_lib_src} ${js_bindings_src} ${js_gear_src})
    target_link_libraries(rime-js-test-objs PRIVATE qjs)
    target_include_directories(rime-js-test-objs PRIVATE
      $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/src>
    )
    if(BUILD_SHARED_LIBS)
      set_target_properties(rime-js-test-objs
        PROPERTIES
        POSITION_INDEPENDENT_CODE ON)
      target_compile_definitions(rime-js-test-objs PRIVATE RIME_IMPORTS)
    endif()

    add_subdirectory(test)
  else()
    message(STATUS "Skipping rime-js tests: GTest::gtest_main not found")
  endif()
endif()

set(plugin_name rime-js PARENT_SCOPE)
set(plugin_objs $<TARGET_OBJECTS:rime-js-objs> PARENT_SCOPE)
set(plugin_deps ${rime_library} rime-js-deps PARENT_SCOPE)
set(plugin_modules "js" PARENT_SCOPE)
