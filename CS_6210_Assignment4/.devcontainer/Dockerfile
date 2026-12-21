# Development environment with the autograder's toolchain: Ubuntu 22.04, the
# packages in apt-packages.txt, and gRPC built from source into /opt/grpc.
# See doc/project_4_dev_environment.md.
FROM ubuntu:22.04

COPY apt-packages.txt install-grpc.sh /tmp/
RUN apt-get update \
 && grep -v '^#' /tmp/apt-packages.txt \
    | DEBIAN_FRONTEND=noninteractive xargs apt-get install -y --no-install-recommends \
 && DEBIAN_FRONTEND=noninteractive apt-get install -y --no-install-recommends gdb \
 && rm -rf /var/lib/apt/lists/*
RUN sh /tmp/install-grpc.sh /opt/grpc
