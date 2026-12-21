# Project 4 Submission

### 1. General Rule

* Submit only through **Gradescope**. We do not accept other submissions,
  for example by email.

* There are two Gradescope assignments:
    - **Code**: a zip file, `project_4_GTUser.zip`.
    - **Report**: a PDF, `project_4_GTUser.pdf`. Any format is fine. If you
      want a template, you can use the ACM template (`acmart.cls`) on
      Overleaf. Follow the page limits in `project_4_description.md`.

* **If you work in a pair**, one person submits both assignments. This
  person adds the other person as a group member on Gradescope. Write in the
  report who did which part of the work.

* The zip must contain only the **gtstore** folder.
    - The autograder builds `gtstore/` with CMake. Then it uses only
      `./start_service` and `./bin/client`, as described in the
      [Interface section](./project_4_description.md#interface).
    - Before you submit, build the project from a clean copy in the
      [devcontainer](./project_4_dev_environment.md) or on the VM cluster.
    - Do not put programs, object files, `build/` or generated files in the
      zip.
    - To create the zip, run `make submission` in `gtstore/`. It runs
      `make clean`. Then it creates the zip without `build/` and without the
      files in `bin/`.
    - `make submission` asks for your GT username. It uses the username only
      in the file name. Gradescope knows who you are from your account.
    - Put all files that your build creates in `build/` or `bin/`. The
      skeleton's `CMakeLists.txt` already puts the code that `protoc` creates
      in `build/gen/`.

* Do not use third-party libraries other than gRPC and protobuf. To use
  another library, ask the instructor or the TAs first.

### 2. Late Policy

Late submissions lose 10% of the score per day, for up to 2 days. For
example, a score of 90 submitted two days late becomes 90 x 0.8 = 72.

Submissions more than 2 days late get 0 points.
