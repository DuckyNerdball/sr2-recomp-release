# sr2 - ReXGlue Recompiled Project
#
# SDK boilerplate lives in generated/rexglue.cmake.

cmake_minimum_required(VERSION 3.25)
project(sr2 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

include(generated/rexglue.cmake)

# Sources
set(SR2_SOURCES
    src/main.cpp
    src/sr2_hooks.cpp
    src/sr2_lua.cpp
    src/sr2_powers.cpp
    src/sr2_dash.cpp
    src/sr2_statue.cpp
)

if(WIN32)
    add_executable(sr2 WIN32 ${SR2_SOURCES})
else()
    add_executable(sr2 ${SR2_SOURCES})
endif()

# xenos = the Xbox 360 GPU on Direct3D 12. Without it every Vd* call is ignored and the window stays black.
rexglue_setup_target(sr2 GPU_PLUGINS xenos)

# src/sr2_hooks.cpp replaces weak recompiled functions with its own definitions. sp00nznet/saintsrow
# links the same way.
if(WIN32)
    target_link_options(sr2 PRIVATE "LINKER:/force:multiple")
endif()
