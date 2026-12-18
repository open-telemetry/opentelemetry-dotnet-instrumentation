# Copyright The OpenTelemetry Authors
# SPDX-License-Identifier: Apache-2.0

cmake_minimum_required (VERSION 3.13..3.20)
cmake_policy(SET CMP0015 NEW)

# ******************************************************
# Environment detection
# ******************************************************

# Detect target operating system early enough to select compilers before project().
if (CMAKE_SYSTEM_NAME MATCHES "Linux" OR (NOT CMAKE_SYSTEM_NAME AND CMAKE_HOST_SYSTEM_NAME MATCHES "Linux"))
    SET(ISLINUX true)
elseif (CMAKE_SYSTEM_NAME MATCHES "Windows" OR (NOT CMAKE_SYSTEM_NAME AND CMAKE_HOST_SYSTEM_NAME MATCHES "Windows"))
    SET(ISWINDOWS true)
elseif (CMAKE_SYSTEM_NAME MATCHES "Darwin" OR (NOT CMAKE_SYSTEM_NAME AND CMAKE_HOST_SYSTEM_NAME MATCHES "Darwin"))
    SET(ISMACOS true)
endif()

# Select Linux compilers before project() so compiler feature checks use the same compiler as the build.
if (ISLINUX)
    find_program(FOUND_CLANG clang)
    if(NOT FOUND_CLANG)
        message(FATAL_ERROR "CLANG is required to build the project")
    endif()

    find_program(FOUND_CLANGPP clang++)
    if(NOT FOUND_CLANGPP)
        message(FATAL_ERROR "CLANG++ is required to build the project")
    endif()

    SET (CMAKE_C_COMPILER   ${FOUND_CLANG})
    SET (CMAKE_CXX_COMPILER ${FOUND_CLANGPP})
endif()

# ******************************************************
# Project definition
# ******************************************************

project("OpenTelemetry.AutoInstrumentation.Native" VERSION ${OTEL_AUTO_VERSION})

# ******************************************************
# Environment report
# ******************************************************

# Report operating system
if (ISWINDOWS)
    message(FATAL_ERROR "Windows builds are not supported using CMAKE. Please use Visual Studio")
elseif (ISLINUX)
    message(STATUS "Preparing Linux build")
elseif (ISMACOS)
    message(STATUS "Preparing macOS build")
endif()

# Detect bitness of the build
if (CMAKE_SIZEOF_VOID_P EQUAL 8)
    message(STATUS "Setting compilation for 64bits processor")
    SET(BIT64 true)
endif()

# Detect architecture
if (CMAKE_SYSTEM_PROCESSOR STREQUAL x86_64 OR CMAKE_SYSTEM_PROCESSOR STREQUAL amd64)
    message(STATUS "Architecture is x64/AMD64")
    SET(ISAMD64 true)
elseif (CMAKE_SYSTEM_PROCESSOR STREQUAL x86 OR CMAKE_SYSTEM_PROCESSOR STREQUAL i686)
    message(STATUS "Architecture is x86")
    SET(ISX86 true)
elseif (CMAKE_SYSTEM_PROCESSOR STREQUAL aarch64 OR CMAKE_SYSTEM_PROCESSOR STREQUAL arm64)
    message(STATUS "Architecture is ARM64")
    SET(ISARM64 true)
elseif (CMAKE_SYSTEM_PROCESSOR STREQUAL armv7l OR CMAKE_SYSTEM_PROCESSOR STREQUAL arm)
    message(STATUS "Architecture is ARM")
    SET(ISARM true)
endif()

# ******************************************************
# Detect prerequisites
# ******************************************************
find_program(FOUND_GIT git)
if (NOT FOUND_GIT)
    message(FATAL_ERROR "GIT is required to build the project")
else()
    message(STATUS "GIT found: ${FOUND_GIT}")
endif()

find_program(FOUND_GCC gcc)
if(NOT FOUND_GCC)
    message(FATAL_ERROR "GCC is required to build the project's dependencies")
else()
    message(STATUS "GCC found: ${FOUND_GCC}")
endif()

if(NOT FOUND_CLANG)
    find_program(FOUND_CLANG clang)
endif()
if(NOT FOUND_CLANG)
    message(FATAL_ERROR "CLANG is required to build the project")
else()
    message(STATUS "CLANG found: ${FOUND_CLANG}")
endif()

if(NOT FOUND_CLANGPP)
    find_program(FOUND_CLANGPP clang++)
endif()
if(NOT FOUND_CLANGPP)
    message(FATAL_ERROR "CLANG++ is required to build the project")
else()
    message(STATUS "CLANG++ found: ${FOUND_CLANGPP}")
endif()

# ******************************************************
# Output folders
# ******************************************************

# Set output folders
SET(OUTPUT_BIN_DIR ${CMAKE_BINARY_DIR}/bin)
SET(OUTPUT_DEPS_DIR ${CMAKE_BINARY_DIR}/deps)
FILE(MAKE_DIRECTORY ${OUTPUT_BIN_DIR})
FILE(MAKE_DIRECTORY ${OUTPUT_DEPS_DIR})

SET(CMAKE_ARCHIVE_OUTPUT_DIRECTORY ${OUTPUT_BIN_DIR})
SET(CMAKE_LIBRARY_OUTPUT_DIRECTORY ${OUTPUT_BIN_DIR})
SET(CMAKE_RUNTIME_OUTPUT_DIRECTORY ${OUTPUT_BIN_DIR})

# ******************************************************
# Compiler options
# ******************************************************

# Sets compiler options
add_compile_options(-std=c++20 -fPIC -fms-extensions -fvisibility=hidden)
add_compile_options(-DPAL_STDCPP_COMPAT -DPLATFORM_UNIX -DUNICODE)
add_compile_options(-Werror -Wno-invalid-noreturn -Wno-macro-redefined)

# ******************************************************
# Security hardening flags
# ******************************************************

# Stack protection (buffer overflow detection)
add_compile_options(-fstack-protector-strong)

# Control Flow Integrity (CFG equivalent)
# We should also enable SafeStack for the compiler and linker too (-fsanitize=safe-stack), but it requires dynamic linking to work.
# See https://github.com/open-telemetry/opentelemetry-dotnet-instrumentation/pull/4770#issuecomment-3758136539.
include(CheckCXXCompilerFlag)
check_cxx_compiler_flag("-fcf-protection=full" HAS_FCF_PROTECTION)

if (HAS_FCF_PROTECTION)
    add_compile_options(-fcf-protection=full)
endif()

if (ISMACOS)
    add_compile_options(-stdlib=libc++ -DMACOS -Wno-pragma-pack)
    # Enable all hardening features on macOS
    add_compile_options(-fstack-check)
elseif(ISLINUX)
    add_compile_options(-stdlib=libstdc++ -DLINUX -Wno-pragmas)
    # Enable additional hardening on modern versions of Linux
    # Require glibc 2.27+ for _FORTIFY_SOURCE=2
    execute_process(COMMAND ldd --version OUTPUT_VARIABLE LDD_VERSION)
    if (LDD_VERSION MATCHES "([0-9]+)\\.([0-9]+)")
        set(GLIBC_MAJOR ${CMAKE_MATCH_1})
        set(GLIBC_MINOR ${CMAKE_MATCH_2})
        if ((GLIBC_MAJOR EQUAL 2 AND GLIBC_MINOR GREATER 26) OR GLIBC_MAJOR GREATER 2)
            add_compile_options(-D_FORTIFY_SOURCE=2)
        endif()
    endif()
endif()

if (BIT64)
    add_compile_options(-DBIT64 -DHOST_64BIT)
endif()
if (ISAMD64)
    add_compile_options(-DAMD64)
elseif (ISX86)
    add_compile_options(-DBX86 -DHOST_X86)
elseif (ISARM64)
    add_compile_options(-DARM64)
    # See https://github.com/dotnet/runtime/issues/78286
    add_compile_definitions(HOST_ARM64)
    # Branch Target Identification for ARM64 (CFG equivalent)
    if (CMAKE_CXX_COMPILER_VERSION VERSION_GREATER_EQUAL 10.0)
        if (ISMACOS)
            # Darwin uses the B key for return address authentication.
            add_compile_options(-mbranch-protection=pac-ret+b-key+bti)
        else()
            add_compile_options(-mbranch-protection=standard)
        endif()
    endif()
elseif (ISARM)
    add_compile_options(-DARM)
endif()

# Produce symbol files
if (ISLINUX)
    set(CMAKE_C_FLAGS_RELEASE "${CMAKE_C_FLAGS_RELEASE} -g")
    set(CMAKE_CXX_FLAGS_RELEASE "${CMAKE_CXX_FLAGS_RELEASE} -g")
endif()

add_compile_definitions(OTEL_AUTO_VERSION_MAJOR=${OTEL_AUTO_VERSION_MAJOR})
add_compile_definitions(OTEL_AUTO_VERSION_MINOR=${OTEL_AUTO_VERSION_MINOR})
add_compile_definitions(OTEL_AUTO_VERSION_PATCH=${OTEL_AUTO_VERSION_PATCH})

# ******************************************************
# Linker options for security hardening
# ******************************************************

# ASLR (Position Independent Executable) and additional security features
if (ISLINUX)
    # Keep symbols from statically linked C++ runtimes private to the profiler. Exported libstdc++ symbols can interpose
    # on the runtime's dynamically linked copy and mix locale state between the two copies. Project-owned static library
    # symbols must remain visible because some of them are consumed through P/Invoke.
    add_link_options(-Wl,--exclude-libs,libstdc++.a:libgcc.a:libgcc_eh.a)

    # Enable RELRO (Relocation Read-Only)
    add_link_options(-Wl,-z,relro)
    # Enable full RELRO (bind now)
    add_link_options(-Wl,-z,now)
    # Mark stack as non-executable
    add_link_options(-Wl,-z,noexecstack)
endif()

# ******************************************************
# Suppress Warning on MacOS
# ******************************************************

# Only necessary with cmake 3.19.x on macos
# See https://stackoverflow.com/questions/4929255/building-static-libraries-on-mac-using-cmake-and-gcc#answer-4953904

if (ISMACOS)
    SET(CMAKE_C_ARCHIVE_CREATE   "<CMAKE_AR> Scr <TARGET> <LINK_FLAGS> <OBJECTS>")
    SET(CMAKE_CXX_ARCHIVE_CREATE "<CMAKE_AR> Scr <TARGET> <LINK_FLAGS> <OBJECTS>")
    SET(CMAKE_C_ARCHIVE_FINISH   "<CMAKE_RANLIB> -no_warning_for_no_symbols -c <TARGET>")
    SET(CMAKE_CXX_ARCHIVE_FINISH "<CMAKE_RANLIB> -no_warning_for_no_symbols -c <TARGET>")
endif()

# ******************************************************
# Define static target
# ******************************************************
add_library("OpenTelemetry.AutoInstrumentation.Native.static" STATIC
        class_factory.cpp
        clr_helpers.cpp
        clr_runtime_capture.cpp
        com_interface_ids.cpp
        configuration.cpp
        continuous_profiler_clr_helpers.cpp
        continuous_profiler.cpp
        shutdown_admission.cpp
        cor_profiler_base.cpp
        cor_profiler.cpp
        il_rewriter_wrapper.cpp
        il_rewriter.cpp
        integration.cpp
        member_resolver.cpp
        metadata_builder.cpp
        miniutf.cpp
        profiler_api_adapter.cpp
        regex_utils.cpp
        string_utils.cpp
        util.cpp
        calltarget_tokens.cpp
        rejit_handler.cpp
        rejit_preprocessor.cpp
        rejit_work_offloader.cpp
        thread_utils.cpp
        runtime_sampler_configuration.cpp
        runtime_sampler_service.cpp
        runtime_async.cpp
        environment_variables_util.cpp
        stack_capturer.cpp
        stub_generator.cpp
        suspension_guards.cpp
        function_control_wrapper.cpp
        tracer_handler_module_method.cpp
        tracer_integration_definition.cpp
        tracer_method_rewriter.cpp
        tracer_rejit_preprocessor.cpp
        tracer_tokens.cpp
        type_name_assembly_reference_parser.cpp
        type_name_assembly_redirection_rewriter.cpp
        unsafe_accessor_type_attribute_blob_rewriter.cpp
        unsafe_accessor_type_attribute_updater.cpp
        lib/coreclr/src/pal/prebuilt/idl/corprof_i.cpp
)

set_target_properties("OpenTelemetry.AutoInstrumentation.Native.static" PROPERTIES PREFIX "")
set_target_properties("OpenTelemetry.AutoInstrumentation.Native.static" PROPERTIES POSITION_INDEPENDENT_CODE ON)

# Define directories includes
target_include_directories("OpenTelemetry.AutoInstrumentation.Native.static"
        PUBLIC lib/coreclr/src/pal/inc/rt
        PUBLIC lib/coreclr/src/pal/prebuilt/inc
        PUBLIC lib/coreclr/src/pal/inc
        PUBLIC lib/coreclr/src/inc
        PUBLIC lib/spdlog/include
)

# Define linker libraries
if (ISMACOS)
    target_link_libraries("OpenTelemetry.AutoInstrumentation.Native.static"
        ${CMAKE_DL_LIBS}
    )
elseif(ISLINUX)
    target_link_libraries("OpenTelemetry.AutoInstrumentation.Native.static"
        ${CMAKE_DL_LIBS}
        -static-libgcc
        -static-libstdc++
    )
endif()

# ******************************************************
# Define shared target
# ******************************************************
SET(TARGET_NAME "OpenTelemetry.AutoInstrumentation.Native")

if (ISMACOS)
    add_library(${TARGET_NAME} SHARED
        dllmain.cpp
        interop.cpp
    )
else()
    add_library(${TARGET_NAME} SHARED
        dllmain.cpp
        interop.cpp
    )
endif()

# Strip symbols from the binaries into a separate file
if (ISLINUX)
    add_custom_command(TARGET "OpenTelemetry.AutoInstrumentation.Native" POST_BUILD
        COMMAND ${CMAKE_OBJCOPY}
                --only-keep-debug $<TARGET_FILE:OpenTelemetry.AutoInstrumentation.Native> $<TARGET_FILE:OpenTelemetry.AutoInstrumentation.Native>.debug
        COMMAND ${CMAKE_STRIP} --strip-debug $<TARGET_FILE:OpenTelemetry.AutoInstrumentation.Native>
        COMMAND ${CMAKE_OBJCOPY} --add-gnu-debuglink=$<TARGET_FILE:OpenTelemetry.AutoInstrumentation.Native>.debug $<TARGET_FILE:OpenTelemetry.AutoInstrumentation.Native>
    )
endif()

set_target_properties(${TARGET_NAME} PROPERTIES PREFIX "")
set_target_properties(${TARGET_NAME} PROPERTIES POSITION_INDEPENDENT_CODE ON)

# Define linker libraries
target_link_libraries(${TARGET_NAME} "OpenTelemetry.AutoInstrumentation.Native.static")

if (ISLINUX)
    target_link_libraries(${TARGET_NAME} -Wl,--build-id)
endif()

option(OTEL_BUILD_NATIVE_TESTS "Build the native unit tests" OFF)
if (OTEL_BUILD_NATIVE_TESTS)
    add_subdirectory(../../test/OpenTelemetry.AutoInstrumentation.Native.Tests native-tests)
endif()
