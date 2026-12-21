cmake_minimum_required(VERSION 3.24)
project(plasma-wallpicker VERSION 1.0.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_AUTOMOC ON)

include(GNUInstallDirs)
include(CheckIPOSupported)
check_ipo_supported(RESULT ipo_supported OUTPUT ipo_error)
if(ipo_supported AND CMAKE_BUILD_TYPE STREQUAL "Release")
    set(CMAKE_INTERPROCEDURAL_OPTIMIZATION TRUE)
endif()

find_package(Qt6 REQUIRED COMPONENTS
    Core
    Gui
    Qml
    Quick
    QuickControls2
    DBus
    Concurrent
    ShaderTools
)
find_package(LayerShellQt REQUIRED)
find_package(KF6WindowSystem REQUIRED)
find_package(KF6Config REQUIRED)

qt_standard_project_setup(REQUIRES 6.5)
qt_policy(SET QTP0004 NEW)

qt_add_executable(plasma-wallpicker
    src/main.cpp
    src/ThemeSync.h
    src/ThemeSync.cpp
    src/WallpaperController.h
    src/WallpaperController.cpp
)

qt_add_qml_module(plasma-wallpicker
    URI PlasmaWallpicker
    VERSION 1.0
    QML_FILES
        src/qml/Main.qml
)

qt_add_shaders(plasma-wallpicker "wallpicker_shaders"
    PREFIX "/shaders"
    BASE "src/qml"
    FILES
        src/qml/rounded_card.frag
)

if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
    target_compile_options(plasma-wallpicker PRIVATE
        -Wall -Wextra
        $<$<CONFIG:Release>:-O3>
    )
endif()

target_link_libraries(plasma-wallpicker PRIVATE
    Qt6::Core
    Qt6::Gui
    Qt6::Qml
    Qt6::Quick
    Qt6::QuickControls2
    Qt6::DBus
    Qt6::Concurrent
    LayerShellQt::Interface
    KF6::WindowSystem
    KF6::ConfigCore
)

install(TARGETS plasma-wallpicker RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
install(FILES packaging/plasma-wallpicker.desktop DESTINATION ${CMAKE_INSTALL_DATADIR}/applications)

option(BUILD_TESTING "Register headless smoke tests with CTest" ON)
if(BUILD_TESTING)
    enable_testing()
    add_test(NAME headless-smoke COMMAND ${CMAKE_CURRENT_SOURCE_DIR}/tests/smoke.sh $<TARGET_FILE:plasma-wallpicker>)
    add_test(NAME plugin-patches COMMAND ${CMAKE_CURRENT_SOURCE_DIR}/tests/plugin_patches.sh)
endif()
