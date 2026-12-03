file(GLOB_RECURSE maa_macos_control_unit_src *.h *.hpp *.cpp *.mm)
file(GLOB_RECURSE maa_macos_control_unit_header ${MAA_PUBLIC_INC}/MaaControlUnit/MacOSControlUnitAPI.h ${MAA_PUBLIC_INC}/MaaControlUnit/ControlUnitAPI.h)

set(maa_macos_app_lifecycle_src
    ${CMAKE_CURRENT_SOURCE_DIR}/../ControlUnitCommon/MacOS/MacOSAppLifecycle.h
    ${CMAKE_CURRENT_SOURCE_DIR}/../ControlUnitCommon/MacOS/MacOSAppLifecycle.mm)

add_library(MaaMacOSControlUnit SHARED ${maa_macos_control_unit_src} ${maa_macos_control_unit_header} ${maa_macos_app_lifecycle_src})

target_include_directories(MaaMacOSControlUnit
    PRIVATE ${CMAKE_CURRENT_SOURCE_DIR} ${CMAKE_CURRENT_SOURCE_DIR}/../ControlUnitCommon ${MAA_PRIVATE_INC} ${MAA_PUBLIC_INC})

# FineWine pure-C bridge library
set(FINEWINE_BRIDGE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../../../finewine_bridge" CACHE PATH "Path to finewine_bridge root")
find_path(FINEWINE_BRIDGE_INCLUDE_DIR
    NAMES finewine_bridge.h
    PATHS "${FINEWINE_BRIDGE_DIR}/include"
    NO_DEFAULT_PATH
    REQUIRED)
find_file(FINEWINE_BRIDGE_LIBRARY
    NAMES libfinewine_bridge.dylib
    PATHS "${FINEWINE_BRIDGE_DIR}/build" "${FINEWINE_BRIDGE_DIR}/lib"
    NO_DEFAULT_PATH
    REQUIRED)

add_library(finewine_bridge SHARED IMPORTED)
set_target_properties(finewine_bridge PROPERTIES
    IMPORTED_LOCATION "${FINEWINE_BRIDGE_LIBRARY}"
    INTERFACE_INCLUDE_DIRECTORIES "${FINEWINE_BRIDGE_INCLUDE_DIR}")

target_link_libraries(MaaMacOSControlUnit PRIVATE MaaUtils ${OpenCV_LIBS} finewine_bridge)

# macOS frameworks
find_library(APPLICATION_SERVICES ApplicationServices REQUIRED)
find_library(CORE_FOUNDATION CoreFoundation REQUIRED)
find_library(FOUNDATION Foundation REQUIRED)
find_library(SCREEN_CAPTURE_KIT ScreenCaptureKit REQUIRED)
find_library(CORE_MEDIA CoreMedia REQUIRED)
find_library(CORE_VIDEO CoreVideo REQUIRED)
find_library(APP_KIT AppKit REQUIRED)
find_library(CARBON Carbon REQUIRED)

target_link_libraries(MaaMacOSControlUnit PRIVATE
    ${APPLICATION_SERVICES}
    ${CORE_FOUNDATION}
    ${FOUNDATION}
    ${SCREEN_CAPTURE_KIT}
    ${CORE_MEDIA}
    ${CORE_VIDEO}
    ${APP_KIT}
    ${CARBON}
)

target_compile_definitions(MaaMacOSControlUnit PRIVATE MAA_CONTROL_UNIT_EXPORTS)

add_dependencies(MaaMacOSControlUnit MaaUtils)

add_custom_command(TARGET MaaMacOSControlUnit POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
        "${FINEWINE_BRIDGE_LIBRARY}"
        "$<TARGET_FILE_DIR:MaaMacOSControlUnit>/libfinewine_bridge.dylib"
    COMMENT "Copying libfinewine_bridge.dylib alongside libMaaMacOSControlUnit.dylib")

install(
    TARGETS MaaMacOSControlUnit
    RUNTIME DESTINATION bin
    LIBRARY DESTINATION bin

    # ARCHIVE DESTINATION lib
)

install(
    PROGRAMS "${FINEWINE_BRIDGE_LIBRARY}"
    DESTINATION bin
)

source_group(TREE ${CMAKE_CURRENT_SOURCE_DIR} FILES ${maa_macos_control_unit_src})

source_group(PREFIX "ControlUnitCommon" TREE ${CMAKE_CURRENT_SOURCE_DIR}/../ControlUnitCommon FILES ${maa_macos_app_lifecycle_src})
