set(module_name "padcolors_test")

add_executable(${module_name} WIN32
    ${module_name}.cpp ${module_name}.h
)

target_compile_definitions(${module_name} PRIVATE
    INPUT_PROFILES_DIR="${CMAKE_SOURCE_DIR}/resources/inputprofiles"
)

target_link_libraries(${module_name} PRIVATE
    qmluitestlib
)
