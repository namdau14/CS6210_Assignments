#include <stdio.h>
#include <unistd.h>
#include <linux/unistd.h>
#include <sys/syscall.h>
#include <sys/time.h>
#include <sys/types.h>
#include <sched.h>
#include <signal.h>
#include <setjmp.h>
#include <errno.h>
#include <assert.h>
#include <string.h>

#include "gt_include.h"
/**********************************************************************/
/** DECLARATIONS **/
/**********************************************************************/


/**********************************************************************/
/* uthread scheduling */
static void uthread_context_func(int);
static int uthread_init(uthread_struct_t *u_new);

/**********************************************************************/
/* uthread creation */
#define UTHREAD_DEFAULT_SSIZE (16 * 1024)

// uthread_create now needs to keep track of credit group and matrix size
extern int uthread_create(uthread_t *u_tid, int (*u_func)(void *), void *u_arg, uthread_group_t u_gid, int original_credit_group, int original_matrix_size);

/**********************************************************************/
/** DEFNITIONS **/
/**********************************************************************/

/**********************************************************************/
/* uthread scheduling */

/* Assumes that the caller has disabled vtalrm and sigusr1 signals */
/* uthread_init will be using */
static int uthread_init(uthread_struct_t *u_new)
{
	stack_t oldstack;
	sigset_t set, oldset;
	struct sigaction act, oldact;

	gt_spin_lock(&(ksched_shared_info.uthread_init_lock));

	/* Register a signal(SIGUSR2) for alternate stack */
	act.sa_handler = uthread_context_func;
	act.sa_flags = (SA_ONSTACK | SA_RESTART);
	sigemptyset(&act.sa_mask); /* was uninitialized stack garbage */
	if(sigaction(SIGUSR2,&act,&oldact))
	{
		fprintf(stderr, "uthread sigusr2 install failed !!");
		gt_spin_unlock(&(ksched_shared_info.uthread_init_lock));
		return -1;
	}

	/* Install alternate signal stack (for SIGUSR2) */
	if(sigaltstack(&(u_new->uthread_stack), &oldstack))
	{
		fprintf(stderr, "uthread sigaltstack install failed.");
		gt_spin_unlock(&(ksched_shared_info.uthread_init_lock));
		return -1;
	}

	/* Unblock the signal(SIGUSR2) */
	sigemptyset(&set);
	sigaddset(&set, SIGUSR2);
	sigprocmask(SIG_UNBLOCK, &set, &oldset);


	/* SIGUSR2 handler expects kthread_runq->cur_uthread
	 * to point to the newly created thread. We will temporarily
	 * change cur_uthread, before entering the synchronous call
	 * to SIGUSR2. */

	/* kthread_runq is made to point to this new thread
	 * in the caller. Raise the signal(SIGUSR2) synchronously */
	syscall(__NR_tkill, kthread_cpu_map[kthread_apic_id()]->tid, SIGUSR2);

	/* Block the signal(SIGUSR2) */
	sigemptyset(&set);
	sigaddset(&set, SIGUSR2);
	sigprocmask(SIG_BLOCK, &set, &oldset);
	if(sigaction(SIGUSR2,&oldact,NULL))
	{
		fprintf(stderr, "uthread sigusr2 revert failed !!");
		gt_spin_unlock(&(ksched_shared_info.uthread_init_lock));
		return -1;
	}

	/* Disable the stack for signal(SIGUSR2) handling */
	u_new->uthread_stack.ss_flags = SS_DISABLE;

	/* Restore the old stack/signal handling */
	if(sigaltstack(&oldstack, NULL))
	{
		fprintf(stderr, "uthread sigaltstack revert failed.");
		gt_spin_unlock(&(ksched_shared_info.uthread_init_lock));
		return -1;
	}

	gt_spin_unlock(&(ksched_shared_info.uthread_init_lock));
	return 0;
}


#define MAX_MIGRATED_UTHREADS 5

// load balancing function
// migration of uthreads between kthreads when there is an idle kthread.
// Implement uthread migration if a kthread is idle (no uthread in the run queue).

// basically, we pick a kthread that is not idle and transfer one or more uthread to the idle kthread
// in our case, we will transfer one to five uthreads per call, depending on how many is left on the target uthread
static void perform_load_balancing(kthread_context_t *idle_kthread)
{
	int thread;
	kthread_context_t *target_kthread = NULL;
	kthread_runqueue_t *target_kthread_runq;
	uthread_struct_t *u_obj;
	kthread_runqueue_t *idle_kthread_runq;
	runqueue_t *idle_kthread_active_runq;
	runqueue_t *idle_kthread_expires_runq;
	unsigned int max_total_uthreads = 0;

	// get runqueue of idle kthread
	idle_kthread_runq = &(idle_kthread->krunqueue);

	// we will choose the kthread with the most uthreads to ensure the most balanced schedule at the cost
	// of more scanning time
	for (thread = 0; thread < GT_MAX_KTHREADS; thread++) {
		kthread_context_t *current_kthread = kthread_cpu_map[thread];
		if (current_kthread != NULL) {
			kthread_runqueue_t *current_kthread_runq = &(current_kthread->krunqueue);

			// if this kthread is not our kthread
			if (current_kthread != idle_kthread) {
				// get total uthreads of this kthread
				runqueue_t *current_kthread_active_runq;
				runqueue_t *current_kthread_expires_runq;
				current_kthread_active_runq = current_kthread_runq->active_runq;
				current_kthread_expires_runq = current_kthread_runq->expires_runq;
				unsigned int total_uthreads = current_kthread_active_runq->uthread_tot + current_kthread_expires_runq->uthread_tot;


				if (total_uthreads > 1 && total_uthreads > max_total_uthreads) {
					max_total_uthreads = total_uthreads;
					target_kthread = current_kthread;
				}
			}
		}
	}

	// if we find a target kthread
	if (target_kthread != NULL) {

		char migrated_uthread_list[256];
		migrated_uthread_list[0] = '\0'; 
		char uthread_entry[32];
		int migrated_count = 0;
		target_kthread_runq = &(target_kthread->krunqueue);

		while (migrated_count < MAX_MIGRATED_UTHREADS) {
			u_obj = NULL;
			// we need to lock the queue to perform migration
			gt_spinlock_t *target_kthread_runqlock;
			runqueue_t *target_kthread_active_runq;
			runqueue_t *target_kthread_expires_runq;
			target_kthread_runqlock = &(target_kthread_runq->kthread_runqlock);
			gt_spin_lock(target_kthread_runqlock);

			// prioritize picking from active runqueue if it has a uthread
			target_kthread_active_runq = target_kthread_runq->active_runq;
			target_kthread_expires_runq = target_kthread_runq->expires_runq;

			// migrate a uthread from that queue to this queue
			if (target_kthread_active_runq->uthread_tot > 0) {
				u_obj = migrate_uthread(target_kthread_active_runq);
			} else if (target_kthread_expires_runq->uthread_tot > 0) {
				u_obj = migrate_uthread(target_kthread_expires_runq);
			} 

			gt_spin_unlock(target_kthread_runqlock);

			if(u_obj == NULL) {
				break;
			}
			// add the uthread to the runqueue of the idle thread
			gt_spinlock_t *idle_kthread_runqlock;
			idle_kthread_runqlock = &(idle_kthread_runq->kthread_runqlock);
			idle_kthread_active_runq = idle_kthread_runq->active_runq;

			add_to_runqueue(idle_kthread_active_runq, idle_kthread_runqlock, u_obj);

			if (migrated_count > 0) {
				strcat(migrated_uthread_list, ",");
			}

			snprintf(uthread_entry, sizeof(uthread_entry), "u%u:g%u", u_obj->uthread_tid, u_obj->uthread_gid);
			strcat(migrated_uthread_list, uthread_entry);

			migrated_count++;
		}

		// print lb event based on format in output_format.txt
		// [4] Migration Event (Print on every thread migration with -s 1 -lb)
        // Tag:     GT_LB|k=<cpu>|from=<cpu>|n=<count>|migrated=u<tid>:g<gid>[,...]
    	// Example: GT_LB|k=1|from=0|n=1|migrated=u3:g2
    	// Rules:   • Receiving CPU (k) != Source CPU (from).
		// Count n >= 1.
        // Followed by GT_CQ with event=lb on CPU k.
        // A migrated thread must appear in a later GT_CQ dump of CPU k.

		if (migrated_count > 0) {
			printf("GT_LB|k=%u|from=%u|n=%d|migrated=%s\n", idle_kthread->cpuid, target_kthread->cpuid, migrated_count, migrated_uthread_list);

			// Followed by GT_CQ with event=lb on CPU k.
			credit_queue_dump(idle_kthread_runq, "lb");
		}
	}
	return;
}

extern void gt_yield(void)
{
	kthread_context_t *k_ctx;
	kthread_runqueue_t *kthread_runq;
	uthread_struct_t *u_obj;

	// get the current runqueue
	k_ctx = kthread_cpu_map[kthread_apic_id()];
	kthread_runq = &(k_ctx->krunqueue);

	// we only perform modification of credit inside the credit scheduler
	if (scheduler == 1) {
		if((u_obj = kthread_runq->cur_uthread)) {

			// define the fields for gt_yield print
			unsigned int cpu = k_ctx->cpuid;
			uthread_t tid = u_obj->uthread_tid;
			uthread_group_t gid = u_obj->uthread_gid;
			struct timeval uthread_work_start_time = u_obj->uthread_work_start_time;

			int before;
			long used;
			int credit_used;
			int charged;
			int after;

			// before amount is obviously just whatever the current credit amount of the uthread is before run
			before = u_obj->current_credit_amount;

			// get total running time for each run
			struct timeval uthread_work_end_time;
			gettimeofday(&uthread_work_end_time, NULL);

			// calculate used time
			long t_sec = uthread_work_end_time.tv_sec - uthread_work_start_time.tv_sec;
			long t_usec = uthread_work_end_time.tv_usec - uthread_work_start_time.tv_usec;
			if(t_usec < 0)
			{
				t_sec--;
				t_usec += 1000000;
			}

			used = t_sec * 1000000L + t_usec;

			// add it to the total cpu time of uthread
			u_obj->cpu_time += used;

			// the thread should be charged credits only for the actual CPU cycles used
			// we will assume that charged is measured in miliseconds (I used the same value as https://piazza.com/class/mt0lw7p15zt3a4/post/18)
			credit_used = t_sec * 1000L + t_usec / 1000;
			u_obj->current_credit_amount -= credit_used;

			// clamp to 0 to prevent negative credits
			if (u_obj->current_credit_amount < 0) {
				u_obj->current_credit_amount = 0;
			}

			// after amount is obviously just whatever the current credit amount of the uthread is after run
			after = u_obj->current_credit_amount;

			charged = before - after;

			u_obj->voluntary_yield = 1;

			// print yield event based on format in output_format.txt
			// [3] Yield Event (Print on every gt_yield() call with -s 1 -y)
			// Tag:     GT_YIELD|k=<cpu>|u=<tid>|g=<gid>|before=<int>|used=<usec>|charged=<int>|after=<int>
			// Example: GT_YIELD|k=0|u=2|g=1|before=100|used=500|charged=25|after=75
			// Rules:   • Math must hold: after = before - charged
			//         • A GT_CQ with event=yield must follow (other lines may interleave).

			printf("GT_YIELD|k=%u|u=%u|g=%u|before=%d|used=%ld|charged=%d|after=%d\n", cpu, tid, gid, before, used, charged, after);

			// A GT_CQ with event=yield must follow (other lines may interleave).
			credit_queue_dump(kthread_runq, "yield");

		}
		// schedule new thread with credit scheduler
		uthread_schedule(&sched_find_best_uthread_credit_scheduler);
	} else {
		// schedule new thread with O(1) scheduler
		uthread_schedule(&sched_find_best_uthread);
	}
	return;
}

extern void uthread_schedule(uthread_struct_t * (*kthread_best_sched_uthread)(kthread_runqueue_t *))
{
	kthread_context_t *k_ctx;
	kthread_runqueue_t *kthread_runq;
	uthread_struct_t *u_obj;

	// if the credit scheduler is active, always use sched_find_best_uthread_credit_scheduler
	if (scheduler == 1) {
		kthread_best_sched_uthread = &sched_find_best_uthread_credit_scheduler;
	}

	/* Scheduler is not reentrant : a signal here would deadlock on the runq
	 * spinlock or corrupt saved contexts. Unblocked again at each resume point. */
	kthread_block_signal(SIGVTALRM);
	kthread_block_signal(SIGUSR1);

	k_ctx = kthread_cpu_map[kthread_apic_id()];
	kthread_runq = &(k_ctx->krunqueue);

	if((u_obj = kthread_runq->cur_uthread))
	{
		/*Go through the runq and schedule the next thread to run */
		kthread_runq->cur_uthread = NULL;

		// boolean to print a periodic credit queue
		int print_credit_queue_periodic = 0;


		if (scheduler == 1 && u_obj->voluntary_yield == 0) {
			// get total running time for each run
			struct timeval uthread_work_end_time;
			gettimeofday(&uthread_work_end_time, NULL);
			struct timeval uthread_work_start_time = u_obj->uthread_work_start_time;

			int before;
			long used;
			int credit_used;
			int charged;
			int after;

			// before amount is obviously just whatever the current credit amount of the uthread is before run
			before = u_obj->current_credit_amount;

			// calculate used time
			long t_sec = uthread_work_end_time.tv_sec - uthread_work_start_time.tv_sec;
			long t_usec = uthread_work_end_time.tv_usec - uthread_work_start_time.tv_usec;
			
			if(t_usec < 0)
			{
				t_sec--;
				t_usec += 1000000;
			}

			used = t_sec * 1000000L + t_usec;

			// add it to the total cpu time of uthread
			u_obj->cpu_time += used;

			// the thread should be charged credits only for the actual CPU cycles used
			// we will assume that charged is measured in miliseconds because seconds might be too much and microseconds might be too little
			// (I have tried running with microseconds as well)
			credit_used = t_sec * 1000L + t_usec / 1000;
			u_obj->current_credit_amount -= credit_used;

			// clamp to 0 to prevent negative credits
			if (u_obj->current_credit_amount < 0) {
				u_obj->current_credit_amount = 0;
			}

			// after amount is obviously just whatever the current credit amount of the uthread is after run
			after = u_obj->current_credit_amount;

			charged = before - after;

			print_credit_queue_periodic = 1; 
		}
		
		u_obj->voluntary_yield = 0;

		if(u_obj->uthread_state & (UTHREAD_DONE | UTHREAD_CANCELLED))
		{
			/* XXX: Inserting uthread into zombie queue is causing improper
			 * cleanup/exit of uthread (core dump) */
			uthread_head_t * kthread_zhead = &(kthread_runq->zombie_uthreads);

			// once uthread is done and we are in the uthread scheduler, record the completion time
			// and write to results array for csv
			if (scheduler == 1) {
				gettimeofday(&(u_obj->uthread_completion_time), NULL);
				write_csv_result_for_thread(u_obj);
			}
			
			gt_spin_lock(&(kthread_runq->kthread_runqlock));
			kthread_runq->kthread_runqlock.holder = 0x01;
			TAILQ_INSERT_TAIL(kthread_zhead, u_obj, uthread_runq);
			gt_spin_unlock(&(kthread_runq->kthread_runqlock));

			{
				ksched_shared_info_t *ksched_info = &ksched_shared_info;	
				gt_spin_lock(&ksched_info->ksched_lock);
				ksched_info->kthread_cur_uthreads--;
				gt_spin_unlock(&ksched_info->ksched_lock);
			}
		}
		else
		{
			u_obj->uthread_state = UTHREAD_RUNNABLE;
			/* Save the context BEFORE it becomes visible in the runqueue,
			 * else it can be picked and resumed with a stale env. */
			if(sigsetjmp(u_obj->uthread_env, 0))
			{
				/* Resumed : re-enable scheduling signals. */
				kthread_unblock_signal(SIGVTALRM);
				kthread_unblock_signal(SIGUSR1);
				return;
			}
			add_to_runqueue(kthread_runq->expires_runq, &(kthread_runq->kthread_runqlock), u_obj);

			if (print_credit_queue_periodic == 1) {                       
				credit_queue_dump(kthread_runq, "periodic"); 
			}
		}
	}

	/* kthread_best_sched_uthread acquires kthread_runqlock. Dont lock it up when calling the function. */
	if(!(u_obj = kthread_best_sched_uthread(kthread_runq)))
	{

		// perform load balancing 
		if (load_balancing == 1) {
			perform_load_balancing(k_ctx);
		}
		/* Done executing all uthreads. Return to main */
		/* XXX: We can actually get rid of KTHREAD_DONE flag */

		// add all_uthreads_flag to make sure that we only quit the kthread when all the uthreads from it have been created
		if(all_uthreads_created == 1 && ksched_shared_info.kthread_tot_uthreads && !ksched_shared_info.kthread_cur_uthreads)
		{
			fprintf(stderr, "Quitting kthread (%d)\n", k_ctx->cpuid);
			k_ctx->kthread_flags |= KTHREAD_DONE;
		}

		siglongjmp(k_ctx->kthread_env, 1);
		return;
	}

	kthread_runq->cur_uthread = u_obj;
	if((u_obj->uthread_state == UTHREAD_INIT) && (uthread_init(u_obj)))
	{
		fprintf(stderr, "uthread_init failed on kthread(%d)\n", k_ctx->cpuid);
		exit(0);
	}

	u_obj->uthread_state = UTHREAD_RUNNING;

	// record the work start time
	if (scheduler == 1) {
		gettimeofday(&(u_obj->uthread_work_start_time), NULL);
	}

	/* Handlers are process-wide (installed once in gtthread_app_init). Signals
	 * stay blocked across the jump; the resume point unblocks them. */
	siglongjmp(u_obj->uthread_env, 1);

	return;
}


/* For uthreads, we obtain a seperate stack by registering an alternate
 * stack for SIGUSR2 signal. Once the context is saved, we turn this 
 * into a regular stack for uthread (by using SS_DISABLE). */
static void uthread_context_func(int signo)
{
	uthread_struct_t *cur_uthread;
	kthread_runqueue_t *kthread_runq;

	kthread_runq = &(kthread_cpu_map[kthread_apic_id()]->krunqueue);

	printf("..... uthread_context_func .....\n");
	/* kthread->cur_uthread points to newly created uthread */
	if(!sigsetjmp(kthread_runq->cur_uthread->uthread_env,0))
	{
		/* In UTHREAD_INIT : saves the context and returns.
		 * Otherwise, continues execution. */
		/* DONT USE any locks here !! */
		assert(kthread_runq->cur_uthread->uthread_state == UTHREAD_INIT);
		kthread_runq->cur_uthread->uthread_state = UTHREAD_RUNNABLE;
		return;
	}

	/* UTHREAD_RUNNING : siglongjmp was executed. */
	cur_uthread = kthread_runq->cur_uthread;
	assert(cur_uthread->uthread_state == UTHREAD_RUNNING);
	/* The scheduler jumped here with scheduling signals blocked : re-enable. */
	kthread_unblock_signal(SIGVTALRM);
	kthread_unblock_signal(SIGUSR1);
	/* Execute the uthread task */
	cur_uthread->uthread_func(cur_uthread->uthread_arg);
	cur_uthread->uthread_state = UTHREAD_DONE;

	uthread_schedule(&sched_find_best_uthread);
	return;
}

/**********************************************************************/
/* uthread creation */

extern kthread_runqueue_t *ksched_find_target(uthread_struct_t *);

// uthread_create now needs to keep track of credit group and matrix size
extern int uthread_create(uthread_t *u_tid, int (*u_func)(void *), void *u_arg, uthread_group_t u_gid, int original_credit_group, int original_matrix_size)
{
	kthread_runqueue_t *kthread_runq;
	uthread_struct_t *u_new;
	sigset_t set, oldset;

	/* Locks taken below must not be interrupted by the scheduler.
	 * Save/restore (not block/unblock) : main keeps them blocked till app_exit. */
	sigemptyset(&set);
	sigaddset(&set, SIGVTALRM);
	sigaddset(&set, SIGUSR1);
	sigprocmask(SIG_BLOCK, &set, &oldset);

	/* create a new uthread structure and fill it */
	if(!(u_new = (uthread_struct_t *)MALLOCZ_SAFE(sizeof(uthread_struct_t))))
	{
		fprintf(stderr, "uthread mem alloc failure !!");
		exit(0);
	}

	u_new->uthread_state = UTHREAD_INIT;
	u_new->uthread_priority = DEFAULT_UTHREAD_PRIORITY;
	u_new->uthread_gid = u_gid;
	u_new->uthread_func = u_func;
	u_new->uthread_arg = u_arg;

	// add definitions for new fields
	// orignally, the credit amount is just equal to the original credit
	u_new->original_credit_group = original_credit_group;
	u_new->current_credit_amount = original_credit_group;
	u_new->original_matrix_size = original_matrix_size;
	u_new->cpu_time = 0;

	// get uthread creation time 
	gettimeofday(&(u_new->uthread_creation_time), NULL);

	/* Allocate new stack for uthread */
	u_new->uthread_stack.ss_flags = 0; /* Stack enabled for signal handling */
	if(!(u_new->uthread_stack.ss_sp = (void *)MALLOC_SAFE(UTHREAD_DEFAULT_SSIZE)))
	{
		fprintf(stderr, "uthread stack mem alloc failure !!");
		sigprocmask(SIG_SETMASK, &oldset, NULL);
		return -1;
	}
	u_new->uthread_stack.ss_size = UTHREAD_DEFAULT_SSIZE;


	{
		ksched_shared_info_t *ksched_info = &ksched_shared_info;

		gt_spin_lock(&ksched_info->ksched_lock);
		u_new->uthread_tid = ksched_info->kthread_tot_uthreads++;
		ksched_info->kthread_cur_uthreads++;
		gt_spin_unlock(&ksched_info->ksched_lock);
	}

	/* XXX: ksched_find_target should be a function pointer */
	kthread_runq = ksched_find_target(u_new);

	*u_tid = u_new->uthread_tid;
	/* Queue the uthread for target-cpu. Let target-cpu take care of initialization.
	 * The active_runq pointer must be resolved under the lock (owner swaps it). */
	add_to_active_runqueue(kthread_runq, u_new);


	/* WARNING : DONOT USE u_new WITHOUT A LOCK, ONCE IT IS ENQUEUED. */

	/* Restore the caller's signal mask */
	sigprocmask(SIG_SETMASK, &oldset, NULL);

	return 0;
}
