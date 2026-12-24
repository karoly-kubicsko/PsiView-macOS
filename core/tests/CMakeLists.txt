# Every test program is one ctest; they are independent and can run side by side (ctest -j).
set(PSIVIEW_TESTS text basis fields surfaces readers psilab chemistry viewer pictures api damage)
foreach(name IN LISTS PSIVIEW_TESTS)
  add_executable(test_${name} test_${name}.cpp)
  target_link_libraries(test_${name} PRIVATE psiview_core ZLIB::ZLIB)
  target_include_directories(test_${name} SYSTEM PRIVATE ${PROJECT_SOURCE_DIR}/third_party)
  target_compile_definitions(test_${name} PRIVATE
    TEST_DATA="${CMAKE_CURRENT_SOURCE_DIR}/data/" EXAMPLES="${PROJECT_SOURCE_DIR}/examples/")
  add_test(NAME ${name} COMMAND test_${name})
  set_tests_properties(${name} PROPERTIES TIMEOUT 300)
endforeach()
