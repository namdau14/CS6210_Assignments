# Finds gRPC and protobuf, and compiles every proto/*.proto file into the
# library gtstore_rpc. CMakeLists.txt links every program against gtstore_rpc.
#
# You do not need to change this file.

# ---- gRPC and protobuf ------------------------------------------------------
# Tried in order:
#   1. an installed CMake package: /opt/grpc (the devcontainer, the VMs and the
#      autograder, installed by .devcontainer/install-grpc.sh), Homebrew, vcpkg,
#      or any prefix in CMAKE_PREFIX_PATH
#   2. pkg-config (distribution packages)
#   3. download and build gRPC inside build/ (slow; the autograder disables this)
# Each one sets GRPC_LIBS, GTSTORE_PROTOC, GTSTORE_GRPC_PLUGIN and
# GTSTORE_FOUND_GRPC_VERSION.
option(GTSTORE_FETCH_GRPC "Download and build gRPC if no installed copy is found" ON)
set(GTSTORE_GRPC_VERSION 1.85.1)
list(APPEND CMAKE_PREFIX_PATH /opt/grpc)
find_package(Threads REQUIRED)

find_package(Protobuf CONFIG QUIET)
find_package(gRPC CONFIG QUIET)
if(gRPC_FOUND AND Protobuf_FOUND)
  message(STATUS "gRPC ${gRPC_VERSION}: CMake package")
  set(GRPC_LIBS gRPC::grpc++ gRPC::grpc++_reflection protobuf::libprotobuf)
  set(GTSTORE_PROTOC $<TARGET_FILE:protobuf::protoc>)
  set(GTSTORE_GRPC_PLUGIN $<TARGET_FILE:gRPC::grpc_cpp_plugin>)
  set(GTSTORE_FOUND_GRPC_VERSION ${gRPC_VERSION})
else()
  find_package(PkgConfig QUIET)
  if(PKG_CONFIG_FOUND)
    pkg_check_modules(GRPC QUIET IMPORTED_TARGET grpc++ protobuf)
  endif()
  if(GRPC_FOUND)
    message(STATUS "gRPC ${GRPC_grpc++_VERSION}: pkg-config")
    set(GRPC_LIBS PkgConfig::GRPC grpc++_reflection)
    find_program(GTSTORE_PROTOC protoc REQUIRED)
    find_program(GTSTORE_GRPC_PLUGIN grpc_cpp_plugin REQUIRED)
    set(GTSTORE_FOUND_GRPC_VERSION ${GRPC_grpc++_VERSION})
  elseif(GTSTORE_FETCH_GRPC)
    message(STATUS "gRPC ${GTSTORE_GRPC_VERSION}: not installed, downloading and building it")
    include(FetchContent)
    # A shallow clone with shallow submodules, as in .devcontainer/install-grpc.sh
    # (GIT_SHALLOW alone still clones every submodule's full history).
    FetchContent_Declare(grpc
      DOWNLOAD_COMMAND git clone --quiet --depth 1 --branch v${GTSTORE_GRPC_VERSION}
                       --recurse-submodules --shallow-submodules
                       https://github.com/grpc/grpc <SOURCE_DIR>)
    set(gRPC_BUILD_TESTS OFF CACHE BOOL "" FORCE)
    set(gRPC_BUILD_CSHARP_EXT OFF CACHE BOOL "" FORCE)
    foreach(lang CSHARP NODE OBJECTIVE_C PHP PYTHON RUBY)
      set(gRPC_BUILD_GRPC_${lang}_PLUGIN OFF CACHE BOOL "" FORCE)
    endforeach()
    set(protobuf_BUILD_TESTS OFF CACHE BOOL "" FORCE)
    # protobuf installs targets that link abseil, so abseil must install too.
    set(ABSL_ENABLE_INSTALL ON CACHE BOOL "" FORCE)
    # Build gRPC without debug info: with -g, build/ grows to 11 GB.
    set(gtstore_saved_flags "${CMAKE_CXX_FLAGS_RELWITHDEBINFO}")
    set(CMAKE_CXX_FLAGS_RELWITHDEBINFO "-O2 -DNDEBUG")
    set(CMAKE_C_FLAGS_RELWITHDEBINFO "-O2 -DNDEBUG")
    FetchContent_MakeAvailable(grpc)
    set(CMAKE_CXX_FLAGS_RELWITHDEBINFO "${gtstore_saved_flags}")
    unset(CMAKE_C_FLAGS_RELWITHDEBINFO)
    set(GRPC_LIBS grpc++ grpc++_reflection libprotobuf)
    set(GTSTORE_PROTOC $<TARGET_FILE:protoc>)
    set(GTSTORE_GRPC_PLUGIN $<TARGET_FILE:grpc_cpp_plugin>)
    set(GTSTORE_PROTOC_DEPS protoc grpc_cpp_plugin)
    set(GTSTORE_FOUND_GRPC_VERSION ${GTSTORE_GRPC_VERSION})
  else()
    message(FATAL_ERROR "gRPC not found through find_package or pkg-config, "
                        "and GTSTORE_FETCH_GRPC is OFF")
  endif()
endif()

if(NOT GTSTORE_FOUND_GRPC_VERSION VERSION_EQUAL GTSTORE_GRPC_VERSION)
  message(WARNING "Building with gRPC ${GTSTORE_FOUND_GRPC_VERSION}. The autograder "
                  "uses ${GTSTORE_GRPC_VERSION}: check that your code builds there too.")
endif()

# ---- generated code ---------------------------------------------------------
# Every proto/*.proto becomes <name>.pb.{h,cc} and <name>.grpc.pb.{h,cc} in
# build/gen/. Include them as "<name>.grpc.pb.h".
file(GLOB GTSTORE_PROTOS CONFIGURE_DEPENDS ${CMAKE_SOURCE_DIR}/proto/*.proto)
set(GTSTORE_GEN ${CMAKE_BINARY_DIR}/gen)
file(MAKE_DIRECTORY ${GTSTORE_GEN})
set(GTSTORE_PROTO_SRCS)
foreach(proto ${GTSTORE_PROTOS})
  get_filename_component(name ${proto} NAME_WE)
  set(out ${GTSTORE_GEN}/${name}.pb.cc ${GTSTORE_GEN}/${name}.pb.h
          ${GTSTORE_GEN}/${name}.grpc.pb.cc ${GTSTORE_GEN}/${name}.grpc.pb.h)
  add_custom_command(
    OUTPUT ${out}
    COMMAND ${GTSTORE_PROTOC} -I ${CMAKE_SOURCE_DIR}/proto
            --cpp_out=${GTSTORE_GEN} --grpc_out=${GTSTORE_GEN}
            --plugin=protoc-gen-grpc=${GTSTORE_GRPC_PLUGIN} ${proto}
    DEPENDS ${proto} ${GTSTORE_PROTOC_DEPS})
  list(APPEND GTSTORE_PROTO_SRCS ${GTSTORE_GEN}/${name}.pb.cc ${GTSTORE_GEN}/${name}.grpc.pb.cc)
endforeach()

# gtstore_rpc: the generated code plus gRPC. Link every program against it.
if(GTSTORE_PROTO_SRCS)
  add_library(gtstore_rpc STATIC ${GTSTORE_PROTO_SRCS})
  target_include_directories(gtstore_rpc PUBLIC ${GTSTORE_GEN})
  target_link_libraries(gtstore_rpc PUBLIC ${GRPC_LIBS} Threads::Threads)
else()
  add_library(gtstore_rpc INTERFACE)
  target_link_libraries(gtstore_rpc INTERFACE ${GRPC_LIBS} Threads::Threads)
endif()
