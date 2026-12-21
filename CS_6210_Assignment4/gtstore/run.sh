#!/bin/bash
# Example: build, start a 2-node service, and run the test app against it.

make clean
make build || exit 1

./start_service --nodes 2 --rep 1 &
SERVICE=$!
sleep 5

# Usage: ./bin/test_app <test> <client_id>
./bin/test_app single_set_get 1 &
C1=$!
./bin/test_app single_set_get 2 &
C2=$!
./bin/test_app single_set_get 3
wait $C1 $C2

kill $SERVICE
