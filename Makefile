# Simple Makefile for gaudi project

CXX = g++
CXXFLAGS_RELEASE = -Wall -Wextra -std=c++11 -O2 -DNDEBUG -I/usr/include/habanalabs -I/usr/include/drm
CXXFLAGS_DEBUG = -Wall -Wextra -std=c++11 -O0 -g -DDEBUG -I/usr/include/habanalabs -I/usr/include/drm
LDFLAGS = -L/usr/lib/habanalabs -lSynapse -lSynapseMme -lSynapse_profiler -lhl-thunk
TARGET = gaudi
TARGET_DEBUG = gaudi_debug
SRC = gaudi.cpp
HEADERS = gaudi.h

# Default to release build
CXXFLAGS = $(CXXFLAGS_RELEASE)

all: $(TARGET)
debug: $(TARGET_DEBUG)

$(TARGET): $(SRC) $(HEADERS)
	$(CXX) $(CXXFLAGS_RELEASE) -o $(TARGET) $(SRC) $(LDFLAGS)

$(TARGET_DEBUG): $(SRC) $(HEADERS)
	$(CXX) $(CXXFLAGS_DEBUG) -o $(TARGET_DEBUG) $(SRC) $(LDFLAGS)

clean:
	rm -f $(TARGET) $(TARGET_DEBUG)

.PHONY: all debug clean
