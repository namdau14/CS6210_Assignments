CFLAGS  = -std=c++17
LFLAGS  =
CC      = g++
RM      = /bin/rm -rf
AR      = ar rc
RANLIB  = ranlib

LIBRARY = bin/libgtfs.a

LIB_SRC = src/gtfs.cpp

LIB_OBJ = $(patsubst %.cpp,%.o,$(LIB_SRC))

# pattern rule for object files
%.o: %.cpp
	$(CC) -c $(CFLAGS) $< -o $@

all: $(LIBRARY) 

$(LIBRARY): $(LIB_OBJ)
	$(AR) $(LIBRARY) $(LIB_OBJ)
	$(RANLIB) $(LIBRARY)

$(LIB_OBJ) : $(LIB_SRC)
	$(CC) -c $(CFLAGS) $< -o $@

clean:
	$(RM) $(LIBRARY) src/*.o tests/test

# Packages the files the autograder needs into ../project_3_<username>.zip
submission : clean
	@read -p "GT Username: " gtid; \
	cd .. && rm -f "project_3_$${gtid}.zip" && \
	zip -r "project_3_$${gtid}.zip" gtfs/Makefile gtfs/run.sh gtfs/src \
		gtfs/tests/Makefile gtfs/tests/test.cpp $$(ls -d gtfs/README* 2>/dev/null) \
		-x "gtfs/src/*.o" && \
	echo "Wrote ../project_3_$${gtid}.zip"

.PHONY: all clean submission
