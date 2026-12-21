# Project 3: GT File System

## 0. Reminder

- Start working on this project as early as possible.
- Write code by yourself and be honest. You can form a team of up to 2 people for this project.
- Ask questions through Piazza or come to office hours.
- Test your program on the [VM cluster](./vm_userguide.md) before packaging and [submitting](./project_3_submission.md) it.

## 1. Introduction

To get full score, you need to finish the program, pass the test cases, and write a complete report.

The implementation details are listed in [section 2](#2-implementation),
the test cases in [section 3](#3-test-cases),
and the report requirements in [section 4](#4-report).

This project has two **extra credit** parts:

- Additional API calls (10 points)
- Creative test cases (5 points)

You can therefore get at most **115** points. Details are in [section 5](#5-extra-credit),
and the rubric is in [section 6](#6-rubric).

### File System Description

The file system keeps track of changes made to the files in one directory
through in-memory and on-disk logs, as described in the [LRVM paper](https://dl.acm.org/doi/abs/10.1145/168619.168631).
Files are mapped to virtual memory segments.
Multiple processes can access the directory,
but the file system must not allow concurrent operations on the same file (see [Semantics](#semantics)).
The file system does not need to support multiple or nested directories:
you can assume all files are in a single directory.
Internally, the file system can use existing file operations (`open`, `mmap`, `close`, `fsync`, etc.),
but it must wrap them to provide persistence and crash recovery through the recoverable virtual memory mechanisms.
The API calls below describe this in more detail.

#### Additional Readings

1. M. Satyanarayanan, Henry H. Mashburn, Puneet Kumar, David C. Steere, and James J. Kistler,
   [Lightweight recoverable virtual memory](https://dl.acm.org/doi/abs/10.1145/168619.168631).
   SOSP'93 (1993).
2. M. Satyanarayanan, J.J. Kistler, P. Kumar, M.E. Okasaki, E.H. Siegel, and D.C. Steere,
   [Coda: A Highly Available File System for a Distributed Workstation Environment](https://ieeexplore.ieee.org/document/54838),
   IEEE Transactions on Computers (1990).

### API Calls

You are given a code skeleton that declares the data structures
and API calls you need to implement,
and a test program that uses the API.

#### Data Structures

- `gtfs_t`: represents a GT File System (GTFS) instance.
- `file_t`: represents a file.
- `write_t`: represents a write operation.
- `do_verbose`: flag that enables detailed printing of the file system's operations.

#### File System Operations

```c
gtfs_t* gtfs_init(string directory, int verbose_flag)
```

Creates a new GTFS instance in the specified directory
and initializes any metadata the file system needs.
The directory must already exist: if it does not, `gtfs_init` fails and creates nothing.
It may already hold files your GTFS did not create (the public tests run in `tests/`, next to `test.cpp`):
leave them untouched. The tests never use their names as GTFS file names.
If the directory is already initialized, returns its existing representation.
A process may call `gtfs_init` on the same directory more than once.
Calling `gtfs_init` on a directory left behind by a crashed process must recover
it: every write that was synced before the crash is visible afterwards.

On success returns the directory representation, else `NULL`.

```c
int gtfs_clean(gtfs_t* gtfs)
```

Reduces the size of the file system logs
by applying and persisting the logged changes to the files in the directory.
After `gtfs_clean` returns, the total size of the files returned by `gtfs_log_files` must be smaller than before the call
(if the logs held any record), and all synced data must still be readable.

On success returns `0`, else `-1`.

```c
vector<string> gtfs_log_files(gtfs_t* gtfs)
```

Returns the paths of **every** file your GTFS uses as an on-disk log, whether you use one log for the whole directory or one per file.
The tests use it to check that your logs are truncated; it is not part of the report. The requirements:

- Every path is a regular file inside the GTFS directory, and none of them is one of the GTFS files themselves.
- Two calls with no other GTFS call in between return the same paths. The list may change as files are opened, written, cleaned or removed (e.g. with one log per file).
- After a write is synced, its data is stored in one of these files, as written, until it is cleaned.
- No other file outside this list holds logged data.

#### File Operations

```c
file_t* gtfs_open_file(gtfs_t* gtfs, string filename, int file_length)
```

A file name is valid if it is 1 to `MAX_FILENAME_LEN` (200) characters long, contains no `/`, is not `.` or `..`,
and does not end in `.gtfs_log`. `gtfs_open_file` rejects any other name.

Any valid name can be a GTFS file, including names like `.hidden`, `foo.log` or `gtfs_log`.
So the files your GTFS keeps for itself (logs, metadata) need names that no valid GTFS file can have:
for example, end them in `.gtfs_log`.

`file_length` must not be negative; `0` is valid and creates an empty file.

A directory can hold at most `MAX_NUM_FILES_PER_DIR` (1024) GTFS files:
only files created with `gtfs_open_file` and not yet removed count, while your logs and metadata files do not.
Opening a new file when the directory already holds 1024 files fails;
opening a file that already exists still succeeds.

If a file with this name does not exist in the directory,
create the file and the **corresponding memory segment** with length `file_length`.
If the file exists but is shorter than `file_length`, extend it.
If `file_length` is smaller than the existing file length, the operation is not permitted, because it would lose data.
If the file exists, the most up-to-date version of its contents must be available.

A file can be open in only one place at a time.
Opening a file that is already open, in another process or in the same process, fails.

On success returns the new or existing file representation, else `NULL`.

```c
int gtfs_close_file(gtfs_t* gtfs, file_t* fl)
```

Closes the file and updates the file system metadata.
Writes that were not synced before the close are discarded.
The `file_t` stays valid after the close, so it can be passed to `gtfs_remove_file`.

On success returns `0`, else `-1`.

```c
int gtfs_remove_file(gtfs_t* gtfs, file_t* fl)
```

Removes the file and updates the file system metadata.
This operation is not permitted on a file that is open, in this process or in another one,
or on a file that was already removed.
Opening a file with the same name afterwards creates a new, empty file.

On success returns `0`, else `-1`.

```c
char* gtfs_read_file(gtfs_t* gtfs, file_t* fl, int offset, int length)
```

Returns a pointer to the most recent data of an open file, from `offset` up to
`offset+length`, followed by a terminating `'\0'`.
The most recent data includes writes that are not synced yet.
If nothing was written at that offset,
returns a pointer to an empty string `""`.
A read outside the file (negative `offset` or `length`, or `offset+length` larger than the file length) fails.
A read of length `0` inside the file, including at `offset` equal to the file length, is valid and returns `""`.

On success returns a pointer to the data read, else `NULL`.

```c
write_t* gtfs_write_file(gtfs_t* gtfs, file_t* fl, int offset, int length, const char* data)
```

Starts a write of `data` into an open file at `offset`
and updates the in-memory metadata,
so that the unmodified file contents can be restored after a crash.
A write outside the file (same rule as for reads) fails; a write of length `0` inside the file is valid.
The write uses exactly the first `length` bytes of `data`:
the buffer may be longer, and it need not end in `'\0'`.
The call copies `data`: the caller may reuse or free its buffer as soon as the call returns.

On success returns a pointer to the write operation,
so that it can later be synced or aborted, else `NULL`.

```c
int gtfs_sync_write_file(write_t* write_id)
```

Finalizes the write started by the corresponding `gtfs_write_file()` call.
It must persist enough information to disk
that the data can be restored after the program crashes.

On success returns the number of data bytes written, not counting any metadata in your logs
(`0` for a write of length `0`), else `-1`.

```c
int gtfs_abort_write_file(write_t* write_id)
```

Restores the file contents to what they were before the `gtfs_write_file()` call.

On success returns `0`, else `-1`.

### Semantics

The tests rely on the following rules.

**Concurrency.** The scope of this project is concurrent **processes**:
several processes can use the same directory at the same time, and a file can be open in only one of them.
Multithreading is out of scope; do not spend time on it.

**Operations on closed files.** `gtfs_read_file` and `gtfs_write_file` on a closed file return `NULL`,
and `gtfs_close_file` on a closed file returns `-1`.
`gtfs_remove_file` on an open file returns `-1`.

**Invalid arguments.** Every call given a `NULL` `gtfs_t*`, `file_t*` or `write_t*` returns its failure value
(`NULL` or `-1`) and changes nothing; it must not crash.

**Pending writes.** A write is pending from `gtfs_write_file` until it is synced, aborted, or the file is closed.
Only a pending write can be synced or aborted:
`gtfs_sync_write_file` and `gtfs_abort_write_file` on a write that is no longer pending
(already synced or aborted, or its file was closed) return `-1`.
Pending writes are never made persistent by anything other than a sync: not by `gtfs_clean`, and not by `gtfs_close_file`.

The pending writes of a file are ordered by when they were started:

- Syncing a write also syncs every earlier pending write of the same file.
- Aborting a write also aborts every later pending write of the same file.

Each file has its own order: syncing or aborting a write never affects the pending writes of another file.

Example 1, writes to the same offset:

```c
a = gtfs_write_file(gtfs, fl, 0, 5, "AAAAA");
b = gtfs_write_file(gtfs, fl, 0, 5, "BBBBB");
c = gtfs_write_file(gtfs, fl, 0, 3, "CCC");
gtfs_abort_write_file(b);   // aborts b and c
// the file now reads "AAAAA": only a remains
```

Example 2, syncing a later write:

```c
w1 = gtfs_write_file(gtfs, fl, 0, 3, "AAA");
w2 = gtfs_write_file(gtfs, fl, 0, 3, "BBB");
w3 = gtfs_write_file(gtfs, fl, 0, 3, "CCC");
gtfs_sync_write_file(w2);   // syncs w1 and w2
gtfs_abort_write_file(w1);  // returns -1: w1 is already synced
// reading the file in this process returns "CCC" (w3 is still pending)
// after a crash or a close, the file reads "BBB"
```

**Sizes.** Files and single writes can be large; the tests use files of up to 1 MB.

**Crashes.** A crash is the process terminating at any point, e.g. through `abort()`.
After a crash, a process that calls `gtfs_init` and opens the file must see exactly the writes that were synced before the crash.

## 2. Implementation

We've provided a code skeleton that you need to fill in with the functionality above
and all necessary checks. The directory `./gtfs` contains:

- `src/gtfs.hpp`: the declarations of the API calls above and any additional functions.
- `src/gtfs.cpp`: the implementation of the API and any additional functions.
- `Makefile`: do not modify.
- `tests/Makefile`: do not modify.
- `tests/test.cpp`: the existing tests.
- `run.sh`: do not modify.

### Instructions

- Do not create additional `.{hpp,cpp}` files: put any additional functions and data structures in `gtfs.{hpp,cpp}`.
- The code is already a mix of C and C++. Feel free to use any C++ data structures,
  as long as your code compiles as-is with `g++ -std=c++17` on the class servers and on the autograder.
- You cannot modify the given APIs, and you must keep their return values.
- The tests create the GTFS directory under `./tests`, so all created files are located there.
  You can assume that the files read and written are **text** files.
- If you implement more tests,
  add them to the existing test file `test.cpp` and follow its **PASS/FAIL** mechanism.

## 3. Test Cases

We've provided a script that compiles your code and runs the given tests:

```
// Enable verbose mode, print all actions taken in the file system
(./gtfs) $ ./run.sh 1

// Disable verbose mode, have a clear screen
(./gtfs) $ ./run.sh 0
```

The given tests only check the minimal functionality of the file system and show how the API fits together.
Your code needs to pass all of them to receive their points.
The autograder also runs hidden tests that check the full expected functionality,
e.g. error checks following the semantics above, crash recovery, and operation by multiple processes.
To emulate a crash, call `abort()` in a forked process
and check from the parent process that recovery succeeds (similar to the existing tests).

## 4. Report

Your report needs to address the following:

- Your logging design: what data you log, when, and how the logs are used across the given APIs.
- How your file system provides
  - data persistence,
  - crash recovery,
  - good performance when reading and writing files.
- Any additional data structures used to store the file system's metadata,
  and how you keep them consistent when several processes access them.
- High-level implementation details, in bullet points, of each of the nine API calls
  `gtfs_init`, `gtfs_clean`, `gtfs_open_file`, `gtfs_close_file`, `gtfs_remove_file`,
  `gtfs_read_file`, `gtfs_write_file`, `gtfs_sync_write_file` and `gtfs_abort_write_file`
  (not `gtfs_log_files`; the two extra credit calls are graded separately).
- If your code doesn't pass one of the existing tests, why do you think that happens?
- Did you implement any additional tests? If so, describe them.

**Report page limit:** 5 pages maximum, plus 1 page if attempting Extra Credit.

## 5. Extra Credit

### Additional API Calls (10 points)

Implement the following two API calls and describe them in your report.
The autograder tests them with hidden tests.

```c
int gtfs_clean_n_bytes(gtfs_t* gtfs, int bytes)
```

Similar to `gtfs_clean`,
but it cleans only the given number of bytes instead of the entire length of the redo records.
`bytes` counts bytes of your logs, including metadata.
If `bytes` covers all of the logs, the call is a complete `gtfs_clean`.
It simulates a crash partway through applying the redo log to the original files:
after a crash following `gtfs_clean_n_bytes`, recovery must still yield every synced write in full.
The call returns, and the process may keep using the GTFS afterwards, including further calls to `gtfs_clean_n_bytes`.

On success returns `0`, else `-1`.

```c
int gtfs_sync_write_file_n_bytes(write_t* write_id, int bytes)
```

Similar to `gtfs_sync_write_file`: it syncs the same writes, but stops after writing `bytes` bytes to your logs, including metadata.
If `bytes` covers everything the sync writes, the call is a complete sync.
It simulates a crash partway through writing the redo log:
after a crash following a partial sync, the write is not visible, and every write synced earlier is intact.
After a partial sync, the process makes no other GTFS call before it crashes.

On success returns `0`, else `-1`.

### Creative Test Cases (5 points)

Beyond checking the correctness of your GTFS,
how does it behave in unusual file access situations?

Implement new tests in `test.cpp`, and explain in your report why they are interesting and whether your GTFS behaves as expected.

## 6. Rubric

For your convenience, we are sharing the project rubric. It might be subject to change, and any updates will be announced in advance.

Code is graded by the autograder on Gradescope; the report is graded by the TAs.

| Item | Graded in | Full Points |
|---|---|---:|
| Submission: attempted, with the correct submission format | Code | 5 |
| Validation against the public tests (3) | Code | 15 |
| Validation against the hidden tests | Code | 30 |
| Logging design (in-memory and on-disk logs) | Report | 8 |
| File system properties: data persistence | Report | 4 |
| File system properties: crash recovery | Report | 4 |
| File system properties: performance | Report | 4 |
| Description of the data structures that store metadata | Report | 3 |
| Implementation details of the 9 API calls listed in [section 4](#4-report), 3 points each | Report | 27 |
| **Total** | | **100** |
| (Extra Credit) Additional API calls: success against the hidden tests | Code | 6 |
| (Extra Credit) Additional API calls: implementation details | Report | 4 |
| (Extra Credit) Creative test cases | Report | 5 |
