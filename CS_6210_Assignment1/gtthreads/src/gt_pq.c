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

#include "gt_include.h"


/**********************************************************************/
/* runqueue operations */
static void __add_to_runqueue(runqueue_t *runq, uthread_struct_t *u_elm);
static void __rem_from_runqueue(runqueue_t *runq, uthread_struct_t *u_elm);


/**********************************************************************/
/* runqueue operations */
static inline void __add_to_runqueue(runqueue_t *runq, uthread_struct_t *u_elem)
{
	unsigned int uprio, ugroup;
	uthread_head_t *uhead;

	/* Find a position in the runq based on priority and group.
	 * Update the masks. */
	uprio = u_elem->uthread_priority;
	ugroup = u_elem->uthread_gid;

	/* Insert at the tail */
	uhead = &runq->prio_array[uprio].group[ugroup];
	TAILQ_INSERT_TAIL(uhead, u_elem, uthread_runq);

	/* Update information */
	if(!IS_BIT_SET(runq->prio_array[uprio].group_mask, ugroup))
		SET_BIT(runq->prio_array[uprio].group_mask, ugroup);

	runq->uthread_tot++;

	runq->uthread_prio_tot[uprio]++;
	if(!IS_BIT_SET(runq->uthread_mask, uprio))
		SET_BIT(runq->uthread_mask, uprio);

	runq->uthread_group_tot[ugroup]++;
	if(!IS_BIT_SET(runq->uthread_group_mask[ugroup], uprio))
		SET_BIT(runq->uthread_group_mask[ugroup], uprio);

	return;
}

static inline void __rem_from_runqueue(runqueue_t *runq, uthread_struct_t *u_elem)
{
	unsigned int uprio, ugroup;
	uthread_head_t *uhead;

	/* Find a position in the runq based on priority and group.
	 * Update the masks. */
	uprio = u_elem->uthread_priority;
	ugroup = u_elem->uthread_gid;

	/* Insert at the tail */
	uhead = &runq->prio_array[uprio].group[ugroup];
	TAILQ_REMOVE(uhead, u_elem, uthread_runq);

	/* Update information */
	if(TAILQ_EMPTY(uhead))
	{
		RESET_BIT(runq->prio_array[uprio].group_mask, ugroup);
		/* The (group, prio) bucket is empty : clear its bit now.
		 * Clearing only when the whole group empties leaves stale bits. */
		RESET_BIT(runq->uthread_group_mask[ugroup], uprio);
	}

	runq->uthread_tot--;

	if(!(--(runq->uthread_prio_tot[uprio])))
		RESET_BIT(runq->uthread_mask, uprio);

	if(!(--(runq->uthread_group_tot[ugroup])))
		assert(TAILQ_EMPTY(uhead));

	return;
}


/**********************************************************************/
/* Exported runqueue operations */
extern void init_runqueue(runqueue_t *runq)
{
	uthread_head_t *uhead;
	int i, j;
	/* Everything else is global, so already initialized to 0(correct init value) */
	for(i=0; i<MAX_UTHREAD_PRIORITY; i++)
	{
		for(j=0; j<MAX_UTHREAD_GROUPS; j++)
		{
			uhead = &((runq)->prio_array[i].group[j]);
			TAILQ_INIT(uhead);
		}
	}
	return;
}

extern void add_to_runqueue(runqueue_t *runq, gt_spinlock_t *runq_lock, uthread_struct_t *u_elem)
{
	gt_spin_lock(runq_lock);
	runq_lock->holder = 0x02;
	__add_to_runqueue(runq, u_elem);
	gt_spin_unlock(runq_lock);
	return;
}

extern void rem_from_runqueue(runqueue_t *runq, gt_spinlock_t *runq_lock, uthread_struct_t *u_elem)
{
	gt_spin_lock(runq_lock);
	runq_lock->holder = 0x03;
	__rem_from_runqueue(runq, u_elem);
	gt_spin_unlock(runq_lock);
	return;
}

extern void switch_runqueue(runqueue_t *from_runq, gt_spinlock_t *from_runqlock,
		runqueue_t *to_runq, gt_spinlock_t *to_runqlock, uthread_struct_t *u_elem)
{
	rem_from_runqueue(from_runq, from_runqlock, u_elem);
	add_to_runqueue(to_runq, to_runqlock, u_elem);
	return;
}

/* active_runq/expires_runq are swapped by the owner kthread (under the lock),
 * so the active pointer must also be read under the lock. */
extern void add_to_active_runqueue(kthread_runqueue_t *kthread_runq, uthread_struct_t *u_elem)
{
	gt_spin_lock(&(kthread_runq->kthread_runqlock));
	kthread_runq->kthread_runqlock.holder = 0x02;
	__add_to_runqueue(kthread_runq->active_runq, u_elem);
	gt_spin_unlock(&(kthread_runq->kthread_runqlock));
	return;
}


/**********************************************************************/

extern void kthread_init_runqueue(kthread_runqueue_t *kthread_runq)
{
	kthread_runq->active_runq = &(kthread_runq->runqueues[0]);
	kthread_runq->expires_runq = &(kthread_runq->runqueues[1]);

	gt_spinlock_init(&(kthread_runq->kthread_runqlock));
	init_runqueue(kthread_runq->active_runq);
	init_runqueue(kthread_runq->expires_runq);

	TAILQ_INIT(&(kthread_runq->zombie_uthreads));
	return;
}

/* Debug helper (currently unused) : the load-balancing deliverable
 * requires printing queue status - hook it up from there. */
static void print_runq_stats(runqueue_t *runq, char *runq_str)
{
	int inx;
	printf("******************************************************\n");
	printf("Run queue(%s) state : \n", runq_str);
	printf("******************************************************\n");
	printf("uthreads details - (tot:%d , mask:%x)\n", runq->uthread_tot, runq->uthread_mask);
	printf("******************************************************\n");
	printf("uthread priority details : \n");
	for(inx=0; inx<MAX_UTHREAD_PRIORITY; inx++)
		printf("uthread priority (%d) - (tot:%d)\n", inx, runq->uthread_prio_tot[inx]);
	printf("******************************************************\n");
	printf("uthread group details : \n");
	for(inx=0; inx<MAX_UTHREAD_GROUPS; inx++)
		printf("uthread group (%d) - (tot:%d , mask:%x)\n", inx, runq->uthread_group_tot[inx], runq->uthread_group_mask[inx]);
	printf("******************************************************\n");
	return;
}

extern uthread_struct_t *sched_find_best_uthread(kthread_runqueue_t *kthread_runq)
{
	/* [1] Tries to find the highest priority RUNNABLE uthread in active-runq.
	 * [2] Found - Jump to [FOUND]
	 * [3] Switches runqueues (active/expires)
	 * [4] Repeat [1] through [2]
	 * [NOT FOUND] Return NULL(no more jobs)
	 * [FOUND] Remove uthread from pq and return it. */

	runqueue_t *runq;
	prio_struct_t *prioq;
	uthread_head_t *u_head;
	uthread_struct_t *u_obj;
	unsigned int uprio, ugroup;

	gt_spin_lock(&(kthread_runq->kthread_runqlock));

	runq = kthread_runq->active_runq;

	kthread_runq->kthread_runqlock.holder = 0x04;
	if(!(runq->uthread_mask))
	{ /* No jobs in active. switch runqueue */
		assert(!runq->uthread_tot);
		kthread_runq->active_runq = kthread_runq->expires_runq;
		kthread_runq->expires_runq = runq;

		/* pick from the swapped-in queue (was re-reading the emptied one) */
		runq = kthread_runq->active_runq;
		if(!runq->uthread_mask)
		{
			assert(!runq->uthread_tot);
			gt_spin_unlock(&(kthread_runq->kthread_runqlock));
			return NULL;
		}
	}

	/* Find the highest priority bucket */
	uprio = LOWEST_BIT_SET(runq->uthread_mask);
	prioq = &(runq->prio_array[uprio]);

	assert(prioq->group_mask);
	ugroup = LOWEST_BIT_SET(prioq->group_mask);

	u_head = &(prioq->group[ugroup]);
	u_obj = TAILQ_FIRST(u_head);
	__rem_from_runqueue(runq, u_obj);

	gt_spin_unlock(&(kthread_runq->kthread_runqlock));
	return(u_obj);
}

extern uthread_struct_t *migrate_uthread(runqueue_t *runq)
{
	unsigned int uprio, ugroup;
	uthread_struct_t *u_obj;
	prio_struct_t *prioq;

	// to migrate, we need to know if there actually are still uthreads
	// then we pick the first uthread and remove it
	if (runq->uthread_tot) {

		for (uprio = 0; uprio < MAX_UTHREAD_PRIORITY; uprio++) {
			prioq = &(runq->prio_array[uprio]);

			for (ugroup = 0; ugroup < MAX_UTHREAD_GROUPS; ugroup++) {
				uthread_head_t *group_head = &(prioq->group[ugroup]);
				u_obj = TAILQ_FIRST(group_head);
				if (u_obj != NULL) {
					__rem_from_runqueue(runq, u_obj);
					return u_obj;
				}
			}
		}
	}

	return NULL;
}

// function to dump the credit queue
static void __credit_queue_dump(kthread_runqueue_t *kthread_runq, const char *event_type)
{
	kthread_context_t *k_ctx;
	k_ctx = kthread_cpu_map[kthread_apic_id()];
	uthread_struct_t *u_obj;
	unsigned int uprio, ugroup;
	int is_list_empty_active;
	int is_list_empty_expired;
	runqueue_t *runq;
	prio_struct_t *prioq;

	// print credit queue dump with this format
	// [2] Credit Queue Dump (Print on refill, yield, load-balance, or periodic)
    // Tag:     GT_CQ|k=<cpu>|event=<refill|yield|lb|periodic>|active=<list>|expired=<list>
    // Example: GT_CQ|k=0|event=refill|active=u1:g0:100/100,u2:g0:50/50|expired=-
    // Rules:   • Must include at least 1 refill dump where every entry has cur == init.
    //          • Must show credits deducted (cur < init) at least once.
    //          • cur must NEVER be greater than init.
    //          • Valid init credit values: {25, 50, 75, 100}.

	printf("GT_CQ|k=%u|event=%s", k_ctx->cpuid, event_type);

	// print contents of the active queue
	printf("|active=");
	runq = kthread_runq->active_runq;
	is_list_empty_active = 1;
	for (uprio = 0; uprio < MAX_UTHREAD_PRIORITY; uprio++) {
		prioq = &(runq->prio_array[uprio]);
		for (ugroup = 0; ugroup < MAX_UTHREAD_GROUPS; ugroup++) {
			uthread_head_t *group_head = &(prioq->group[ugroup]);
			u_obj = TAILQ_FIRST(group_head);
			while (u_obj != NULL) {
				// • Queue Entry:  `u<tid>:g<gid>:<cur>/<init>` (e.g., `u2:g0:50/100`).
                // Separate multiple entries with commas. Use `-` if empty.
				// if the list is not yet empty, continue with a comma
				if (is_list_empty_active == 0) {
					printf(",");
				} 
				printf("u%u:g%u:%d/%d", u_obj->uthread_tid, u_obj->uthread_gid, u_obj->current_credit_amount, u_obj->original_credit_group);

				is_list_empty_active = 0;

				u_obj = TAILQ_NEXT(u_obj, uthread_runq);
			}
		}
	}

	if (is_list_empty_active == 1) {
		printf("-");
	}

	printf("|expired=");
	runq = kthread_runq->expires_runq;
	is_list_empty_expired = 1;
	for (uprio = 0; uprio < MAX_UTHREAD_PRIORITY; uprio++) {
		prioq = &(runq->prio_array[uprio]);
		for (ugroup = 0; ugroup < MAX_UTHREAD_GROUPS; ugroup++) {
			uthread_head_t *group_head = &(prioq->group[ugroup]);
			u_obj = TAILQ_FIRST(group_head);
			while (u_obj != NULL) {
				// • Queue Entry:  `u<tid>:g<gid>:<cur>/<init>` (e.g., `u2:g0:50/100`).
                // Separate multiple entries with commas. Use `-` if empty.
				// if the list is not yet empty, continue with a comma
				if (is_list_empty_expired == 0) {
					printf(",");
				} 
				printf("u%u:g%u:%d/%d", u_obj->uthread_tid, u_obj->uthread_gid, u_obj->current_credit_amount, u_obj->original_credit_group);

				is_list_empty_expired = 0;

				u_obj = TAILQ_NEXT(u_obj, uthread_runq);
			}
		}
	}

	if (is_list_empty_expired == 1) {
		printf("-");
	}

	printf("\n");
	return;
}

// function to dump the credit queue with lock
extern void credit_queue_dump(kthread_runqueue_t *kthread_runq, const char *event_type)
{
	gt_spin_lock(&(kthread_runq->kthread_runqlock));
	kthread_runq->kthread_runqlock.holder = 0x05;
	__credit_queue_dump(kthread_runq, event_type);
	gt_spin_unlock(&(kthread_runq->kthread_runqlock));
	return;
}

extern uthread_struct_t *sched_find_best_uthread_credit_scheduler(kthread_runqueue_t *kthread_runq)
{
	/* [1] Tries to find the uthread with the hgest credit in active-runq.
	 * [2] Found - Jump to [FOUND]
	 * [3] Switches runqueues (active/expires)
	 * [4] Repeat [1] through [2]
	 * [NOT FOUND] Return NULL(no more jobs)
	 * [FOUND] Remove uthread from pq and return it. */

	runqueue_t *runq;
	prio_struct_t *prioq;
	uthread_struct_t *best_uthread = NULL;
	uthread_struct_t *u_obj;
	unsigned int uprio, ugroup;
	int largest_credit = -1;
	// parameter to track if we need to refill so that cur == init (this happens if we swap the queues)
	int is_refill_needed = 0;

	gt_spin_lock(&(kthread_runq->kthread_runqlock));

	runq = kthread_runq->active_runq;

	kthread_runq->kthread_runqlock.holder = 0x06;
	if(!(runq->uthread_mask))
	{ /* No jobs in active. switch runqueue */
		assert(!runq->uthread_tot);
		kthread_runq->active_runq = kthread_runq->expires_runq;
		kthread_runq->expires_runq = runq;

		/* pick from the swapped-in queue (was re-reading the emptied one) */
		runq = kthread_runq->active_runq;
		if(!runq->uthread_mask)
		{
			assert(!runq->uthread_tot);
			gt_spin_unlock(&(kthread_runq->kthread_runqlock));
			return NULL;
		}

		// mark that uthread needs to be refilled 
		is_refill_needed = 1;
	}


	// scan all buckets and find one with the largest credit

	for (uprio = 0; uprio < MAX_UTHREAD_PRIORITY; uprio++) {
		prioq = &(runq->prio_array[uprio]);

		for (ugroup = 0; ugroup < MAX_UTHREAD_GROUPS; ugroup++) {

			uthread_head_t *group_head = &(prioq->group[ugroup]);

			u_obj = TAILQ_FIRST(group_head);
			while (u_obj != NULL) {
				// we need to refill the uthread to ensure it has credits for next run
				if (is_refill_needed == 1) {
					u_obj->current_credit_amount = u_obj->original_credit_group;
				}

				// get the largest credit possible
				if (u_obj->current_credit_amount > largest_credit) {
					largest_credit = u_obj->current_credit_amount;
					best_uthread = u_obj;
				}

				u_obj = TAILQ_NEXT(u_obj, uthread_runq);
			}
		}
	}

	if(is_refill_needed == 1) {
		// since there is already a lock, we don't use the locked function
		__credit_queue_dump(kthread_runq, "refill");
	}

	// remove best uthread if it exists
	if (best_uthread != NULL) {
		__rem_from_runqueue(runq, best_uthread);
	}

	gt_spin_unlock(&(kthread_runq->kthread_runqlock));
	return(best_uthread);
}
