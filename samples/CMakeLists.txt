# Samples: one runnable example per feature.
#
# Each sample is self-contained: its template (and optional data file) is
# copied next to the binary and located relative to the executable path.

function(scheda_add_sample dir)
  # Optional extra link libraries (e.g. 08_fish_sqlite links the SQLite
  # target for its BLOB bridge).
  set(sample_extra_libs ${ARGN})
  # Pure-template samples have no main.cpp of their own and share
  # common_main.cpp (load every *.xml + register every *.json, then
  # render and export).
  if(EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/${dir}/main.cpp)
    set(sample_main ${dir}/main.cpp)
  else()
    set(sample_main common_main.cpp)
  endif()
  add_executable(sample_${dir} ${sample_main})
  target_link_libraries(sample_${dir} PRIVATE scheda ${sample_extra_libs})
  target_include_directories(sample_${dir} PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}
    ${CMAKE_SOURCE_DIR}/common)
  # MSVC multi-config generators append a per-config subdir (Debug/,
  # Release/) to RUNTIME_OUTPUT_DIRECTORY - unless the value uses a
  # generator expression. The empty $<0:> keeps every config output in
  # the plain directory, next to the copied templates.
  set_target_properties(sample_${dir} PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/samples/${dir}/$<0:>")
  # Copy template/data files next to the binary. configure_file(COPYONLY)
  # re-syncs on every build (unlike file(COPY), which only runs at
  # configure time), so editing a sample template never leaves a stale
  # copy in the build tree.
  file(GLOB resources
    ${CMAKE_CURRENT_SOURCE_DIR}/${dir}/*.xml
    ${CMAKE_CURRENT_SOURCE_DIR}/${dir}/*.json
    ${CMAKE_CURRENT_SOURCE_DIR}/${dir}/*.csv
    ${CMAKE_CURRENT_SOURCE_DIR}/${dir}/*.db
    ${CMAKE_CURRENT_SOURCE_DIR}/${dir}/*.png)
  foreach(res ${resources})
    get_filename_component(res_name ${res} NAME)
    configure_file(${res} "${CMAKE_BINARY_DIR}/samples/${dir}/${res_name}"
                   COPYONLY)
  endforeach()
endfunction()

# 01 covers the former 01-04 samples in one report: static text, a
# callback Data band, report variables and page chrome (merged 2026-12-17).
# 08_fish_sqlite / 14_scale live in the SCHEDA_WITH_SQLITE block below;
# 41/42 close the run (41 has a main.cpp of its own, 42 is the golden
# baseline referenced by tests/).
scheda_add_sample(01_basics)
scheda_add_sample(02_grouping)
scheda_add_sample(03_shapes_images)
scheda_add_sample(04_image_sources)
scheda_add_sample(05_json)
scheda_add_sample(06_csv)
scheda_add_sample(07_sqlite)
scheda_add_sample(09_embedded_sql)
scheda_add_sample(10_mariadb)
scheda_add_sample(11_mysql)
scheda_add_sample(12_postgresql)
scheda_add_sample(13_model_data)
scheda_add_sample(15_expression)
scheda_add_sample(16_script)
scheda_add_sample(17_functions)
scheda_add_sample(22_chart)
scheda_add_sample(23_table)
scheda_add_sample(24_table_summary)
scheda_add_sample(25_crosstab)
scheda_add_sample(26_nested_table)
scheda_add_sample(27_subdetail)
scheda_add_sample(28_subreport)
scheda_add_sample(29_multigroup)
scheda_add_sample(30_tearoff)
scheda_add_sample(31_printwhen)
scheda_add_sample(32_barcode)
scheda_add_sample(33_htmlitem)
scheda_add_sample(34_link)
scheda_add_sample(35_drilldown)
scheda_add_sample(36_parameters)
scheda_add_sample(37_features)
scheda_add_sample(38_advanced)
scheda_add_sample(39_png)
scheda_add_sample(40_programmatic)
if(SCHEDA_WITH_SQLITE)
  scheda_add_sample(08_fish_sqlite ${SQLITE_TARGET})
  # 14 generates its SQLite file at run time (no *.db resource), so it
  # only ships the XML template; it still needs the SQLite C API itself.
  scheda_add_sample(14_scale ${SQLITE_TARGET})
else()
  message(STATUS "samples 08_fish_sqlite/14_scale skipped: SCHEDA_WITH_SQLITE=OFF")
endif()
# Template encryption: the host packages the plain XML with the engine's
# crypto core (core/secure_template.hpp, part of the scheda library) and
# walks the key-registration / tamper contract through the C ABI.
scheda_add_sample(41_template_crypto)
# Golden baseline: one template rendered through every backend, byte-
# compared by tests/test_golden.cpp (references 42_golden by path).
scheda_add_sample(42_golden)
