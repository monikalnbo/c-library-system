CC        := gcc
CFLAGS    := -std=c23 -Wall -Wextra -Werror -O2
CORE_SRCS := src/domain.c src/sqlite_repo.c src/app.c
CLI_SRCS  := $(CORE_SRCS) src/cli.c src/main_cli.c
GUI_SRCS  := $(CORE_SRCS) src/gui.c src/main_gui.c

BUILD_DIR := build

ifeq ($(OS),Windows_NT)
  EXE         := .exe
  MKDIR_BUILD := @powershell -NoProfile -Command "New-Item -ItemType Directory -Force -Path '$(BUILD_DIR)' | Out-Null"
  RM_BUILD    := @powershell -NoProfile -Command "if (Test-Path '$(BUILD_DIR)') { Remove-Item -Recurse -Force '$(BUILD_DIR)' }"
  CLI_LDFLAGS := -lsqlite3 -static
  GUI_LDFLAGS := -lsqlite3 -lcomctl32 -mwindows -static
else
  EXE         :=
  MKDIR_BUILD := @mkdir -p $(BUILD_DIR)
  RM_BUILD    := @rm -rf $(BUILD_DIR)
  CLI_LDFLAGS := -lsqlite3
endif

CLI_TARGET := $(BUILD_DIR)/library$(EXE)
GUI_TARGET := $(BUILD_DIR)/library_gui$(EXE)

.PHONY: all cli gui run run-gui test test-cli test-gui clean

all: cli

cli: $(CLI_TARGET)

$(BUILD_DIR):
	$(MKDIR_BUILD)

$(CLI_TARGET): $(CLI_SRCS) | $(BUILD_DIR)
	$(CC) $(CFLAGS) $(CLI_SRCS) -o $(CLI_TARGET) $(CLI_LDFLAGS)

ifeq ($(OS),Windows_NT)
gui: $(GUI_TARGET)

$(GUI_TARGET): $(GUI_SRCS) | $(BUILD_DIR)
	$(CC) $(CFLAGS) $(GUI_SRCS) -o $(GUI_TARGET) $(GUI_LDFLAGS)

run-gui: gui
	./$(GUI_TARGET)

test-gui: gui
	./$(GUI_TARGET) --test

test: test-cli test-gui
else
gui:
	@echo "Win32 GUI target is only supported on Windows."

test: test-cli
endif

run: cli
	./$(CLI_TARGET)

test-cli: cli
	./$(CLI_TARGET) --test

clean:
	$(RM_BUILD)
