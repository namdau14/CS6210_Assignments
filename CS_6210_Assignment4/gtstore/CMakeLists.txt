cmake_minimum_required(VERSION 3.22)
project(gtstore LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE RelWithDebInfo)
endif()
add_compile_options(-Wall)

# gRPC, protobuf and the code generated from proto/*.proto: see cmake/grpc.cmake.
include(cmake/grpc.cmake)

# ---- programs ---------------------------------------------------------------
# TODO: add your files here. Each program lists its own .cpp files. Put a file
# that several programs use (for example src/client.cpp) in each of their lists.
# Put new .proto files in proto/: cmake/grpc.cmake finds them, do not list them.
add_executable(manager src/manager.cpp src/ring.cpp)
add_executable(storage src/storage.cpp src/ring.cpp)
add_executable(client src/client_driver.cpp src/client.cpp src/ring.cpp)
add_executable(test_app src/test_app.cpp src/client.cpp src/ring.cpp)
foreach(prog manager storage client test_app)
  # start_service and the autograder run the programs from gtstore/bin/
  set_target_properties(${prog} PROPERTIES RUNTIME_OUTPUT_DIRECTORY ${CMAKE_SOURCE_DIR}/bin)
  target_include_directories(${prog} PRIVATE src)
  target_link_libraries(${prog} PRIVATE gtstore_rpc)
endforeach()
