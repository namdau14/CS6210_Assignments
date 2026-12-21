# Project 3 - GT File System

**Release Date: Oct 18**

**Due Date: Nov 8, 11:59 PM**

---

In this project you will build GTFS, a small file system that keeps your data
safe even when a program crashes. Following the ideas of Lightweight Recoverable
Virtual Memory (LRVM), GTFS records every change in a log before applying it, so
committed writes survive a crash and uncommitted ones can be rolled back. You
will implement the API declared in the provided code skeleton on top of ordinary
Linux files, and test it with crashes, aborts, and several processes sharing one
directory.

You may discuss ideas with other students in the class, but the project must be
done **by you and your teammate** only.
Copying others is NEVER allowed, for any reason.
Please refer to the Georgia Tech [honor code](https://www.honor.gatech.edu/).

* Clone the repo to get the source code
* [Project Description](./doc/project_3_description.md)
* [Project Submission](./doc/project_3_submission.md)
