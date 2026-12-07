# Tests for the quickjs runtime. They only need quickjs-ng's C API, so they do
# not depend on how the binding layer is built on top of it.

add_executable(rime-quickjs-test runtime_test.cc)
target_link_libraries(rime-quickjs-test
  PRIVATE
  qjs
  GTest::gtest_main)

add_test(NAME rime-quickjs-test COMMAND rime-quickjs-test)

# The gear tests drive the four components against a real engine. rime_library
# names the core target, which is created after this directory, so it cannot be
# probed with TARGET here.
if(TARGET rime-quickjs-objs AND rime_library)
  add_executable(rime-quickjs-gear-test
    gear_test.cc
    gear_api_test.cc
    module_test.cc
    sample_test.cc
    gear_test_main.cc)
  target_link_libraries(rime-quickjs-gear-test
    PRIVATE
    rime-quickjs-objs
    rime-quickjs-deps
    ${rime_library}
    GTest::gtest)
  target_include_directories(rime-quickjs-gear-test
    PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../src)
  # The sample tests read the shipped samples in place.
  target_compile_definitions(rime-quickjs-gear-test
    PRIVATE
    RIME_QUICKJS_SAMPLE_DIR="${CMAKE_CURRENT_SOURCE_DIR}/../sample")
  if(BUILD_SHARED_LIBS)
    target_compile_definitions(rime-quickjs-gear-test PRIVATE RIME_IMPORTS)
  endif()
  add_test(NAME rime-quickjs-gear-test COMMAND rime-quickjs-gear-test)
endif()
