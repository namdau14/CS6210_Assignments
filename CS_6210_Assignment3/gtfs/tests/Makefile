CFLAGS  = -std=c++17
LFLAGS  =
CC      = g++
RM      = /bin/rm -rf

LIBRARY = ../bin/libgtfs.a

TESTS = test

all: $(TESTS)

test : test.cpp
	$(CC) -Wall $(CFLAGS) test.cpp $(LIBRARY) -o test -pthread

clean:
	$(RM) *.o $(TESTS)
