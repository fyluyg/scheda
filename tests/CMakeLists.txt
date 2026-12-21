# Tests: unit tests for each engine layer.

foreach(test_name test_core test_report_xml test_layout test_json test_csv
                  test_pdf
                  test_preview test_model_json test_model_edit test_script
                  test_subreport test_chart test_table test_datasource_model
                  test_png test_advanced test_features test_stress
                  test_expr_builtins test_band_printwhen
                  test_global_scripts test_programmatic
                  test_secure_template test_template_crypto test_link
                  test_crosstab test_nested_table test_multigroup
                  test_drilldown test_parameters test_ext_hooks)
  add_executable(${test_name} ${test_name}.cpp)
  target_link_libraries(${test_name} PRIVATE scheda)
  target_include_directories(${test_name} PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}
    ${CMAKE_SOURCE_DIR}/common)
  add_test(NAME ${test_name} COMMAND ${test_name})
endforeach()

# test_png inflates the IDAT chunks itself (zlib.h): give it the same
# zlib as the engine (system target, vendored static fallback).
if(ZLIB_FOUND)
  target_link_libraries(test_png PRIVATE ZLIB::ZLIB)
else()
  target_link_libraries(test_png PRIVATE zlibstatic)
endif()

# The golden test needs the source tree path to locate the golden template.
add_executable(test_golden test_golden.cpp)
target_link_libraries(test_golden PRIVATE scheda)
target_include_directories(test_golden PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}
  ${CMAKE_SOURCE_DIR}/common)
target_compile_definitions(test_golden PRIVATE
  SCHEDA_SOURCE_DIR="${CMAKE_SOURCE_DIR}")
add_test(NAME test_golden COMMAND test_golden)

# Cairo backend cross-check: compiles in both modes; with
# SCHEDA_BACKEND_CAIRO=OFF it reports a skip (stub API assertions still run).
add_executable(test_cairo_backend test_cairo_backend.cpp)
target_link_libraries(test_cairo_backend PRIVATE scheda)
target_include_directories(test_cairo_backend PRIVATE
  ${CMAKE_CURRENT_SOURCE_DIR} ${CMAKE_SOURCE_DIR}/common)
target_compile_definitions(test_cairo_backend PRIVATE
  SCHEDA_SOURCE_DIR="${CMAKE_SOURCE_DIR}")
if(SCHEDA_BACKEND_CAIRO)
  target_compile_definitions(test_cairo_backend PRIVATE SCHEDA_BACKEND_CAIRO)
  target_link_libraries(test_cairo_backend PRIVATE ${CAIRO_TARGET})
endif()
add_test(NAME test_cairo_backend COMMAND test_cairo_backend)

# Designer-op smoke assertions (duplicateItem / distribute / scatter / seed)
# hosted on the model + C ABI level; also needs the golden template path.
add_executable(test_designer_ops test_designer_ops.cpp)
target_link_libraries(test_designer_ops PRIVATE scheda)
target_include_directories(test_designer_ops PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}
  ${CMAKE_SOURCE_DIR}/common)
target_compile_definitions(test_designer_ops PRIVATE
  SCHEDA_SOURCE_DIR="${CMAKE_SOURCE_DIR}")
add_test(NAME test_designer_ops COMMAND test_designer_ops)

# Text shaping cross-check: compiles in both modes; the CJK run assertions
# switch between the HarfBuzz and the per-character FreeType paths. Links
# freetype for its PUBLIC include dirs (backend_text.hpp uses FT headers).
add_executable(test_text_shaping test_text_shaping.cpp)
target_link_libraries(test_text_shaping PRIVATE scheda freetype)
target_include_directories(test_text_shaping PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}
${CMAKE_SOURCE_DIR}/common)
if(SCHEDA_WITH_HARFBUZZ)
  target_compile_definitions(test_text_shaping PRIVATE SCHEDA_WITH_HARFBUZZ)
  target_link_libraries(test_text_shaping PRIVATE harfbuzz)
endif()
add_test(NAME test_text_shaping COMMAND test_text_shaping)

# PDF/A-2b output: structure assertions always run; the sample file is
# written next to the test binary, and a veraPDF validation test is
# registered whenever the veraPDF CLI is available on the host.
add_executable(test_pdf_a test_pdf_a.cpp)
target_link_libraries(test_pdf_a PRIVATE scheda)
target_include_directories(test_pdf_a PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}
${CMAKE_SOURCE_DIR}/common)
add_test(NAME test_pdf_a_emit
         COMMAND test_pdf_a ${CMAKE_CURRENT_BINARY_DIR}/pdfa_sample.pdf)

find_program(VERAPDF_EXECUTABLE verapdf)
if(VERAPDF_EXECUTABLE)
  add_test(NAME test_pdfa_verapdf
           COMMAND ${VERAPDF_EXECUTABLE} --format text
                   ${CMAKE_CURRENT_BINARY_DIR}/pdfa_sample.pdf)
  set_tests_properties(test_pdfa_verapdf PROPERTIES
                       DEPENDS test_pdf_a_emit)
  message(STATUS "veraPDF found: PDF/A validation test enabled")
else()
  message(STATUS "veraPDF not found: PDF/A validation test skipped")
endif()
