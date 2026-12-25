# SPDX-FileCopyrightText: (C) 2026 Deskflow Developers
# SPDX-License-Identifier: MIT

# Small Explorer "Send To" launcher. It writes selected paths to the per-user pipe
# owned by the already running core and exits; it does not contain transfer logic.
set(target ${CMAKE_PROJECT_NAME}-sendto)

add_executable(${target} WIN32 main.cpp)
target_include_directories(${target} PRIVATE ${CMAKE_SOURCE_DIR}/src/lib)
target_compile_definitions(${target} PRIVATE UNICODE _UNICODE NOMINMAX)
target_link_libraries(${target} PRIVATE advapi32 user32 shell32)

install(
  TARGETS ${target}
  RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
)
