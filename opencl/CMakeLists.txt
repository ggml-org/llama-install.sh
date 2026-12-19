find_package(OpenCL REQUIRED)
add_executable(probe probe.c)
target_link_libraries(probe PRIVATE OpenCL::OpenCL)
set_target_properties(probe PROPERTIES OUTPUT_NAME "probe")
