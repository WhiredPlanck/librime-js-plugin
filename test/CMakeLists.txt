# Tests for the quickjs runtime. They only need quickjs-ng's C API, so they do
# not depend on how the binding layer is built on top of it.

add_executable(rime-js-test
  runtime_test.cc
  ../src/lib/js/value.cc)
target_include_directories(rime-js-test PRIVATE ../src)
target_link_libraries(rime-js-test
  PRIVATE
  QuickJS::QuickJS
  GTest::gtest_main)

add_test(NAME rime-js-test COMMAND rime-js-test)

# The gear tests drive the four components against a real engine. The parent
# directory decides which object library they link; rime_library names a target
# created after this directory, so it cannot be probed with TARGET here.
if(rime_js_test_objects AND rime_library)
  add_library(rime-js-gear-test-objs OBJECT
    gear_test.cc
    gear_api_test.cc
    module_test.cc
    schema_test.cc
    contract_test.cc
    sample_test.cc
    filter_test.cc
    translator_test.cc
    processor_test.cc
    spec_test.cc
    gear_test_main.cc)
  target_link_libraries(rime-js-gear-test-objs
    PRIVATE
    ${rime_js_test_objects}
    rime-js-deps
    ${rime_library}
    GTest::gtest)
  target_include_directories(rime-js-gear-test-objs
    PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../src)
  # The sample tests read the shipped samples in place.
  target_compile_definitions(rime-js-gear-test-objs
    PRIVATE
    RIME_JS_SAMPLE_DIR="${CMAKE_CURRENT_SOURCE_DIR}/../sample")
  if(Opencc_DICT_DIR)
    target_compile_definitions(rime-js-gear-test-objs
      PRIVATE
      RIME_JS_OPENCC_DICT_DIR="${Opencc_DICT_DIR}")
  endif()
  if(BUILD_SHARED_LIBS)
    target_compile_definitions(rime-js-gear-test-objs PRIVATE RIME_IMPORTS)
  endif()
  # Without this MSVC reads sources in the system code page, and the sample
  # tests compare against UTF-8 literals.
  if(CMAKE_CXX_COMPILER_ID STREQUAL "MSVC")
    target_compile_options(rime-js-gear-test-objs PRIVATE /utf-8)
  endif()
  add_executable(rime-js-gear-test
    $<TARGET_OBJECTS:rime-js-gear-test-objs>)
  target_link_libraries(rime-js-gear-test
    PRIVATE
    ${rime_js_test_objects}
    rime-js-deps
    ${rime_library}
    GTest::gtest)
  # Windows does not look for rime.dll next to a test run from another
  # directory, so put it where the executable can find it.
  if(WIN32 AND BUILD_SHARED_LIBS)
    add_custom_command(TARGET rime-js-gear-test POST_BUILD
      COMMAND ${CMAKE_COMMAND} -E copy_if_different
        $<TARGET_FILE:${rime_library}>
        $<TARGET_FILE_DIR:rime-js-gear-test>)
  endif()
  add_test(NAME rime-js-gear-test COMMAND rime-js-gear-test)
  # One of the tests runs a script until the execution timeout interrupts it,
  # so a timeout that stops working would hang the run instead of failing it.
  set_tests_properties(rime-js-gear-test PROPERTIES TIMEOUT 600)
endif()

# The C API console loads the plugin the way a package does. Only a build with
# external plugins has something to load.
if(UNIX AND BUILD_SHARED_LIBS AND ENABLE_EXTERNAL_PLUGINS
    AND EXISTS "${CMAKE_SOURCE_DIR}/tools/rime_api_console.cc")
  add_test(NAME rime-js-console-smoke
    COMMAND bash ${CMAKE_CURRENT_SOURCE_DIR}/console-smoke.sh
            ${CMAKE_BINARY_DIR})
  set_tests_properties(rime-js-console-smoke PROPERTIES TIMEOUT 120)
endif()

# A real fcitx5 session exercises the installed plugin through the same
# DBus input context a desktop frontend uses. It is optional: it needs fcitx5,
# its rime addon, dbus-run-session and the Python D-Bus bindings.
if(CMAKE_SYSTEM_NAME STREQUAL "Linux" AND BUILD_SHARED_LIBS AND rime_js_test_objects)
  find_package(Python3 QUIET COMPONENTS Interpreter)
  find_program(FCITX5_EXECUTABLE fcitx5)
  find_program(DBUS_RUN_SESSION_EXECUTABLE dbus-run-session)
  file(GLOB FCITX5_RIME_ADDON
    "/usr/lib/fcitx5/librime.so"
    "/usr/lib64/fcitx5/librime.so"
    "/usr/lib/*/fcitx5/librime.so"
    "/usr/local/lib/fcitx5/librime.so")
  if(Python3_Interpreter_FOUND AND FCITX5_EXECUTABLE
      AND DBUS_RUN_SESSION_EXECUTABLE AND FCITX5_RIME_ADDON)
    execute_process(
      COMMAND ${Python3_EXECUTABLE} -c "import dbus, gi"
      RESULT_VARIABLE RIME_JS_FCITX5_PYTHON
      OUTPUT_QUIET ERROR_QUIET)
    if(RIME_JS_FCITX5_PYTHON EQUAL 0)
      add_test(NAME rime-js-fcitx5-smoke
        COMMAND ${DBUS_RUN_SESSION_EXECUTABLE} --
                ${Python3_EXECUTABLE}
                ${CMAKE_CURRENT_SOURCE_DIR}/fcitx5-smoke.py
                --build ${CMAKE_BINARY_DIR}
                --sample-dir ${CMAKE_CURRENT_SOURCE_DIR}/../sample/js)
      set_tests_properties(rime-js-fcitx5-smoke PROPERTIES TIMEOUT 120)
    endif()
  endif()
endif()

# The declarations file is part of the contract. Keep it in step with the
# binding tables, so a name cannot be added or renamed in only one place.
find_package(Python3 QUIET COMPONENTS Interpreter)
if(Python3_Interpreter_FOUND)
  add_test(NAME rime-js-api-coverage
    COMMAND ${Python3_EXECUTABLE}
            ${CMAKE_CURRENT_SOURCE_DIR}/../tools/check-api-coverage.py)
endif()
