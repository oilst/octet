# Builds Csound 7.0.0 (LGPL-2.1-or-later) as a static library and defines octet::csound_lib.
#
# The build leaves out libsndfile, curl, sockets libraries, audio devices and MIDI devices. Generated code
# is untrusted, and Octet does all audio input and output itself.
#
# cmake/PatchCsound.cmake removes a lock from the audio thread (H7) and makes all random numbers repeatable (H3).
#
# Set OCTET_CSOUND_ROOT to use an existing build. The folder must contain lib/ and include/csound/. Run
# PatchCsound.cmake on the sources before you build them.
include(ExternalProject)

set(OCTET_CSOUND_ROOT "" CACHE PATH "Folder of an existing static Csound build for Octet")
set(_cs_lib_name "${CMAKE_STATIC_LIBRARY_PREFIX}CsoundLib64${CMAKE_STATIC_LIBRARY_SUFFIX}")
if(NOT APPLE)
    message(FATAL_ERROR "Octet builds on macOS only at this time. Windows follows after the first release (requirement D5).")
endif()

if(OCTET_CSOUND_ROOT)
    set(_cs_prefix "${OCTET_CSOUND_ROOT}")
    if(NOT EXISTS "${_cs_prefix}/lib/${_cs_lib_name}")
        message(FATAL_ERROR "OCTET_CSOUND_ROOT does not contain lib/${_cs_lib_name}")
    endif()
    file(STRINGS "${_cs_prefix}/lib/${_cs_lib_name}" _patched REGEX "octet-csound-patch-1" LIMIT_COUNT 1)
    if(NOT _patched)
        message(WARNING "Octet: the Csound library in OCTET_CSOUND_ROOT does not have the patch. The audio thread "
                        "then locks a mutex in each frame, and two passes of the same notes can be different. "
                        "Run cmake/PatchCsound.cmake on the Csound sources and build the library again.")
    endif()
else()
    set(_cs_prefix "${CMAKE_BINARY_DIR}/csound")
    set(_cs_depends "")

    # The Csound parser needs Bison 3. macOS supplies 2.3.
    find_program(OCTET_BISON NAMES bison HINTS /opt/homebrew/opt/bison/bin /usr/local/opt/bison/bin)
    set(_bison_ok FALSE)
    if(OCTET_BISON)
        execute_process(COMMAND "${OCTET_BISON}" --version OUTPUT_VARIABLE _bison_out ERROR_QUIET)
        if(_bison_out MATCHES "Bison\\) ([0-9]+\\.[0-9]+)" AND CMAKE_MATCH_1 VERSION_GREATER_EQUAL 3.0)
            set(_bison_ok TRUE)
        endif()
    endif()
    if(_bison_ok)
        set(_bison "${OCTET_BISON}")
    else()
        message(STATUS "Octet: no Bison 3 found. A private copy is built in the build folder.")
        ExternalProject_Add(octet_bison
            URL https://ftp.gnu.org/gnu/bison/bison-3.8.2.tar.gz
                https://ftpmirror.gnu.org/bison/bison-3.8.2.tar.gz
            URL_HASH SHA256=06c9e13bdf7eb24d4ceb6b59205a4f67c2c7e7213119644430fe82fbd14a0abb
            PREFIX "${CMAKE_BINARY_DIR}/bison"
            CONFIGURE_COMMAND <SOURCE_DIR>/configure --prefix=<INSTALL_DIR> --disable-nls --disable-dependency-tracking
            BUILD_COMMAND make -j8
            INSTALL_COMMAND make install
            LOG_CONFIGURE ON LOG_BUILD ON LOG_INSTALL ON)
        set(_bison "${CMAKE_BINARY_DIR}/bison/bin/bison")
        set(_cs_depends DEPENDS octet_bison)
    endif()

    string(REPLACE ";" "|" _cs_archs "${CMAKE_OSX_ARCHITECTURES}")
    set(_cs_deployment "${CMAKE_OSX_DEPLOYMENT_TARGET}")
    if(NOT _cs_deployment)
        set(_cs_deployment 12.0)
    endif()
    # The hash is a part of the patch command. So a change of the script patches and builds Csound again, also in
    # an old build folder.
    set(_cs_patch "${CMAKE_CURRENT_LIST_DIR}/PatchCsound.cmake")
    file(SHA256 "${_cs_patch}" _cs_patch_hash)
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${_cs_patch}")
    ExternalProject_Add(octet_csound
        GIT_REPOSITORY https://github.com/csound/csound.git
        GIT_TAG c58f4de6b8056b9356f31615b395b3bfd9bd0775 # 7.0.0
        GIT_SUBMODULES ""
        UPDATE_DISCONNECTED ON
        PATCH_COMMAND ${CMAKE_COMMAND} -DCSOUND_DIR=<SOURCE_DIR> -DSCRIPT_HASH=${_cs_patch_hash} -P "${_cs_patch}"
        PREFIX "${CMAKE_BINARY_DIR}/csound-build"
        LIST_SEPARATOR "|"
        ${_cs_depends}
        CMAKE_ARGS
            -DCMAKE_INSTALL_PREFIX=<INSTALL_DIR>
            -DCMAKE_BUILD_TYPE=Release
            -DCMAKE_OSX_DEPLOYMENT_TARGET=${_cs_deployment}
            -DCMAKE_OSX_ARCHITECTURES=${_cs_archs}
            -DBISON_EXECUTABLE=${_bison}
            -DBUILD_STATIC_LIBRARY=ON -DBUILD_PLUGINS=OFF -DBUILD_UTILITIES=OFF -DBUILD_MULTI_CORE=OFF
            -DUSE_LIBSNDFILE=OFF -DUSE_LIBSAMPLERATE=OFF -DUSE_CURL=OFF -DUSE_WASMTIME=OFF -DUSE_GETTEXT=OFF
            -DUSE_DEFAULT_OPCODEDIR=OFF -DUSE_AVX2=OFF
            -DUSE_PORTAUDIO=OFF -DUSE_COREMIDI=OFF -DUSE_AUDIOUNIT=OFF
        BUILD_COMMAND ${CMAKE_COMMAND} --build <BINARY_DIR> --target CsoundLib64-static --parallel 8
        INSTALL_COMMAND ${CMAKE_COMMAND} -E make_directory "${_cs_prefix}/lib" "${_cs_prefix}/include"
        COMMAND ${CMAKE_COMMAND} -E copy "<BINARY_DIR>/${_cs_lib_name}" "${_cs_prefix}/lib/"
        COMMAND ${CMAKE_COMMAND} -E copy_directory "<SOURCE_DIR>/include" "${_cs_prefix}/include/csound"
        COMMAND ${CMAKE_COMMAND} -E copy "<BINARY_DIR>/include/float-version.h" "<BINARY_DIR>/include/version.h"
                "${_cs_prefix}/include/csound/"
        BUILD_BYPRODUCTS "${_cs_prefix}/lib/${_cs_lib_name}"
        LOG_DOWNLOAD ON LOG_CONFIGURE ON LOG_BUILD ON LOG_INSTALL ON)
endif()

file(MAKE_DIRECTORY "${_cs_prefix}/include/csound")
add_library(octet_csound_lib STATIC IMPORTED GLOBAL)
add_library(octet::csound_lib ALIAS octet_csound_lib)
set_target_properties(octet_csound_lib PROPERTIES
    IMPORTED_LOCATION "${_cs_prefix}/lib/${_cs_lib_name}"
    INTERFACE_INCLUDE_DIRECTORIES "${_cs_prefix}/include/csound"
    INTERFACE_LINK_LIBRARIES "-framework Accelerate;-framework CoreFoundation")
if(TARGET octet_csound)
    add_dependencies(octet_csound_lib octet_csound)
endif()
