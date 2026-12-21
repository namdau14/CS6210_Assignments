# Project 4 Tests and Report

Your service and client driver must handle the test sequences below. The
autograder runs Tests 1-4 (and hidden variations of them) through the
[interface](./project_4_description.md#interface): `./start_service` and
`./bin/client`, from inside `gtstore/`. The performance tests are graded from
your report.

## Starting the Service

```shell
./start_service --nodes 3 --rep 2
storage localhost:8560 41237
storage localhost:8561 41238
storage localhost:8562 41239
ready
```

The server ids (`localhost:8560`, ...) and PIDs above are only an example.
To fail a storage node, kill its PID: `kill -9 41238`.

## Client Driver

Write a client driver program that connects to the service and performs a
single GET or PUT:

```shell
./bin/client --put <key> --val <value>
OK, <server_id>

./bin/client --get <key>
<key>, <value>, <server_id>
```

Keys and values are strings without spaces; see the
[interface](./project_4_description.md#interface) for the exact rules. You
will use this program to step through the failure scenarios below.

## Test 1: Basic Single-Server GET/PUT

Store, retrieve, and overwrite key-value pairs.

```shell
./start_service --nodes 1 --rep 1

./bin/client --put key1 --val value1
OK, server1

./bin/client --get key1
key1, value1, server1

./bin/client --put key1 --val value2
OK, server1

./bin/client --put key2 --val value3
OK, server1

./bin/client --put key3 --val value4
OK, server1

./bin/client --get key1
key1, value2, server1

./bin/client --get key2
key2, value3, server1

./bin/client --get key3
key3, value4, server1
```

## Test 2: Basic Multi-Server GET/PUT

The same trace as Test 1, with multiple storage nodes. The hashed key space
should be distributed across the nodes, so the keys should not all go to the
same server. The server ids in the output must be self-consistent.

```shell
./start_service --nodes 5 --rep 3

./bin/client --put key1 --val value1
OK, server...

./bin/client --get key1
key1, value1, server...

./bin/client --put key1 --val value2
OK, server...

./bin/client --put key2 --val value3
OK, server...

./bin/client --put key3 --val value4
OK, server...

./bin/client --get key1
key1, value2, server...

./bin/client --get key2
key2, value3, server...

./bin/client --get key3
key3, value4, server...
```

## Handling Node Failure

The service handles a node failure as follows:

1. A storage node is killed with `kill -9 <pid>`.
2. The manager detects the failure and reorganizes the service: the keys the
   failed node was the primary for are taken over by other node(s).
3. A client's view of the servers is now out of date. If a client contacts the
   failed node, the request times out, the client asks the manager for a new
   view, and it re-sends the request.

## Test 3: Availability Through a Single Node Failure

```shell
./start_service --nodes 3 --rep 2

./bin/client --put key1 --val value1
OK, serverX
./bin/client --put key1 --val newvalue1
OK, serverX

# Put more keys until 3 of them are mapped to serverX

# kill serverX

./bin/client --get key1
key1, newvalue1, server...

# Get the other keys that were mapped to serverX: they are now served by
# other nodes, with the same values.
```

There are different ways to redistribute keys after a failure, so your output
may differ; it only needs to be self-consistent, and the latest version of
every key must be returned.

## Test 4: Availability Through Multiple Node Failures

```shell
./start_service --nodes 7 --rep 3

# Put around 20 keys, so that they are split across at least 4-5 servers.
# Overwrite at least 3 of them.
# Kill 2 servers.
# Get every key again: the most recent value of each must be returned.
```

Because this test has many operations, you may find it easier to script it
(the autograder does the same).

## Performance Tests

Write a separate client program (the skeleton's `src/test_app.cpp` is a
starting point) that runs the following benchmarks. Include the test code,
the results, and the graphs in your report. Explain each result using your
design.

### Throughput

Perform 200k operations (a 50/50 read/write mix) on 7 nodes, with 1, 3, and
5 replicas. Plot the throughput (ops/s) against the number of replicas in a
bar chart.

### Load Balance

Perform 100k inserts on 7 nodes with 1 replica, then plot a histogram of the
number of keys per node id, to show that the key space is balanced across the
nodes.
