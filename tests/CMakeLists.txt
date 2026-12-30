find_package(Qt6 REQUIRED COMPONENTS
    Core
    Gui
    Qml
    Quick
    QuickTest
    Test
)

# QML tests (tst_*.qml in this directory)
add_executable(tst_sortfilterproxymodel
    tst_sortfilterproxymodel.cpp
    indexsorter.cpp
    indexsorter.h
    testroles.cpp
    testroles.h
)
target_compile_definitions(tst_sortfilterproxymodel PRIVATE
    QT_NO_KEYWORDS
    QUICK_TEST_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}"
)
target_link_libraries(tst_sortfilterproxymodel PRIVATE
    SortFilterProxyModel
    Qt6::Core
    Qt6::Qml
    Qt6::Quick
    Qt6::QuickTest
)
add_test(NAME tst_sortfilterproxymodel COMMAND tst_sortfilterproxymodel)
set_tests_properties(tst_sortfilterproxymodel PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

# C++ tests
foreach(test tst_signals tst_indexfilter tst_expressions tst_sorting)
    add_executable(${test}
        ${test}.cpp
        proxytest.h
        signalrecorder.h
        testmodel.h
    )
    target_link_libraries(${test} PRIVATE
        SortFilterProxyModel
        Qt6::Core
        Qt6::Gui
        Qt6::Qml
        Qt6::Test
    )
    add_test(NAME ${test} COMMAND ${test})
endforeach()
