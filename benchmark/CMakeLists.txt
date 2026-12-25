# The benchmark needs the plugin's classes, the same way the gear tests do. A
# shared rime does not export them, so use the test objects when they exist and
# build a private copy otherwise.
if(TARGET rime-js-test-objs)
  set(rime_js_bench_objects rime-js-test-objs)
elseif(BUILD_SHARED_LIBS)
  add_library(rime-js-bench-objs OBJECT
    ${js_src} ${js_lib_src} ${js_bindings_src} ${js_compat_src} ${js_gear_src})
  target_link_libraries(rime-js-bench-objs PRIVATE QuickJS::QuickJS)
  target_include_directories(rime-js-bench-objs PRIVATE
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/../src>
  )
  set_target_properties(rime-js-bench-objs
    PROPERTIES
    POSITION_INDEPENDENT_CODE ON)
  target_compile_definitions(rime-js-bench-objs PRIVATE RIME_IMPORTS)
  set(rime_js_bench_objects rime-js-bench-objs)
else()
  set(rime_js_bench_objects rime-js-objs)
endif()

add_executable(rime-js-benchmark
  rime_js_benchmark.cc
  process_memory.cc)
target_link_libraries(rime-js-benchmark
  PRIVATE
  ${rime_js_bench_objects}
  rime-js-deps
  ${rime_library})
target_include_directories(rime-js-benchmark
  PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../src)
target_compile_definitions(rime-js-benchmark
  PRIVATE RIME_JS_SAMPLE_DIR="${CMAKE_CURRENT_SOURCE_DIR}/../sample")

if(WIN32)
  target_link_libraries(rime-js-benchmark PRIVATE Psapi)
endif()

if(WIN32 AND BUILD_SHARED_LIBS)
  add_custom_command(TARGET rime-js-benchmark POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
      $<TARGET_FILE:${rime_library}>
      $<TARGET_FILE_DIR:rime-js-benchmark>)
endif()