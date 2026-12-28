find_package(Qt6 REQUIRED COMPONENTS
    Core
    Qml
    Test
)

# Not registered in CTest: build it in Release and run it by hand, for example
#   bench_sortfilterproxymodel -minimumtotal 500
add_executable(bench_sortfilterproxymodel
    bench_sortfilterproxymodel.cpp
    ../tests/testmodel.h
)
target_include_directories(bench_sortfilterproxymodel PRIVATE ../tests)
target_link_libraries(bench_sortfilterproxymodel PRIVATE
    SortFilterProxyModel
    Qt6::Core
    Qt6::Qml
    Qt6::Test
)
