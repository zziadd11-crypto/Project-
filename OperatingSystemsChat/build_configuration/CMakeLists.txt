cmake_minimum_required(VERSION 3.16)
project(OperatingSystemsDualChat LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

add_compile_options(-Wall -Wextra -Wpedantic)

find_package(Threads REQUIRED)
find_package(PkgConfig REQUIRED)
pkg_check_modules(GTK3 REQUIRED gtk+-3.0)

set(ROOT_DIR "${CMAKE_CURRENT_SOURCE_DIR}/..")

# ------------------------------------------------------------------
# System 1: Network Chat (TCP Sockets + Multithreading)
# ------------------------------------------------------------------
add_executable(network_server
    ${ROOT_DIR}/NetworkChat/server/server_main.cpp
    ${ROOT_DIR}/NetworkChat/server/network_server.cpp
)
target_link_libraries(network_server PRIVATE Threads::Threads)

add_executable(network_client_cli
    ${ROOT_DIR}/NetworkChat/client/network_client_cli.cpp
    ${ROOT_DIR}/NetworkChat/client/network_client.cpp
)
target_link_libraries(network_client_cli PRIVATE Threads::Threads)

add_executable(network_chat_gui
    ${ROOT_DIR}/NetworkChat/gui/network_chat_gui.cpp
    ${ROOT_DIR}/NetworkChat/client/network_client.cpp
)
target_include_directories(network_chat_gui PRIVATE ${GTK3_INCLUDE_DIRS})
target_compile_options(network_chat_gui PRIVATE ${GTK3_CFLAGS_OTHER})
target_link_libraries(network_chat_gui PRIVATE Threads::Threads ${GTK3_LIBRARIES})

# ------------------------------------------------------------------
# System 2: Shared Memory Chat (POSIX shm_open + Semaphores)
# ------------------------------------------------------------------
add_executable(shm_chat_cli
    ${ROOT_DIR}/SharedMemoryChat/ipc/shm_chat_cli.cpp
    ${ROOT_DIR}/SharedMemoryChat/ipc/shm_chat_manager.cpp
    ${ROOT_DIR}/SharedMemoryChat/synchronization/semaphore_lock.cpp
)
target_link_libraries(shm_chat_cli PRIVATE Threads::Threads rt pthread)

add_executable(shm_chat_gui
    ${ROOT_DIR}/SharedMemoryChat/gui/shm_chat_gui.cpp
    ${ROOT_DIR}/SharedMemoryChat/ipc/shm_chat_manager.cpp
    ${ROOT_DIR}/SharedMemoryChat/synchronization/semaphore_lock.cpp
)
target_include_directories(shm_chat_gui PRIVATE ${GTK3_INCLUDE_DIRS})
target_compile_options(shm_chat_gui PRIVATE ${GTK3_CFLAGS_OTHER})
target_link_libraries(shm_chat_gui PRIVATE Threads::Threads rt pthread ${GTK3_LIBRARIES})

# ------------------------------------------------------------------
# Automated C++ Verification Tests
# ------------------------------------------------------------------
add_executable(test_network_chat
    ${ROOT_DIR}/tests/network_tests/test_network_chat.cpp
    ${ROOT_DIR}/NetworkChat/server/network_server.cpp
    ${ROOT_DIR}/NetworkChat/client/network_client.cpp
)
target_link_libraries(test_network_chat PRIVATE Threads::Threads)

add_executable(test_shm_chat
    ${ROOT_DIR}/tests/shared_memory_tests/test_shm_chat.cpp
    ${ROOT_DIR}/SharedMemoryChat/ipc/shm_chat_manager.cpp
    ${ROOT_DIR}/SharedMemoryChat/synchronization/semaphore_lock.cpp
)
target_link_libraries(test_shm_chat PRIVATE Threads::Threads rt pthread)
