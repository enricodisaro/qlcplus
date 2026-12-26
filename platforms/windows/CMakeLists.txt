project(windows)

# Set paths
set(SYS_LIBS_PATH $ENV{SystemDrive}/msys64/clang64/bin)

function(copy_system_library target libname)
    if(EXISTS ${SYS_LIBS_PATH}/${libname})
        list(APPEND ${target} ${SYS_LIBS_PATH}/${libname})
        set(${target} "${${target}}" PARENT_SCOPE)
    else()
        message(FATAL_ERROR "ERROR: missing DLL detected: ${libname}")
    endif()
endfunction()

# MSYS2 libraries
set(msys_path "${INSTALLROOT}/${LIBSDIR}")
copy_system_library(msys_files "libusb-1.0.dll")

# C++ runtime. These must come from the MSYS2 CLANG64 toolchain we build with,
# NOT from Qt: the libc++.dll shipped with Qt's LLVM-MinGW kit does not export
# the unwind ABI (_Unwind_Resume and friends), which our binaries import from
# libc++.dll. Deploying Qt's copy makes every executable fail to start with
# "The procedure entry point _Unwind_Resume could not be located".
# Pass --no-compiler-runtime to windeployqt so it does not overwrite these.
copy_system_library(msys_files "libc++.dll")
copy_system_library(msys_files "libunwind.dll")
install(FILES ${msys_files} DESTINATION ${msys_path})

# audio libraries
set(mmedia_path "${INSTALLROOT}/${LIBSDIR}")
copy_system_library(mmedia_files "libogg-0.dll")
copy_system_library(mmedia_files "libopus-0.dll")
copy_system_library(mmedia_files "libmp3lame-0.dll")
copy_system_library(mmedia_files "libmpg123-0.dll")
copy_system_library(mmedia_files "libvorbis-0.dll")
copy_system_library(mmedia_files "libvorbisenc-2.dll")
copy_system_library(mmedia_files "libFLAC.dll")
copy_system_library(mmedia_files "libsndfile-1.dll")

# file names only, as arguments of a command
set(mmedia_names "")
foreach(mmedia_file ${mmedia_files})
    get_filename_component(mmedia_name ${mmedia_file} NAME)
    string(APPEND mmedia_names " ${mmedia_name}")
endforeach()

install(FILES ${mmedia_files} DESTINATION ${mmedia_path})

# The libraries above depend on other ones, which change with every MSYS2
# update: e.g. FLAC 1.5.0-3 started to need libwinpthread-1.dll and LAME 4.1
# needs libiconv-2.dll. If one is missing, Windows refuses to load the audio
# plugin and no audio file is recognized anymore, with no visible error.
# So follow the actual dependencies, and stop the build if one is not found.
find_package(Python3 REQUIRED COMPONENTS Interpreter)
install(CODE "
    execute_process(
        COMMAND \"${Python3_EXECUTABLE}\" \"${CMAKE_CURRENT_SOURCE_DIR}/copy_dll_deps.py\"
                \"${SYS_LIBS_PATH}\" \"${mmedia_path}\" ${mmedia_names}
        RESULT_VARIABLE deps_result)
    if(NOT deps_result EQUAL 0)
        message(FATAL_ERROR \"Cannot deploy the dependencies of the audio libraries\")
    endif()
")

# NullSoft installer files
set(nsis_path "${INSTALLROOT}/${DATADIR}")
if(qmlui)
    set(nsis_files qlcplus5Qt6.nsi)
else()
    set(nsis_files qlcplus4Qt6.nsi)
endif()
install(FILES ${nsis_files} DESTINATION ${nsis_path})

# install(FILES ../Sample.qxw DESTINATION ${INSTALLROOT}/${DATADIR})
