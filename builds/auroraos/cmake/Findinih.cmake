# CMake finder for the vendored inih target.
# The parent AuroraOS build creates inih::inih from third_party/inih/ini.c.
if(TARGET inih::inih)
    set(inih_FOUND TRUE)
else()
    set(inih_FOUND FALSE)
endif()
