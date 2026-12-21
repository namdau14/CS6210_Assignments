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


#define ROWS 512
#define COLS ROWS
#define SIZE COLS

#define NUM_CPUS 2
#define NUM_GROUPS NUM_CPUS
#define PER_GROUP_COLS (SIZE/NUM_GROUPS)

#define NUM_THREADS 32
#define PER_THREAD_ROWS (SIZE/NUM_THREADS)

// define new values for matrix combination
#define NUM_CREDIT_GROUPS 4
#define MATRIX_SIZES 4
#define NUM_UTHREAD_PER_COMBINATION 8
#define NUM_COMBINATIONS (NUM_CREDIT_GROUPS * MATRIX_SIZES)
#define NUM_UTHREADS (NUM_CREDIT_GROUPS * MATRIX_SIZES * NUM_UTHREAD_PER_COMBINATION) 

// define credit groups and matrix sizes
static const int credit_values[NUM_CREDIT_GROUPS] = {25, 50, 75, 100};
static const int size_values[MATRIX_SIZES] = {32, 64, 128, 256};


// define config variables that will be used to control the output of running commands

// varible to determine the scheduler (priority or credit)
int scheduler = 0;

// variable to decide if load balancing should be run or not
int load_balancing = 0;

// variable to decide if we are enabling gt_yield
int gt_yield_enabling = 0;

// fix a bug so that program only terminates after all uthreads have been created to prevent early exits
volatile int all_uthreads_created = 0;


/* A[SIZE][SIZE] X B[SIZE][SIZE] = C[SIZE][SIZE]
 * Let T(g, t) be thread 't' in group 'g'. 
 * T(g, t) is responsible for multiplication : 
 * A(rows)[(t-1)*SIZE -> (t*SIZE - 1)] X B(cols)[(g-1)*SIZE -> (g*SIZE - 1)] */

typedef struct matrix
{
	int m[256][256]; // make sure it is the largest value to account for all matrix multiplication scenarios

	int rows;
	int cols;
	unsigned int reserved[2];
} matrix_t;


typedef struct __uthread_arg
{
	matrix_t *_A, *_B, *_C;

	// define each matrix separately since each uthread has their own matrix
	matrix_t A, B, C; 
	unsigned int reserved0;

	unsigned int tid;
	unsigned int gid;
	int start_row; /* start_row -> (start_row + PER_THREAD_ROWS) */
	int start_col; /* start_col -> (start_col + PER_GROUP_COLS) */

	// add fields to uthread_arg for credit and matrix size
	// credit group is used to build the csv file later
	// matrix size is required to perform correct multiplication
	int original_credit_group;
	int original_matrix_size;

	// define the uthread group name for csv file
	char uthread_group_name[16];

}uthread_arg_t;

struct timeval tv1;

// the size of the matrix can now change depend on the uthread, so we need to make sure we have the correct size for multiplication
static void generate_matrix(matrix_t *mat, int val, int matrix_size)
{

	int i,j;
	mat->rows = matrix_size;
	mat->cols = matrix_size;
	for(i = 0; i < mat->rows;i++)
		for( j = 0; j < mat->cols; j++ )
		{
			mat->m[i][j] = val;
		}
	return;
}

extern int uthread_create(uthread_t *, int (*)(void *), void *, uthread_group_t, int, int);

// we no longer use one mulmat function, but instead it is now performed per thread
// static int uthread_mulmat(void *p)
// {
// 	int i, j, k;
// 	int start_row, end_row;
// 	int start_col, end_col;
// 	unsigned int cpuid;
// 	struct timeval tv2;

// #define ptr ((uthread_arg_t *)p)

// 	i=0; j= 0; k=0;

// 	start_row = ptr->start_row;
// 	end_row = (ptr->start_row + PER_THREAD_ROWS);

// #ifdef GT_GROUP_SPLIT
// 	start_col = ptr->start_col;
// 	end_col = (ptr->start_col + PER_THREAD_ROWS);
// #else
// 	start_col = 0;
// 	end_col = SIZE;
// #endif

// #ifdef GT_THREADS
// 	cpuid = kthread_cpu_map[kthread_apic_id()]->cpuid;
// 	fprintf(stderr, "\nThread(id:%d, group:%d, cpu:%d) started",ptr->tid, ptr->gid, cpuid);
// #else
// 	fprintf(stderr, "\nThread(id:%d, group:%d) started",ptr->tid, ptr->gid);
// #endif

// 	for(i = start_row; i < end_row; i++)
// 		for(j = start_col; j < end_col; j++)
// 			for(k = 0; k < SIZE; k++)
// 				ptr->_C->m[i][j] += ptr->_A->m[i][k] * ptr->_B->m[k][j];

// 	gettimeofday(&tv2,NULL); /* tv2 was never set in the GT_THREADS branch */
// 	{
// 		/* Normalize : %lu on a negative usec diff printed garbage */
// 		long t_sec = tv2.tv_sec - tv1.tv_sec;
// 		long t_usec = tv2.tv_usec - tv1.tv_usec;
// 		if(t_usec < 0)
// 		{
// 			t_sec--;
// 			t_usec += 1000000;
// 		}
// #ifdef GT_THREADS
// 		fprintf(stderr, "\nThread(id:%d, group:%d, cpu:%d) finished (TIME : %ld s and %ld us)",
// 				ptr->tid, ptr->gid, cpuid, t_sec, t_usec);
// #else
// 		fprintf(stderr, "\nThread(id:%d, group:%d) finished (TIME : %ld s and %ld us)",
// 				ptr->tid, ptr->gid, t_sec, t_usec);
// #endif
// 	}

// #undef ptr
// 	return 0;
// }

static int uthread_mulmat_per_thread(void *p)
{
	int i, j, k;
	int matrix_size;
	unsigned int cpuid;

#define ptr ((uthread_arg_t *)p)

	i=0; j=0; k=0;
	matrix_size = ptr->original_matrix_size;

#ifdef GT_THREADS
	cpuid = kthread_cpu_map[kthread_apic_id()]->cpuid;
	fprintf(stderr, "\nThread(id:%d, group:%d, cpu:%d) started",ptr->tid, ptr->gid, cpuid);
#else
	fprintf(stderr, "\nThread(id:%d, group:%d) started",ptr->tid, ptr->gid);
#endif

	// perform full matrix multiplication
	for(i = 0; i < matrix_size; i++) {
		for(j = 0; j < matrix_size; j++) {
			for(k = 0; k < matrix_size; k++) {
				ptr->C.m[i][j] += ptr->A.m[i][k] * ptr->B.m[k][j];
			}
		}

		// yield to next thread using the flag 
		// in our case, we are yielding when the multiplication almost finish but haven't completely finished.
		if (gt_yield_enabling == 1 && i == matrix_size - 2) {
			gt_yield();
		}
	}

#ifdef GT_THREADS
		fprintf(stderr, "\nThread(id:%d, group:%d, cpu:%d) finished",
				ptr->tid, ptr->gid, cpuid);
#else
		fprintf(stderr, "\nThread(id:%d, group:%d) finished",
				ptr->tid, ptr->gid);
#endif

#undef ptr
	return 0;
}

// we no longer generate matrices first anymore, but generate them on the fly per uthread
// so this will be commented out
// matrix_t A, B, C;

// static void init_matrices()
// {
// 	generate_matrix(&A, 1);
// 	generate_matrix(&B, 1);
// 	generate_matrix(&C, 0);

// 	return;
// }


void parse_args(int argc, char* argv[])
{
	int inx;

	for(inx=0; inx<argc; inx++)
	{
		if(argv[inx][0]=='-')
		{
			if(!strcmp(&argv[inx][1], "lb"))
			{
				//TODO: add option of load balancing mechanism
				// printf("enable load balancing\n");

				// if we set lb flag, enable load balancing
				load_balancing = 1;
			}
			else if(!strcmp(&argv[inx][1], "s"))
			{
				//TODO: add different types of scheduler
				// enable correct scheduler flag
				inx++;
				if(!strcmp(&argv[inx][0], "0"))
				{
					// printf("use priority scheduler\n");
					scheduler = 0;
				}
				else if(!strcmp(&argv[inx][0], "1"))
				{
					// printf("use credit scheduler\n");
					scheduler = 1;
				}
			}
			else if(!strcmp(&argv[inx][1], "y")) 
			{
				// if we set y flag, enable yield
				gt_yield_enabling = 1;
			}
		}
	}

	return;
}

// define result struct to use for csv file writing
// based on the definition in the README
typedef struct
{
	char group_name[NUM_COMBINATIONS];
	int thread_number;
	long cpu_time;
	long wait_time;
	long exec_time;
} csv_result_per_uthread;

// use NUM_UTHREADS now to define these variables since we need that many threads
uthread_arg_t uargs[NUM_UTHREADS];
uthread_t utids[NUM_UTHREADS];
csv_result_per_uthread uthread_results[NUM_UTHREADS];

// function to record the CSV result for a particular thread when we are finished running with the credit scheduler
extern void write_csv_result_for_thread(uthread_struct_t *u_obj)
{
	// get the thread id and the object pointing to it
	unsigned int tid = u_obj->uthread_tid;
	uthread_arg_t *uarg = &uargs[tid];

	// define creation time and completion time of uthread
	struct timeval uthread_completion_time = u_obj->uthread_completion_time;
	struct timeval uthread_creation_time = u_obj->uthread_creation_time;

	// calculate cpu_time, wait_time, exec_time
	// using the same logic as uthread_mulmat
	long t_sec = uthread_completion_time.tv_sec - uthread_creation_time.tv_sec;
	long t_usec = uthread_completion_time.tv_usec - uthread_creation_time.tv_usec;

	if(t_usec < 0)
	{
		t_sec--;
		t_usec += 1000000;
	}
	long exec_usec = t_sec * 1000000L + t_usec;
	long cpu_usec = u_obj->cpu_time;
	long wait_usec = exec_usec - cpu_usec;

	// define the group name
	strcpy(uthread_results[tid].group_name, uarg->uthread_group_name);

	// divide the thread by the number of combination to get the thread group for the csv file
	uthread_results[tid].thread_number = tid % NUM_UTHREAD_PER_COMBINATION;

	// set the time value
	uthread_results[tid].cpu_time = cpu_usec;
	uthread_results[tid].wait_time = wait_usec;
	uthread_results[tid].exec_time = exec_usec;

	return;
}

// function to actually write the results to the csv files Detailed_output.csv and Cummulative_output.csv
static void write_detailed_output_csv(void)
{
	// create file Detailed_output.csv
	FILE *f_detailed = fopen("Detailed_output.csv", "w");

	if (f_detailed == NULL) {
		fprintf(stderr, "Error opening file Detailed_output.csv\n");
		return;
	}

	// write the headeer line
	fprintf(f_detailed, "group_name,thread_number,cpu_time(us),wait_time(us),exec_time(us)\n");

	int thread;

	// record each uthread's results to Detailed_output.csv
	for(thread = 0; thread < NUM_UTHREADS; thread++) {
		csv_result_per_uthread *result = &uthread_results[thread];
		int thread_number = result->thread_number;
		long cpu_time = result->cpu_time;
		long wait_time = result->wait_time;
		long exec_time = result->exec_time;
		fprintf(f_detailed, "%s,%d,%ld,%ld,%ld\n", result->group_name, thread_number, cpu_time, wait_time, exec_time);
	}
	
    // close the file
	fclose(f_detailed);

	return;
}

static void write_cummulative_output_csv(void) 
{
	// define arrays to store sum of cpu_time, wait_time, exec_time per combinations
	double sum_cpu_time[NUM_COMBINATIONS];
	double sum_wait_time[NUM_COMBINATIONS];
	double sum_exec_time[NUM_COMBINATIONS];

	// prefilled them with 0 values to prevent garbage values from memory

	for(int i = 0; i < NUM_COMBINATIONS; i++) {
		sum_cpu_time[i] = 0;
		sum_wait_time[i] = 0;
		sum_exec_time[i] = 0;
	}

	int thread;
	int combination;

	// record the sum of each combination
	for (thread = 0; thread < NUM_UTHREADS; thread++) {
		combination = thread / NUM_UTHREAD_PER_COMBINATION;
		csv_result_per_uthread *result = &uthread_results[thread];
		sum_cpu_time[combination]  += result->cpu_time;
		sum_wait_time[combination] += result->wait_time;
		sum_exec_time[combination] += result->exec_time;
	}

	// create file Cummulative_output.csv
	FILE *f_cummulative = fopen("Cummulative_output.csv", "w");

	if (f_cummulative == NULL) {
		fprintf(stderr, "Error opening file Cummulative_output.csv\n");
		return;
	}

	// write header line
	fprintf(f_cummulative, "group_name,mean_cpu_time,mean_wait_time,mean_exec_time\n");

	// write the mean value to the file
	for(combination = 0; combination < NUM_COMBINATIONS; combination++) {
		int thread = combination * NUM_UTHREAD_PER_COMBINATION;
		csv_result_per_uthread *result = &uthread_results[thread];
		double mean_cpu_time = sum_cpu_time[combination] / NUM_UTHREAD_PER_COMBINATION;
		double mean_wait_time = sum_wait_time[combination] / NUM_UTHREAD_PER_COMBINATION;
		double mean_exec_time = sum_exec_time[combination] / NUM_UTHREAD_PER_COMBINATION;
		fprintf(f_cummulative, "%s,%.3f,%.3f,%.3f\n", result->group_name, mean_cpu_time, mean_wait_time, mean_exec_time);
	}

	// close the file
	fclose(f_cummulative);

	return;
}


// add argc and argv to main to call parse_args
int main(int argc, char *argv[])
{
	uthread_arg_t *uarg;
	int inx;

	// string to decide which scheduler to use
	const char *schedule_str;

	// following output_format.text, add `setvbuf(stdout, NULL, _IOLBF, 0);` at start of main() for output formatting
	setvbuf(stdout, NULL, _IOLBF, 0);

	parse_args(argc, argv);


	// following output_format.text, print GT_ARGS with format
	// [1] Startup Configuration (Print ONCE at start) Tag: GT_ARGS|sched=<prio|credit>|lb=<0|1>|yield=<0|1>
	// and output rule: Print each line using a single `printf` with `\n` at the end.

	if (scheduler == 0) {
		schedule_str = "prio";
	} else {
		schedule_str = "credit";
	}

	printf("GT_ARGS|sched=%s|lb=%d|yield=%d\n", schedule_str, load_balancing, gt_yield_enabling);

	gtthread_app_init();

	// this is no longer needed now that we have each thread use its own matrix
	// init_matrices();

	gettimeofday(&tv1,NULL);

	// this is no longer correct, so comment out

// 	for(inx=0; inx<NUM_THREADS; inx++)
// 	{
// 		uarg = &uargs[inx];
// 		uarg->_A = &A;
// 		uarg->_B = &B;
// 		uarg->_C = &C;

// 		uarg->tid = inx;

// 		uarg->gid = (inx % NUM_GROUPS);

// 		uarg->start_row = (inx * PER_THREAD_ROWS);
// #ifdef GT_GROUP_SPLIT
// 		/* Wanted to split the columns by groups !!! */
// 		uarg->start_col = (uarg->gid * PER_GROUP_COLS);
// #endif

// 		uthread_create(&utids[inx], uthread_mulmat, uarg, uarg->gid);
// 	}

	// perform matrix multiplication per thread
	int current_matrix_index = 0;
	for(int cur_credit_group = 0; cur_credit_group < NUM_CREDIT_GROUPS; cur_credit_group++) {
		for(int cur_matrix_size = 0; cur_matrix_size < MATRIX_SIZES; cur_matrix_size++) {
			for(int cur_uthread = 0; cur_uthread < NUM_UTHREAD_PER_COMBINATION; cur_uthread++) {
				uthread_arg_t *uarg = &uargs[current_matrix_index];

				// set tid and gid for recording
				uarg->tid = current_matrix_index;
				uarg->gid = current_matrix_index % NUM_CREDIT_GROUPS;

				uarg->original_credit_group = credit_values[cur_credit_group];
				uarg->original_matrix_size = size_values[cur_matrix_size];

				// store the group name
				sprintf(uarg->uthread_group_name, "c_%d_m_%d", uarg->original_credit_group, uarg->original_matrix_size);

				// generate a matrix for each uthread
				generate_matrix(&uarg->A, 1, uarg->original_matrix_size);
				generate_matrix(&uarg->B, 1, uarg->original_matrix_size);
				generate_matrix(&uarg->C, 0, uarg->original_matrix_size);

				// switch to calling uthead_mulmat_per_thread now
				uthread_create(&utids[current_matrix_index], uthread_mulmat_per_thread, uarg, uarg->gid, uarg->original_credit_group, uarg->original_matrix_size);

				current_matrix_index++;
			}
		}
	}

	// set that uthreads have been created to inform program
	all_uthreads_created = 1;
	
	gtthread_app_exit();

	// write to the csv 
	write_detailed_output_csv();
	write_cummulative_output_csv();

	// following output_format.text, print GT_DONE with format
	// Exit Line (Print ONCE right before successful exit): GT_DONE|threads=128|sched=<prio|credit>|lb=<0|1>|yield=<0|1>
	// and output rule: Print each line using a single `printf` with `\n` at the end.
	printf("GT_DONE|threads=%d|sched=%s|lb=%d|yield=%d\n", NUM_UTHREADS, schedule_str, load_balancing, gt_yield_enabling);

	return(0);
}
