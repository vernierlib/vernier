# Matlab interface of the VERNIER library.
#
# Builds `vernier_matlab`, a shared library whose header (VernierMatlab.hpp)
# Matlab turns into the `clib.vernier` package with clibgen: run
# build_interface.m from this directory once the library is built. CMake only
# gathers the pieces here; Matlab and a supported C++ compiler are needed for
# that last step and for the tests.

message(STATUS "Adding Matlab interface.")

add_library(vernier_matlab SHARED VernierMatlab.cpp)

# the C++ library is static, so linking it into a shared one requires
# position-independent code (see BUILD_MATLAB_BINDINGS in the top-level CMakeLists)
target_link_libraries(vernier_matlab vernier ${OpenCV_LIBS})
if(NOT WIN32)
  target_link_libraries(vernier_matlab gdstk)
endif()

target_include_directories(vernier_matlab PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_include_directories(vernier_matlab PRIVATE
  ${CMAKE_SOURCE_DIR}/include
  ${CMAKE_SOURCE_DIR}/3rdparty
  ${CMAKE_SOURCE_DIR}/3rdparty/gdstk/include
  ${OpenCV_INCLUDE_DIRS})

target_compile_definitions(vernier_matlab PRIVATE
  VERNIER_MATLAB_BUILD
  VERNIER_VERSION="${PROJECT_VERSION}"
  OPENCV_DISABLE_EIGEN_TENSOR_SUPPORT)

# Only the classes of VernierMatlab.hpp are exported, the C++ internals stay
# hidden so that they cannot clash with the OpenCV and Eigen Matlab ships. The
# library lands in this directory whatever the generator, next to the scripts.
set_target_properties(vernier_matlab PROPERTIES
  CXX_VISIBILITY_PRESET hidden
  VISIBILITY_INLINES_HIDDEN ON
  RUNTIME_OUTPUT_DIRECTORY "$<1:${CMAKE_CURRENT_BINARY_DIR}>"
  LIBRARY_OUTPUT_DIRECTORY "$<1:${CMAKE_CURRENT_BINARY_DIR}>"
  ARCHIVE_OUTPUT_DIRECTORY "$<1:${CMAKE_CURRENT_BINARY_DIR}>")
if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
  set_target_properties(vernier_matlab PROPERTIES LINK_FLAGS "-Wl,--exclude-libs,ALL")
endif()

# the header clibgen reads, the build script, the tests, the example and the
# Linux preload helper
foreach(file VernierMatlab.hpp build_interface.m test_vernier.m vernier_example.m matlab_preload.sh)
  configure_file(${CMAKE_CURRENT_SOURCE_DIR}/${file} ${CMAKE_CURRENT_BINARY_DIR}/${file} COPYONLY)
endforeach(file)

# the images the tests and the example read: the interface exposes the
# detectors only, so they cannot render their own
file(GLOB FIXTURES ${CMAKE_SOURCE_DIR}/c/data/*.pgm ${CMAKE_SOURCE_DIR}/c/data/*.png)
foreach(file ${FIXTURES})
  get_filename_component(filename ${file} NAME)
  configure_file(${file} ${CMAKE_CURRENT_BINARY_DIR}/data/${filename} COPYONLY)
endforeach(file)

set(CAMERA_IMAGES megarenaPatternImage_12bits_9um.jpg HPCodeImage_20um.png
  stampPatternImage_15um.jpg stampPattern.png)
foreach(filename ${CAMERA_IMAGES})
  configure_file(${CMAKE_SOURCE_DIR}/examples/${filename}
    ${CMAKE_CURRENT_BINARY_DIR}/${filename} COPYONLY)
endforeach(filename)

if(BUILD_TESTS)
  find_package(Matlab COMPONENTS MAIN_PROGRAM)
  if(Matlab_FOUND)
    add_test(NAME TestMatlabInterface
      COMMAND ${Matlab_MAIN_PROGRAM} -batch "build_interface; test_vernier"
      WORKING_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR})
  else()
    message(STATUS "Skiping the Matlab tests (Matlab not found).")
  endif()
endif()

install(TARGETS vernier_matlab DESTINATION lib)
install(FILES VernierMatlab.hpp build_interface.m DESTINATION matlab)
install(PROGRAMS matlab_preload.sh DESTINATION matlab)
