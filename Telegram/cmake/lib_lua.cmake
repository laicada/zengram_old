# This file is part of Zengram, a fork of Telegram Desktop.
#
# For license and copyright information please follow this link:
# https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL

# Lua 5.4 for Zengram plugins (SourceFiles/zengram/zengram_plugins.cpp).
# The sources in ThirdParty/lua are vendored from https://github.com/lua/lua
# (MIT license, see the end of lua.h), without the standalone interpreter,
# the test library and the io, package and debug libraries, which plugins
# don't get.
#
# Lua is compiled as C++: then lua_error() throws an exception instead of
# calling longjmp(), so destructors of C++ objects in the plugin API run.

add_library(lib_lua STATIC)
init_target(lib_lua "(external)")

add_library(desktop-app::lib_lua ALIAS lib_lua)

set(lua_loc ${third_party_loc}/lua)

set(lua_sources
    lapi.c
    lauxlib.c
    lbaselib.c
    lcode.c
    lcorolib.c
    lctype.c
    ldebug.c
    ldo.c
    ldump.c
    lfunc.c
    lgc.c
    llex.c
    lmathlib.c
    lmem.c
    lobject.c
    lopcodes.c
    loslib.c
    lparser.c
    lstate.c
    lstring.c
    lstrlib.c
    ltable.c
    ltablib.c
    ltm.c
    lundump.c
    lutf8lib.c
    lvm.c
    lzio.c
)
list(TRANSFORM lua_sources PREPEND ${lua_loc}/)

target_sources(lib_lua PRIVATE ${lua_sources})
set_source_files_properties(${lua_sources} PROPERTIES LANGUAGE CXX)

target_include_directories(lib_lua
PUBLIC
    ${lua_loc}
)

# Silence third-party warnings. On MSVC the flags must ride an INTERFACE lib
# linked after common_options to land last and beat its /W4 /WX.
if (MSVC)
    add_library(lib_lua_warnings_off INTERFACE)
    target_compile_options(lib_lua_warnings_off
    INTERFACE
        /W0
        /WX-
        /EHsc
    )
    target_compile_definitions(lib_lua_warnings_off
    INTERFACE
        _CRT_SECURE_NO_WARNINGS
    )
    target_link_libraries(lib_lua PRIVATE lib_lua_warnings_off)
else()
    target_compile_options(lib_lua PRIVATE -w)
    if (LINUX)
        target_compile_definitions(lib_lua PRIVATE LUA_USE_LINUX)
    elseif (APPLE)
        target_compile_definitions(lib_lua PRIVATE LUA_USE_MACOSX)
    endif()
endif()
