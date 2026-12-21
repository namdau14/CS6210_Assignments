# Shortcuts for the CMake build. The autograder runs CMake itself and does not
# use this file. See doc/project_4_dev_environment.md.

BUILD ?= build
PROGRAMS = bin/manager bin/storage bin/client bin/test_app

build:
	cmake -S . -B $(BUILD)
	cmake --build $(BUILD) -j

clean:
	rm -rf $(BUILD) $(PROGRAMS)

# Writes ../project_4_<username>.zip with gtstore/, without build output.
submission: clean
	@read -p "GT Username: " gtid; \
	cd .. && rm -f "project_4_$${gtid}.zip" && \
	zip -r "project_4_$${gtid}.zip" gtstore -x "gtstore/$(BUILD)/*" "gtstore/bin/*" "*/.git/*" && \
	zip "project_4_$${gtid}.zip" gtstore/bin/.gitignore && \
	echo "Wrote ../project_4_$${gtid}.zip"

.PHONY: build clean submission
