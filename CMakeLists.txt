cmake_minimum_required(VERSION 3.25)
project(HPControl VERSION 1.1.0 LANGUAGES C CXX RC)

set(WINZERO_DIR "" CACHE PATH "WinZero source checkout")
if(NOT WINZERO_DIR AND NOT CMAKE_PREFIX_PATH AND EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/.winzero-local")
    file(STRINGS "${CMAKE_CURRENT_SOURCE_DIR}/.winzero-local" WINZERO_DIR LIMIT_COUNT 1 ENCODING UTF-8)
endif()
if(WINZERO_DIR)
    add_subdirectory("${WINZERO_DIR}" "${CMAKE_CURRENT_BINARY_DIR}/sdk" EXCLUDE_FROM_ALL)
else()
    find_package(WinZero 1.2.1 EXACT CONFIG REQUIRED COMPONENTS core images tray settings)
endif()

set(APP_VERSION "${PROJECT_VERSION}" CACHE STRING "Application SemVer")
set(publisher [=[beanbo]=])
set(description [=[HPControl — Fast Native HP Printer & Scanner Control]=])

set(hpc_ui_sources src/main.cpp src/shortcut.cpp src/app_ui.cpp src/app_ui_scan.cpp src/app_ui_panels.cpp
    src/app_documents.cpp src/app_ui_documents.cpp src/ui_kit.cpp)

add_library(hpc_documents STATIC src/ocr.cpp src/document_ops.cpp src/image_ops.cpp src/pdf_writer.cpp)
winzero_apply_compile_options(hpc_documents COLD)
target_include_directories(hpc_documents PUBLIC src)
target_link_libraries(hpc_documents PUBLIC winzero::images runtimeobject)
target_link_options(hpc_documents INTERFACE /DELAYLOAD:combase.dll /IGNORE:4199)

winzero_add_app(HPControl
    NAME "HPControl"
    VERSION "${APP_VERSION}"
    PUBLISHER "${publisher}"
    DESCRIPTION "${description}"
    ICON "${CMAKE_CURRENT_SOURCE_DIR}/assets/hpcontrol.ico"
    HOT_SOURCES
        ${hpc_ui_sources}
    COLD_SOURCES
        src/i18n.cpp
        src/js_parser.cpp
        src/http_client.cpp
        src/ipp_client.cpp
        src/snmp_client.cpp
        src/printer_discovery.cpp
        src/printer_telemetry.cpp
        src/spooler_control.cpp
        src/scanner_engine.cpp
        src/quick_print.cpp
        src/history_store.cpp
    MODULES tray images settings
)

target_include_directories(HPControl PRIVATE assets "${CMAKE_CURRENT_SOURCE_DIR}" "${CMAKE_CURRENT_SOURCE_DIR}/src")
target_include_directories(HPControl_cold PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src")
target_sources(HPControl PRIVATE assets/illustration.rc)

# Windows SDK libs for networking, printing, PrintTicket, discovery, WIA/COM
set(hpc_system_libs
    winhttp
    winspool
    prntvpt
    ws2_32
    setupapi
    cfgmgr32
    oleaut32
    wiaguid
    shell32
)
target_link_libraries(HPControl PRIVATE ${hpc_system_libs} hpc_documents)

# Keep Frame 0 spotless: delay-load every DLL not required for first CPU bitmap present
target_link_options(HPControl PRIVATE
    /DELAYLOAD:winhttp.dll
    /DELAYLOAD:winspool.drv
    /DELAYLOAD:prntvpt.dll
    /DELAYLOAD:ws2_32.dll
    /DELAYLOAD:setupapi.dll
    /DELAYLOAD:cfgmgr32.dll
    /DELAYLOAD:oleaut32.dll
    /DELAYLOAD:shell32.dll
)

option(HPControl_BUILD_SETUP "Build per-user Setup" OFF)
if(HPControl_BUILD_SETUP)
    winzero_add_setup(HPControl-Setup APP_TARGET HPControl APP_ID "HPControl"
        PUBLISHER "${publisher}" DESCRIPTION "${description}"
        HOMEPAGE "https://github.com/beanbo/HPControl"
        EXTRA_FILES "${CMAKE_CURRENT_SOURCE_DIR}/THIRD-PARTY-NOTICES.txt"
        ICON "${CMAKE_CURRENT_SOURCE_DIR}/assets/hpcontrol.ico")
endif()

enable_testing()
add_test(NAME first_frame COMMAND HPControl --bench --bench-out=frame.json)

add_executable(HPControl_tests
    tests/test_main.cpp
    src/js_parser.cpp
    src/ipp_client.cpp
    src/snmp_client.cpp
    src/http_client.cpp
    src/printer_discovery.cpp
    src/history_store.cpp
    src/i18n.cpp
)
winzero_apply_compile_options(HPControl_tests COLD)
target_include_directories(HPControl_tests PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src")
target_link_libraries(HPControl_tests PRIVATE
    hpc_documents
    winzero::images
    winhttp
    winspool
    ws2_32
    setupapi
    cfgmgr32
    oleaut32
)
target_link_options(HPControl_tests PRIVATE /IGNORE:4199 $<$<AND:$<CONFIG:Release>,$<CXX_COMPILER_ID:MSVC>>:/LTCG>)
add_test(NAME unit_tests COMMAND HPControl_tests)
add_executable(HPControl_documents tests/document_test.cpp)
winzero_apply_compile_options(HPControl_documents COLD)
target_link_libraries(HPControl_documents PRIVATE hpc_documents)
target_link_options(HPControl_documents PRIVATE $<$<AND:$<CONFIG:Release>,$<CXX_COMPILER_ID:MSVC>>:/LTCG>)
add_test(NAME documents COMMAND HPControl_documents)

option(HPC_UI_TESTS "Build offscreen interaction and layout tests" OFF)
if(HPC_UI_TESTS)
    add_executable(HPControl_ui_tests tests/ui_test.cpp tests/ui_frames.cpp tests/workflows.cpp tests/hotkeys.cpp ${hpc_ui_sources} assets/illustration.rc $<TARGET_OBJECTS:HPControl_cold>)
    winzero_apply_compile_options(HPControl_ui_tests HOT)
    target_include_directories(HPControl_ui_tests PRIVATE src assets "${CMAKE_CURRENT_SOURCE_DIR}" "${CMAKE_CURRENT_BINARY_DIR}/generated/HPControl")
    target_link_libraries(HPControl_ui_tests PRIVATE winzero::tray winzero::images winzero::settings ${hpc_system_libs} hpc_documents)
    target_link_options(HPControl_ui_tests PRIVATE /IGNORE:4199 $<$<AND:$<CONFIG:Release>,$<CXX_COMPILER_ID:MSVC>>:/LTCG>)
    add_test(NAME ui_tests COMMAND HPControl_ui_tests)
    add_test(NAME window_frames COMMAND HPControl_ui_tests --window)
    add_test(NAME document_workflow COMMAND HPControl_ui_tests --workflow)
    add_test(NAME hotkeys COMMAND HPControl_ui_tests --hotkeys)
    set_tests_properties(hotkeys PROPERTIES TIMEOUT 30)
    set_tests_properties(document_workflow PROPERTIES TIMEOUT 90 DEPENDS documents)
    set_tests_properties(ui_tests PROPERTIES DEPENDS documents)
    set_tests_properties(window_frames PROPERTIES TIMEOUT 40)
endif()
