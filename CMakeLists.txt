cmake_minimum_required(VERSION 3.21)

project(Miliastra++ CXX)

option(MILIASTRA_BUILD_COMPILER "Build the optional C++ source-to-GIA compiler" OFF)

set_property(GLOBAL PROPERTY USE_FOLDERS ON)

function(MILIASTRA_ASSIGN_DIRECTORY_TARGETS_TO_FOLDER DIRECTORY FOLDER_NAME)
    get_property(MILIASTRA_DIRECTORY_TARGETS
        DIRECTORY "${DIRECTORY}"
        PROPERTY BUILDSYSTEM_TARGETS
    )

    foreach(MILIASTRA_TARGET IN LISTS MILIASTRA_DIRECTORY_TARGETS)
        set_property(TARGET ${MILIASTRA_TARGET} PROPERTY FOLDER "${FOLDER_NAME}")
    endforeach()

    get_property(MILIASTRA_SUBDIRECTORIES
        DIRECTORY "${DIRECTORY}"
        PROPERTY SUBDIRECTORIES
    )

    foreach(MILIASTRA_SUBDIRECTORY IN LISTS MILIASTRA_SUBDIRECTORIES)
        MILIASTRA_ASSIGN_DIRECTORY_TARGETS_TO_FOLDER(
            "${MILIASTRA_SUBDIRECTORY}"
            "${FOLDER_NAME}"
        )
    endforeach()
endfunction()

set(CMAKE_CONFIGURATION_TYPES "Debug;Release;Dist" CACHE STRING
    "Supported build configurations" FORCE
)

include(CTest)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

set(MILIASTRA_MSVC_STATIC_RUNTIME "MultiThreaded$<$<CONFIG:Debug>:Debug>")
set(CMAKE_MSVC_RUNTIME_LIBRARY "${MILIASTRA_MSVC_STATIC_RUNTIME}")

# --------------------------------------------
# Offline third-party dependencies
# --------------------------------------------

set(ABSL_ENABLE_INSTALL OFF CACHE BOOL "" FORCE)
set(ABSL_BUILD_TESTING OFF CACHE BOOL "" FORCE)
set(ABSL_BUILD_TEST_HELPERS OFF CACHE BOOL "" FORCE)
set(ABSL_USE_EXTERNAL_GOOGLETEST OFF CACHE BOOL "" FORCE)
set(ABSL_USE_GOOGLETEST_HEAD OFF CACHE BOOL "" FORCE)
set(ABSL_BUILD_MONOLITHIC_SHARED_LIBS OFF CACHE BOOL "" FORCE)
set(ABSL_MSVC_STATIC_RUNTIME ON CACHE BOOL "" FORCE)
set(ABSL_PROPAGATE_CXX_STD ON CACHE BOOL "" FORCE)

add_subdirectory(
    ${CMAKE_CURRENT_SOURCE_DIR}/Miliastra++/Vendor/abseil-cpp
    ${CMAKE_CURRENT_BINARY_DIR}/ThirdParty/abseil-cpp
    EXCLUDE_FROM_ALL
)

MILIASTRA_ASSIGN_DIRECTORY_TARGETS_TO_FOLDER(
    "${CMAKE_CURRENT_SOURCE_DIR}/Miliastra++/Vendor/abseil-cpp"
    "Dependencies/Abseil"
)

if(NOT TARGET absl::strings)
    message(FATAL_ERROR "The pinned local Abseil targets were not created")
endif()

set(protobuf_LOCAL_DEPENDENCIES_ONLY ON CACHE BOOL "" FORCE)
set(protobuf_FORCE_FETCH_DEPENDENCIES OFF CACHE BOOL "" FORCE)
set(protobuf_BUILD_TESTS OFF CACHE BOOL "" FORCE)
set(protobuf_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
set(protobuf_BUILD_CONFORMANCE OFF CACHE BOOL "" FORCE)
set(protobuf_BUILD_SHARED_LIBS OFF CACHE BOOL "" FORCE)
set(protobuf_INSTALL OFF CACHE BOOL "" FORCE)
set(protobuf_WITH_ZLIB OFF CACHE BOOL "" FORCE)
set(protobuf_BUILD_PROTOBUF_BINARIES ON CACHE BOOL "" FORCE)
set(protobuf_BUILD_PROTOC_BINARIES ON CACHE BOOL "" FORCE)
set(protobuf_BUILD_LIBPROTOC ON CACHE BOOL "" FORCE)
set(protobuf_BUILD_LIBUPB OFF CACHE BOOL "" FORCE)
set(protobuf_MSVC_STATIC_RUNTIME ON CACHE BOOL "" FORCE)

add_subdirectory(
    ${CMAKE_CURRENT_SOURCE_DIR}/Miliastra++/Vendor/protobuf
    ${CMAKE_CURRENT_BINARY_DIR}/ThirdParty/protobuf
    EXCLUDE_FROM_ALL
)

MILIASTRA_ASSIGN_DIRECTORY_TARGETS_TO_FOLDER(
    "${CMAKE_CURRENT_SOURCE_DIR}/Miliastra++/Vendor/protobuf"
    "Dependencies/Protobuf"
)

if(NOT TARGET protobuf::libprotobuf OR NOT TARGET protobuf::libprotoc OR NOT TARGET protobuf::protoc)
    message(FATAL_ERROR "The pinned local Protobuf targets were not created")
endif()

set(MILIASTRA_THIRD_PARTY_RUNTIME_TARGETS
    libprotobuf
    libprotoc
    protoc
    utf8_validity
)

foreach(MILIASTRA_TARGET ${MILIASTRA_THIRD_PARTY_RUNTIME_TARGETS})
    if(TARGET ${MILIASTRA_TARGET})
        set_property(
            TARGET ${MILIASTRA_TARGET}
            PROPERTY MSVC_RUNTIME_LIBRARY "${MILIASTRA_MSVC_STATIC_RUNTIME}"
        )
    endif()
endforeach()

set(MILIASTRA_GIA_PROTO_DIR
    ${CMAKE_CURRENT_BINARY_DIR}/Generated/GiaProto
)
set(MILIASTRA_GIA_PROTO
    ${CMAKE_CURRENT_SOURCE_DIR}/Miliastra++/Vendor/genshin-ts/gia.proto
)
set(MILIASTRA_GIA_PROTO_HEADER
    ${MILIASTRA_GIA_PROTO_DIR}/gia.pb.h
)
set(MILIASTRA_GIA_PROTO_SOURCE
    ${MILIASTRA_GIA_PROTO_DIR}/gia.pb.cc
)

add_custom_command(
    OUTPUT
        ${MILIASTRA_GIA_PROTO_HEADER}
        ${MILIASTRA_GIA_PROTO_SOURCE}
    COMMAND ${CMAKE_COMMAND} -E make_directory ${MILIASTRA_GIA_PROTO_DIR}
    COMMAND $<TARGET_FILE:protobuf::protoc>
        --proto_path=${CMAKE_CURRENT_SOURCE_DIR}/Miliastra++/Vendor/genshin-ts
        --cpp_out=${MILIASTRA_GIA_PROTO_DIR}
        gia.proto
    DEPENDS
        protobuf::protoc
        ${MILIASTRA_GIA_PROTO}
    WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}/Miliastra++/Vendor/genshin-ts
    VERBATIM
)

add_custom_target(MiliastraGiaProtoGeneration
    DEPENDS
        ${MILIASTRA_GIA_PROTO_HEADER}
        ${MILIASTRA_GIA_PROTO_SOURCE}
)

set_property(
    TARGET MiliastraGiaProtoGeneration
    PROPERTY FOLDER "Dependencies/Protobuf"
)

# Output directories
set(MILIASTRA_OUTPUT_ROOT "${CMAKE_CURRENT_SOURCE_DIR}" CACHE PATH
    "Root for first-party build outputs; defaults to the repository root")

set(CMAKE_RUNTIME_OUTPUT_DIRECTORY
    ${MILIASTRA_OUTPUT_ROOT}/Bin/$<CONFIG>-windows-x86_64/${PROJECT_NAME}
)

set(CMAKE_LIBRARY_OUTPUT_DIRECTORY
    ${MILIASTRA_OUTPUT_ROOT}/Bin/$<CONFIG>-windows-x86_64/${PROJECT_NAME}
)

set(CMAKE_ARCHIVE_OUTPUT_DIRECTORY
    ${MILIASTRA_OUTPUT_ROOT}/Int/$<CONFIG>-windows-x86_64/${PROJECT_NAME}
)

# --------------------------------------------
# Gather source files
# --------------------------------------------

set(MILIASTRA_SOURCES
    ${CMAKE_CURRENT_SOURCE_DIR}/Miliastra++/Source/mpppch.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/Miliastra++/Source/mpppch.h
    ${CMAKE_CURRENT_SOURCE_DIR}/Miliastra++/Source/Private/MiliastraPlusPlusGiaClientBooleanFilterBeyondPackage.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/Miliastra++/Source/Private/MiliastraPlusPlusGiaExporter.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/Miliastra++/Source/Private/MiliastraPlusPlusGiaProtobufEncoder.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/Miliastra++/Source/Private/MiliastraPlusPlusGiaServerEntityBeyondPackage.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/Miliastra++/Source/Public/MiliastraPlusPlusCompiler.h
    ${CMAKE_CURRENT_SOURCE_DIR}/Miliastra++/Source/Public/MiliastraPlusPlusDescriptorCatalogue.h
    ${CMAKE_CURRENT_SOURCE_DIR}/Miliastra++/Source/Public/MiliastraPlusPlusDescriptorCatalogueSnapshot.h
    ${CMAKE_CURRENT_SOURCE_DIR}/Miliastra++/Source/Public/MiliastraPlusPlusDescriptors.h
    ${CMAKE_CURRENT_SOURCE_DIR}/Miliastra++/Source/Public/MiliastraPlusPlusDescriptorSpecialization.h
    ${CMAKE_CURRENT_SOURCE_DIR}/Miliastra++/Source/Public/MiliastraPlusPlusDiagnostics.h
    ${CMAKE_CURRENT_SOURCE_DIR}/Miliastra++/Source/Public/MiliastraPlusPlusEnumTypes.h
    ${CMAKE_CURRENT_SOURCE_DIR}/Miliastra++/Source/Public/MiliastraPlusPlusGenshinClientBooleanFilterDescriptorSourceAdapter.h
    ${CMAKE_CURRENT_SOURCE_DIR}/Miliastra++/Source/Public/MiliastraPlusPlusGenshinClientBooleanFilterReflectedDescriptorFamilySourceAdapter.h
    ${CMAKE_CURRENT_SOURCE_DIR}/Miliastra++/Source/Public/MiliastraPlusPlusGenshinClientBooleanFilterResultNodeSourceAdapter.h
    ${CMAKE_CURRENT_SOURCE_DIR}/Miliastra++/Source/Public/MiliastraPlusPlusGiaBackendGraph.h
    ${CMAKE_CURRENT_SOURCE_DIR}/Miliastra++/Source/Public/MiliastraPlusPlusGiaBackendMapping.h
    ${CMAKE_CURRENT_SOURCE_DIR}/Miliastra++/Source/Public/MiliastraPlusPlusGiaClientBooleanFilterBeyondPackage.h
    ${CMAKE_CURRENT_SOURCE_DIR}/Miliastra++/Source/Public/MiliastraPlusPlusGiaExportConfiguration.h
    ${CMAKE_CURRENT_SOURCE_DIR}/Miliastra++/Source/Public/MiliastraPlusPlusGiaExportContext.h
    ${CMAKE_CURRENT_SOURCE_DIR}/Miliastra++/Source/Public/MiliastraPlusPlusGiaExporter.h
    ${CMAKE_CURRENT_SOURCE_DIR}/Miliastra++/Source/Public/MiliastraPlusPlusGiaGraphLowerer.h
    ${CMAKE_CURRENT_SOURCE_DIR}/Miliastra++/Source/Public/MiliastraPlusPlusGiaGraphResolver.h
    ${CMAKE_CURRENT_SOURCE_DIR}/Miliastra++/Source/Public/MiliastraPlusPlusGiaProtobufEncoder.h
    ${CMAKE_CURRENT_SOURCE_DIR}/Miliastra++/Source/Public/MiliastraPlusPlusGiaResolvedBackendGraph.h
    ${CMAKE_CURRENT_SOURCE_DIR}/Miliastra++/Source/Public/MiliastraPlusPlusGiaServerEntityBeyondPackage.h
    ${CMAKE_CURRENT_SOURCE_DIR}/Miliastra++/Source/Public/MiliastraPlusPlusGraph.h
    ${CMAKE_CURRENT_SOURCE_DIR}/Miliastra++/Source/Public/MiliastraPlusPlusGraphBuilder.h
    ${CMAKE_CURRENT_SOURCE_DIR}/Miliastra++/Source/Public/MiliastraPlusPlusGraphIR.h
    ${CMAKE_CURRENT_SOURCE_DIR}/Miliastra++/Source/Public/MiliastraPlusPlusGraphIRAdapter.h
    ${CMAKE_CURRENT_SOURCE_DIR}/Miliastra++/Source/Public/MiliastraPlusPlusGraphIRGenericValidation.h
    ${CMAKE_CURRENT_SOURCE_DIR}/Miliastra++/Source/Public/MiliastraPlusPlusGraphIRJson.h
    ${CMAKE_CURRENT_SOURCE_DIR}/Miliastra++/Source/Public/MiliastraPlusPlusGraphIRValidation.h
    ${CMAKE_CURRENT_SOURCE_DIR}/Miliastra++/Source/Public/MiliastraPlusPlusIdentifiers.h
    ${CMAKE_CURRENT_SOURCE_DIR}/Miliastra++/Source/Public/MiliastraPlusPlusLink.h
    ${CMAKE_CURRENT_SOURCE_DIR}/Miliastra++/Source/Public/MiliastraPlusPlusNode.h
    ${CMAKE_CURRENT_SOURCE_DIR}/Miliastra++/Source/Public/MiliastraPlusPlusPin.h
    ${CMAKE_CURRENT_SOURCE_DIR}/Miliastra++/Source/Public/MiliastraPlusPlusRegistry.h
    ${CMAKE_CURRENT_SOURCE_DIR}/Miliastra++/Source/Public/MiliastraPlusPlusTypeDesc.h
    ${CMAKE_CURRENT_SOURCE_DIR}/Miliastra++/Source/Public/MiliastraPlusPlusValueTypes.h
)

set(MILIASTRA_VENDOR_HEADERS
    ${CMAKE_CURRENT_SOURCE_DIR}/Miliastra++/Vendor/nlohmann/json.hpp
)

set(MILIASTRA_PROJECT_FILES
    ${MILIASTRA_SOURCES}
    ${MILIASTRA_VENDOR_HEADERS}
    ${MILIASTRA_GIA_PROTO_SOURCE}
)

# --------------------------------------------
# Core Static Library
# --------------------------------------------

add_library(${PROJECT_NAME} STATIC
    ${MILIASTRA_PROJECT_FILES}
)

add_dependencies(${PROJECT_NAME} MiliastraGiaProtoGeneration)

target_link_libraries(${PROJECT_NAME} PRIVATE
    protobuf::libprotobuf
)

# --------------------------------------------
# Test Executables
# --------------------------------------------

if(BUILD_TESTING)
set(TEST_TARGETS
    Phase1Tests
    Phase2Milestone1Tests
    Phase2Milestone2Tests
    Phase2Milestone3Tests
    Phase2Milestone4Tests
    Phase2Milestone5Tests
    Phase2Milestone6Tests
    Phase2Milestone7Tests
    Phase2Milestone8Tests
    Phase3Milestone1Tests
    Phase3Milestone2Tests
    Phase3Milestone3Tests
    Phase4Milestone1Tests
    Phase4Milestone2Tests
    Phase4Milestone3Tests
    Phase4Milestone4Tests
    Phase5Milestone1Tests
    Phase5Milestone2Tests
    Phase5Milestone3Tests
    Phase5Milestone4Tests
    Phase5Milestone5Tests
    Phase6Milestone1Tests
    Phase6FirstFixtureCoverageTests
    Phase6Milestone2Tests
    Phase6Milestone3Tests
    Phase6Milestone4Tests
    Phase6Milestone5Tests
    Phase8Milestone2Tests
    Phase10ServerEntityGraphTests
)

foreach(TEST_NAME ${TEST_TARGETS})
    add_executable(${TEST_NAME}
        ${CMAKE_CURRENT_SOURCE_DIR}/Tests/${TEST_NAME}.cpp
    )

    set_property(TARGET ${TEST_NAME} PROPERTY FOLDER "Tests")

    target_link_libraries(${TEST_NAME} PRIVATE
        ${PROJECT_NAME}
    )

    add_test(NAME ${TEST_NAME} COMMAND ${TEST_NAME})
endforeach()
endif()

if(WIN32)
    add_library(MiliastraPlusPlusOutput STATIC
        ${CMAKE_CURRENT_SOURCE_DIR}/Miliastra++/Source/Private/MiliastraPlusPlusGiaArtifactWriter.cpp
        ${CMAKE_CURRENT_SOURCE_DIR}/Miliastra++/Source/Public/MiliastraPlusPlusGiaArtifactWriter.h
    )

    set_property(TARGET MiliastraPlusPlusOutput PROPERTY FOLDER "Output")

    target_link_libraries(MiliastraPlusPlusOutput PUBLIC
        ${PROJECT_NAME}
    )

    target_include_directories(MiliastraPlusPlusOutput PUBLIC
        ${CMAKE_CURRENT_SOURCE_DIR}/Miliastra++/Source/Public
    )

    target_compile_definitions(MiliastraPlusPlusOutput PRIVATE
        _CRT_SECURE_NO_WARNINGS
        MW_PLATFORM_WINDOWS
        $<$<CONFIG:Debug>:MW_DEBUG>
        $<$<CONFIG:Release>:MW_RELEASE>
        $<$<CONFIG:Dist>:MW_DIST>
    )

    if(MSVC)
        target_compile_options(MiliastraPlusPlusOutput PRIVATE
            /utf-8
            $<$<CONFIG:Release>:/O2>
            $<$<CONFIG:Dist>:/O2>
        )
    endif()

    if(BUILD_TESTING)
    add_executable(Phase7Milestone2Tests
        ${CMAKE_CURRENT_SOURCE_DIR}/Tests/Phase7Milestone2Tests.cpp
    )

    set_property(TARGET Phase7Milestone2Tests PROPERTY FOLDER "Tests")

    target_link_libraries(Phase7Milestone2Tests PRIVATE
        ${PROJECT_NAME}
        protobuf::libprotobuf
    )
    add_dependencies(Phase7Milestone2Tests MiliastraGiaProtoGeneration)

    target_include_directories(Phase7Milestone2Tests PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}/Miliastra++/Source/Public
        ${CMAKE_CURRENT_SOURCE_DIR}/Miliastra++/Vendor
        ${MILIASTRA_GIA_PROTO_DIR}
    )

    target_compile_definitions(Phase7Milestone2Tests PRIVATE
        MILIASTRA_PHASE7_TEST_ACCESS
        _CRT_SECURE_NO_WARNINGS
        MW_PLATFORM_WINDOWS
        $<$<CONFIG:Debug>:MW_DEBUG>
        $<$<CONFIG:Release>:MW_RELEASE>
        $<$<CONFIG:Dist>:MW_DIST>
    )

    add_library(Phase7Milestone2WriterTestAccess OBJECT
        ${CMAKE_CURRENT_SOURCE_DIR}/Miliastra++/Source/Private/MiliastraPlusPlusGiaArtifactWriter.cpp
    )

    set_property(TARGET Phase7Milestone2WriterTestAccess PROPERTY FOLDER "Tests")

    target_include_directories(Phase7Milestone2WriterTestAccess PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}/Miliastra++/Source/Public
        ${CMAKE_CURRENT_SOURCE_DIR}/Miliastra++/Vendor
    )

    target_compile_definitions(Phase7Milestone2WriterTestAccess PRIVATE
        MILIASTRA_PHASE7_TEST_ACCESS
        _CRT_SECURE_NO_WARNINGS
        MW_PLATFORM_WINDOWS
        $<$<CONFIG:Debug>:MW_DEBUG>
        $<$<CONFIG:Release>:MW_RELEASE>
        $<$<CONFIG:Dist>:MW_DIST>
    )

    if(MSVC)
        target_compile_options(Phase7Milestone2Tests PRIVATE
            /utf-8
            $<$<CONFIG:Release>:/O2>
            $<$<CONFIG:Dist>:/O2>
        )
        target_compile_options(Phase7Milestone2WriterTestAccess PRIVATE
            /utf-8
            $<$<CONFIG:Release>:/O2>
            $<$<CONFIG:Dist>:/O2>
        )
    endif()

    target_sources(Phase7Milestone2Tests PRIVATE
        $<TARGET_OBJECTS:Phase7Milestone2WriterTestAccess>
    )

    add_test(NAME Phase7Milestone2Tests COMMAND Phase7Milestone2Tests)
    endif()
endif()

if(BUILD_TESTING)
target_link_libraries(Phase6Milestone4Tests PRIVATE
    protobuf::libprotobuf
)

target_link_libraries(Phase6Milestone5Tests PRIVATE
    protobuf::libprotobuf
)

target_link_libraries(Phase8Milestone2Tests PRIVATE
    protobuf::libprotobuf
)

target_link_libraries(Phase10ServerEntityGraphTests PRIVATE
    protobuf::libprotobuf
)

target_include_directories(Phase6Milestone5Tests PRIVATE
    ${MILIASTRA_GIA_PROTO_DIR}
)

target_include_directories(Phase8Milestone2Tests PRIVATE
    ${MILIASTRA_GIA_PROTO_DIR}
)

target_include_directories(Phase10ServerEntityGraphTests PRIVATE
    ${MILIASTRA_GIA_PROTO_DIR}
)

add_dependencies(
    Phase6Milestone5Tests
    MiliastraGiaProtoGeneration
)

add_dependencies(
    Phase8Milestone2Tests
    MiliastraGiaProtoGeneration
)

add_dependencies(
    Phase10ServerEntityGraphTests
    MiliastraGiaProtoGeneration
)
set_tests_properties(Phase10ServerEntityGraphTests PROPERTIES TIMEOUT 30)

target_compile_definitions(Phase6Milestone4Tests PRIVATE
    MILIASTRA_PHASE6_TEST_ACCESS
)

target_compile_definitions(Phase4Milestone2Tests PRIVATE
    MILIASTRA_PHASE4_TEST_ACCESS
)

target_compile_definitions(Phase4Milestone3Tests PRIVATE
    MILIASTRA_PHASE4_TEST_ACCESS
)

target_compile_definitions(Phase4Milestone4Tests PRIVATE
    MILIASTRA_PHASE4_TEST_ACCESS
)
endif()

# --------------------------------------------
# Include Directories
# --------------------------------------------

target_include_directories(${PROJECT_NAME}
    PUBLIC
        ${CMAKE_CURRENT_SOURCE_DIR}/Miliastra++/Source/Public
        ${CMAKE_CURRENT_SOURCE_DIR}/Miliastra++/Vendor
    PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}/Miliastra++/Source
        ${CMAKE_CURRENT_SOURCE_DIR}/Miliastra++/Source/Private
        ${MILIASTRA_GIA_PROTO_DIR}
)

# --------------------------------------------
# Compile Definitions
# --------------------------------------------

target_compile_definitions(${PROJECT_NAME} PRIVATE
    _CRT_SECURE_NO_WARNINGS

    $<$<PLATFORM_ID:Windows>:MW_PLATFORM_WINDOWS>

    $<$<CONFIG:Debug>:MW_DEBUG>
    $<$<CONFIG:Release>:MW_RELEASE>
    $<$<CONFIG:Dist>:MW_DIST>
)

# --------------------------------------------
# MSVC Options
# --------------------------------------------

if(MSVC)
    target_compile_options(${PROJECT_NAME} PRIVATE
        /utf-8

        $<$<CONFIG:Release>:/O2>
        $<$<CONFIG:Dist>:/O2>
    )
    set_property(
        TARGET ${PROJECT_NAME}
        PROPERTY VS_USE_MSVCCLMP true
    )
endif()

# --------------------------------------------
# Precompiled Header
# --------------------------------------------

target_precompile_headers(${PROJECT_NAME} PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/Miliastra++/Source/mpppch.h
)

# The P6.4 failure-injection and protobuf-inspection seam is compiled only into
# the dedicated test executable. The production archive keeps the same encoder
# source without test-only definitions or symbols.
if(BUILD_TESTING)
add_library(Phase6Milestone4EncoderTestAccess OBJECT
    ${CMAKE_CURRENT_SOURCE_DIR}/Miliastra++/Source/Private/MiliastraPlusPlusGiaProtobufEncoder.cpp
)

set_property(
    TARGET Phase6Milestone4EncoderTestAccess
    PROPERTY FOLDER "Tests"
)

target_include_directories(Phase6Milestone4EncoderTestAccess PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/Miliastra++/Source/Public
    ${CMAKE_CURRENT_SOURCE_DIR}/Miliastra++/Vendor
    ${CMAKE_CURRENT_SOURCE_DIR}/Miliastra++/Source
    ${CMAKE_CURRENT_SOURCE_DIR}/Miliastra++/Source/Private
    ${MILIASTRA_GIA_PROTO_DIR}
)

target_link_libraries(Phase6Milestone4EncoderTestAccess PRIVATE
    protobuf::libprotobuf
)

target_compile_definitions(Phase6Milestone4EncoderTestAccess PRIVATE
    MILIASTRA_PHASE6_TEST_ACCESS
    _CRT_SECURE_NO_WARNINGS

    $<$<PLATFORM_ID:Windows>:MW_PLATFORM_WINDOWS>

    $<$<CONFIG:Debug>:MW_DEBUG>
    $<$<CONFIG:Release>:MW_RELEASE>
    $<$<CONFIG:Dist>:MW_DIST>
)

if(MSVC)
    target_compile_options(Phase6Milestone4EncoderTestAccess PRIVATE
        /utf-8

        $<$<CONFIG:Release>:/O2>
        $<$<CONFIG:Dist>:/O2>
    )
    set_property(
        TARGET Phase6Milestone4EncoderTestAccess
        PROPERTY VS_USE_MSVCCLMP true
    )
endif()

target_precompile_headers(Phase6Milestone4EncoderTestAccess PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/Miliastra++/Source/mpppch.h
)

target_sources(Phase6Milestone4Tests PRIVATE
    $<TARGET_OBJECTS:Phase6Milestone4EncoderTestAccess>
)
endif()

if(MILIASTRA_BUILD_COMPILER)
    if(NOT WIN32 OR NOT MSVC)
        message(FATAL_ERROR "The optional compiler frontend currently requires the Windows MSVC toolchain.")
    endif()

    if(NOT CMAKE_SIZEOF_VOID_P EQUAL 8)
        message(FATAL_ERROR "The optional compiler frontend requires an x64 build.")
    endif()

    # The official LLVM package exports Release libraries only. The frontend DLL
    # uses /MT and iterator level 0 in every configuration, matching those libraries.
    # The CLI and engine remain on the repository's existing /MTd Debug and /MT
    # Release/Dist runtimes; only the versioned C ABI crosses the module boundary.
    set(CMAKE_MAP_IMPORTED_CONFIG_DEBUG Release)
    set(CMAKE_MAP_IMPORTED_CONFIG_DIST Release)
    set(CMAKE_FIND_PACKAGE_PREFER_CONFIG ON)

    find_package(ZLIB 1.4 EXACT CONFIG REQUIRED COMPONENTS static)
    if(TARGET ZLIB::ZLIBSTATIC AND NOT TARGET ZLIB::ZLIB)
        add_library(ZLIB::ZLIB ALIAS ZLIB::ZLIBSTATIC)
    endif()
    if(NOT TARGET ZLIB::ZLIB)
        message(FATAL_ERROR "The optional compiler requires a static ZLIB::ZLIB target.")
    endif()

    find_package(zstd 1.6.0 EXACT CONFIG REQUIRED)
    find_package(LLVM 23.1.7 EXACT CONFIG REQUIRED)
    find_package(Clang 23.1.7 EXACT CONFIG REQUIRED)

    # LLVM's static export references this optional target for PDB-writing
    # support. The source frontend does not use that subsystem.
    if(NOT TARGET DIASDK::Diaguids)
        add_library(DIASDK::Diaguids INTERFACE IMPORTED GLOBAL)
    endif()

    string(REGEX MATCH "^[0-9]+" MILIASTRA_CLANG_RESOURCE_MAJOR "${LLVM_PACKAGE_VERSION}")
    set(MILIASTRA_CLANG_RESOURCE_DIR
        "${LLVM_INSTALL_PREFIX}/lib/clang/${MILIASTRA_CLANG_RESOURCE_MAJOR}/include"
    )
    if(NOT EXISTS "${MILIASTRA_CLANG_RESOURCE_DIR}/stddef.h")
        message(FATAL_ERROR
            "The Clang SDK resource headers were not found at ${MILIASTRA_CLANG_RESOURCE_DIR}.")
    endif()

    if(NOT TARGET clangTooling)
        message(FATAL_ERROR "The selected Clang SDK does not export the clangTooling target.")
    endif()

    add_library(MiliastraPlusPlusCompilerPipeline STATIC
        ${CMAKE_CURRENT_SOURCE_DIR}/Tools/Compiler/Source/Private/MiliastraPlusPlusCompilerService.cpp
        ${CMAKE_CURRENT_SOURCE_DIR}/Tools/Compiler/Source/Public/MiliastraPlusPlusCompilerService.h
    )
    set_property(TARGET MiliastraPlusPlusCompilerPipeline PROPERTY FOLDER "Tools/Compiler")
    set_property(TARGET MiliastraPlusPlusCompilerPipeline PROPERTY MSVC_RUNTIME_LIBRARY "${MILIASTRA_MSVC_STATIC_RUNTIME}")
    target_include_directories(MiliastraPlusPlusCompilerPipeline PUBLIC
        ${CMAKE_CURRENT_SOURCE_DIR}/Tools/Compiler/Source/Public
    )
    target_link_libraries(MiliastraPlusPlusCompilerPipeline PUBLIC
        MiliastraPlusPlusOutput
    )
    target_compile_options(MiliastraPlusPlusCompilerPipeline PRIVATE
        /utf-8
        $<$<CONFIG:Release>:/O2>
        $<$<CONFIG:Dist>:/O2>
    )

    add_library(MiliastraPlusPlusCompilerFrontend SHARED
        ${CMAKE_CURRENT_SOURCE_DIR}/Tools/Compiler/Source/Private/MiliastraPlusPlusCompilerFrontend.cpp
        ${CMAKE_CURRENT_SOURCE_DIR}/Tools/Compiler/Source/Public/MiliastraPlusPlusCompilerFrontend.h
    )

    set_property(TARGET MiliastraPlusPlusCompilerFrontend PROPERTY FOLDER "Tools/Compiler")
    set_property(TARGET MiliastraPlusPlusCompilerFrontend PROPERTY OUTPUT_NAME "MiliastraCompilerFrontend")
    set_property(TARGET MiliastraPlusPlusCompilerFrontend PROPERTY MSVC_RUNTIME_LIBRARY "MultiThreaded")

    target_include_directories(MiliastraPlusPlusCompilerFrontend
        PUBLIC
            ${CMAKE_CURRENT_SOURCE_DIR}/Tools/Compiler/Source/Public
    )
    target_include_directories(MiliastraPlusPlusCompilerFrontend SYSTEM PRIVATE
        ${LLVM_INCLUDE_DIRS}
    )
    target_compile_definitions(MiliastraPlusPlusCompilerFrontend PRIVATE
        MILIASTRA_COMPILER_FRONTEND_EXPORTS
        MILIASTRA_CLANG_RESOURCE_MAJOR=${MILIASTRA_CLANG_RESOURCE_MAJOR}
        _ITERATOR_DEBUG_LEVEL=0
        WIN32_LEAN_AND_MEAN
        NOMINMAX
    )
    target_compile_options(MiliastraPlusPlusCompilerFrontend PRIVATE
        /utf-8
        /GR-
        /EHsc
        /bigobj
        $<$<CONFIG:Release>:/O2>
        $<$<CONFIG:Dist>:/O2>
    )
    target_link_libraries(MiliastraPlusPlusCompilerFrontend PRIVATE
        clangTooling
    )

    add_custom_target(MiliastraPlusPlusCompilerResources
        COMMAND ${CMAKE_COMMAND}
            -DSOURCE_RESOURCE_DIR=${MILIASTRA_CLANG_RESOURCE_DIR}
            -DSTAGE_ROOT=$<TARGET_FILE_DIR:MiliastraPlusPlusCompilerFrontend>
            -DRESOURCE_MAJOR=${MILIASTRA_CLANG_RESOURCE_MAJOR}
            -DAUTHORING_HEADER=${CMAKE_CURRENT_SOURCE_DIR}/Tools/Compiler/Source/Public/MiliastraPlusPlusAuthoring.h
            -P ${CMAKE_CURRENT_SOURCE_DIR}/Tools/Compiler/CMake/StageCompilerResources.cmake
        DEPENDS
            MiliastraPlusPlusCompilerFrontend
            ${CMAKE_CURRENT_SOURCE_DIR}/Tools/Compiler/Source/Public/MiliastraPlusPlusAuthoring.h
            ${CMAKE_CURRENT_SOURCE_DIR}/Tools/Compiler/CMake/StageCompilerResources.cmake
        VERBATIM
    )

    add_executable(MiliastraPlusPlusCompiler
        ${CMAKE_CURRENT_SOURCE_DIR}/Tools/Compiler/Source/Private/MiliastraPlusPlusCompiler.cpp
    )

    set_property(TARGET MiliastraPlusPlusCompiler PROPERTY FOLDER "Tools/Compiler")
    set_property(TARGET MiliastraPlusPlusCompiler PROPERTY OUTPUT_NAME "mppc")
    set_property(TARGET MiliastraPlusPlusCompiler PROPERTY MSVC_RUNTIME_LIBRARY "${MILIASTRA_MSVC_STATIC_RUNTIME}")

    target_include_directories(MiliastraPlusPlusCompiler PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}/Tools/Compiler/Source/Public
    )
    target_link_libraries(MiliastraPlusPlusCompiler PRIVATE
        MiliastraPlusPlusCompilerPipeline
        MiliastraPlusPlusCompilerFrontend
    )
    add_dependencies(MiliastraPlusPlusCompiler MiliastraPlusPlusCompilerResources)
    target_compile_options(MiliastraPlusPlusCompiler PRIVATE
        /utf-8
    )

    if(BUILD_TESTING)
    add_executable(Phase9Milestone2Tests
        ${CMAKE_CURRENT_SOURCE_DIR}/Tests/Phase9Milestone2Tests.cpp
    )

    set_property(TARGET Phase9Milestone2Tests PROPERTY FOLDER "Tests")
    set_property(TARGET Phase9Milestone2Tests PROPERTY MSVC_RUNTIME_LIBRARY "${MILIASTRA_MSVC_STATIC_RUNTIME}")
    target_include_directories(Phase9Milestone2Tests PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}/Tools/Compiler/Source/Public
        ${CMAKE_CURRENT_SOURCE_DIR}/Miliastra++/Source/Public
        ${CMAKE_CURRENT_SOURCE_DIR}/Miliastra++/Vendor
        ${MILIASTRA_GIA_PROTO_DIR}
    )
    target_link_libraries(Phase9Milestone2Tests PRIVATE
        MiliastraPlusPlusCompilerPipeline
        MiliastraPlusPlusOutput
        MiliastraPlusPlusCompilerFrontend
        protobuf::libprotobuf
    )
    target_compile_options(Phase9Milestone2Tests PRIVATE
        /utf-8
    )
    add_dependencies(Phase9Milestone2Tests MiliastraGiaProtoGeneration)
    add_dependencies(Phase9Milestone2Tests MiliastraPlusPlusCompiler)
    add_test(NAME Phase9Milestone2Tests
        COMMAND Phase9Milestone2Tests
            $<TARGET_FILE:MiliastraPlusPlusCompiler>
            ${CMAKE_CURRENT_SOURCE_DIR}/Samples/Client/KeepEntity.cpp
            ${CMAKE_CURRENT_SOURCE_DIR}/Samples/Client/CursorActiveFilter.cpp
            ${CMAKE_CURRENT_SOURCE_DIR}/Samples/Server/EntityCreated.cpp
            ${CMAKE_CURRENT_SOURCE_DIR}/Samples/Server/PersistentCounterBranch.cpp
            ${CMAKE_CURRENT_SOURCE_DIR}/Samples/Server/CountedLoop.cpp
            ${CMAKE_CURRENT_SOURCE_DIR}/Samples/Server/SignalReceiver.cpp
            ${CMAKE_CURRENT_SOURCE_DIR}/Samples/Server/RepeatingTimer.cpp
            ${CMAKE_CURRENT_SOURCE_DIR}/Samples/Server/ProjectChaosWave.cpp
    )
    set_tests_properties(Phase9Milestone2Tests PROPERTIES TIMEOUT 180)

    add_library(Phase9PublicHeaderCompatibility OBJECT
        ${CMAKE_CURRENT_SOURCE_DIR}/Tests/Phase9PublicHeaderCompatibilityServiceFirst.cpp
        ${CMAKE_CURRENT_SOURCE_DIR}/Tests/Phase9PublicHeaderCompatibilityLegacyFirst.cpp
    )
    set_property(TARGET Phase9PublicHeaderCompatibility PROPERTY FOLDER "Tests")
    set_property(TARGET Phase9PublicHeaderCompatibility PROPERTY MSVC_RUNTIME_LIBRARY "${MILIASTRA_MSVC_STATIC_RUNTIME}")
    target_include_directories(Phase9PublicHeaderCompatibility PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}/Tools/Compiler/Source/Public
        ${CMAKE_CURRENT_SOURCE_DIR}/Miliastra++/Source/Public
        ${CMAKE_CURRENT_SOURCE_DIR}/Miliastra++/Vendor
    )
    target_compile_options(Phase9PublicHeaderCompatibility PRIVATE
        /utf-8
    )
    endif()
endif()
