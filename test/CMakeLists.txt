# Tests for the quickjs runtime. They only need quickjs-ng's C API, so they do
# not depend on how the binding layer is built on top of it.

add_executable(rime-quickjs-test runtime_test.cc)
target_link_libraries(rime-quickjs-test
  PRIVATE
  qjs
  GTest::gtest_main)

add_test(NAME rime-quickjs-test COMMAND rime-quickjs-test)
