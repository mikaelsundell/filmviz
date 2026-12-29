# SPDX-License-Identifier: BSD-3-Clause
# Copyright (c) 2025 - present Mikael Sundell.

# ---------------------------------------------------------------------------
# Production OpenFX front end.
#
# The production plug-in follows the GPU API supplied by the OpenFX host.
# CPU processing remains available only to standalone validation utilities.
# ---------------------------------------------------------------------------

option(FILMVIZ_OFX_PREBAKE_CACHE
    "Pre-generate common Filmviz OFX transform caches during the build" ON)

# Keep the direct spectral algorithm in one canonical kernel. The OpenCL
# backend translates its small amount of Metal syntax at program-build time.
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
    "${CMAKE_CURRENT_SOURCE_DIR}/filmvizdirectmetalprocessor.mm")
file(READ "${CMAKE_CURRENT_SOURCE_DIR}/filmvizdirectmetalprocessor.mm"
    FILMVIZ_DIRECT_METAL_PROCESSOR_SOURCE)
string(FIND "${FILMVIZ_DIRECT_METAL_PROCESSOR_SOURCE}" "R\"METAL(" FILMVIZ_DIRECT_KERNEL_BEGIN)
string(FIND "${FILMVIZ_DIRECT_METAL_PROCESSOR_SOURCE}" ")METAL\";" FILMVIZ_DIRECT_KERNEL_END)
if(FILMVIZ_DIRECT_KERNEL_BEGIN LESS 0 OR FILMVIZ_DIRECT_KERNEL_END LESS 0)
    message(FATAL_ERROR "Could not extract the Filmviz direct GPU kernel")
endif()
math(EXPR FILMVIZ_DIRECT_KERNEL_BEGIN "${FILMVIZ_DIRECT_KERNEL_BEGIN} + 8")
math(EXPR FILMVIZ_DIRECT_KERNEL_LENGTH
    "${FILMVIZ_DIRECT_KERNEL_END} - ${FILMVIZ_DIRECT_KERNEL_BEGIN}")
string(SUBSTRING "${FILMVIZ_DIRECT_METAL_PROCESSOR_SOURCE}"
    ${FILMVIZ_DIRECT_KERNEL_BEGIN} ${FILMVIZ_DIRECT_KERNEL_LENGTH}
    FILMVIZ_DIRECT_KERNEL_SOURCE)
configure_file(
    "${CMAKE_CURRENT_SOURCE_DIR}/filmvizdirectkernelsource.h.in"
    "${CMAKE_CURRENT_BINARY_DIR}/filmvizdirectkernelsource.h"
    @ONLY)

add_library(filmviz_ofx_processing STATIC
    filmvizofxprocessor.cpp
    filmvizofxprocessor.h
    filmvizofxcache.cpp
    filmvizofxcache.h
    filmvizofxlog.cpp
    filmvizofxlog.h
)

target_include_directories(filmviz_ofx_processing
    PUBLIC
        ${CMAKE_CURRENT_SOURCE_DIR}
    PRIVATE
        ${CMAKE_SOURCE_DIR}
)

target_link_libraries(filmviz_ofx_processing
    PUBLIC
        filmviz_core
)

target_compile_features(filmviz_ofx_processing PUBLIC cxx_std_17)
set_target_properties(filmviz_ofx_processing PROPERTIES
    POSITION_INDEPENDENT_CODE ON
)

add_executable(filmviz_ofx_pregenerate
    filmviz_ofx_pregenerate.cpp
)

target_link_libraries(filmviz_ofx_pregenerate
    PRIVATE
        filmviz_ofx_processing
)

target_compile_features(filmviz_ofx_pregenerate PRIVATE cxx_std_17)

add_library(filmviz_ofx MODULE
    filmvizofx.cpp
)

if(NOT APPLE)
    target_sources(filmviz_ofx PRIVATE filmvizsavedialog.cpp filmvizopenurl.cpp)
    if(WIN32)
        target_link_libraries(filmviz_ofx PRIVATE comdlg32 shell32)
    endif()
endif()

math(EXPR FILMVIZ_OFX_VERSION_MAJOR
    "${PROJECT_VERSION_MAJOR} + 1")
math(EXPR FILMVIZ_OFX_VERSION_MINOR
    "${PROJECT_VERSION_MINOR} * 1000 + ${PROJECT_VERSION_PATCH}")
target_compile_definitions(filmviz_ofx PRIVATE
    FILMVIZ_VERSION_STRING="${PROJECT_VERSION}"
    FILMVIZ_OFX_VERSION_MAJOR=${FILMVIZ_OFX_VERSION_MAJOR}
    FILMVIZ_OFX_VERSION_MINOR=${FILMVIZ_OFX_VERSION_MINOR}
)

target_include_directories(filmviz_ofx PRIVATE
    ${CMAKE_CURRENT_BINARY_DIR}
)

if(OpenCL_FOUND)
    target_sources(filmviz_ofx PRIVATE
        filmvizdirectopenclprocessor.cpp
        filmvizdirectopenclprocessor.h
        filmvizdirectparams.h
    )
    target_link_libraries(filmviz_ofx PRIVATE OpenCL::OpenCL)
    target_compile_definitions(filmviz_ofx PRIVATE FILMVIZ_HAS_OPENCL=1)

    add_executable(filmviz_opencl_compare
        filmviz_opencl_compare.cpp
        filmvizdirectopenclprocessor.cpp
    )
    target_include_directories(filmviz_opencl_compare PRIVATE
        ${CMAKE_SOURCE_DIR}
        ${CMAKE_CURRENT_SOURCE_DIR}
        ${CMAKE_CURRENT_BINARY_DIR}
    )
    target_link_libraries(filmviz_opencl_compare PRIVATE
        filmviz_core
        filmviz_ofx_processing
        OpenCL::OpenCL
    )
else()
    target_compile_definitions(filmviz_ofx PRIVATE FILMVIZ_HAS_OPENCL=0)
endif()

if(APPLE)
    enable_language(OBJCXX)

    target_sources(filmviz_ofx
        PRIVATE
            filmvizdirectmetalprocessor.mm
            filmvizsavedialog.mm
            filmvizopenurl.mm
            filmvizdirectmetalprocessor.h
    )

    target_compile_definitions(filmviz_ofx PRIVATE FILMVIZ_HAS_METAL=1)
    target_compile_options(filmviz_ofx PRIVATE
        "$<$<COMPILE_LANGUAGE:OBJCXX>:-fobjc-arc>"
    )
    set_target_properties(filmviz_ofx PROPERTIES
        XCODE_ATTRIBUTE_CLANG_LINK_OBJC_RUNTIME "NO"
    )

    target_link_libraries(filmviz_ofx
        PRIVATE
            "-framework AppKit"
            "-framework UniformTypeIdentifiers"
            "-framework Foundation"
            "-framework Metal"
    )

    add_executable(filmviz_metal_benchmark
        filmviz_metal_benchmark.mm
        filmvizdirectmetalprocessor.mm
    )
    target_include_directories(filmviz_metal_benchmark PRIVATE
        ${CMAKE_SOURCE_DIR} ${CMAKE_CURRENT_SOURCE_DIR} ${FILMVIZ_JSON_INCLUDE_DIR})
    target_link_libraries(filmviz_metal_benchmark PRIVATE
        filmviz_core filmviz_ofx_processing "-framework Foundation" "-framework Metal")
    target_compile_options(filmviz_metal_benchmark PRIVATE
        "$<$<COMPILE_LANGUAGE:OBJCXX>:-fobjc-arc>")

    add_executable(filmviz_metal_compare
        filmviz_metal_compare.mm
        filmvizdirectmetalprocessor.mm
    )
    target_include_directories(filmviz_metal_compare PRIVATE
        ${CMAKE_SOURCE_DIR}
        ${CMAKE_CURRENT_SOURCE_DIR}
    )
    target_link_libraries(filmviz_metal_compare PRIVATE
        filmviz_core
        filmviz_ofx_processing
        "-framework Foundation"
        "-framework Metal"
    )
    target_compile_options(filmviz_metal_compare PRIVATE
        "$<$<COMPILE_LANGUAGE:OBJCXX>:-fobjc-arc>"
    )
    set_target_properties(filmviz_metal_compare PROPERTIES
        XCODE_ATTRIBUTE_CLANG_LINK_OBJC_RUNTIME "NO"
    )
else()
    target_compile_definitions(filmviz_ofx PRIVATE FILMVIZ_HAS_METAL=0)
endif()

target_include_directories(filmviz_ofx
    PRIVATE
        ${FILMVIZ_OFX_INCLUDE_DIR}
        ${CMAKE_SOURCE_DIR}
        ${CMAKE_CURRENT_SOURCE_DIR}
)

target_link_libraries(filmviz_ofx
    PRIVATE
        filmviz_ofx_processing
)

target_compile_features(filmviz_ofx PRIVATE cxx_std_17)

set_target_properties(filmviz_ofx PROPERTIES
    PREFIX ""
    OUTPUT_NAME "Filmviz"
    SUFFIX ".ofx"
    BUNDLE FALSE
)

set(FILMVIZ_OFX_BUNDLE_DIR
    "${CMAKE_BINARY_DIR}/ofx/Filmviz.ofx.bundle"
    CACHE INTERNAL "Filmviz OFX bundle directory")

set(FILMVIZ_OFX_PREBAKED_DIR
    "${CMAKE_BINARY_DIR}/ofx/prebaked")
set(FILMVIZ_OFX_PREBAKED_MANIFEST
    "${FILMVIZ_OFX_PREBAKED_DIR}/manifest.txt")
set(FILMVIZ_OFX_COPY_PREBAKED)

if(FILMVIZ_OFX_PREBAKE_CACHE AND EXISTS "${CMAKE_SOURCE_DIR}/resources")
    file(GLOB_RECURSE FILMVIZ_OFX_PREBAKE_RESOURCE_FILES CONFIGURE_DEPENDS
        "${CMAKE_SOURCE_DIR}/resources/configs/*"
        "${CMAKE_SOURCE_DIR}/resources/profiles/*"
        "${CMAKE_SOURCE_DIR}/resources/colorimetry/*"
        "${CMAKE_SOURCE_DIR}/resources/spectral/*")

    add_custom_command(
        OUTPUT "${FILMVIZ_OFX_PREBAKED_MANIFEST}"
        COMMAND ${CMAKE_COMMAND} -E remove_directory
            "${FILMVIZ_OFX_PREBAKED_DIR}"
        COMMAND ${CMAKE_COMMAND} -E make_directory
            "${FILMVIZ_OFX_PREBAKED_DIR}"
        COMMAND ${CMAKE_COMMAND} -E env
            "FILMVIZ_OFX_CACHE_DIR=${FILMVIZ_OFX_PREBAKED_DIR}"
            "FILMVIZ_OFX_LOG=0"
            $<TARGET_FILE:filmviz_ofx_pregenerate>
            --resources "${CMAKE_SOURCE_DIR}/resources"
            --output "${FILMVIZ_OFX_PREBAKED_DIR}"
            --lut-size 33
        DEPENDS
            filmviz_ofx_pregenerate
            ${FILMVIZ_OFX_PREBAKE_RESOURCE_FILES}
        COMMENT "Pre-generating common Filmviz OFX transform caches"
        VERBATIM
    )

    add_custom_target(filmviz_ofx_prebaked
        DEPENDS "${FILMVIZ_OFX_PREBAKED_MANIFEST}"
    )

    add_dependencies(filmviz_ofx filmviz_ofx_prebaked)
    set_property(TARGET filmviz_ofx APPEND PROPERTY LINK_DEPENDS
        "${FILMVIZ_OFX_PREBAKED_MANIFEST}")
    set(FILMVIZ_OFX_COPY_PREBAKED
        COMMAND ${CMAKE_COMMAND} -E copy_directory
            "${FILMVIZ_OFX_PREBAKED_DIR}"
            "${FILMVIZ_OFX_BUNDLE_DIR}/Contents/Resources/filmviz/cache/ofx")
endif()

if(APPLE)
    set(FILMVIZ_OFX_ARCH_DIRECTORY "MacOS")
elseif(WIN32)
    if(CMAKE_SYSTEM_PROCESSOR MATCHES "ARM64|arm64|aarch64")
        set(FILMVIZ_OFX_ARCH_DIRECTORY "Win-arm64ec")
    else()
        set(FILMVIZ_OFX_ARCH_DIRECTORY "Win64")
    endif()
else()
    if(CMAKE_SYSTEM_PROCESSOR MATCHES "aarch64|arm64")
        set(FILMVIZ_OFX_ARCH_DIRECTORY "Linux-aarch64")
    else()
        set(FILMVIZ_OFX_ARCH_DIRECTORY "Linux-x86-64")
    endif()
endif()


set(FILMVIZ_OFX_BINARY_DIR
    "${FILMVIZ_OFX_BUNDLE_DIR}/Contents/${FILMVIZ_OFX_ARCH_DIRECTORY}")

set(FILMVIZ_OFX_ICON
    "${CMAKE_CURRENT_SOURCE_DIR}/resources/icon.png")

set(FILMVIZ_OFX_ICON_SVG
    "${CMAKE_CURRENT_SOURCE_DIR}/resources/icon.svg")

set_property(TARGET filmviz_ofx APPEND PROPERTY
    LINK_DEPENDS "${FILMVIZ_OFX_ICON};${FILMVIZ_OFX_ICON_SVG}")

# Importing a corrected stock or changing its renderer policy must refresh the
# bundle even when no C++ source changed. Packaging is a POST_BUILD command.
file(GLOB_RECURSE FILMVIZ_OFX_PROFILE_INPUTS CONFIGURE_DEPENDS
    "${CMAKE_SOURCE_DIR}/resources/profiles/*"
    "${CMAKE_SOURCE_DIR}/resources/densitometry/*")
set_property(TARGET filmviz_ofx APPEND PROPERTY
    LINK_DEPENDS "${CMAKE_CURRENT_LIST_FILE};${FILMVIZ_OFX_PROFILE_INPUTS}")

if(APPLE)
    set(FILMVIZ_OFX_PACKAGE_COMMAND
        sh
        "${CMAKE_CURRENT_SOURCE_DIR}/scripts/package_bundle.sh"
        "${FILMVIZ_OFX_BUNDLE_DIR}"
        "Filmviz")
elseif(WIN32)
    if(CMAKE_VERSION VERSION_LESS 3.21)
        message(FATAL_ERROR "Standalone Windows OFX bundles require CMake 3.21 or newer")
    endif()
    set(FILMVIZ_OFX_PACKAGE_COMMAND
        "${CMAKE_COMMAND}"
        "-DFILMVIZ_RUNTIME_DLLS=$<JOIN:$<TARGET_RUNTIME_DLLS:filmviz_ofx>,|>"
        "-DFILMVIZ_OFX_BINARY_DIR=${FILMVIZ_OFX_BINARY_DIR}"
        -P "${CMAKE_CURRENT_SOURCE_DIR}/scripts/package_bundle_windows.cmake")
else()
    # Dependency rewriting and code signing are macOS packaging operations.
    # Other platforms retain the standard OFX bundle assembled below.
    set(FILMVIZ_OFX_PACKAGE_COMMAND
        "${CMAKE_COMMAND}" -E true)
endif()

configure_file(
    "${CMAKE_CURRENT_SOURCE_DIR}/Info.plist.in"
    "${CMAKE_CURRENT_BINARY_DIR}/Info.plist"
    @ONLY
)

add_custom_command(
    TARGET filmviz_ofx
    POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E remove_directory
        "${FILMVIZ_OFX_BUNDLE_DIR}"
    COMMAND ${CMAKE_COMMAND} -E make_directory
        "${FILMVIZ_OFX_BINARY_DIR}"
    COMMAND ${CMAKE_COMMAND} -E make_directory
        "${FILMVIZ_OFX_BUNDLE_DIR}/Contents/Resources"
    COMMAND ${CMAKE_COMMAND} -E make_directory
        "${FILMVIZ_OFX_BUNDLE_DIR}/Contents/Resources/icons"
    COMMAND ${CMAKE_COMMAND} -E make_directory
        "${FILMVIZ_OFX_BUNDLE_DIR}/Contents/Resources/filmviz"
    COMMAND ${CMAKE_COMMAND} -E make_directory
        "${FILMVIZ_OFX_BUNDLE_DIR}/Contents/Libraries"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
        "$<TARGET_FILE:filmviz_ofx>"
        "${FILMVIZ_OFX_BINARY_DIR}/Filmviz.ofx"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
        "${CMAKE_CURRENT_BINARY_DIR}/Info.plist"
        "${FILMVIZ_OFX_BUNDLE_DIR}/Contents/Info.plist"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
        "${FILMVIZ_OFX_ICON}"
        "${FILMVIZ_OFX_BUNDLE_DIR}/Contents/Resources/icons/filmviz.png"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
        "${FILMVIZ_OFX_ICON_SVG}"
        "${FILMVIZ_OFX_BUNDLE_DIR}/Contents/Resources/icons/filmviz.svg"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
        "${FILMVIZ_OFX_ICON}"
        "${FILMVIZ_OFX_BUNDLE_DIR}/Contents/Resources/com.github.mikaelsundell.filmviz.png"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
        "$<TARGET_FILE:filmviz_core>"
        "${FILMVIZ_OFX_BUNDLE_DIR}/Contents/Libraries/$<TARGET_FILE_NAME:filmviz_core>"
    COMMAND ${CMAKE_COMMAND} -E copy_directory
        "${CMAKE_SOURCE_DIR}/resources/configs"
        "${FILMVIZ_OFX_BUNDLE_DIR}/Contents/Resources/filmviz/configs"
    COMMAND ${CMAKE_COMMAND} -E copy_directory
        "${CMAKE_SOURCE_DIR}/resources/profiles"
        "${FILMVIZ_OFX_BUNDLE_DIR}/Contents/Resources/filmviz/profiles"
    COMMAND ${CMAKE_COMMAND} -E copy_directory
        "${CMAKE_SOURCE_DIR}/resources/colorimetry"
        "${FILMVIZ_OFX_BUNDLE_DIR}/Contents/Resources/filmviz/colorimetry"
    COMMAND ${CMAKE_COMMAND} -E copy_directory
        "${CMAKE_SOURCE_DIR}/resources/spectral"
        "${FILMVIZ_OFX_BUNDLE_DIR}/Contents/Resources/filmviz/spectral"
    COMMAND ${CMAKE_COMMAND} -E copy_directory
        "${CMAKE_SOURCE_DIR}/resources/densitometry"
        "${FILMVIZ_OFX_BUNDLE_DIR}/Contents/Resources/filmviz/densitometry"
    ${FILMVIZ_OFX_COPY_PREBAKED}
    COMMAND ${FILMVIZ_OFX_PACKAGE_COMMAND}
    COMMAND_EXPAND_LISTS
    VERBATIM
)

add_custom_target(filmviz_ofx_bundle
    DEPENDS filmviz_ofx
    COMMENT "Build Filmviz OFX full-processing bundle"
)

if(UNIX)
    set(FILMVIZ_OFX_INSTALL_SCRIPT
        "${CMAKE_BINARY_DIR}/ofx/install_filmviz_ofx.sh")

    file(GENERATE
        OUTPUT "${FILMVIZ_OFX_INSTALL_SCRIPT}"
        CONTENT "#!/bin/sh
set -eu

bundle=\"${FILMVIZ_OFX_BUNDLE_DIR}\"
destination=\"${FILMVIZ_OFX_INSTALL_DIR}\"
target=\"$destination/Filmviz.ofx.bundle\"

if [ ! -d \"$bundle\" ]; then
    echo \"Filmviz OFX bundle has not been built yet:\"
    echo \"  $bundle\"
    exit 1
fi

echo \"Installing Filmviz OFX plug-in\"
echo \"  from: $bundle\"
echo \"  to:   $target\"

install_bundle()
{
    mkdir -p \"$destination\"
    rm -rf \"$target\"
    cp -R \"$bundle\" \"$target\"
    chmod -R a+rX \"$target\"
}

if [ -d \"$destination\" ] && [ -w \"$destination\" ]; then
    install_bundle
elif [ ! -e \"$destination\" ] && [ -w \"$(dirname \"$destination\")\" ]; then
    install_bundle
else
    echo \"Administrator permission is required for $destination\"
    sudo mkdir -p \"$destination\"
    sudo rm -rf \"$target\"
    sudo cp -R \"$bundle\" \"$target\"
    sudo chmod -R a+rX \"$target\"
fi

if [ \"$(uname -s)\" = \"Darwin\" ]; then
    sudo xattr -dr com.apple.quarantine \"$target\" 2>/dev/null || true
    sudo codesign --force --deep --sign - --timestamp=none \"$target\"
    sudo codesign --verify --deep --strict \"$target\"

    cache=\"$HOME/Library/Application Support/Blackmagic Design/DaVinci Resolve/OFXPluginCacheV2.xml\"
    if [ -f \"$cache\" ]; then
        echo \"Removing Resolve OFX cache:\"
        echo \"  $cache\"
        rm -f \"$cache\"
    fi
fi

echo
echo \"Installed Filmviz.\"
echo \"Restart DaVinci Resolve and search OpenFX for 'Filmviz'.\"
"
        FILE_PERMISSIONS
            OWNER_READ OWNER_WRITE OWNER_EXECUTE
            GROUP_READ GROUP_EXECUTE
            WORLD_READ WORLD_EXECUTE
    )
endif()

# A signed bundle must be replaced rather than merged with a previous install;
# stale sealed resources invalidate its signature.
install(CODE
    "file(REMOVE_RECURSE \"\$ENV{DESTDIR}${FILMVIZ_OFX_INSTALL_DIR}/Filmviz.ofx.bundle\")
    if(APPLE)
        # Resolve caches failed as well as successful OFX scans. Invalidate its
        # per-user cache whenever the system bundle is replaced so a previous
        # load failure cannot hide the freshly installed plug-in.
        file(REMOVE \"\$ENV{HOME}/Library/Application Support/Blackmagic Design/DaVinci Resolve/OFXPluginCacheV2.xml\")
    endif()"
    COMPONENT ofx)

install(
    DIRECTORY "${FILMVIZ_OFX_BUNDLE_DIR}"
    DESTINATION "${FILMVIZ_OFX_INSTALL_DIR}"
    COMPONENT ofx
    USE_SOURCE_PERMISSIONS
)

# CMake installation preserves executable bits, but must not preserve private
# source-data read permissions in an administrator-owned runtime bundle.
if(UNIX)
    install(CODE "
        execute_process(COMMAND /bin/sh
            \"${CMAKE_CURRENT_SOURCE_DIR}/scripts/normalize_bundle_permissions.sh\"
            \"\$ENV{DESTDIR}${FILMVIZ_OFX_INSTALL_DIR}/Filmviz.ofx.bundle\"
            RESULT_VARIABLE permission_status)
        if(NOT permission_status EQUAL 0)
            message(FATAL_ERROR \"Failed to make the Filmviz runtime bundle readable\")
        endif()
    " COMPONENT ofx)
endif()

filmviz_configure_ide_targets()
