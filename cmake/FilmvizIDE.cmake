# SPDX-License-Identifier: BSD-3-Clause
# Copyright (c) 2022 - present Mikael Sundell.

set_property(GLOBAL PROPERTY USE_FOLDERS ON)
set_property(GLOBAL PROPERTY PREDEFINED_TARGETS_FOLDER "CMake")

# Include inactive diagnostics and adapter files in the IDE without building
# them or changing which regression programs are registered with CTest.
file(GLOB_RECURSE FILMVIZ_IDE_FILES CONFIGURE_DEPENDS
    "${PROJECT_SOURCE_DIR}/sources/*.cpp"
    "${PROJECT_SOURCE_DIR}/sources/*.h"
    "${PROJECT_SOURCE_DIR}/examples/*.cpp"
    "${PROJECT_SOURCE_DIR}/tests/*.cpp"
    "${PROJECT_SOURCE_DIR}/tests/*.h"
    "${PROJECT_SOURCE_DIR}/tests/*.mm"
    "${PROJECT_SOURCE_DIR}/tests/*.py"
    "${PROJECT_SOURCE_DIR}/ofx/*.cpp"
    "${PROJECT_SOURCE_DIR}/ofx/*.h"
    "${PROJECT_SOURCE_DIR}/ofx/*.mm"
    "${PROJECT_SOURCE_DIR}/ofx/*.in"
    "${PROJECT_SOURCE_DIR}/ofx/*.sh"
    "${PROJECT_SOURCE_DIR}/ofx/*.py"
    "${PROJECT_SOURCE_DIR}/python/*.cpp"
    "${PROJECT_SOURCE_DIR}/python/*.h"
    "${PROJECT_SOURCE_DIR}/python/*.mm"
    "${PROJECT_SOURCE_DIR}/python/*.py"
    "${PROJECT_SOURCE_DIR}/*.sh"
    "${PROJECT_SOURCE_DIR}/*.bat"
    "${PROJECT_SOURCE_DIR}/resources/profiles/renderer-policies.json"
    "${PROJECT_SOURCE_DIR}/catalogue/*.json"
    "${PROJECT_SOURCE_DIR}/catalogue/*.md"
    "${PROJECT_SOURCE_DIR}/scripts/*.sh"
    "${PROJECT_SOURCE_DIR}/tools/*.sh"
    "${PROJECT_SOURCE_DIR}/tools/*.py"
    "${PROJECT_SOURCE_DIR}/cmake/*.cmake"
    "${PROJECT_SOURCE_DIR}/skills/*.md"
    "${PROJECT_SOURCE_DIR}/mitsuba/*.c"
    "${PROJECT_SOURCE_DIR}/mitsuba/*.cpp"
    "${PROJECT_SOURCE_DIR}/mitsuba/*.h"
)
add_custom_target(filmviz_sources SOURCES
    ${FILMVIZ_IDE_FILES}
    ${PROJECT_SOURCE_DIR}/CMakeLists.txt
    ${PROJECT_SOURCE_DIR}/ofx/CMakeLists.txt
    ${PROJECT_SOURCE_DIR}/README.md
    ${PROJECT_SOURCE_DIR}/AGENTS.md
)

# Call in each target's directory so Xcode groups and Visual Studio filters
# use the same relative directory tree as the checkout.
function(filmviz_configure_ide_targets)
    get_property(ide_targets DIRECTORY PROPERTY BUILDSYSTEM_TARGETS)
    foreach(ide_target IN LISTS ide_targets)
        if(ide_target STREQUAL "filmviz_sources")
            set(ide_folder "Sources")
        elseif(ide_target MATCHES "^test_")
            set(ide_folder "Tests")
        elseif(ide_target MATCHES "^example_")
            set(ide_folder "Examples")
        elseif(ide_target MATCHES "^(filmviz_python|python_filmviz_app)$")
            set(ide_folder "Python")
        elseif(ide_target MATCHES "^filmviz_(ofx|metal_compare|opencl_compare)")
            set(ide_folder "OpenFX")
        elseif(ide_target STREQUAL "rgb2spec_opt" OR ide_target STREQUAL "filmviz_benchmark" OR ide_target MATCHES "^filmviz_profile_(inspect|compare)$")
            set(ide_folder "Tools")
        else()
            set(ide_folder "Filmviz")
        endif()
        set_target_properties(${ide_target} PROPERTIES FOLDER "${ide_folder}")

        get_target_property(ide_sources ${ide_target} SOURCES)
        foreach(ide_source IN LISTS ide_sources)
            if(ide_source MATCHES "\\$<")
                continue()
            endif()
            get_filename_component(ide_source "${ide_source}" ABSOLUTE
                BASE_DIR "${CMAKE_CURRENT_SOURCE_DIR}")
            file(RELATIVE_PATH ide_relative "${PROJECT_SOURCE_DIR}" "${ide_source}")
            file(RELATIVE_PATH ide_binary_relative "${PROJECT_BINARY_DIR}" "${ide_source}")
            if(NOT ide_binary_relative MATCHES "^\\.\\.")
                source_group("Generated" FILES "${ide_source}")
            elseif(NOT ide_relative MATCHES "^\\.\\.")
                source_group(TREE "${PROJECT_SOURCE_DIR}" PREFIX "Sources"
                    FILES "${ide_source}")
            endif()
        endforeach()
    endforeach()
endfunction()
