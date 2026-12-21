# VM Cluster

The course has five shared machines for your experiments. Use them to run
your performance tests. Do not use them to develop or debug your code.
Develop on your own machine (see
[Development environment](./project_4_dev_environment.md)).

## Connecting

1. Connect to the GT VPN.
2. Connect with `ssh`. Use your GT username and password.

```sh
ssh gburdell3@advos-03.cc.gatech.edu
```

The machines are `advos-01.cc.gatech.edu` to `advos-05.cc.gatech.edu`. You can
use any of them.

## Installed software

All machines have the same tools as the autograder: Ubuntu 22.04, g++ 11,
CMake 3.22, and gRPC 1.85.1 in `/opt/grpc`.

## Rules

* **Files.** Each machine has its own disk. To use a different machine, copy
  your files to it.
* **Load.** Other students use the same machines. If many people use one
  machine, your results can be wrong. Before you run a test, check the load
  with `who` and `top`. If a machine is busy, use another one.
* **Clean up.** When you finish, stop all your processes. Delete large files
  that you do not need.
