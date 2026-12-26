cmake_minimum_required(VERSION 3.20)
project(GeoSearchNative VERSION 0.8.2 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# Strictly consume the formally sealed Geo Search SDK 0.8.2 (zero Core source dependencies)
set(GEOSEARCH_SDK_DIR "E:/Geo/Geo Search SDK/0.8.2" CACHE PATH "Path to sealed Geo Search SDK")
find_package(GeoSearch 0.8.2 EXACT CONFIG REQUIRED
    PATHS "${GEOSEARCH_SDK_DIR}/lib/cmake/GeoSearch"
    NO_DEFAULT_PATH
)

# Shared pure logic library (easily unit tested with zero UI dependencies)
add_library(gs_native_core STATIC
    src/app/Formatters.h
    src/app/Formatters.cpp
    src/app/AppSettings.h
    src/app/AppSettings.cpp
)

target_compile_definitions(gs_native_core PUBLIC
    UNICODE
    _UNICODE
    WIN32_LEAN_AND_MEAN
    NOMINMAX
    _CRT_SECURE_NO_WARNINGS
)

target_link_libraries(gs_native_core PUBLIC
    GeoSearch::geosearch_shared
    user32
    advapi32
)

if(MSVC)
    target_compile_options(gs_native_core PRIVATE /utf-8 /EHsc /W4 $<$<CONFIG:Release>:/O2;/GL>)
endif()

# Copy donation QR PNG from docs/ to build dir under an ASCII name so rc.exe embeds it cleanly
set(DONATION_QR_SRC "${CMAKE_CURRENT_SOURCE_DIR}/docs/赞赏码.png")
configure_file("${DONATION_QR_SRC}" "${CMAKE_CURRENT_BINARY_DIR}/donation_qr.png" COPYONLY)

add_executable(GeoSearchNative WIN32
    src/app/main.cpp
    src/app/CrashHandler.h
    src/app/CrashHandler.cpp
    src/core/CoreHost.h
    src/core/CoreHost.cpp
    src/ui/ThemeTokens.h
    src/ui/D2DContext.h
    src/ui/D2DContext.cpp
    src/ui/UiPrimitives.h
    src/ui/UiPrimitives.cpp
    src/ui/FluentPopupMenu.h
    src/ui/FluentPopupMenu.cpp
    src/ui/SearchHistoryPopup.h
    src/ui/SearchHistoryPopup.cpp
    src/ui/QuickHudWindow.h
    src/ui/QuickHudWindow.cpp
    src/views/AppState.h
    src/views/DashboardView.h
    src/views/DashboardView.cpp
    src/views/ResultsView.h
    src/views/ResultsView.cpp
    src/views/SettingsView.h
    src/views/SettingsView.cpp
    src/views/MainWindow.h
    src/views/MainWindow.cpp
    src/resource.h
    src/app.rc
    src/app.manifest
)

if(MSVC)
    target_compile_options(GeoSearchNative PRIVATE /utf-8 /EHsc /W4 $<$<CONFIG:Release>:/O2;/GL>)
    target_link_options(GeoSearchNative PRIVATE $<$<CONFIG:Release>:/LTCG;/OPT:REF;/OPT:ICF> /SUBSYSTEM:WINDOWS)
endif()

target_include_directories(GeoSearchNative PRIVATE "${CMAKE_CURRENT_BINARY_DIR}")
target_compile_definitions(GeoSearchNative PRIVATE
    GS_APP_VERSION_MAJOR=${PROJECT_VERSION_MAJOR}
    GS_APP_VERSION_MINOR=${PROJECT_VERSION_MINOR}
    GS_APP_VERSION_PATCH=${PROJECT_VERSION_PATCH}
)

target_link_libraries(GeoSearchNative PRIVATE
    gs_native_core
    GeoSearch::geosearch_shared
    d2d1
    dwrite
    dwmapi
    shell32
    ole32
    windowscodecs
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
    COMMENT "Deploying sealed geosearch.dll (0.8.2) side-by-side"
)

enable_testing()
add_executable(GeoSearchNativeTests
    tests/GeoSearchNativeTests.cpp
)
target_link_libraries(GeoSearchNativeTests PRIVATE gs_native_core)
if(MSVC)
    target_compile_options(GeoSearchNativeTests PRIVATE /utf-8 /EHsc /W4)
    target_link_options(GeoSearchNativeTests PRIVATE $<$<CONFIG:Release>:/LTCG>)
endif()
add_custom_command(TARGET GeoSearchNativeTests POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
        "${GEOSEARCH_SDK_DIR}/bin/geosearch.dll"
        "$<TARGET_FILE_DIR:GeoSearchNativeTests>/geosearch.dll"
    COMMENT "Ensuring geosearch.dll is side-by-side with unit tests"
)
add_test(NAME GeoSearchNativeUnitTests COMMAND GeoSearchNativeTests)
