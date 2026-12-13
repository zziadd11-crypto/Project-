cmake_minimum_required(VERSION 3.16)
project(OperatingSystemsDualChatWindows LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

if(MSVC)
    add_compile_options(/W4 /EHsc)
    add_compile_definitions(_CRT_SECURE_NO_WARNINGS)
else()
    add_compile_options(-Wall -Wextra -Wpedantic)
endif()

add_executable(network_server_win
    NetworkChat_Win/server/win_server_main.cpp
    NetworkChat_Win/server/win_network_server.cpp
)
target_link_libraries(network_server_win PRIVATE ws2_32)

add_executable(network_client_cli_win
    NetworkChat_Win/client/win_network_client_cli.cpp
    NetworkChat_Win/client/win_network_client.cpp
)
target_link_libraries(network_client_cli_win PRIVATE ws2_32)

add_executable(network_chat_gui_win WIN32
    NetworkChat_Win/gui/win_network_chat_gui.cpp
    NetworkChat_Win/client/win_network_client.cpp
)
target_link_libraries(network_chat_gui_win PRIVATE ws2_32 user32 gdi32)

add_executable(shm_chat_cli_win
    SharedMemoryChat_Win/ipc/win_shm_chat_cli.cpp
    SharedMemoryChat_Win/ipc/win_shm_chat_manager.cpp
    SharedMemoryChat_Win/synchronization/win_semaphore_lock.cpp
)

add_executable(shm_chat_gui_win WIN32
    SharedMemoryChat_Win/gui/win_shm_chat_gui.cpp
    SharedMemoryChat_Win/ipc/win_shm_chat_manager.cpp
    SharedMemoryChat_Win/synchronization/win_semaphore_lock.cpp
)
target_link_libraries(shm_chat_gui_win PRIVATE user32 gdi32)

add_executable(test_win_shm_chat
    SharedMemoryChat_Win/tests/test_win_shm_chat.cpp
    SharedMemoryChat_Win/ipc/win_shm_chat_manager.cpp
    SharedMemoryChat_Win/synchronization/win_semaphore_lock.cpp
)
