#ifndef __GT_UTHREAD_H
#define __GT_UTHREAD_H

/* User-level thread implementation (using alternate signal stacks) */

typedef unsigned int uthread_t;
typedef unsigned int uthread_group_t;

/* uthread states */
#define UTHREAD_INIT 0x01
#define UTHREAD_RUNNABLE 0x02
#define UTHREAD_RUNNING 0x04
#define UTHREAD_CANCELLED 0x08
#define UTHREAD_DONE 0x10

/* uthread struct : has all the uthread context info */
typedef struct uthread_struct
{

	int uthread_state; /* UTHREAD_INIT, UTHREAD_RUNNABLE, UTHREAD_RUNNING, UTHREAD_CANCELLED, UTHREAD_DONE */
	int uthread_priority; /* uthread running priority */
	int cpu_id; /* cpu it is currently executing on */
	int last_cpu_id; /* last cpu it was executing on */

	uthread_t uthread_tid; /* thread id */
	uthread_group_t uthread_gid; /* thread group id  */
	int (*uthread_func)(void*);
	void *uthread_arg;

	void *exit_status; /* exit status */

	// replace the reserved fields with definitions for the credit scheduler

	// the matrix sizes, one of {32, 64, 128, 256}
	int original_matrix_size;

	// original credit group amount, one of {25, 50, 75, 100}
	int original_credit_group;

	// the current credit number after each uthread run
	int current_credit_amount;

	// value to collect uthread creation and finish time, as well as cpu time used
	struct timeval uthread_creation_time;
	struct timeval uthread_completion_time;
	long cpu_time;

	// track the time when a uthread actually starts its work
	struct timeval uthread_work_start_time;

	// variable to track if voluntary yield has happened (so we can perform involuntary yield)
	int voluntary_yield;

	sigjmp_buf uthread_env; /* 156 bytes : save user-level thread context*/
	stack_t uthread_stack; /* 12 bytes : user-level thread stack */
	TAILQ_ENTRY(uthread_struct) uthread_runq;
} uthread_struct_t;

struct __kthread_runqueue;
extern void uthread_schedule(uthread_struct_t * (*kthread_best_sched_uthread)(struct __kthread_runqueue *));

// Fix - adding extern int uthread_create(uthread_t *u_tid, int (*u_func)(void *), void *u_arg, uthread_group_t u_gid); to file gt_uthread.h fixes.
// based on the FAQ
extern int uthread_create(uthread_t *u_tid, int (*u_func)(void *), void *u_arg, uthread_group_t u_gid, int original_credit_group, int original_matrix_size);

// add this function to call it later when the uthread is done running to record the time
extern void write_csv_result_for_thread(uthread_struct_t *u_obj);

// get the flags for command lines from matrix.c so we can use them
// varible to determine the scheduler (priority or credit)
extern int scheduler;

// variable to decide if load balancing should be run or not
extern int load_balancing;

// variable to decide if we are enabling gt_yield
extern int gt_yield_enabling;

extern volatile int all_uthreads_created;

// add the gt_yield function here so it can be called
extern void gt_yield(void);

#endif
