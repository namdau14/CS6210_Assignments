CXX      := g++
CXXFLAGS := -std=c++17 -g -O2 -pthread -Isrc -Isnappy-c
CC       := gcc
CFLAGS   := -O2 -Isnappy-c
SNAPPY_OBJ = snappy-c/snappy.o

.PHONY: build clean


build: src/server src/client

src/server: src/server.cpp src/server.h src/tinyfile.h src/tinyfile.o $(SNAPPY_OBJ)
	$(CXX) $(CXXFLAGS) src/server.cpp src/tinyfile.o $(SNAPPY_OBJ) -o $@

src/client: src/client.cpp src/tinyfile.h src/tinyfile.o
	$(CXX) $(CXXFLAGS) src/client.cpp src/tinyfile.o -o $@

src/tinyfile.o: src/tinyfile.cpp src/tinyfile.h
	$(CXX) $(CXXFLAGS) -c $< -o $@

snappy-c/snappy.o: snappy-c/snappy.c snappy-c/snappy.h snappy-c/compat.h
	$(CC) $(CFLAGS) -c $< -o $@

clean:
	rm -f src/server src/client src/tinyfile.o $(SNAPPY_OBJ)
