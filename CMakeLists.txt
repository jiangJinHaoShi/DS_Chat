cmake_minimum_required(VERSION 3.19)
project(DS_Chat LANGUAGES CXX)

find_package(Qt6 6.5 REQUIRED COMPONENTS Core Widgets LinguistTools Network)

qt_standard_project_setup()

qt_add_executable(DS_Chat
    WIN32 MACOSX_BUNDLE
    main.cpp
    widget.cpp
    widget.h
    widget.ui
    settingsdialog.h settingsdialog.cpp settingsdialog.ui
)

qt_add_translations(
    TARGETS DS_Chat
    TS_FILES DS_Chat_zh_CN.ts
)

target_link_libraries(DS_Chat
    PRIVATE
        Qt::Core
        Qt::Widgets
        Qt::Network
)

install(TARGETS DS_Chat
    BUNDLE DESTINATION .
    RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
    LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}
)

qt_generate_deploy_app_script(
    TARGET DS_Chat
    OUTPUT_SCRIPT deploy_script
    NO_UNSUPPORTED_PLATFORM_ERROR
)
install(SCRIPT ${deploy_script})
