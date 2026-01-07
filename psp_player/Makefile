# Makefile for PSP project

# Project name
PROJECT_NAME = psp_player

# Build directory
BUILD_DIR = build

# PSP toolchain environment variable
PSPDEV ?= /usr/local/pspdev2

# Default target: clean + build
all: clean build

# Remove previous build
clean:
	@echo "Cleaning previous build..."
	@rm -rf $(BUILD_DIR)

# Configure and build
build:
	@echo "Creating build directory..."
	@mkdir -p $(BUILD_DIR)
	@echo "Configuring with CMake..."
	@cd $(BUILD_DIR) && psp-cmake ..
	@echo "Building project..."
	@cd $(BUILD_DIR) && make

# Optional: run in PSP emulator
run: all
	@echo "Launching PSP emulator..."
	@psp-run $(BUILD_DIR)/$(PROJECT_NAME).pbp

.PHONY: all clean build run
