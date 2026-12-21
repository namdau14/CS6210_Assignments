# Project 4: GT Store

## 0. Reminder

- You may work in a pair on this project.
- Test your program on the [VM cluster](./vm_userguide.md) before you
  [submit](./project_4_submission.md).

## 1. Introduction

In this project you will implement GTStore, a distributed key-value store whose
nodes communicate through network calls. GTStore has one centralized manager
and multiple storage (data) nodes. A driver application performs gets and puts
on key-value pairs while storage nodes are killed, and the service must recover
from those failures.

### System Components

1. **GTStore**
   1. **Centralized manager**: one user-space process handles all control-path
      decisions of the key-value store. Its tasks include, but are not limited
      to:
      1. Membership management.
      2. Load balancing of clients across replica nodes.
      3. Index management. For example, clients may (but need not) contact the
         manager on initialization to find out which storage nodes to send
         their requests to.

   2. **Storage nodes**: N user-space processes act as the storage nodes. Each
      keeps the key-value pairs it is responsible for in memory. These
      processes are the actual key-value store.

2. **Driver application**: a process that [interacts with GTStore](./project_4_test_report.md).
   In a typical interaction, the application
   1. reads the latest version of an object,
   2. mutates it, and
   3. stores it back.

3. **Client library**: driver applications interact with the key-value store
   through a simple programming interface. The base API is:
   1. `init()`: initialize the client session with the manager and any other
      control-path operations.
   2. `put(key, value)`
   3. `get(key)`
   4. `finalize()`: control-path cleanup (some designs may not need any; we do
      not require a specific behavior).

A key is at most `20` bytes and a value at most `1000` bytes
(`MAX_KEY_BYTE_PER_REQUEST` and `MAX_VALUE_BYTE_PER_REQUEST` in `gtstore.hpp`).

## 2. Project Details

### Design Principles

1. **Data Partitioning**
   GTStore aims to be a highly scalable key-value store, so storing all the
   data on a single node will not work. Ideally, the system serves a number of
   client requests that grows in proportion to the hardware we provision (the
   number of storage nodes). A data partitioning scheme divides the
   responsibility for the data across the storage nodes. In this section you
   will design and implement:
   1. A data partitioning scheme that partitions incoming data across the
      storage nodes.
   2. An insert/lookup algorithm or protocol for that partitioning scheme.
   3. A discussion of the pros and cons of your design.

2. **Data Replication**
   GTStore keeps K replicas of every stored object. Replication increases
   fault tolerance and, under some consistency schemes, availability. In this
   section you will design and implement:
   1. A data replication mechanism for GTStore.
   2. A clear description of the replication protocol (the sequence of events)
      during insert and lookup.
   3. How your replication mechanism works together with your partitioning
      scheme, e.g. when the node holding the primary replica fails.

3. **Data Consistency**
   The consistency scheme plays a major role in the availability of any data
   store. Immediate (synchronous) replication is fine, and it is the
   recommended way to get the behavior the [tests](./project_4_test_report.md)
   expect. For instance, your consistency protocol may guarantee that:
   1. An inserted object is stored on K nodes (the replication factor) within
      a bounded time.
   2. A read always returns the latest version of the requested object.

## 3. Implementation

We provide a very basic code skeleton in `gtstore/` as a usage example. You
may change the classes and function signatures in the given `.hpp`/`.cpp`
files, add files, and change `CMakeLists.txt`. To install gRPC and build the
project, see [Development environment](./project_4_dev_environment.md).

* Implement in C/C++.
* Model each node of the distributed system as a separate process on a single
  machine.
* Nodes must communicate through network calls only: no shared memory and no
  files, so that GTStore would also work when deployed across many machines.
* You may use sockets.
* You may also use a Remote Procedure Call (RPC) framework; see the
  [references](#5-reference). An RPC framework mostly saves you the message
  buffer management (sending and receiving the key-value pairs); you still
  have to orchestrate the distributed interactions among clients and servers
  yourself.
* Do not use any other third-party library without explicit permission.

### Interface

The autograder uses only the commands in this section. It builds your code,
starts your service and runs your client. Your commands must work exactly as
described here. All other design choices are yours.

**Building**

The autograder runs these two commands in `gtstore/`:

```sh
cmake -S . -B build -DGTSTORE_FETCH_GRPC=OFF -DFETCHCONTENT_FULLY_DISCONNECTED=ON
cmake --build build -j4
```

* After the build, the programs must be in `gtstore/bin/`. The skeleton's
  `CMakeLists.txt` already does this.
* gRPC 1.85.1 is installed in `/opt/grpc` (see [RPC options](#5-reference)).
  The build cannot download anything.
* The build must finish in 10 minutes or less.
* The autograder does not use your `Makefile`. The `Makefile` is only for you
  (`make build`, `make submission`).

**Starting the service**: `./start_service --nodes N --rep K`

* `start_service` starts one manager and `N` storage nodes. Each node is a
  separate process.
* `K` is the number of copies of each key (the replication factor).
  `1 <= K <= N <= 7`.
* `start_service` can be a script, like in the skeleton, or a program.
* For each storage node, print one line on stdout: `storage <server_id> <pid>`.
  * `<server_id>` is the name your client prints for this node.
  * `<pid>` is the process ID of this node.
* When the service can answer requests, print one line: `ready`. Print it
  within 30 seconds.
* After `ready`, keep running. Do not exit until the autograder kills the
  service.
* The autograder ignores all other lines on stdout. Print your logs to stderr.
* Start all `N` storage nodes at the same time. Do not wait for one node to
  join before you start the next one. Your manager and storage nodes must
  work when many nodes join at the same time.
* All processes must stay in the process group of `start_service`. Do not
  daemonize and do not call `setsid`. The autograder stops the service by
  killing this process group.
* Only one service runs at a time. You can use fixed ports on `localhost`.
* The autograder starts a new service right after it kills the previous one.
  Your processes must be able to use the same ports again immediately. gRPC
  already does this. With plain sockets, set `SO_REUSEADDR`.

**Client**: `./bin/client`

* `./bin/client --put <key> --val <value>` stores the value and prints
  `OK, <server_id>`. `<server_id>` is the primary storage node for this
  write.
* `./bin/client --get <key>` prints `<key>, <value>, <server_id>`.
  `<server_id>` is the storage node that returned the value.
* The result must be the last line on stdout. Print logs to stderr.
* Many `./bin/client` processes can run at the same time. They can use the
  same key.
* Exit status: 0 on success. Not 0 for a `get` of a key that was never stored.
* Keys and values contain only letters, digits, `_` and `-`. Their sizes are
  within the limits in section 1.
* Each command must finish in 10 seconds or less. This includes commands
  right after a storage node fails. Then the client must stop waiting for the
  failed node, ask the manager for the current list of nodes, and try again.

A server id is any text without spaces or commas, for example
`localhost:8560` or `server3`. The client must print the same ids that
`start_service` printed.

**Correctness**

Your service must follow these rules. The autograder checks them. Some of its
tests are hidden until grades are published.

* A `get` returns the value of the last `put` of that key. This is also true
  when many clients run at the same time.
* If two clients `put` the same key at the same time, all copies of the key
  must end up with the same value: one of the two values.
* Storage nodes can fail (`kill -9`), only between client commands. At most
  `K - 1` storage nodes fail at the same time. The manager does not fail.
  After a failure, every key keeps the value of its last `put`, and new
  `put`s work.
* A storage node that is alive can be slow to answer when many clients run at
  the same time. Do not treat a node as failed unless it has not answered for
  at least 1 second.
* After a failure, your service must make new copies, so that every key again
  has `K` copies (or one copy on each live node, if fewer than `K` are left).
  Then more nodes can fail, so in total more than `K` nodes can fail. Before
  the next failure, the autograder runs client commands and waits at least 5
  seconds.
* The keys are spread evenly over the storage nodes.

## 4. Report & Deliverables

Your report is as important as your code. Describe your design choices and
functionality in detail, with screenshots of the relevant log messages for
each piece of functionality. Address the questions in
[section 2](#2-project-details) and [section 3](#3-implementation) in this
structure:

* **System Components**
  * GTStore centralized manager.
  * GTStore storage node.
  * Client API calls (one by one) and the client driver.

* **Design Principles**
  * Data partitioning
  * Data replication
  * Data consistency

* **Design Tradeoffs**
  We often have to trade one property of a system for another. Describe one
  interesting property of your data store, e.g. very fast responses or linear
  scalability, and how that design decision affects the rest of the system or
  a particular aspect of it, such as lower throughput or more storage for
  replicas.

* **Implementation Issues**
  Describe any restrictions or faults of your current implementation, if any.

* **Performance Tests and Graphs**: run the
  [throughput and load balance tests and create the graphs](./project_4_test_report.md#performance-tests).
  Explain the results using your design.

**Report page limit:** 6 pages maximum (excluding graphs).

## 5. Reference

Read the following paper, available in `canvas/files/papers/`:

* [Dynamo: Amazon's Highly Available Key-value Store](https://dl.acm.org/doi/10.1145/1323293.1294281).
  Neither your design nor your report needs to reference it.

**RPC options**: we recommend gRPC. Take some time to learn it before you
start. The autograder, the VM cluster and our devcontainer all have gRPC
1.85.1 in `/opt/grpc`. The script `.devcontainer/install-grpc.sh` installs
it. To install the same version on your own machine, see
[Development environment](./project_4_dev_environment.md).

* [gRPC C++ basics tutorial](https://grpc.io/docs/languages/cpp/basics/)
* [gRPC demo](https://github.com/danieldzahka/gRPC_Demo)

## 6. Rubric

For your convenience, we are sharing the project rubric. It might be subject to change, and any updates will be announced in advance.

Code is graded by the autograder on Gradescope; the report is graded by the TAs.

| Item | Graded in | Full Points |
|---|---|---:|
| Submission: attempted, with the correct submission format, builds, follows the [interface](#interface) | Code | 5 |
| Tests 1-2: basic single- and multi-server get/put | Code | 10 |
| Tests 3-4 and hidden failure tests: availability through node failures | Code | 20 |
| Load balance across storage nodes | Code | 5 |
| Design: data partitioning | Report | 5 |
| Design: data replication | Report | 5 |
| Design: data consistency | Report | 5 |
| Design tradeoff discussion | Report | 5 |
| Implementation (with details): GTStore centralized manager | Report | 7 |
| Implementation (with details): GTStore storage node | Report | 7 |
| Implementation (with details): client API calls and client driver | Report | 6 |
| Performance test: throughput (test code, results, plot, and explanation) | Report | 10 |
| Performance test: load balance (test code, results, histogram, and explanation) | Report | 10 |
| **Total** | | **100** |
