# Phoenix — Makefile
# Requires: g++ (C++17), Boost.Asio headers, libsodium
# If system headers are missing, uses local deps/ directory.

CXX       := g++
CXXFLAGS  := -std=c++17 -Wall -Wextra -O2 -pthread

# Local dependency paths (extracted .deb headers/libs)
DEPS_DIR  := deps/usr
LOCAL_INC := -I$(DEPS_DIR)/include
LOCAL_LIB := -L$(DEPS_DIR)/lib/x86_64-linux-gnu

# Linker flags
LDFLAGS   := $(LOCAL_LIB) -lsodium -lpthread

# Source files
COMMON_SRC  := src/common/crypto.cpp
SERVER_SRC  := src/server/server.cpp $(COMMON_SRC)
CLIENT_SRC  := src/client/client.cpp $(COMMON_SRC)

# Output
BUILD_DIR   := build
SERVER_BIN  := $(BUILD_DIR)/phoenix_server
CLIENT_BIN  := $(BUILD_DIR)/phoenix

.PHONY: all clean server client

all: server client

$(BUILD_DIR):
	mkdir -p $(BUILD_DIR)

server: $(BUILD_DIR)
	$(CXX) $(CXXFLAGS) $(LOCAL_INC) $(SERVER_SRC) -o $(SERVER_BIN) $(LDFLAGS)
	@echo "\n  ✓ Server built: $(SERVER_BIN)\n"

client: $(BUILD_DIR)
	$(CXX) $(CXXFLAGS) $(LOCAL_INC) $(CLIENT_SRC) -o $(CLIENT_BIN) $(LDFLAGS)
	@echo "\n  ✓ Client built: $(CLIENT_BIN)\n"

clean:
	rm -rf $(BUILD_DIR)
	@echo "  ✓ Cleaned\n"
