# SPDX-License-Identifier: BSD-3-Clause
# Copyright (c) 2022 - present Mikael Sundell.

cmake_minimum_required(VERSION 3.23)

project(
    filmviz
    VERSION 0.2.0
    LANGUAGES C CXX
)

option(FILMVIZ_BUILD_RGB2SPEC_OPT "Build the rgb2spec table optimizer" ON)
option(FILMVIZ_BUILD_EXAMPLES "Build current Filmviz API examples" ON)
option(FILMVIZ_BUILD_PYTHON_APP "Build the pybind11 module for the PySide6 app" ON)
option(FILMVIZ_BUILD_OFX "Build the Filmviz OpenFX plug-in" ON)


set(FILMVIZ_OFX_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/external/openfx" CACHE PATH
    "OpenFX SDK/source root")
set(FILMVIZ_OFX_INCLUDE_DIR "" CACHE PATH
    "Directory containing ofxImageEffect.h")
set(FILMVIZ_OFX_INSTALL_DIR "" CACHE PATH
    "OpenFX plug-in install directory")

include(CTest)
include(cmake/FilmvizIDE.cmake)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

if(WIN32)
    set(CMAKE_WINDOWS_EXPORT_ALL_SYMBOLS ON)
endif()

# Keep single-config executables in build/bin, matching the multi-config
# build/Debug layout used during development.
if(NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
endif()

find_package(Imath CONFIG REQUIRED)
find_package(OpenImageIO CONFIG REQUIRED)
find_package(Threads REQUIRED)
find_package(OpenColorIO 2.5 CONFIG REQUIRED)
find_package(OpenCL QUIET)

set(FILMVIZ_CORE_SOURCES
    sources/color/colorimetry.cpp
    sources/color/colorprofilecatalog.cpp
    sources/color/colortransform.cpp
    sources/color/displaygamutcompressor.cpp
    sources/color/inputtransform.cpp
    sources/color/ocioconfig.cpp
    sources/color/outputtransform.cpp
    sources/color/prophotorgbtable.cpp
    sources/color/spectralilluminant.cpp
    sources/color/spectralreconstructor.cpp
    sources/core/filmdirectdata.cpp
    sources/core/filmpipeline.cpp
    sources/core/threading.cpp
    sources/effects/bleachbypass.cpp
    sources/effects/filmcolorresponse.cpp
    sources/effects/granularitymodel.cpp
    sources/effects/halationmodel.cpp
    sources/effects/spatialresponsemodel.cpp
    sources/film/compactfilmprofile.cpp
    sources/film/compactprofileadapter.cpp
    sources/film/colorreversalmodel.cpp
    sources/film/statusadensitycoordinates.cpp
    sources/film/filmdensitycalibration.cpp
    sources/film/filmdyemodel.cpp
    sources/film/filmformat.cpp
    sources/film/filmprocessor.cpp
    sources/film/filmstock.cpp
    sources/film/monochromeprintmodel.cpp
    sources/film/negativeprofile.cpp
    sources/film/printfilmprocessor.cpp
    sources/film/printfilmstock.cpp
    sources/film/printprofile.cpp
    sources/film/printviewer.cpp
    sources/film/profileinventory.cpp
    sources/film/runtimeprofiles.cpp
    sources/film/preparedprofile.cpp
    sources/film/statusmdensitometer.cpp
    sources/image/diagramwriter.cpp
    sources/image/imageprocessor.cpp
    sources/image/lut3d.cpp
    mitsuba/rgb2spec.c
)

set(FILMVIZ_CORE_HEADERS
    sources/color/adobergbtable.h
    sources/color/colorimetry.h
    sources/color/colorprofilecatalog.h
    sources/color/colortransform.h
    sources/color/displaygamutcompressor.h
    sources/color/inputtransform.h
    sources/color/ocioconfig.h
    sources/color/outputtransform.h
    sources/color/prophotorgbtable.h
    sources/color/spectralilluminant.h
    sources/color/spectralreconstructor.h
    sources/core/displayorder.h
    sources/core/filmdata.h
    sources/core/filmdirectdata.h
    sources/core/filmpipeline.h
    sources/core/filmviz.h
    sources/core/threading.h
    sources/effects/bleachbypass.h
    sources/effects/filmcolorresponse.h
    sources/effects/granularitymodel.h
    sources/effects/halationmodel.h
    sources/effects/lensmodel.h
    sources/effects/spatialresponsemodel.h
    sources/film/compactfilmprofile.h
    sources/film/compactprofileadapter.h
    sources/film/statusadensitycoordinates.h
    sources/film/colorreversalmodel.h
    sources/film/printdensitycoordinates.h
    sources/film/filmdensitycalibration.h
    sources/film/filmdyemodel.h
    sources/film/filmformat.h
    sources/film/filmprocessor.h
    sources/film/filmstock.h
    sources/film/monochromereversalmodel.h
    sources/film/monochromeprintmodel.h
    sources/film/negativeprofile.h
    sources/film/printfilmprocessor.h
    sources/film/printfilmstock.h
    sources/film/printprofile.h
    sources/film/printviewer.h
    sources/film/profileinventory.h
    sources/film/runtimeprofiles.h
    sources/film/preparedprofile.h
    sources/film/statusmdensitometer.h
    sources/image/diagramwriter.h
    sources/image/imageprocessor.h
    sources/image/lut3d.h
)

add_library(filmviz_core SHARED
    ${FILMVIZ_CORE_SOURCES}
    ${FILMVIZ_CORE_HEADERS}
)

target_include_directories(filmviz_core
    PUBLIC
        ${CMAKE_CURRENT_SOURCE_DIR}/sources/app
        ${CMAKE_CURRENT_SOURCE_DIR}/sources/core
        ${CMAKE_CURRENT_SOURCE_DIR}/sources/color
        ${CMAKE_CURRENT_SOURCE_DIR}/sources/film
        ${CMAKE_CURRENT_SOURCE_DIR}/sources/effects
        ${CMAKE_CURRENT_SOURCE_DIR}/sources/image
        ${CMAKE_CURRENT_SOURCE_DIR}
)

target_link_libraries(filmviz_core
    PUBLIC
        Imath::Imath
        OpenImageIO::OpenImageIO
        Threads::Threads
        OpenColorIO::OpenColorIO
        ${CMAKE_DL_LIBS}
)

target_compile_features(filmviz_core PUBLIC cxx_std_17)
find_path(FILMVIZ_JSON_INCLUDE_DIR nlohmann/json.hpp REQUIRED)
target_include_directories(filmviz_core PRIVATE ${FILMVIZ_JSON_INCLUDE_DIR})
target_compile_definitions(filmviz_core PRIVATE
    FILMVIZ_SOURCE_RESOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}/resources")

add_executable(filmviz
    sources/app/main.cpp
)
target_compile_definitions(filmviz PRIVATE FILMVIZ_VERSION_STRING="${PROJECT_VERSION}")

target_link_libraries(filmviz
    PRIVATE
        filmviz_core
)

# Native package inspection and same-data CPU comparison tools.
add_executable(filmviz_render_compare sources/app/render_profile_compare.cpp)
target_link_libraries(filmviz_render_compare PRIVATE filmviz_core)

add_executable(filmviz_profile_inspect sources/app/profile_inspect.cpp)
target_link_libraries(filmviz_profile_inspect PRIVATE filmviz_core)

add_executable(filmviz_profile_compare sources/app/profile_compare.cpp)
target_include_directories(filmviz_profile_compare PRIVATE ${FILMVIZ_JSON_INCLUDE_DIR})
target_link_libraries(filmviz_profile_compare PRIVATE filmviz_core)

# Diagnostic bridge to the production Status-M measurement operator.
add_executable(filmviz_statusm_probe sources/app/statusm_probe.cpp)
target_include_directories(filmviz_statusm_probe PRIVATE ${FILMVIZ_JSON_INCLUDE_DIR})
target_link_libraries(filmviz_statusm_probe PRIVATE filmviz_core)

add_executable(filmviz_benchmark sources/app/benchmark.cpp)
target_include_directories(filmviz_benchmark PRIVATE ${FILMVIZ_JSON_INCLUDE_DIR})
target_link_libraries(filmviz_benchmark PRIVATE filmviz_core)

# ---------------------------------------------------------------------------
# Resource layout
# ---------------------------------------------------------------------------
#
# Filmviz expects a directory named resources next to the executable at
# runtime. Source archives may intentionally omit the measured resource files.
# If resources exists in the checkout, copy it next to built executables.
# Missing resources do not make compilation fail.

set(FILMVIZ_RESOURCE_DIR "")

if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/resources")
    set(FILMVIZ_RESOURCE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/resources")
endif()

function(filmviz_copy_resources target)
    if(FILMVIZ_RESOURCE_DIR)
        add_custom_target(${target}_resources ALL
            COMMAND ${CMAKE_COMMAND} -E copy_directory
                "${FILMVIZ_RESOURCE_DIR}"
                "$<TARGET_FILE_DIR:${target}>/resources"
            COMMAND ${CMAKE_COMMAND}
                "-DFILMVIZ_PROFILE_OUTPUT=$<TARGET_FILE_DIR:${target}>/resources/profiles"
                -P "${CMAKE_CURRENT_SOURCE_DIR}/cmake/RemoveLegacyStockCSV.cmake"
            VERBATIM
        )
        add_dependencies(${target} ${target}_resources)
    endif()
endfunction()

filmviz_copy_resources(filmviz)

# ---------------------------------------------------------------------------
# Tests
# ---------------------------------------------------------------------------
# The active suite contains only deterministic tests.

if(BUILD_TESTING)
    add_executable(test_adobe_rgbtable tests/test_adobe_rgbtable.cpp)
    target_link_libraries(test_adobe_rgbtable PRIVATE filmviz_core)
    target_include_directories(test_adobe_rgbtable PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/sources/color)
    add_test(NAME test_adobe_rgbtable COMMAND test_adobe_rgbtable)
    add_executable(test_display_order tests/test_display_order.cpp)
    target_include_directories(test_display_order PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/sources/core)
    add_test(NAME test_display_order COMMAND test_display_order)
    add_executable(test_render_context tests/test_render_context.cpp)
    target_include_directories(test_render_context PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
    add_test(NAME test_render_context COMMAND test_render_context)
    add_executable(test_render_quality tests/test_render_quality.cpp)
    target_include_directories(test_render_quality PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
    target_link_libraries(test_render_quality PRIVATE filmviz_core)
    add_test(NAME test_render_quality COMMAND test_render_quality)
    find_package(Python3 COMPONENTS Interpreter QUIET)
    add_executable(test_shadow_reconstruction tests/test_shadow_reconstruction.cpp)
    target_link_libraries(test_shadow_reconstruction PRIVATE filmviz_core)
    target_compile_definitions(test_shadow_reconstruction PRIVATE FILMVIZ_TEST_RESOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}/resources")
    add_test(NAME test_shadow_reconstruction COMMAND test_shadow_reconstruction)
    add_executable(test_midscale_reference tests/test_midscale_reference.cpp)
    target_link_libraries(test_midscale_reference PRIVATE filmviz_core)
    target_compile_definitions(test_midscale_reference PRIVATE FILMVIZ_TEST_RESOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}/resources")
    add_test(NAME test_midscale_reference COMMAND test_midscale_reference)
    add_executable(test_monochrome_reversal tests/test_monochrome_reversal.cpp)
    target_link_libraries(test_monochrome_reversal PRIVATE filmviz_core)
    target_compile_definitions(test_monochrome_reversal PRIVATE FILMVIZ_TEST_RESOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}/resources")
    add_test(NAME test_monochrome_reversal COMMAND test_monochrome_reversal)
    add_executable(test_profile_inventory tests/test_profile_inventory.cpp)
    target_link_libraries(test_profile_inventory PRIVATE filmviz_core)
    target_include_directories(test_profile_inventory PRIVATE ${FILMVIZ_JSON_INCLUDE_DIR})
    target_compile_definitions(test_profile_inventory PRIVATE FILMVIZ_TEST_RESOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}/resources")
    add_test(NAME test_profile_inventory COMMAND test_profile_inventory)
    add_executable(test_compact_adapter tests/test_compact_adapter.cpp)
    target_link_libraries(test_compact_adapter PRIVATE filmviz_core)
    if(Python3_Interpreter_FOUND)
        add_test(NAME test_compact_adapter
            COMMAND ${Python3_EXECUTABLE} -B ${CMAKE_CURRENT_SOURCE_DIR}/tests/test_compact_pipeline.py
                --adapter-test $<TARGET_FILE:test_compact_adapter>)
        set_tests_properties(test_compact_adapter PROPERTIES TIMEOUT 60 LABELS "unit;profiles")
    endif()
    if(Python3_Interpreter_FOUND)
        add_executable(test_compact_profile tests/test_compact_profile.cpp)
        target_link_libraries(test_compact_profile PRIVATE filmviz_core)
        add_test(NAME test_statusm_probe
            COMMAND ${Python3_EXECUTABLE} -B ${CMAKE_CURRENT_SOURCE_DIR}/tests/test_statusm_probe.py
                $<TARGET_FILE:filmviz_statusm_probe>)
        add_test(NAME test_xmp
            COMMAND ${Python3_EXECUTABLE} -B ${CMAKE_CURRENT_SOURCE_DIR}/tests/test_xmp.py)
        add_test(NAME test_ofx_bundle_permissions
            COMMAND ${Python3_EXECUTABLE} -B ${CMAKE_CURRENT_SOURCE_DIR}/tests/test_ofx_bundle_permissions.py)
        add_test(NAME test_download_catalogue
            COMMAND ${Python3_EXECUTABLE} -B ${CMAKE_CURRENT_SOURCE_DIR}/tests/test_download_catalogue.py)
        add_test(NAME test_workflow
            COMMAND ${Python3_EXECUTABLE} -B ${CMAKE_CURRENT_SOURCE_DIR}/tests/test_workflow.py)
        add_test(NAME test_profile_install
            COMMAND ${Python3_EXECUTABLE} -B ${CMAKE_CURRENT_SOURCE_DIR}/tests/test_profile_install.py)
        add_test(NAME test_repository_layout
            COMMAND ${Python3_EXECUTABLE} -B ${CMAKE_CURRENT_SOURCE_DIR}/tests/test_repository_layout.py)
        add_test(NAME test_native_inventory
            COMMAND ${Python3_EXECUTABLE} -B ${CMAKE_CURRENT_SOURCE_DIR}/tests/test_native_inventory.py
                ${CMAKE_CURRENT_SOURCE_DIR}/resources)
        add_test(NAME test_profile_import
            COMMAND ${Python3_EXECUTABLE} -B
                ${CMAKE_CURRENT_SOURCE_DIR}/tests/test_profile_import.py
                ImportTests.test_round_trip_metadata_and_precision
                ImportTests.test_determinism_and_changed_inputs
                ImportTests.test_invalid_points_and_float_overflow
                ImportTests.test_malformed_binary
        )
        add_test(NAME test_compact_profile
            COMMAND ${Python3_EXECUTABLE} -B
                ${CMAKE_CURRENT_SOURCE_DIR}/tests/test_profile_import.py
                --reader-test $<TARGET_FILE:test_compact_profile>
                --inspector $<TARGET_FILE:filmviz_profile_inspect>
                ImportTests.test_cpp_reader_and_sampler
        )
        set_tests_properties(test_profile_import test_compact_profile
            PROPERTIES TIMEOUT 120 LABELS "unit;profiles")
    endif()

    set(FILMVIZ_TEST_SOURCES
        tests/test_apd_densitometry.cpp
        tests/test_apd_resource.cpp
        tests/test_apd_spectral_selectivity.cpp
        tests/test_apd_verita_model.cpp
        tests/test_bleach_bypass.cpp
        tests/test_film_color_response.cpp
        tests/test_bounded_density_calibration.cpp
        tests/test_density_calibration.cpp
        tests/test_double_x_profile.cpp
        tests/test_plus_x_profile.cpp
        tests/test_fuji_64d.cpp
        tests/test_negative_dye_basis.cpp
        tests/test_rgb2spec_refinement.cpp
        tests/test_display_gamut_compressor.cpp
        tests/test_exposure_boundary.cpp
        tests/test_granularity.cpp
        tests/test_grain_response.cpp
        tests/test_output_precision.cpp
        tests/test_halation_model.cpp
        tests/test_input_transform.cpp
        tests/test_kodak_50d_sensitivity.cpp
        tests/test_lens_model.cpp
        tests/test_lut3d.cpp
        tests/test_negative_profile.cpp
        tests/test_pipeline.cpp
        tests/test_prepared_profile.cpp
        tests/test_color_reversal.cpp
        tests/test_ektachrome_160d.cpp
        tests/test_ektachrome_400d.cpp
        tests/test_ektachrome_64t.cpp
        tests/test_kodachrome_25d.cpp
        tests/test_print_coordinates.cpp
        tests/test_native_profiles.cpp
        tests/test_profile_sampling.cpp
        tests/test_regression_set.cpp
    )

    foreach(test_source IN LISTS FILMVIZ_TEST_SOURCES)
        get_filename_component(test_name "${test_source}" NAME_WE)

        add_executable(${test_name}
            "${test_source}"
        )

        target_link_libraries(${test_name}
            PRIVATE
                filmviz_core
        )

        target_compile_features(${test_name} PRIVATE cxx_std_17)

        target_compile_definitions(${test_name}
            PRIVATE
                FILMVIZ_TEST_RESOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}/resources"
                FILMVIZ_REGRESSION_DIR="${CMAKE_CURRENT_SOURCE_DIR}/regression_set"
        )

        add_test(
            NAME ${test_name}
            COMMAND $<TARGET_FILE:${test_name}>
        )

        set_tests_properties(${test_name}
            PROPERTIES
                TIMEOUT 120
        )
    endforeach()

    # This regression uses a checkout-relative resources path.
    set_tests_properties(test_double_x_profile PROPERTIES
        WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}"
    )

    set_tests_properties(
        test_density_calibration
        test_exposure_boundary
        test_grain_response
        test_negative_profile
        test_pipeline
        PROPERTIES LABELS "integration;spectral"
    )

    set_tests_properties(
        test_apd_resource
        test_bleach_bypass
        test_display_gamut_compressor
        test_film_color_response
        test_granularity
        test_halation_model
        test_input_transform
        test_kodak_50d_sensitivity
        test_lut3d
        PROPERTIES LABELS "unit"
    )

    target_include_directories(test_native_profiles PRIVATE ${FILMVIZ_JSON_INCLUDE_DIR})
    target_include_directories(test_print_coordinates PRIVATE ${FILMVIZ_JSON_INCLUDE_DIR})
    target_include_directories(test_color_reversal PRIVATE ${FILMVIZ_JSON_INCLUDE_DIR})
    target_include_directories(test_monochrome_reversal PRIVATE ${FILMVIZ_JSON_INCLUDE_DIR})
    target_include_directories(test_plus_x_profile PRIVATE ${FILMVIZ_JSON_INCLUDE_DIR})
    target_include_directories(test_ektachrome_160d PRIVATE ${FILMVIZ_JSON_INCLUDE_DIR})
    target_include_directories(test_ektachrome_400d PRIVATE ${FILMVIZ_JSON_INCLUDE_DIR})
    target_include_directories(test_ektachrome_64t PRIVATE ${FILMVIZ_JSON_INCLUDE_DIR})
    target_include_directories(test_kodachrome_25d PRIVATE ${FILMVIZ_JSON_INCLUDE_DIR})


endif()

# ---------------------------------------------------------------------------
# Examples
# ---------------------------------------------------------------------------

if(FILMVIZ_BUILD_EXAMPLES)
    set(FILMVIZ_EXAMPLE_SOURCES
        examples/example_convert_arri_image.cpp
        examples/example_density_calibration.cpp
        examples/example_grain_density_diagnostic.cpp
        examples/example_profile_diagrams.cpp
        examples/example_process_pixel.cpp
    )

    foreach(example_source IN LISTS FILMVIZ_EXAMPLE_SOURCES)
        get_filename_component(example_name "${example_source}" NAME_WE)

        add_executable(${example_name}
            "${example_source}"
        )

        target_link_libraries(${example_name}
            PRIVATE
                filmviz_core
        )

        target_compile_features(${example_name} PRIVATE cxx_std_17)
    endforeach()

endif()

# ---------------------------------------------------------------------------
# Python application binding
# ---------------------------------------------------------------------------

if(FILMVIZ_BUILD_PYTHON_APP)
    set(PYBIND11_FINDPYTHON ON)
    find_package(Python3 COMPONENTS Interpreter Development.Module QUIET)
    find_package(pybind11 CONFIG QUIET)

    if(Python3_FOUND AND pybind11_FOUND)
        pybind11_add_module(filmviz_python MODULE
            python/filmviz_pybind.cpp
        )

        target_link_libraries(filmviz_python
            PRIVATE
                filmviz_core
        )

        target_compile_features(filmviz_python PRIVATE cxx_std_17)
        filmviz_copy_resources(filmviz_python)

        add_custom_command(
            TARGET filmviz_python
            POST_BUILD
            COMMAND ${CMAKE_COMMAND} -E copy_if_different
                "${CMAKE_CURRENT_SOURCE_DIR}/python/filmviz_app.py"
                "$<TARGET_FILE_DIR:filmviz_python>/filmviz_app.py"
            COMMAND ${CMAKE_COMMAND} -E copy_if_different
                "${CMAKE_CURRENT_SOURCE_DIR}/python/filmviz_memory.py"
                "$<TARGET_FILE_DIR:filmviz_python>/filmviz_memory.py"
            VERBATIM
        )

        # Both entry points delegate to the shared cache-aware app launcher.
        foreach(app_launcher filmviz_app python_filmviz_app)
            if(WIN32)
                file(TO_NATIVE_PATH "${CMAKE_CURRENT_SOURCE_DIR}/filmviz_app.bat" FILMVIZ_APP_BATCH)
                file(GENERATE
                    OUTPUT "$<TARGET_FILE_DIR:filmviz_python>/${app_launcher}.bat"
                    CONTENT "@echo off
call \"${FILMVIZ_APP_BATCH}\" $<CONFIG> --build-dir \"${CMAKE_BINARY_DIR}\" %*
exit /b %errorlevel%
"
                    TARGET filmviz_python)
            else()
                file(GENERATE
                    OUTPUT "$<TARGET_FILE_DIR:filmviz_python>/${app_launcher}.sh"
                    CONTENT "#!/bin/sh
set -e
exec \"${CMAKE_CURRENT_SOURCE_DIR}/filmviz_app.sh\" $<CONFIG> --build-dir \"${CMAKE_BINARY_DIR}\" \"$@\"
"
                    TARGET filmviz_python
                    FILE_PERMISSIONS OWNER_READ OWNER_WRITE OWNER_EXECUTE
                        GROUP_READ GROUP_EXECUTE WORLD_READ WORLD_EXECUTE)
            endif()
        endforeach()

        add_custom_target(python_filmviz_app ALL
            DEPENDS filmviz_python
            COMMAND ${CMAKE_COMMAND} -E copy_if_different
                "${CMAKE_CURRENT_SOURCE_DIR}/python/filmviz_app.py"
                "$<TARGET_FILE_DIR:filmviz_python>/filmviz_app.py"
            COMMAND ${CMAKE_COMMAND} -E copy_if_different
                "${CMAKE_CURRENT_SOURCE_DIR}/python/filmviz_memory.py"
                "$<TARGET_FILE_DIR:filmviz_python>/filmviz_memory.py"
            COMMENT
                "Build the Filmviz Python module and generated application launcher"
            VERBATIM
        )

        # Per-stock rendering baseline (tests/baselines/stocks), frozen with
        # tools/profile_import/stock_baseline.py freeze. The quick check renders
        # every negative/print configuration through the exact CPU path and
        # probes neutral and saturated colours for each default configuration.
        if(BUILD_TESTING AND EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/tests/baselines/stocks/manifest.json")
            add_test(NAME test_stock_baseline
                COMMAND ${Python3_EXECUTABLE} -B
                    ${CMAKE_CURRENT_SOURCE_DIR}/tools/profile_import/stock_baseline.py check --quick
                    --module-dir $<TARGET_FILE_DIR:filmviz_python>
                    --resources ${CMAKE_CURRENT_SOURCE_DIR}/resources)
            set_tests_properties(test_stock_baseline PROPERTIES TIMEOUT 300 LABELS "regression;profiles")
        endif()
    else()
        message(STATUS
            "Filmviz Python binding disabled: Python3 development files or pybind11 were not found")
    endif()
endif()


# ---------------------------------------------------------------------------
# OpenFX plug-in
# ---------------------------------------------------------------------------

if(FILMVIZ_BUILD_OFX)
    if(NOT FILMVIZ_OFX_INCLUDE_DIR)
        if(EXISTS "${FILMVIZ_OFX_ROOT}/include/ofxImageEffect.h")
            set(FILMVIZ_OFX_INCLUDE_DIR "${FILMVIZ_OFX_ROOT}/include")
        elseif(EXISTS "${FILMVIZ_OFX_ROOT}/include/openfx/ofxImageEffect.h")
            set(FILMVIZ_OFX_INCLUDE_DIR "${FILMVIZ_OFX_ROOT}/include/openfx")
        elseif(DEFINED ENV{OFX_HEADER_DIR}
               AND EXISTS "$ENV{OFX_HEADER_DIR}/ofxImageEffect.h")
            set(FILMVIZ_OFX_INCLUDE_DIR "$ENV{OFX_HEADER_DIR}")
        endif()
    endif()

    if(NOT FILMVIZ_OFX_INSTALL_DIR)
        if(APPLE)
            set(FILMVIZ_OFX_INSTALL_DIR "/Library/OFX/Plugins")
        elseif(WIN32)
            set(FILMVIZ_OFX_INSTALL_DIR
                "C:/Program Files/Common Files/OFX/Plugins")
        else()
            set(FILMVIZ_OFX_INSTALL_DIR "/usr/OFX/Plugins")
        endif()
    endif()

    if(EXISTS "${FILMVIZ_OFX_INCLUDE_DIR}/ofxImageEffect.h")
        message(STATUS
            "Filmviz OFX headers: ${FILMVIZ_OFX_INCLUDE_DIR}")
        add_subdirectory(ofx)

        if(APPLE AND TARGET filmviz_python)
            target_sources(filmviz_python PRIVATE
                python/filmviz_metal_preview.mm
                python/filmviz_metal_preview.h
                ofx/filmvizdirectmetalprocessor.mm
            )
            target_include_directories(filmviz_python PRIVATE
                ${CMAKE_CURRENT_SOURCE_DIR}/ofx
                ${CMAKE_CURRENT_SOURCE_DIR}/python
            )
            target_link_libraries(filmviz_python PRIVATE
                filmviz_ofx_processing
                "-framework Foundation"
                "-framework Metal"
            )
            target_compile_definitions(filmviz_python PRIVATE
                FILMVIZ_PYTHON_HAS_METAL=1
            )
            target_compile_options(filmviz_python PRIVATE
                "$<$<COMPILE_LANGUAGE:OBJCXX>:-fobjc-arc>"
            )
            set_target_properties(filmviz_python PROPERTIES
                XCODE_ATTRIBUTE_CLANG_LINK_OBJC_RUNTIME "NO"
            )
        endif()
    else()
        message(STATUS
            "Filmviz OFX disabled: OpenFX headers were not found")
        message(STATUS
            "  expected submodule: ${FILMVIZ_OFX_ROOT}")
        message(STATUS
            "  initialize with: git submodule update --init --recursive")
        message(STATUS
            "  or override FILMVIZ_OFX_INCLUDE_DIR explicitly")
    endif()
endif()

# GPU diagnostics share the OFX processing target and its generated kernel header.
# Register them only after SDK discovery has actually enabled that target.
if(BUILD_TESTING AND TARGET filmviz_ofx_processing)
    if(APPLE)
        enable_language(OBJCXX)
        add_executable(test_metal_direct
            tests/test_metal_direct.mm
            ofx/filmvizdirectmetalprocessor.mm
        )
        target_include_directories(test_metal_direct PRIVATE
            ${CMAKE_CURRENT_SOURCE_DIR}
            ${CMAKE_CURRENT_SOURCE_DIR}/ofx
        )
        target_include_directories(test_metal_direct PRIVATE ${FILMVIZ_JSON_INCLUDE_DIR})
        target_link_libraries(test_metal_direct PRIVATE
            filmviz_core
            filmviz_ofx_processing
            "-framework Foundation"
            "-framework Metal"
        )
        target_compile_options(test_metal_direct PRIVATE
            "$<$<COMPILE_LANGUAGE:OBJCXX>:-fobjc-arc>"
        )
        set_target_properties(test_metal_direct PROPERTIES
            XCODE_ATTRIBUTE_CLANG_LINK_OBJC_RUNTIME "NO"
        )
        target_compile_definitions(test_metal_direct PRIVATE
            FILMVIZ_TEST_RESOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}/resources"
        )
        add_executable(test_metal_ocio tests/test_metal_ocio.mm ofx/filmvizdirectmetalprocessor.mm)
        target_include_directories(test_metal_ocio PRIVATE ${CMAKE_CURRENT_SOURCE_DIR} ${CMAKE_CURRENT_SOURCE_DIR}/ofx)
        target_link_libraries(test_metal_ocio PRIVATE filmviz_core filmviz_ofx_processing "-framework Foundation" "-framework Metal")
        target_compile_options(test_metal_ocio PRIVATE "$<$<COMPILE_LANGUAGE:OBJCXX>:-fobjc-arc>")
        target_compile_definitions(test_metal_ocio PRIVATE FILMVIZ_TEST_RESOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}/resources")
        add_executable(test_metal_rgb2spec tests/test_metal_rgb2spec.mm ofx/filmvizdirectmetalprocessor.mm)
        target_include_directories(test_metal_rgb2spec PRIVATE ${CMAKE_CURRENT_SOURCE_DIR} ${CMAKE_CURRENT_SOURCE_DIR}/ofx)
        target_link_libraries(test_metal_rgb2spec PRIVATE filmviz_core filmviz_ofx_processing "-framework Foundation" "-framework Metal")
        target_compile_options(test_metal_rgb2spec PRIVATE "$<$<COMPILE_LANGUAGE:OBJCXX>:-fobjc-arc>")
        target_compile_definitions(test_metal_rgb2spec PRIVATE FILMVIZ_TEST_RESOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}/resources")
        add_executable(test_metal_fast_playback tests/test_metal_fast_playback.mm ofx/filmvizdirectmetalprocessor.mm)
        target_include_directories(test_metal_fast_playback PRIVATE ${CMAKE_CURRENT_SOURCE_DIR} ${CMAKE_CURRENT_SOURCE_DIR}/ofx)
        target_link_libraries(test_metal_fast_playback PRIVATE filmviz_core filmviz_ofx_processing "-framework Foundation" "-framework Metal")
        target_compile_options(test_metal_fast_playback PRIVATE "$<$<COMPILE_LANGUAGE:OBJCXX>:-fobjc-arc>")
        target_compile_definitions(test_metal_fast_playback PRIVATE FILMVIZ_TEST_RESOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}/resources")
        add_test(NAME test_metal_fast_playback COMMAND test_metal_fast_playback)
        set_tests_properties(test_metal_fast_playback PROPERTIES SKIP_RETURN_CODE 77 LABELS "integration;gpu;spectral")
        add_executable(test_metal_exact_regression tests/test_metal_exact_regression.mm ofx/filmvizdirectmetalprocessor.mm)
        target_include_directories(test_metal_exact_regression PRIVATE ${CMAKE_CURRENT_SOURCE_DIR} ${CMAKE_CURRENT_SOURCE_DIR}/ofx ${FILMVIZ_JSON_INCLUDE_DIR})
        target_link_libraries(test_metal_exact_regression PRIVATE filmviz_core filmviz_ofx_processing "-framework Foundation" "-framework Metal")
        target_compile_options(test_metal_exact_regression PRIVATE "$<$<COMPILE_LANGUAGE:OBJCXX>:-fobjc-arc>")
        target_compile_definitions(test_metal_exact_regression PRIVATE
            FILMVIZ_TEST_RESOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}/resources"
            FILMVIZ_EXACT_BASELINE="${CMAKE_CURRENT_SOURCE_DIR}/tests/baselines/metal_exact.json")
        add_test(NAME test_metal_exact_regression COMMAND test_metal_exact_regression)
        set_tests_properties(test_metal_exact_regression PROPERTIES SKIP_RETURN_CODE 77 LABELS "integration;gpu;spectral")
        add_test(NAME test_metal_rgb2spec COMMAND test_metal_rgb2spec)
        set_tests_properties(test_metal_rgb2spec PROPERTIES SKIP_RETURN_CODE 77 LABELS "integration;gpu;spectral")
        add_test(NAME test_metal_ocio COMMAND test_metal_ocio)
        set_tests_properties(test_metal_ocio PROPERTIES SKIP_RETURN_CODE 77 LABELS "integration;gpu")
        add_test(NAME test_metal_direct COMMAND test_metal_direct)
        set_tests_properties(test_metal_direct PROPERTIES SKIP_RETURN_CODE 77)
        add_test(NAME test_negative_dye_basis_metal COMMAND test_metal_direct --diagnostic-negative-basis)
        set_tests_properties(test_negative_dye_basis_metal PROPERTIES SKIP_RETURN_CODE 77 LABELS "integration;gpu;diagnostic")
        # GPU tests share one device; running them concurrently lets macOS discard long submissions.
        set_tests_properties(test_metal_fast_playback test_metal_exact_regression test_metal_rgb2spec test_metal_ocio
                             test_metal_direct test_negative_dye_basis_metal PROPERTIES RESOURCE_LOCK filmviz_gpu)
    endif()

    if(OpenCL_FOUND)
        add_executable(test_opencl_direct
            tests/test_opencl_direct.cpp
            ofx/filmvizdirectopenclprocessor.cpp
        )
        target_include_directories(test_opencl_direct PRIVATE
            ${CMAKE_CURRENT_SOURCE_DIR}
            ${CMAKE_CURRENT_SOURCE_DIR}/ofx
            ${CMAKE_CURRENT_BINARY_DIR}/ofx
        )
        target_include_directories(test_opencl_direct PRIVATE ${FILMVIZ_JSON_INCLUDE_DIR})
        target_link_libraries(test_opencl_direct PRIVATE
            filmviz_core
            filmviz_ofx_processing
            OpenCL::OpenCL
        )
        target_compile_definitions(test_opencl_direct PRIVATE
            FILMVIZ_TEST_RESOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}/resources"
        )
        add_test(NAME test_opencl_direct COMMAND test_opencl_direct)
        set_tests_properties(test_opencl_direct PROPERTIES SKIP_RETURN_CODE 77)
        add_test(NAME test_negative_dye_basis_opencl COMMAND test_opencl_direct --diagnostic-negative-basis)
        set_tests_properties(test_negative_dye_basis_opencl PROPERTIES SKIP_RETURN_CODE 77 LABELS "integration;gpu;diagnostic")
        add_executable(test_opencl_exact_regression tests/test_opencl_exact_regression.cpp ofx/filmvizdirectopenclprocessor.cpp)
        target_include_directories(test_opencl_exact_regression PRIVATE
            ${CMAKE_CURRENT_SOURCE_DIR}
            ${CMAKE_CURRENT_SOURCE_DIR}/ofx
            ${CMAKE_CURRENT_BINARY_DIR}/ofx
            ${FILMVIZ_JSON_INCLUDE_DIR}
        )
        target_link_libraries(test_opencl_exact_regression PRIVATE filmviz_core filmviz_ofx_processing OpenCL::OpenCL)
        target_compile_definitions(test_opencl_exact_regression PRIVATE
            FILMVIZ_TEST_RESOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}/resources"
            FILMVIZ_OPENCL_EXACT_BASELINE="${CMAKE_CURRENT_SOURCE_DIR}/tests/baselines/opencl_exact.json"
        )
        add_test(NAME test_opencl_exact_regression COMMAND test_opencl_exact_regression)
        set_tests_properties(test_opencl_exact_regression PROPERTIES SKIP_RETURN_CODE 77 LABELS "integration;gpu;spectral")
        add_executable(test_opencl_fast_playback tests/test_opencl_fast_playback.cpp ofx/filmvizdirectopenclprocessor.cpp)
        target_include_directories(test_opencl_fast_playback PRIVATE
            ${CMAKE_CURRENT_SOURCE_DIR}
            ${CMAKE_CURRENT_SOURCE_DIR}/ofx
            ${CMAKE_CURRENT_BINARY_DIR}/ofx
        )
        target_link_libraries(test_opencl_fast_playback PRIVATE filmviz_core filmviz_ofx_processing OpenCL::OpenCL)
        target_compile_definitions(test_opencl_fast_playback PRIVATE
            FILMVIZ_TEST_RESOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}/resources"
        )
        add_test(NAME test_opencl_fast_playback COMMAND test_opencl_fast_playback)
        set_tests_properties(test_opencl_fast_playback PROPERTIES SKIP_RETURN_CODE 77 LABELS "integration;gpu;spectral")
        set_tests_properties(test_opencl_direct test_negative_dye_basis_opencl test_opencl_exact_regression
                             test_opencl_fast_playback PROPERTIES RESOURCE_LOCK filmviz_gpu)
    endif()
endif()

# ---------------------------------------------------------------------------
# rgb2spec optimizer
# ---------------------------------------------------------------------------

if(FILMVIZ_BUILD_RGB2SPEC_OPT)
    add_executable(rgb2spec_opt
        mitsuba/rgb2spec_opt.cpp
        mitsuba/rgb2spec.c
        mitsuba/rgb2spec.h
        mitsuba/macros.h
        mitsuba/details/cie1931.h
        mitsuba/details/lu.h
        mitsuba/LICENSE.txt
        mitsuba/README.md
    )

    target_include_directories(rgb2spec_opt
        PRIVATE
            ${CMAKE_CURRENT_SOURCE_DIR}/mitsuba
            ${CMAKE_CURRENT_SOURCE_DIR}/mitsuba/details
    )

    target_link_libraries(rgb2spec_opt
        PRIVATE
            Threads::Threads
    )

    target_compile_features(rgb2spec_opt PRIVATE cxx_std_17)
endif()

# ---------------------------------------------------------------------------
# Installation
# ---------------------------------------------------------------------------

# Installed CLI/Python adapters find our shared core beside the install prefix.
# External dependencies keep their normal developer-prefix linkage.
if(APPLE)
    set(FILMVIZ_INSTALL_RPATH "@loader_path/../lib")
elseif(UNIX)
    set(FILMVIZ_INSTALL_RPATH "$ORIGIN/../lib")
endif()
if(DEFINED FILMVIZ_INSTALL_RPATH)
    set_target_properties(filmviz filmviz_core filmviz_profile_inspect
        filmviz_profile_compare filmviz_benchmark PROPERTIES
        INSTALL_RPATH "${FILMVIZ_INSTALL_RPATH}")
    if(TARGET filmviz_python)
        set_target_properties(filmviz_python PROPERTIES INSTALL_RPATH "${FILMVIZ_INSTALL_RPATH}")
    endif()
endif()

install(
    TARGETS filmviz filmviz_core filmviz_profile_inspect
    RUNTIME DESTINATION bin
    LIBRARY DESTINATION lib
    ARCHIVE DESTINATION lib
)

install(
    FILES
        sources/effects/bleachbypass.h
        sources/film/compactfilmprofile.h
        sources/film/compactprofileadapter.h
        sources/film/profileinventory.h
    sources/film/runtimeprofiles.h
        sources/film/preparedprofile.h
        sources/core/filmviz.h
        sources/core/filmdata.h
        sources/film/statusadensitycoordinates.h
    sources/film/colorreversalmodel.h
    sources/film/printdensitycoordinates.h
    sources/film/filmdensitycalibration.h
        sources/core/filmdirectdata.h
        sources/effects/filmcolorresponse.h
        sources/film/filmdyemodel.h
        sources/film/filmformat.h
        sources/core/filmpipeline.h
        sources/film/filmprocessor.h
        sources/film/filmstock.h
        sources/effects/granularitymodel.h
        sources/effects/halationmodel.h
        sources/image/imageprocessor.h
        sources/color/inputtransform.h
        sources/image/lut3d.h
        sources/film/negativeprofile.h
        sources/film/printfilmprocessor.h
        sources/film/printfilmstock.h
        sources/film/printprofile.h
        sources/film/printviewer.h
        sources/color/spectralilluminant.h
        sources/color/spectralreconstructor.h
        sources/effects/spatialresponsemodel.h
        sources/film/statusmdensitometer.h
        sources/core/threading.h
    DESTINATION include/filmviz
)

if(FILMVIZ_BUILD_RGB2SPEC_OPT)
    install(
        TARGETS rgb2spec_opt
        RUNTIME DESTINATION bin
    )
endif()

if(TARGET filmviz_python)
    install(
        TARGETS filmviz_python
        LIBRARY DESTINATION python
        RUNTIME DESTINATION python
    )

    install(
        PROGRAMS python/filmviz_app.py
        DESTINATION bin
        RENAME filmviz-app
    )

    install(FILES python/filmviz_memory.py DESTINATION bin)

endif()

if(FILMVIZ_RESOURCE_DIR)
    install(
        DIRECTORY "${FILMVIZ_RESOURCE_DIR}/"
        DESTINATION bin/resources
    )
endif()

install(
    FILES
        README.md
        AGENTS.md
    DESTINATION share/filmviz
)

install(
    DIRECTORY skills/
    DESTINATION share/filmviz/skills
    FILES_MATCHING PATTERN "*.md"
)

install(PROGRAMS tools/profile_import/install_profiles.py
    DESTINATION bin RENAME filmviz-profile-install)

if(TARGET filmviz_profile_compare)
    install(TARGETS filmviz_profile_compare RUNTIME DESTINATION bin)
endif()

# IDE source browsing and target folders (no additional compilation).
filmviz_configure_ide_targets()

install(TARGETS filmviz_benchmark RUNTIME DESTINATION bin)

# Python adapter packs tables sampled by the native executable; no extra runtime library.
install(PROGRAMS tools/xmp/export_xmp.py DESTINATION bin RENAME filmviz-xmp)
install(FILES tools/xmp/filmviz_xmp.py DESTINATION bin)
