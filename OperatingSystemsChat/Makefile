CXX := g++
CXXFLAGS := -std=c++17 -Wall -Wextra -Wpedantic -O2 -pthread
GTK_CFLAGS := $(shell pkg-config --cflags gtk+-3.0)
GTK_LIBS := $(shell pkg-config --libs gtk+-3.0)
IPC_LIBS := -lrt -pthread

BIN_DIR := bin

ALL_TARGETS := \
	$(BIN_DIR)/network_server \
	$(BIN_DIR)/network_client_cli \
	$(BIN_DIR)/network_chat_gui \
	$(BIN_DIR)/shm_chat_cli \
	$(BIN_DIR)/shm_chat_gui \
	$(BIN_DIR)/test_network_chat \
	$(BIN_DIR)/test_shm_chat

.PHONY: all clean test

all: $(ALL_TARGETS)

$(BIN_DIR):
	mkdir -p $(BIN_DIR)

$(BIN_DIR)/network_server: NetworkChat/server/server_main.cpp NetworkChat/server/network_server.cpp NetworkChat/server/network_server.hpp NetworkChat/common/protocol.hpp | $(BIN_DIR)
	$(CXX) $(CXXFLAGS) NetworkChat/server/server_main.cpp NetworkChat/server/network_server.cpp -o $@

$(BIN_DIR)/network_client_cli: NetworkChat/client/network_client_cli.cpp NetworkChat/client/network_client.cpp NetworkChat/client/network_client.hpp NetworkChat/common/protocol.hpp | $(BIN_DIR)
	$(CXX) $(CXXFLAGS) NetworkChat/client/network_client_cli.cpp NetworkChat/client/network_client.cpp -o $@

$(BIN_DIR)/network_chat_gui: NetworkChat/gui/network_chat_gui.cpp NetworkChat/client/network_client.cpp NetworkChat/client/network_client.hpp NetworkChat/common/protocol.hpp | $(BIN_DIR)
	$(CXX) $(CXXFLAGS) $(GTK_CFLAGS) NetworkChat/gui/network_chat_gui.cpp NetworkChat/client/network_client.cpp -o $@ $(GTK_LIBS)

$(BIN_DIR)/shm_chat_cli: SharedMemoryChat/ipc/shm_chat_cli.cpp SharedMemoryChat/ipc/shm_chat_manager.cpp SharedMemoryChat/synchronization/semaphore_lock.cpp SharedMemoryChat/common/shm_protocol.hpp | $(BIN_DIR)
	$(CXX) $(CXXFLAGS) SharedMemoryChat/ipc/shm_chat_cli.cpp SharedMemoryChat/ipc/shm_chat_manager.cpp SharedMemoryChat/synchronization/semaphore_lock.cpp -o $@ $(IPC_LIBS)

$(BIN_DIR)/shm_chat_gui: SharedMemoryChat/gui/shm_chat_gui.cpp SharedMemoryChat/ipc/shm_chat_manager.cpp SharedMemoryChat/synchronization/semaphore_lock.cpp SharedMemoryChat/common/shm_protocol.hpp | $(BIN_DIR)
	$(CXX) $(CXXFLAGS) $(GTK_CFLAGS) SharedMemoryChat/gui/shm_chat_gui.cpp SharedMemoryChat/ipc/shm_chat_manager.cpp SharedMemoryChat/synchronization/semaphore_lock.cpp -o $@ $(IPC_LIBS) $(GTK_LIBS)

$(BIN_DIR)/test_network_chat: tests/network_tests/test_network_chat.cpp NetworkChat/server/network_server.cpp NetworkChat/client/network_client.cpp | $(BIN_DIR)
	$(CXX) $(CXXFLAGS) tests/network_tests/test_network_chat.cpp NetworkChat/server/network_server.cpp NetworkChat/client/network_client.cpp -o $@

$(BIN_DIR)/test_shm_chat: tests/shared_memory_tests/test_shm_chat.cpp SharedMemoryChat/ipc/shm_chat_manager.cpp SharedMemoryChat/synchronization/semaphore_lock.cpp | $(BIN_DIR)
	$(CXX) $(CXXFLAGS) tests/shared_memory_tests/test_shm_chat.cpp SharedMemoryChat/ipc/shm_chat_manager.cpp SharedMemoryChat/synchronization/semaphore_lock.cpp -o $@ $(IPC_LIBS)

test: all
	./$(BIN_DIR)/test_network_chat
	./$(BIN_DIR)/test_shm_chat
	bash tests/gui_tests/run_gui_tests.sh

clean:
	rm -rf $(BIN_DIR) build
