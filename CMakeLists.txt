cmake_minimum_required(VERSION 3.14)

project(SortFilterProxyModel)

set(CMAKE_CXX_STANDARD 17)

option(SFPM_BUILD_TESTS "Build the SortFilterProxyModel tests" OFF)
option(SFPM_BENCHMARKS "Build the SortFilterProxyModel benchmarks" OFF)

find_package(Qt6 REQUIRED COMPONENTS
    Core
    Qml
)
# Since Qt 6.10 private modules are separate packages
if (Qt6Core_VERSION VERSION_GREATER_EQUAL 6.10)
    find_package(Qt6 REQUIRED COMPONENTS CorePrivate)
endif()

set(CMAKE_AUTOMOC ON)
set(CMAKE_INCLUDE_CURRENT_DIR ON) # This is to find generated *.moc and *.h files in build dir

add_library(SortFilterProxyModel OBJECT
    qqmlsortfilterproxymodel.cpp
    qqmlsortfilterproxymodeltypes.cpp
    qvariantlessthan.cpp
    rowexpression.cpp
    filters/filter.cpp
    filters/filtercontainer.cpp
    filters/rolefilter.cpp
    filters/valuefilter.cpp
    filters/indexfilter.cpp
    filters/regexpfilter.cpp
    filters/rangefilter.cpp
    filters/expressionfilter.cpp
    filters/filtercontainerfilter.cpp
    filters/anyoffilter.cpp
    filters/alloffilter.cpp
    filters/filtersqmltypes.cpp
    sorters/sorter.cpp
    sorters/sortercontainer.cpp
    sorters/rolesorter.cpp
    sorters/stringsorter.cpp
    sorters/expressionsorter.cpp
    sorters/keysorter.cpp
    sorters/sortersqmltypes.cpp
    proxyroles/proxyrole.cpp
    proxyroles/proxyrolecontainer.cpp
    proxyroles/joinrole.cpp
    proxyroles/switchrole.cpp
    proxyroles/expressionrole.cpp
    proxyroles/proxyrolesqmltypes.cpp
    proxyroles/singlerole.cpp
    proxyroles/regexprole.cpp
    sorters/filtersorter.cpp
    proxyroles/filterrole.cpp
)

target_link_libraries(SortFilterProxyModel
    PRIVATE
        Qt::Core
        Qt::CorePrivate
        Qt::Qml
)

if ((MSVC) AND (MSVC_VERSION GREATER_EQUAL 1914))
    target_compile_options(SortFilterProxyModel PUBLIC "/Zc:__cplusplus")
endif()

target_include_directories(SortFilterProxyModel PUBLIC
    ${CMAKE_CURRENT_LIST_DIR}
    $<TARGET_PROPERTY:Qt::Core,INTERFACE_INCLUDE_DIRECTORIES>
    $<TARGET_PROPERTY:Qt::Qml,INTERFACE_INCLUDE_DIRECTORIES>
)

if (SFPM_BUILD_TESTS)
    enable_testing()
    add_subdirectory(tests)
endif()

if (SFPM_BENCHMARKS)
    add_subdirectory(benchmarks)
endif()
