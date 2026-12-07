.DEFAULT_GOAL := test
.PHONY: test portable

# Use Windows PowerShell consistently, including when Make is launched from MSYS.
SHELL := cmd.exe
.SHELLFLAGS := /c

QT_ROOT ?= $(QT_ROOT_DIR)
COMPILER_BIN ?=
CMAKE ?= cmake
TEST_BUILD_DIR ?= build-test
PORTABLE_BUILD_DIR ?= build-release
# Optional portable folder/archive name under out/ (without the .zip extension).
NAME ?=

test:
	powershell.exe -NoProfile -ExecutionPolicy Bypass -File tools/test-windows.ps1 -QtRoot "$(QT_ROOT)" -CompilerBin "$(COMPILER_BIN)" -CMakePath "$(CMAKE)" -BuildDirectory "$(TEST_BUILD_DIR)"

portable:
	powershell.exe -NoProfile -ExecutionPolicy Bypass -File tools/package-windows.ps1 $(if $(strip $(QT_ROOT)),-QtRoot "$(QT_ROOT)") $(if $(strip $(COMPILER_BIN)),-CompilerBin "$(COMPILER_BIN)") -CMakePath "$(CMAKE)" -BuildDirectory "$(PORTABLE_BUILD_DIR)" $(if $(strip $(NAME)),-OutputDirectory "out/$(NAME)")
