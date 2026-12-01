# Makefile for the reMarkable-Bible AppLoad C++ backend.
#
# Targets:
#   make        native build for the PC emulator   -> ./entry
#   make rm     cross build for rM1/rM2 (armv7)     -> ./entry
#   make rmpp   cross build for rMPP (aarch64)      -> ./entry
#   make clean
#
# The build-*.sh scripts in the parent directory copy ./entry to
# <output>/backend/entry.

CXX      ?= g++
CXXFLAGS ?= -std=c++17 -O2 -Wall -Wextra

TARGET := entry
SRC    := $(wildcard src/*.cpp)
HDR    := $(wildcard src/*.h)

all: $(TARGET)

$(TARGET): $(SRC) $(HDR)
	$(CXX) $(CXXFLAGS) -o $@ $(SRC)

# reMarkable 1/2: armv7 hard-float with NEON/VFPv4.
# -static: fully static binary, so it runs on the tablet regardless of the
# device's glibc version (a dynamically linked cross build can fail with
# "GLIBC_x.yy not found" on the device).
rm: CXX      := arm-linux-gnueabihf-g++
rm: CXXFLAGS := -std=c++17 -O2 -Wall -Wextra -march=armv7-a -mfpu=neon-vfpv4 -mfloat-abi=hard -static
rm: $(TARGET)

# reMarkable Paper Pro: aarch64, fully static (-static).
rmpp: CXX      := aarch64-linux-gnu-g++
rmpp: CXXFLAGS := -std=c++17 -O2 -Wall -Wextra -static
rmpp: $(TARGET)

clean:
	rm -f $(TARGET)

.PHONY: all rm rmpp clean
