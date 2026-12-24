cmake_minimum_required(VERSION 3.20)
project(GeoSearchNative VERSION 0.1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# Strictly consume the formally sealed Geo Search SDK 0.7.0 (zero Core source dependencies)
set(GEOSEARCH_SDK_DIR "E:/Geo/Geo Search SDK/0.7.0" CACHE PATH "Path to sealed Geo Search SDK")
find_package(GeoSearch 0.7.0 EXACT CONFIG REQUIRED
    PATHS "${GEOSEARCH_SDK_DIR}/lib/cmake/GeoSearch"
    NO_DEFAULT_PATH
)

add_executable(GeoSearchNative WIN32
    src/main.cpp
    src/AppSettings.h
    src/AppSettings.cpp
    src/ThemeTokens.h
    src/CoreHost.h
    src/CoreHost.cpp
    src/FluentPopupMenu.h
    src/FluentPopupMenu.cpp
    src/QuickHudWindow.h
    src/QuickHudWindow.cpp
    src/MainWindow.h
    src/MainWindow.cpp
    src/resource.h
    src/app.rc
    src/app.manifest
)

target_compile_definitions(GeoSearchNative PRIVATE
    UNICODE
    _UNICODE
    WIN32_LEAN_AND_MEAN
    NOMINMAX
    _CRT_SECURE_NO_WARNINGS
)

if(MSVC)
    target_compile_options(GeoSearchNative PRIVATE /utf-8 /EHsc /W3 /O2 /GL)
    target_link_options(GeoSearchNative PRIVATE /LTCG /OPT:REF /OPT:ICF /SUBSYSTEM:WINDOWS)
endif()

target_link_libraries(GeoSearchNative PRIVATE
    GeoSearch::geosearch_shared
    d2d1
    dwrite
    dwmapi
    shell32
    ole32
    comctl32
    uxtheme
    user32
    gdi32
)

# Copy sealed geosearch.dll side-by-side into output directory
add_custom_command(TARGET GeoSearchNative POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
        "${GEOSEARCH_SDK_DIR}/bin/geosearch.dll"
        "$<TARGET_FILE_DIR:GeoSearchNative>/geosearch.dll"
    COMMENT "Deploying sealed geosearch.dll (0.7.0) side-by-side"
)
