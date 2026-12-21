# Project 3 Submission

### 1. General Rule

* Submit through **Gradescope** only. Other types of submission will not be
  accepted, e.g. email.

* There are two separate Gradescope assignments:
    - **Code**: a zip file, `project_3_GTUser.zip`.
    - **Report**: a PDF, `project_3_GTUser.pdf`. No specific format is
      required; the ACM template (`acmart.cls`), available on Overleaf, is
      suggested if you'd like one.

* **If you work in a pair**, one of you submits both assignments and adds the
  other as a group member on Gradescope.

* The zip must contain only the **gtfs** directory.
    - The autograder builds your code with the provided `Makefile`,
      `tests/Makefile` and `run.sh`, and only uses `src/gtfs.hpp` and
      `src/gtfs.cpp`. Do not add other source files.
    - Verify that your code compiles and runs on the VM cluster with
      `./run.sh 0`.
    - Run `make submission` from inside `gtfs/` to build the zip: it cleans
      the tree and packages a zip for you, so no binaries, build artifacts or
      test files end up in the archive. It prompts for your GT username to
      name the file, purely for your own bookkeeping — Gradescope identifies
      your submission by your account, not the filename.

### 2. Late Policy

A penalty of 10% per day will be applied for late submissions, up to 2 days.
For instance, if your score is 90 with a two-day late submission, your final
score would be 90 x 0.8 = 72.

Submissions received more than 2 days late will receive no credit.
