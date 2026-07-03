cmake_minimum_required (VERSION 3.10)
project (testing)

set(CMAKE_CXX_STANDARD 20)


set(CMAKE_CXX_STANDARD_REQUIRED on)
set(CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS} -DNDEBUG -O3 -g -pthread -I ~/include") 

add_subdirectory(BLAKE3/c)

include_directories(  ~/include)
include_directories(  ~/lib)
link_directories(~/lib)

add_executable(main_server ../server/main_server.cpp)
target_link_libraries(main_server)

add_executable(main_client ./main_client.cpp)
target_link_libraries(main_client divsufsort sdsl divsufsort64 blake3 ssl crypto)