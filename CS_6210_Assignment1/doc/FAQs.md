Please go through the following FAQs before posting queries on Piazza. Note that there might be questions that are not answered here; for those, please post on Piazza. Go through the communication policy.

# General
* We will ask everyone to participate in the discussion, and we note there is no single "correct" design choice for the project. You have the freedom to make design decisions as you see fit; we would not want to tell you to pick a specific one.

### Server / VMs

* To develop code locally we recommend using either a Linux machine or use a VM over VirtualBox. https://www.virtualbox.org/wiki/Downloads
* In addition, CoC has some other resources available also https://support.cc.gatech.edu/facilities/general-access-servers Use them for deployment, not testing.
* Testing should be done with ADVOS VMs we provide for the project.

### Testing - How do I go about checking if I have implemented the scheduler correctly?

* Discuss on piazza and identify a way to verify the scheduler. Correct behavior is part of the rubric; therefore, TAs will not provide answers.

### Debugging

* GDB is a good friend for debugging code, but based on our experience it may or may not be that friendly for this project.
* We recommend also making use of print statements to debug the code.

### Results

* The expected values of mean and standard deviation (SD) may be different for each of you. However, the trend of these values will be the same for everyone. We are looking for the overall behavior/trend, not the exact value of the mean/SD.

### Demo on personal / some other machine

* We will check the code only on the VMs provided to you as part of the project.
* The demo requirement covers special cases, e.g. we failed to run your code, or the numbers in your experiments look strange, etc.

### Errors

* Mac computers with Apple silicon: Project 1 depends on x86 assembly, so it is not compatible with ARM-based Apple silicon. Please use class VMs or other x86 school machines for (locally) developing this project. Testing should be done using ADVOS VMs, so make sure you can access GT VPN and the VMs from your Mac. If you have issues with machine availability, please visit TAs.

* fatal error 'linux/unistd.h' file not found If you run on Mac (x86) you might face this issue. However, if you run it on Linux it should work. For Mac checkout this answer here, if it helps https://stackoverflow.com/questions/29357618/clang-fatal-error-unistd-h-file-not-found. However, we would recommend using a Linux environment.

* Warning: implicit declaration of function

    * It's not required that you fix the warning, since the executable is building successfully, but if it bothers you, do so. :)
    * How to fix - You can fix them by adding the appropriate extern or declarations.
    * For example -

    > Warning: implicit declaration of function ‘uthread_create’; did you mean ‘kthread_create’? [-Wimplicit-function-declaration] uthread_create(&utids[inx], uthread_mulmat, uarg, uarg->gid);

    > Fix - adding extern int uthread_create(uthread_t *u_tid, int (*u_func)(void *), void *u_arg, uthread_group_t u_gid); to file gt_uthread.h fixes.

# Project Specific

### Yield Implementation

* When will the user thread call this function? When its credits are over? Or for the sake of fair scheduling? Or does it mean that the actual user application function like uthread_mulmat would be calling it?
* Answer - You can arbitrarily yield at some point inside the matrix multiply, just to make sure you correctly implemented the yield functionality. Include the corresponding printfs in your report, so that we can see if the thread yielded and the next appropriate thread got scheduled.

### Can we change the functionality of Priority scheduling so that Co_Sched works?

* The functionality of Priority scheduling should not be changed.
* You should add extra functionality, as stated in the description, and flag it as part of the credit scheduler so that the O(1) scheduler is preserved.
    * E.g. have a command-line argument that tells which scheduler you're running, the O(1) priority or the credit scheduler.

### Is it ok to change a core library file such as gt_kthread?

* We would recommend not changing such core files. However, if you think it is reasonable to change, please clearly explain what you changed and why in the report.

### Deadlocks / Code gets stuck

* Yes, this happens sometimes, and we are aware of the issue - once in a while the program may deadlock. As long as it is not a constant behavior, e.g. every 2nd execution, it is ok.
* Put some effort into the report explaining the observed behavior, along with everything else requested in the project description.
* We also state a related disclaimer in doc/project_1_description.md.

### How to divide uthreads among kernel threads

* This is part of the project: you are required to find a mechanism to ensure uthreads are divided in a balanced way among the kernel threads.

### In the project description, it is mentioned that different threads will have different credit values `{25,50,75,100}`. Are these supposed to indicate the number of credits a thread starts with?

* Please spend some time in understanding how a credit scheduler works.
