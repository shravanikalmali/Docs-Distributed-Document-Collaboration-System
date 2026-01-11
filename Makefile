# Makefile for Docs++ Distributed File System
# Compiles Name Server, Storage Server, and Client

CC = gcc
CFLAGS = -Wall -Wextra -pthread -I./include
LDFLAGS = -pthread

# Source and build directories
SRC_DIR = src
INCLUDE_DIR = include
BUILD_DIR = build

# Source files
UTILS_SRC = $(SRC_DIR)/utils.c
NM_SRC = $(SRC_DIR)/nameserver.c
SS_SRC = $(SRC_DIR)/storage.c
CLIENT_SRC = $(SRC_DIR)/client.c

# Object files
UTILS_OBJ = $(BUILD_DIR)/utils.o
NM_OBJ = $(BUILD_DIR)/nameserver.o
SS_OBJ = $(BUILD_DIR)/storage.o
CLIENT_OBJ = $(BUILD_DIR)/client.o

# Executables
NAMESERVER = nameserver
STORAGE = storage
CLIENT = client

# Default target
all: $(NAMESERVER) $(STORAGE) $(CLIENT)

# Create build directory
$(BUILD_DIR):
	@mkdir -p $(BUILD_DIR)

# Compile utils.o
$(UTILS_OBJ): $(UTILS_SRC) | $(BUILD_DIR)
	$(CC) $(CFLAGS) -c $< -o $@

# Compile nameserver
$(NAMESERVER): $(NM_SRC) $(UTILS_OBJ) | $(BUILD_DIR)
	$(CC) $(CFLAGS) $^ -o $@ $(LDFLAGS)
	@echo "Built: $@"

# Compile storage server
$(STORAGE): $(SS_SRC) $(UTILS_OBJ) | $(BUILD_DIR)
	$(CC) $(CFLAGS) $^ -o $@ $(LDFLAGS)
	@echo "Built: $@"

# Compile client
$(CLIENT): $(CLIENT_SRC) $(UTILS_OBJ) | $(BUILD_DIR)
	$(CC) $(CFLAGS) $^ -o $@ $(LDFLAGS)
	@echo "Built: $@"

# Clean build artifacts
clean:
	rm -rf $(BUILD_DIR) $(NAMESERVER) $(STORAGE) $(CLIENT)
	@echo "Cleaned build artifacts"

# Clean everything including logs
distclean: clean
	rm -f *.log
	@echo "Cleaned all artifacts and logs"

# Run targets (for testing)
run-nm:
	./$(NAMESERVER) 9999

run-ss1:
	./$(STORAGE) ss1 127.0.0.1 9999 8000 ./ss1_storage

run-ss2:
	./$(STORAGE) ss2 127.0.0.1 9999 8001 ./ss2_storage

run-client:
	./$(CLIENT) 127.0.0.1 9999

# Phony targets
.PHONY: all clean distclean run-nm run-ss1 run-ss2 run-client

# Help target
help:
	@echo "Available targets:"
	@echo "  all          - Build all components (default)"
	@echo "  clean        - Remove build artifacts"
	@echo "  distclean    - Remove all artifacts and logs"
	@echo "  run-nm       - Run Name Server on port 9999"
	@echo "  run-ss1      - Run Storage Server 1 on port 8000"
	@echo "  run-ss2      - Run Storage Server 2 on port 8001"
	@echo "  run-client   - Run Client connected to localhost:9999"
	@echo "  help         - Display this help message"
