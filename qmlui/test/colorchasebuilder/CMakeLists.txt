set(module_name "colorchasebuilder_test")

add_executable(${module_name} WIN32
    ${module_name}.cpp ${module_name}.h
    ${QMLUI_DIR}/stagewizard/colorchasebuilder.cpp ${QMLUI_DIR}/stagewizard/colorchasebuilder.h
)

target_include_directories(${module_name} PRIVATE
    ${QMLUI_DIR}/stagewizard
    ../../../plugins/interfaces
    ../../../engine/src
)

target_link_libraries(${module_name} PRIVATE
    Qt${QT_MAJOR_VERSION}::Core
    Qt${QT_MAJOR_VERSION}::Gui
    Qt${QT_MAJOR_VERSION}::Test
    qlcplusengine
)
