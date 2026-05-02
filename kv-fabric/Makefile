# kv-fabric Aether Makefile

AE := ../aether/build/ae
BIN_DIR := ../aether/build

.PHONY: all build scenarios bench clean

all: build

build:
	$(AE) build kv_fabric.ae
	$(AE) build scenarios.ae
	$(AE) build benchmark.ae

scenarios: build
	$(BIN_DIR)/scenarios

bench: build
	$(BIN_DIR)/benchmark

clean:
	rm -f $(BIN_DIR)/kv_fabric
	rm -f $(BIN_DIR)/scenarios
	rm -f $(BIN_DIR)/benchmark
