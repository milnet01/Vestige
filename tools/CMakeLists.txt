## @file CMakeLists.txt
## @brief Build configuration for Vestige development tools.

# FormulaWorkbench — interactive formula discovery and fitting tool.
# POSIX-only: it forks a Python process (popen / fork / waitpid, sys/wait.h) for
# curve fitting, so it is not built on Windows. The engine + app it depends on
# are cross-platform; only this authoring tool is gated. (Its tool-side unit
# tests are likewise excluded from the Windows test build — see tests/CMakeLists.txt.)
if(NOT WIN32)
add_executable(formula_workbench
    formula_workbench/main.cpp
    formula_workbench/workbench.cpp
    formula_workbench/workbench_layout.cpp
    formula_workbench/workbench_fit_options.cpp
    formula_workbench/reference_harness.cpp
    formula_workbench/fit_history.cpp
    formula_workbench/benchmark.cpp
    formula_workbench/fit_diagnostics.cpp
    formula_workbench/async_driver.cpp
    formula_workbench/pysr_parser.cpp
    formula_workbench/markdown_render.cpp
    formula_workbench/plot_cache_guard.cpp
    formula_workbench/formula_node_editor_core.cpp
    formula_workbench/formula_node_editor_panel.cpp
)

target_include_directories(formula_workbench PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/formula_workbench
)

target_link_libraries(formula_workbench PRIVATE
    vestige_engine
    implot_lib
)

target_compile_definitions(formula_workbench PRIVATE
    VESTIGE_WORKBENCH_SCRIPTS_DIR="${CMAKE_CURRENT_SOURCE_DIR}/formula_workbench/scripts"
)

target_compile_options(formula_workbench PRIVATE
    $<$<CXX_COMPILER_ID:GNU,Clang>:
        -Wall -Wextra -Wpedantic
        -fstack-protector-strong
        -D_GLIBCXX_ASSERTIONS
        -Wformat=2
        -Werror=format-security
    >
)
endif()  # NOT WIN32
