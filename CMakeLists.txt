cmake_minimum_required(VERSION 3.10)
project(rime-js)

list(APPEND CMAKE_MODULE_PATH "${CMAKE_CURRENT_SOURCE_DIR}/cmake")

set(RIME_JS_MIN_QUICKJS_NG_VERSION 0.18.0)
option(RIME_JS_BUILD_BENCHMARKS "Build the performance and memory benchmark" OFF)

if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
  set(rime_js_use_system_quickjs_default ON)
else()
  set(rime_js_use_system_quickjs_default OFF)
endif()
option(RIME_JS_USE_SYSTEM_QUICKJS
  "Use the system quickjs-ng instead of the bundled submodule"
  ${rime_js_use_system_quickjs_default})

if(RIME_JS_USE_SYSTEM_QUICKJS)
  find_package(QuickJS ${RIME_JS_MIN_QUICKJS_NG_VERSION} QUIET)
  if(QuickJS_VERSION
      AND QuickJS_VERSION VERSION_LESS RIME_JS_MIN_QUICKJS_NG_VERSION)
    message(FATAL_ERROR
      "System quickjs-ng ${QuickJS_VERSION} is too old; "
      "RIME_JS_USE_SYSTEM_QUICKJS requires "
      "${RIME_JS_MIN_QUICKJS_NG_VERSION} or newer.")
  endif()
  if(NOT QuickJS_FOUND)
    message(FATAL_ERROR
      "RIME_JS_USE_SYSTEM_QUICKJS is ON, but no system quickjs-ng "
      "${RIME_JS_MIN_QUICKJS_NG_VERSION} or newer was found. "
      "Install quickjs-ng or configure with -DRIME_JS_USE_SYSTEM_QUICKJS=OFF "
      "to use the bundled submodule.")
  endif()
else()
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
  add_library(QuickJS::QuickJS ALIAS qjs)
endif()

aux_source_directory(src js_src)
aux_source_directory(src/lib/js js_lib_src)
aux_source_directory(src/bindings js_bindings_src)
aux_source_directory(src/compat js_compat_src)
aux_source_directory(src/gear js_gear_src)

add_library(rime-js-objs OBJECT
  ${js_src} ${js_lib_src} ${js_bindings_src} ${js_compat_src} ${js_gear_src})
target_link_libraries(rime-js-objs PRIVATE QuickJS::QuickJS)
target_include_directories(rime-js-objs PRIVATE
  $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/src>
)
if(BUILD_SHARED_LIBS)
  set_target_properties(rime-js-objs
    PROPERTIES
    POSITION_INDEPENDENT_CODE ON)
endif()

add_library(rime-js-deps INTERFACE)
target_link_libraries(rime-js-deps INTERFACE QuickJS::QuickJS)

# Tests join the ctest run of the host project, which provides gtest and its
# own testing setup when BUILD_TEST is on.
if(BUILD_TEST)
  if(TARGET GTest::gtest_main)
    # A shared rime.dll does not export the plugin's classes, so the tests link
    # their own copy of the sources. That copy has to import rime rather than
    # define it again: on Windows a class marked RIME_DLL in a header exports
    # its inline members from the DLL too, and redefining them makes the link
    # fail with LNK2005. A static rime has no such boundary, so the plugin's
    # usual objects are reused instead of compiling everything twice.
    if(BUILD_SHARED_LIBS)
      add_library(rime-js-test-objs OBJECT
        ${js_src} ${js_lib_src} ${js_bindings_src} ${js_compat_src} ${js_gear_src})
      target_link_libraries(rime-js-test-objs PRIVATE QuickJS::QuickJS)
      target_include_directories(rime-js-test-objs PRIVATE
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/src>
      )
      set_target_properties(rime-js-test-objs
        PROPERTIES
        POSITION_INDEPENDENT_CODE ON)
      target_compile_definitions(rime-js-test-objs PRIVATE RIME_IMPORTS)
      set(rime_js_test_objects rime-js-test-objs)
    else()
      set(rime_js_test_objects rime-js-objs)
    endif()

    add_subdirectory(test)

    # A Linux link sees every symbol in the Linux library, so a member that
    # rime.dll does not export only fails in the Windows job. Check both the
    # plugin objects and the test case objects against a Windows export
    # manifest while they are built.
    if(UNIX AND TARGET rime-js-test-objs AND TARGET rime-js-gear-test-objs)
      find_package(Python3 QUIET COMPONENTS Interpreter)
      if(Python3_Interpreter_FOUND)
        add_custom_target(rime-js-windows-abi
          COMMAND ${Python3_EXECUTABLE}
                  ${CMAKE_CURRENT_SOURCE_DIR}/tools/windows-abi-check.py
                  --exports ${CMAKE_CURRENT_SOURCE_DIR}/tools/windows-exports.txt
                  $<TARGET_OBJECTS:rime-js-test-objs>
                  $<TARGET_OBJECTS:rime-js-gear-test-objs>
          DEPENDS rime-js-test-objs rime-js-gear-test-objs
          COMMENT
            "Checking plugin and test objects against the Windows rime export list"
          COMMAND_EXPAND_LISTS
          VERBATIM)
        if(TARGET rime-js-gear-test)
          add_dependencies(rime-js-gear-test rime-js-windows-abi)
        endif()
      endif()
    endif()
  else()
    message(STATUS "Skipping rime-js tests: GTest::gtest_main not found")
  endif()
endif()

if(RIME_JS_BUILD_BENCHMARKS)
  add_subdirectory(benchmark)
endif()

set(plugin_name rime-js PARENT_SCOPE)
set(plugin_objs $<TARGET_OBJECTS:rime-js-objs> PARENT_SCOPE)
set(plugin_deps ${rime_library} rime-js-deps PARENT_SCOPE)
set(plugin_modules "js" PARENT_SCOPE)

# Type declarations for component authors. They are data, not a module, so the
# plugin loader never sees them; `cmake --install` places them under the share
# directory so a binary install or release package carries them.
install(FILES contrib/rime.d.ts contrib/jsconfig.json
        DESTINATION ${CMAKE_INSTALL_DATADIR}/rime-js)
