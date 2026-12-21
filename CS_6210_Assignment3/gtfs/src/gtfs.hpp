#ifndef GTFS
#define GTFS

#include <cstdio>
#include <cstdlib>
#include <iostream>
#include <string>
#include <sys/wait.h>
#include <unistd.h>
#include <vector>

using namespace std;

#define PASS "\033[32;1m PASS \033[0m\n"
#define FAIL "\033[31;1m FAIL \033[0m\n"

/* GTFileSystem Data Structures */

#define MAX_FILENAME_LEN (200)
#define MAX_NUM_FILES_PER_DIR (1024)

#define RECORD_HEADER_SIZE (12)
#define TAIL_BYTE (0xFF)

extern int do_verbose;

typedef struct gtfs {
  string dirname;
  int directory_log_fd =
      -1; /* Holds directory log lock so we can release it when close */

  gtfs() = default;
  gtfs(string name, int fd) : dirname(std::move(name)), directory_log_fd(fd) {};

} gtfs_t;

typedef struct file {
  string filename;
  int file_length = 0;
  vector<char>
      memory_segment; /*  Holds memory used to store current file state */
  int file_fd = -1;   /* Holds lock so only one file can open it at a time */
  vector<struct write *> pending_writes; /* Pending writes for syncing */
  gtfs_t *gtfs = NULL;

  file() = default;
  file(string name, int len, vector<char> mem, int fd, gtfs_t *gtfs)
      : filename(std::move(name)), file_length(len),
        memory_segment(std::move(mem)), file_fd(fd), gtfs(gtfs) {};
} file_t;

typedef struct write {
  file_t *current_file = NULL;
  int offset = 0;
  int length = 0;
  vector<char> data;
  bool is_pending =
      false; /* Checks if write is pending or already synced/aborted */

  /*
   * Store old value similar to LRVM set-range
   * The bounds and contents of old-value records are known to
   * RVM from the set-range operations issued during a
   * transaction. Upon commit, old-value records are replaced
   * by new-value records that reflect the current contents of the
   * corresponding ranges of memory
   */

  vector<char> old_value;

  write() = default;
  write(file_t *fp, int offset, int len, const char *new_data)
      : current_file(fp), offset(offset), length(len),
        data(new_data, new_data + len), is_pending(true),
        old_value(fp->memory_segment.begin() + offset,
                  fp->memory_segment.begin() + offset + len) {};
} write_t;

struct record {
  string filename;
  int offset = 0;
  vector<char> data;

  record() = default;
  record(string name, int offset, vector<char> data)
      : filename(std::move(name)), offset(offset), data(std::move(data)) {};
};

/* GTFileSystem API Calls */

gtfs_t *gtfs_init(string directory, int verbose_flag);
int gtfs_clean(gtfs_t *gtfs);
vector<string> gtfs_log_files(gtfs_t *gtfs);

file_t *gtfs_open_file(gtfs_t *gtfs, string filename, int file_length);
int gtfs_close_file(gtfs_t *gtfs, file_t *fl);
int gtfs_remove_file(gtfs_t *gtfs, file_t *fl);

char *gtfs_read_file(gtfs_t *gtfs, file_t *fl, int offset, int length);
write_t *gtfs_write_file(gtfs_t *gtfs, file_t *fl, int offset, int length,
                         const char *data);
int gtfs_sync_write_file(write_t *write_id);
int gtfs_abort_write_file(write_t *write_id);

/* BONUS */

int gtfs_clean_n_bytes(gtfs_t *gtfs, int bytes);
int gtfs_sync_write_file_n_bytes(write_t *write_id, int bytes);

#endif
