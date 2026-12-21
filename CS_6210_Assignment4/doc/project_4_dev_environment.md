# Development Environment

This page explains how to set up your machine to build GTStore. It also
explains how the autograder builds your code.

To build GTStore, you need the tools in this table. The autograder, the VM
cluster and our devcontainer (in `.devcontainer/`) have these versions:

| Tool | Version |
|---|---|
| Ubuntu | 22.04 |
| g++ | 11 |
| CMake | 3.22 |
| gRPC (includes protobuf) | 1.85.1, in `/opt/grpc` |

Two files define these tools:

* `.devcontainer/apt-packages.txt` lists the Ubuntu packages.
* `.devcontainer/install-grpc.sh` builds gRPC from source and installs it.

The autograder uses the same two files.

Building gRPC takes about 30 minutes on 4 cores (we measured 1789 s on
Ubuntu 22.04). It needs about 2 GB of free disk space. You do this only once.

## 1. Setup

Choose one of these options.

**VS Code devcontainer (recommended).**

1. Install Docker and the VS Code extension "Dev Containers".
2. Open the repository in VS Code.
3. Run the command **Dev Containers: Reopen in Container**.

The first start builds the container image. This includes gRPC, so it takes
about 30 minutes. Later starts use the same image and are fast. The container
has the C/C++ and CMake Tools extensions, set up for `gtstore/`.

**Docker without VS Code.** Run these commands in the repository root:

```sh
docker build -t gtstore-dev .devcontainer
docker run --rm -it -v "$PWD":/work -w /work/gtstore gtstore-dev bash
```

Then build inside the container (section 2). The container uses the
repository folder on your machine, so your files stay on your machine.

**Ubuntu 22.04 or WSL.** Use Ubuntu 22.04, or WSL with Ubuntu 22.04
(`wsl --install -d Ubuntu-22.04`). Run these commands in the repository root.
They install the packages and build gRPC into `/opt/grpc`:

```sh
sudo apt-get update
grep -v '^#' .devcontainer/apt-packages.txt | xargs sudo apt-get install -y
sudo sh .devcontainer/install-grpc.sh
```

**Other Linux or macOS.**

1. Install a C++17 compiler, CMake 3.22 or newer, and git.
2. Run `sudo sh .devcontainer/install-grpc.sh`.

Without `sudo`, give the script a folder you own, and give the same folder to
CMake:

```sh
sh .devcontainer/install-grpc.sh "$HOME/grpc"
cmake -S . -B build -DCMAKE_PREFIX_PATH="$HOME/grpc"
```

We test `install-grpc.sh` only on Ubuntu 22.04. A gRPC from Homebrew or from
your Linux distribution also works, but it has a different version (see
section 3).

**VM cluster.** The advos machines have gRPC in `/opt/grpc`. Use them to run
your experiments. Do not use them for development. See the
[VM user guide](./vm_userguide.md).

## 2. Building

Run these commands in `gtstore/`:

| Command | What it does |
|---|---|
| `make build` (or `make`) | Runs CMake in `build/`. The programs go to `bin/`. |
| `make clean` | Deletes `build/` and the programs in `bin/`. |
| `make submission` | Runs `make clean`, then creates `../project_4_<username>.zip`. See [Submission](./project_4_submission.md). |

The `Makefile` only runs CMake. To change the build, edit `CMakeLists.txt`:

* **Protocol files.** Put your `.proto` files in `gtstore/proto/`. For each
  file `proto/<name>.proto`, CMake creates `<name>.pb.h`, `<name>.pb.cc`,
  `<name>.grpc.pb.h` and `<name>.grpc.pb.cc` in `build/gen/`. Include them
  with `#include "<name>.grpc.pb.h"`. Every program links them and gRPC.
* **Source files.** Add new `.cpp` files to the `add_executable` lists in
  `CMakeLists.txt`, below the line `TODO: add your files here`.
* **Output.** The programs must stay in `gtstore/bin/`. `start_service` and
  the autograder run them from there.

## 3. How CMake finds gRPC

`cmake/grpc.cmake` finds gRPC. You do not need to change this file. It tries
three ways, in this order, and prints the way it used.

1. **CMake package.** gRPC in `/opt/grpc`, in a folder in
   `CMAKE_PREFIX_PATH`, or from Homebrew or vcpkg.
2. **pkg-config.** gRPC from your Linux distribution's packages.
3. **Download.** If CMake finds no gRPC, it downloads gRPC 1.85.1 and builds
   it in `build/`. This takes about 35 minutes on 4 cores (we measured
   2190 s) and 1.8 GB of disk space. `make clean` deletes it, and the next
   build downloads it again. Use an option from section 1 instead. To turn
   the download off, run `cmake -S . -B build -DGTSTORE_FETCH_GRPC=OFF`.

If CMake finds a gRPC version other than 1.85.1, it prints a warning. Other
versions can have a different API. Build your code in the devcontainer before
you submit.

## 4. How the autograder builds

The autograder uses Ubuntu 22.04. It installs `.devcontainer/apt-packages.txt`
and builds gRPC with `.devcontainer/install-grpc.sh`. Then it runs these
commands in your `gtstore/`:

```sh
cmake -S . -B build -DGTSTORE_FETCH_GRPC=OFF -DFETCHCONTENT_FULLY_DISCONNECTED=ON
cmake --build build -j4
```

* It does not use your `Makefile`.
* It never downloads gRPC.
* The build must finish in 10 minutes or less.
* If the build fails, the `submission_format` test shows the last lines of
  the build output. You see this test right after you submit.

## 5. Troubleshooting

* **`gRPC not found through find_package or pkg-config`.** gRPC is not
  installed, and the download is off. Use an option from section 1.
* **Warning `Building with gRPC <version>`.** CMake found a gRPC version other
  than 1.85.1. Build in the devcontainer before you submit.
* **Errors after you change machines or gRPC installs.** `build/` remembers
  the old paths. Run `make clean`.
* **Files owned by root on a Linux machine.** The container runs as root.
  Files it creates in your repository belong to root. Run `make clean` in the
  container, or run `sudo chown -R "$USER" .` on your machine.
