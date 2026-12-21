# ── Template packaging tool ──────────────────────────────────────────
#
# Standalone executable: compiles only the crypto core
# (src/core/secure_template.cpp) with no engine dependencies, so it runs
# on any build host. Pairs with sc_report_set_template_key on the
# consuming side (see include/scheda.h).
# One subdirectory per tool (tpl_encrypt/tpl_encrypt.cpp).
add_executable(tpl_encrypt
  tpl_encrypt/tpl_encrypt.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/../src/core/secure_template.cpp)
target_include_directories(tpl_encrypt PRIVATE
  ${CMAKE_CURRENT_SOURCE_DIR}/../src
  ${CMAKE_CURRENT_SOURCE_DIR}/../common)

install(TARGETS tpl_encrypt
        RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
