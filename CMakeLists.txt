# qhrsd - human-readable structured data for Qt6 (TOML and JSON families)
cmake_minimum_required(VERSION 3.24)

project(qhrsd VERSION 0.1.0 LANGUAGES CXX)

# Version du projet, exposée aux outils (setApplicationVersion)
add_compile_definitions(QHRSD_VERSION="${PROJECT_VERSION}")

# compile_commands.json for clangd (picked up in build/ automatically)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# Default to an optimized build (-O2, debug info kept for usable
# backtraces) unless the user chose a build type explicitly.
if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE RelWithDebInfo CACHE STRING "Build type" FORCE)
endif()

add_compile_options(-Wall -Wextra)

if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
    # Discard unused code/data at link time (smaller executables).
    set(CMAKE_CXX_FLAGS_RELEASE
        "-O2 -DNDEBUG -ffunction-sections -fdata-sections")
    set(CMAKE_CXX_FLAGS_RELWITHDEBINFO
        "-O2 -g -DNDEBUG -ffunction-sections -fdata-sections")
    set(CMAKE_EXE_LINKER_FLAGS_RELEASE "-Wl,--gc-sections")
    set(CMAKE_EXE_LINKER_FLAGS_RELWITHDEBINFO "-Wl,--gc-sections")

    option(QTOML_LTO "Link-time optimization (longer builds)" OFF)
    if(QTOML_LTO)
        include(CheckIPOSupported)
        check_ipo_supported(RESULT qtoml_ipo_result ERROR qtoml_ipo_error)
        if(NOT qtoml_ipo_result)
            message(FATAL_ERROR "LTO not supported: ${qtoml_ipo_error}")
        endif()
        set(CMAKE_INTERPROCEDURAL_OPTIMIZATION TRUE)
    endif()
endif()

find_package(Qt6 REQUIRED COMPONENTS Core)

set(QTOML_HEADERS
    includes/qtomlglobal.h
    includes/qtomlvalue.h
    includes/qtomlarray.h
    includes/qtomlobject.h
    includes/qtomlparseerror.h
    includes/qtomldocument.h
)

set(QTOML_SOURCES
    src/toml/qtomlvalue.cpp
    src/toml/qtomlarray.cpp
    src/toml/qtomlobject.cpp
    src/toml/qtomlparseerror.cpp
    src/toml/qtomldocument.cpp
    src/toml/qtomlparser.cpp
    src/toml/qtomlwriter.cpp
)

set(QTOML_PRIVATE_HEADERS
    src/toml/qtomlparser_p.h
    src/toml/qtomlwriter_p.h
    src/core/qhrsdcontainer_p.h
)

# QJson - the QToml-family rewrite of Qt's QJson* (namespace osange::json)
set(QJSON_HEADERS
    includes/qjsonglobal.h
    includes/qjsonparseerror.h
    includes/qjsondocument.h
    includes/qjsonvalue.h
    includes/qjsonarray.h
    includes/qjsonobject.h
)

set(QJSON_SOURCES
    src/json/qjsonparseerror.cpp
    src/json/qjsonvalue.cpp
    src/json/qjsonarray.cpp
    src/json/qjsonobject.cpp
    src/json/qjsondocument.cpp
    src/json/qjsonreader.cpp
    src/json/qjsonwriter.cpp
)

set(QJSON_PRIVATE_HEADERS
    src/json/qjsonreader_p.h
    src/json/qjsonwriter_p.h
)

# One static library, libqhrsd.a: the common storage engine
# (src/core) plus both handle families (osange::toml and osange::json).
add_library(qhrsd STATIC
    src/core/qhrsdcontainer_p.cpp
    src/core/qhrsdcontainer_p.h
    ${QTOML_SOURCES} ${QTOML_HEADERS} ${QTOML_PRIVATE_HEADERS}
    ${QJSON_SOURCES} ${QJSON_HEADERS} ${QJSON_PRIVATE_HEADERS})

target_include_directories(qhrsd
    PUBLIC $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/includes>)
target_include_directories(qhrsd PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/src/core
    ${CMAKE_CURRENT_SOURCE_DIR}/src/toml
    ${CMAKE_CURRENT_SOURCE_DIR}/src/json)
target_link_libraries(qhrsd PUBLIC Qt6::Core)
target_compile_definitions(qhrsd PRIVATE QTOML_LIBRARY QJSON_LIBRARY)

enable_testing()

# The tq filter is not part of the default build (build it explicitly
# with `cmake --build build --target tq`) and is not installed.
add_executable(tq EXCLUDE_FROM_ALL
    tools/tq/main.cpp
    tools/tq/tqfilter.cpp
    tools/tq/tqfilter.h
    tools/tq/tqeval.cpp
    tools/tq/tqeval_p.h
)
target_include_directories(tq PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src/toml)
target_link_libraries(tq PRIVATE qhrsd Qt6::Core)

set(CONVERT_SOURCES
    tools/convert/convertio.cpp
    tools/convert/convertio.h
    tools/convert/tomljsonconvert.cpp
    tools/convert/tomljsonconvert.h
)

add_executable(toml2json tools/toml2json/main.cpp ${CONVERT_SOURCES})
target_include_directories(toml2json PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/src/core
    ${CMAKE_CURRENT_SOURCE_DIR}/src/toml
    ${CMAKE_CURRENT_SOURCE_DIR}/src/json)
target_link_libraries(toml2json PRIVATE qhrsd Qt6::Core)

add_executable(json2toml tools/json2toml/main.cpp ${CONVERT_SOURCES})
target_include_directories(json2toml PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/src/core
    ${CMAKE_CURRENT_SOURCE_DIR}/src/toml
    ${CMAKE_CURRENT_SOURCE_DIR}/src/json)
target_link_libraries(json2toml PRIVATE qhrsd Qt6::Core)

add_executable(toml-pp
    tools/tomlpp/main.cpp
    tools/tomlpp/tomlpp.cpp
    tools/tomlpp/tomlpp.h
)
target_include_directories(toml-pp PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src/toml)
target_link_libraries(toml-pp PRIVATE qhrsd Qt6::Core)

add_executable(toml-fmt
    tools/tomlfmt/main.cpp
    tools/tomlpp/tomlpp.cpp
    tools/tomlpp/tomlpp.h
)
target_include_directories(toml-fmt PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/src/toml
    ${CMAKE_CURRENT_SOURCE_DIR}/tools/tomlpp)
target_link_libraries(toml-fmt PRIVATE qhrsd Qt6::Core)

add_executable(toml-check
    tools/tomlcheck/main.cpp
    tools/tomlcheck/tomlcheck.cpp
    tools/tomlcheck/tomlcheck.h
)
target_include_directories(toml-check PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src/toml)
target_link_libraries(toml-check PRIVATE qhrsd Qt6::Core)

add_executable(toml-validate
    tools/tomlvalidate/main.cpp
    tools/tomlvalidate/tomlvalidate.cpp
    tools/tomlvalidate/tomlvalidate.h
)
target_include_directories(toml-validate PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src/toml)
target_link_libraries(toml-validate PRIVATE qhrsd Qt6::Core)

add_executable(tst_qtoml tests/tst_qtoml.cpp
    tools/tq/tqfilter.cpp tools/tq/tqeval.cpp ${CONVERT_SOURCES}
    tools/tomlpp/tomlpp.cpp tools/tomlcheck/tomlcheck.cpp
    tools/tomlvalidate/tomlvalidate.cpp)
target_include_directories(tst_qtoml PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/src/toml
    ${CMAKE_CURRENT_SOURCE_DIR}/src/core
    ${CMAKE_CURRENT_SOURCE_DIR}/src/json
    ${CMAKE_CURRENT_SOURCE_DIR}/tools/tq
    ${CMAKE_CURRENT_SOURCE_DIR}/tools/convert
    ${CMAKE_CURRENT_SOURCE_DIR}/tools/tomlpp
    ${CMAKE_CURRENT_SOURCE_DIR}/tools/tomlcheck
    ${CMAKE_CURRENT_SOURCE_DIR}/tools/tomlvalidate)
target_compile_definitions(tst_qtoml PRIVATE
    QTOML_DATA_DIR="${CMAKE_CURRENT_SOURCE_DIR}/data")
target_link_libraries(tst_qtoml PRIVATE qhrsd Qt6::Core)
add_test(NAME tst_qtoml COMMAND tst_qtoml)

add_executable(tst_qjson tests/tst_qjson.cpp)
target_include_directories(tst_qjson PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src/json)
target_link_libraries(tst_qjson PRIVATE qhrsd Qt6::Core)
add_test(NAME tst_qjson COMMAND tst_qjson)

# --- Installation ---

include(GNUInstallDirs)

# The library: archive, public headers and the CMake export go to the
# Development component (tq is neither built by default nor installed).
install(TARGETS qhrsd
    EXPORT qhrsdTargets
    ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR}
    COMPONENT Development)
install(FILES ${QTOML_HEADERS} ${QJSON_HEADERS}
    DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}
    COMPONENT Development)
install(EXPORT qhrsdTargets
    FILE qhrsdTargets.cmake
    DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/qhrsd
    COMPONENT Development)

# The utilities, apart from tq.
set(QHRSD_TOOLS toml2json json2toml toml-pp toml-fmt toml-check
    toml-validate)
install(TARGETS ${QHRSD_TOOLS}
    RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
    COMPONENT Tools)
