find_path(OPENCL_HEADERS
    NAMES CL/cl.h
    HINTS "${CMAKE_SOURCE_DIR}/deps/opencl"
    PATH_SUFFIXES include
)

list(INSERT CMAKE_MODULE_PATH 0 "${CMAKE_CURRENT_LIST_DIR}")

if (OPENCL_HEADERS)
    add_library(opencl_stub SHARED ${CMAKE_CURRENT_LIST_DIR}/stub.c)

    target_include_directories(opencl_stub PUBLIC ${OPENCL_HEADERS})

    set_target_properties(opencl_stub PROPERTIES
        OUTPUT_NAME OpenCL
        VERSION 1.0.0
        POSITION_INDEPENDENT_CODE ON
        C_VISIBILITY_PRESET default
    )

    if(WIN32)
        set_target_properties(opencl_stub PROPERTIES
            PREFIX ""
            SUFFIX ".dll"
        )
    else()
        set_target_properties(opencl_stub PROPERTIES
            SOVERSION 1
            SUFFIX ".so"
        )
    endif()
endif()
