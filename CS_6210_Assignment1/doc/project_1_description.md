# Project 1 Description

**Due Date: Sep 20, 11:59 PM**

## 0. Reminder
- Start working on this project as early as possible.
- Write code by yourself and be honest.
- Ask questions through Piazza or come to office hours.
- Test program on [VM cluster](./vm_userguide.md) before compressing and [submitting](./project_1_submission.md) it.

## 1. Introduction
The goal of the project is to understand and implement a credit-based scheduler in a user-level threads library.
Please refer to the existing codebase and implement the credit scheduler design.

You can find general project overview slides on Canvas (under Files).
Please ignore the last slide that mentions the "Reference Piazza post." It's up to your design decision how you assign different amounts of tasks to each uthread.
To get full score, students will need to finish the program and write a complete report.
The implementation details are listed in [section 2](#2-implementation);
the report requirements are listed in [section 3](#3-report).
We also release the rubric in [section 5](#5-rubric).
Please note the essential disclaimers for this project in [section 6](#6-disclaimer).

### GTThreads Library

GTThreads is a user-level thread library. Some of the features of the library are as follows:

* Multi-Processor support

   The user-level threads (uthreads) are run on all the processors available on the system.

* Local runqueue

   Each CPU has its own runqueue. Uthreads are assigned to one of these runqueues at creation time. Part of the project may involve choosing a metric for that initial assignment, and/or balancing runqueues at run time.

* O(1) priority scheduler

   The library includes an O(1) priority scheduler: each kthread keeps a pair
of runqueues (active/expires) with priority and group bitmasks.
This machinery can be reused for the purpose of the credit scheduler.
In particular, look at `sched_find_best_uthread` (pick + queue swap),
`switch_runqueue`, and the runqueue bookkeeping in `gt_pq.c`
(`print_runq_stats` shows how to walk a runqueue; `gt_pq.h` ends with a
short example of picking the best uthread within a single group).


## 2. Implementation
There are three main components to implement: the credit scheduler, yield function, and load balancing.
These components should be configured via input arguments.
Enable three input arguments: (i) choosing the running scheduler, by flag `-s`, with option `0` for O(1) priority scheduler and `1` for credit scheduler. (ii) choosing to run load balancing or not, by flag `-lb`. (iii) enabling the `gt_yield` demonstration, by flag `-y`.

E.g., `$ ./bin/matrix -s 1 -lb` — this uses the credit scheduler with the load balancing mechanism.

 * We will test your program with the exact arguments mentioned above. Please make sure these arguments work with your `$ ./bin/matrix`.
 * Part of the grade is assigned automatically by parsing your program's output. The required lines and CSV files are specified in [Required Output Format](./output_format.txt) — follow it exactly.
 * Update `Makefile` and `README.txt` if you have special compile steps or instructions to run your program.

### 2.1. The Credit Scheduler
  - You should modify matrix multiplication first. In the original codebase, uthreads across CPUs run a single matrix multiplication by splitting the matrix into rows and columns. Students are asked to change this so that **each uthread works on its own matrix multiplication**.
  - The credit scheduler is a proportional fair share CPU scheduler built from the ground up to be work conserving on SMP hosts.
  - There are four different credit groups: **`{25, 50, 75, 100}`**. As a uthread runs, its credit is reduced by the used CPU cycles.
  - Please take a look at the following resources for more details of the credit scheduler:
    - [XenWiki for Credit Scheduler](http://wiki.xenproject.org/wiki/CreditScheduler)
    - [The introduction slides of Xen Credit CPU Scheduler](https://web.archive.org/web/20211019034445/http://www-archive.xenproject.org/files/summit_3/sched.pdf)
    - [Comparison of the Three CPU Schedulers in Xen](https://web.archive.org/web/20120714081759/http://www.xen.org/files/xensummit_4/3schedulers-xen-summit_Cherkosova.pdf)
  - To show the correctness, *students should print the queue of uthread credits* (exact line format: [Required Output Format](./output_format.txt)).



### 2.2. CPU Yield Function - `gt_yield`
  - When an uthread executes this function, it should yield the CPU to the scheduler, which then schedules the next thread (per its scheduling scheme).
  - On voluntary preemption by `gt_yield()`, the thread should be charged credits only for the actual CPU cycles used.
  - For this, students need to implement a library function for voluntary preemption `gt_yield()`.
  - `gt_yield` is a pluggable module: it must be enabled/disabled with the `-y` flag (e.g. `$ ./bin/matrix -s 1 -y`).
  - To show the correctness, *students should print credit before/after yield with the queue of uthread credits* (exact line format: [Required Output Format](./output_format.txt)).


### 2.3. Load Balancing
  - Load balancing across kthreads is done through the migration of uthreads between kthreads when there is an **idle** kthread.
  - Implement uthread migration if a kthread is idle (no uthread in the run queue).
  - To show the correctness, *students should print queue status after load balancing* (exact line format: [Required Output Format](./output_format.txt)).


## 3. Report

There is no specific style for the report, but the page limit, excluding references and appendices, is up to 6 pages.
Make sure to cover at least the following content:

  - Present your understanding of the GTThreads package, including the O(1) priority scheduler, with an overall flow chart as **Appendix A**.
  - Briefly present how the credit scheduler works; try to explain its basic algorithm and rules.
  - Sketch your design of the credit scheduler. Show how you implement it with the provided package.
  - Clearly show when your design adds or deducts credit, when it calls gt\_yield, how it does load balancing, and what happens to the scheduling process.
  - Experiments setup

    Use this setup to evaluate the credit scheduler's performance:
    - Run 128 uthreads with 4 credit groups and 4 matrix sizes.
    - Each uthread will work on a matrix of its own.
    - Turn off the `gt_yield` function.
    - Credit groups are `{25, 50, 75, 100}`.
    - Matrix sizes range over `{32, 64, 128, 256}`.
    - So, there are 16 possible combinations of 4 credit groups and 4 matrix sizes.

      Since there will be 128 uthreads, there will be 8 uthreads for each combination. (It isn't always interesting to parallelize matrix multiplication. Here multiple sets of threads need to be running over your scheduler with different workloads and priorities).
      - ex) 8 uthreads with credit 25 and matrix size 32, 8 uthreads with credit 50 and matrix size 32 ...

    - Collect the time taken (to the accuracy of micro-seconds) by each uthread, from the time it was created, to the time it completed its task. Also measure the CPU time that each uthread spent running (i.e., excluding the time that it spent waiting to be scheduled) every time it was scheduled.

  - Experiment results
    - You will run two experiments using the previously mentioned setup: credit scheduling without load balancing, and credit scheduling with load balancing.
    - Collect the following numbers for each uthread during the experiment run:
      -  CPU Time: time spent by a uthread running every time it was scheduled
      -  Wait Time: time spent by a uthread waiting in the queue, to be scheduled
      -  Execution Time: CPU Time + Wait Time
    - Collect the output of each experiment run in a file with the following format:

    |group_name|thread_number|cpu_time(us)|wait_time(us)|exec_time(us)|
    |----------|----------|----------|----------|----------|
    |c_25_m_32|0| | | |
    |c_25_m_32|1| | | |
    |c_25_m_32|2| | | |
    - This file should have 128 entries (one for each uthread), and it should be named Detailed_output.csv
    - You will also provide another file that summarizes the above data on a per group basis with the following format:

    |group_name|mean_cpu_time|mean_wait_time|mean_exec_time|
    |----------|----------|----------|----------|
    |c_25_m_32| | | |
    |c_25_m_64| | | |
    |c_25_m_128| | | |
    - This file will have 16 entries (one for each group), and it should be named Cummulative_output.csv
    - Take the Cummulative_output.csv dataset and produce four different bar charts, one for each matrix size. The bar charts should plot mean execution time vs. group name (ordered by increasing credits), and each mean execution time bar should be split into two stacked bars: mean CPU time on the bottom, and mean wait time on top.
    - Students need to create **figures of graphs for the 2 experiments (credit scheduler with and without load balancing)**.
    - In the report, group the 4 plots for a given experiment into a 2x2 matrix and label the whole figure accordingly.
    - While showing the results, please try to explain your findings:
      - Does the credit scheduler work as expected?
      - Does the load balancing mechanism improve performance?
      - Does the credit scheduler perform better than the O(1) priority scheduler?
  - **Appendix B**: screenshot of the printed credit before/after yield with the queue of uthread credits.
    - It is fine to select uthreads of any credit group in any matrix size to call yield.
  - **Appendix C**: screenshot of the printed queue of uthread credits with load-balancing.

  - Mention implementation issues, if any
    - You might want to point out some inefficiencies in your code.
If there are any minor issues, like performance, don't spend too much time trying to fix them,
but make sure you list ways in which you might improve them.


## 4. Delivery Suggestions

In order to successfully complete the project, it is recommended that during **the first week** you are able
(i) to understand the GTThreads library, (ii) to understand the mechanisms and algorithm of the credit scheduler,
and (iii) to have a solid design of the implementation plan you will pursue.
It will be helpful to create diagrams illustrating the control flow of the GTThreads library.

The major goal is implementing your credit scheduler design.
You can follow the item ordering in [section 2](#2-implementation) for implementation; the items listed earlier are more important (more credit for sure).

Don't wait until the last minute to write the report.
As mentioned in [section 3](#3-report), some requirements relate to your understanding and design ideas.
Starting the write-up earlier not only gives you a better overview of the project, but also results in a more complete report to submit.

## 5. Rubric

For students' convenience, we are sharing the project rubric.
Please note that it might be subject to change, and any updates will be announced in advance.

| Item | Full Points |
|---|---:|
| Submission: Attempted with correct submission format | 10 |
| Code functionality check | 5 |
| Design and Impl: Credit scheduler — (1) Add or deduct credit | 5 |
| Design and Impl: Credit scheduler — (2) `gt_yield` behavior | 5 |
| Design and Impl: Credit scheduler — (3) Load balancing | 5 |
| Evaluation: (1) 4 graphs per matrix size without load balancing | 20 (5 per graph) |
| Evaluation: (2) 4 graphs per matrix size with load balancing | 20 (5 per graph) |
| Analysis: Answer to question with result analysis — (1) Does the credit scheduler work as expected? | 5 |
| Analysis: Answer to question with result analysis — (2) Does the load balancing mechanism improve performance? | 5 |
| Analysis: Answer to question with result analysis — (3) Does the credit scheduler perform better than the O(1) priority scheduler? | 5 |
| (Appendix A) Flow chart: GTThreads priority scheduler | 5 |
| (Appendix B) Screenshot of the printed credit before/after yield | 5 |
| (Appendix C) Screenshot of the printed queue of uthread credits with load balancing | 5 |
| **Total** | **100** |

## 6. Disclaimer

Some of you might **occasionally** encounter segmentation faults (segfaults) in your programs due to hardware and OS incompatibility.  
Note: this semester's starter code fixes several race conditions in the original skeleton (signal masking, timer setup, runqueue locking) that caused most of the historical crashes, so persistent segfaults are much more likely to come from your own changes.  
We are clarifying a few points about grading and provide some debugging guidance:

- **Grading Focus**: Our primary focus for grading will be on the report you submit rather than the code itself. While code functionality is important, it will not be the main determinant of your grade.  

- **Code Evaluation**: We will assess whether your code compiles and runs successfully on an ADVOS machine. This assessment will be based on **10 attempts** and will contribute to your grade, but it will carry significantly less weight than your report. Please refer to the rubric we defined in [Section 5](#5-rubric).  

- **If you feel that 10 attempts are not sufficient**, you may include a screenshot in your report showing that the code has run successfully on your ADVOS account setup at least once.  

- **Debugging Tips**:  
    - Ensure you're testing on an x86 machine.  
    - Use an up-to-date Linux kernel.  
    - For reference, the ADVOS machines are running kernel version `5.4.0-192-generic`.

Remember, while it's beneficial to fix bugs in your code, don't let this overshadow the importance of your report.
