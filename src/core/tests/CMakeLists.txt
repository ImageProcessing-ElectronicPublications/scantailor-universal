INCLUDE_DIRECTORIES(BEFORE ..)

SET(
        sources
        main.cpp TestContentSpanFinder.cpp
        TestSmartFilenameOrdering.cpp
        TestUtils.cpp
        TestMatrixCalc.cpp
        TestOutsideContentFinder.cpp
        ../ContentSpanFinder.cpp ../ContentSpanFinder.h
        ../OutsideContentFinder.cpp ../OutsideContentFinder.h
        ../SmartFilenameOrdering.cpp ../SmartFilenameOrdering.h
)

SOURCE_GROUP("Sources" FILES ${sources})

SET(
        libs
        imageproc math ${Boost_UNIT_TEST_FRAMEWORK_LIBRARY}
         ${EXTRA_LIBS}
)

ADD_EXECUTABLE(generic_tests ${sources})
TARGET_LINK_LIBRARIES(generic_tests Qt${QT_VERSION_MAJOR}::Widgets)
TARGET_LINK_LIBRARIES(generic_tests ${libs})

# We want the executable located where we copy all the DLLs.
SET_TARGET_PROPERTIES(
        generic_tests PROPERTIES
        RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}"
)

ADD_TEST(NAME generic_tests COMMAND generic_tests --log_level=message)
