cmake_minimum_required(VERSION 3.24)
project(rouen_mercadopago_ar VERSION 0.1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

option(BUILD_TESTING "Build unit tests" ON)

find_package(CURL REQUIRED)

find_package(glaze CONFIG QUIET)
if(NOT glaze_FOUND AND NOT TARGET glaze::glaze)
    include(FetchContent)
    FetchContent_Declare(
        glaze
        GIT_REPOSITORY https://github.com/stephenberry/glaze.git
        GIT_TAG v5.5.0
        GIT_SHALLOW TRUE
    )
    FetchContent_MakeAvailable(glaze)
endif()

add_library(mp_ar_core STATIC
    src/http_client.cpp
    src/rouen_registry.cpp
    src/mercadopago_client.cpp
    src/adaptive_card.cpp
)

target_include_directories(mp_ar_core PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/include
)

target_link_libraries(mp_ar_core PUBLIC
    CURL::libcurl
    glaze::glaze
)

if(MSVC)
    target_compile_options(mp_ar_core PRIVATE /W4 /permissive-)
else()
    target_compile_options(mp_ar_core PRIVATE
        -Wall -Wextra -Wpedantic -Wconversion -Wshadow
    )
endif()

add_executable(rouen-mercadopago-ar
    src/main.cpp
)

target_link_libraries(rouen-mercadopago-ar PRIVATE mp_ar_core)

if(MSVC)
    target_compile_options(rouen-mercadopago-ar PRIVATE /W4 /permissive-)
else()
    target_compile_options(rouen-mercadopago-ar PRIVATE
        -Wall -Wextra -Wpedantic -Wconversion -Wshadow
    )
endif()

install(TARGETS rouen-mercadopago-ar RUNTIME DESTINATION bin)

if(BUILD_TESTING)
    enable_testing()
    find_package(GTest REQUIRED)
    add_executable(mp_ar_tests
        tests/test_mp_ar.cpp
    )
    target_link_libraries(mp_ar_tests PRIVATE
        mp_ar_core
        GTest::gtest_main
    )
    if(MSVC)
        target_compile_options(mp_ar_tests PRIVATE /W4 /permissive-)
    else()
        target_compile_options(mp_ar_tests PRIVATE
            -Wall -Wextra -Wpedantic -Wconversion -Wshadow
        )
    endif()
    include(GoogleTest)
    gtest_discover_tests(mp_ar_tests)
endif()
