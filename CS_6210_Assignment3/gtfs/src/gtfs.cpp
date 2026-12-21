#include <algorithm>
#include <cstdint>
#include <cstring>
#include <fcntl.h>
#include <filesystem>
#include <memory>
#include <sys/file.h>
#include <sys/stat.h>
#include <unordered_map>

#include "gtfs.hpp"

#define VERBOSE_PRINT(verbose, str...)                                         \
  do {                                                                         \
    if (verbose)                                                               \
      cout << "VERBOSE: " << __FILE__ << ":" << __LINE__ << " " << __func__    \
           << "(): " << str;                                                   \
  } while (0)

/* Defined Constants & Macros */

#define GTFS_FILE_DIR ".gtfs_files"
#define GTFS_LOG ".gtfs_log"

#define GTFS_FILE_PATH(dirname, name)                                          \
  ((dirname) + "/" + GTFS_FILE_DIR + "/" + (name))
#define GTFS_FILE_DIR_PATH(dirname) ((dirname) + "/" + GTFS_FILE_DIR)
#define GTFS_LOG_PATH(dirname) ((dirname) + "/" + GTFS_LOG)

/* Global Variables */

int do_verbose;

/* Maps directory names to their gtfs instance */

std::unordered_map<string, gtfs_t *> gtfs_instances;

/*
 * Creates a new GTFS instance in the specified directory and initializes any
 * metadata the file system needs. If the directory is already initialized,
 * returns its existing representation. Calling gtfs_init on a directory left
 * behind by a crashed process will recover it (i.e. every write synced before
 * the crash will be applied) On success returns the directory representation,
 * else NULL
 */

gtfs_t *gtfs_init(string directory, int verbose_flag) {
  do_verbose = verbose_flag;
  gtfs_t *gtfs = NULL;
  VERBOSE_PRINT(do_verbose, "Initializing GTFileSystem inside directory "
                                << directory << "\n");

  /* See if there is existing gtfs instance and create one if necessary */

  auto it = gtfs_instances.find(directory);
  if (it == gtfs_instances.end()) {

    /* Create data directory to store the actual gtfs data */

    std::error_code error_code;
    std::filesystem::create_directory(GTFS_FILE_DIR_PATH(directory),
                                      error_code);

    if (error_code) {
      VERBOSE_PRINT(do_verbose, "[gtfs_init] Error creating data directory: "
                                    << error_code.message() << "\n");
      return NULL;
    }

    /*
     * Create the log file (this is safe since the tests only fork before the
     * forking process has made any GTFS call, so a child never inherits GTFS
     * state (open files, file descriptors, locks))
     * (https://piazza.com/class/mt0lw7p15zt3a4/post/129#folder=project2)
     */

    std::string log_directory = GTFS_LOG_PATH(directory);
    int log_fd = open(log_directory.c_str(), O_RDWR | O_CREAT | O_APPEND,
                      S_IRUSR | S_IWUSR);
    if (log_fd == -1) {
      VERBOSE_PRINT(do_verbose, "Cannot open log file\n");
      return NULL;
    }
    gtfs = new gtfs_t(directory, log_fd);

    /* If init is called after a crash, gtfs should be recovered */

    gtfs_clean(gtfs);

    /* Store in map for O(1) access */

    gtfs_instances[directory] = gtfs;
  } else {
    gtfs = it->second;
  }

  VERBOSE_PRINT(do_verbose, "Success\n");
  return gtfs;
}

vector<record> parse_log(gtfs_t *gtfs) {

  /* Get size of log */

  struct stat st;
  if (fstat(gtfs->directory_log_fd, &st) == -1) {
    return {};
  }
  int log_size = st.st_size;

  /* Read entire log */

  vector<char> buffer(log_size);
  if (pread(gtfs->directory_log_fd, buffer.data(), log_size, 0) != log_size) {
    return {};
  }

  int pos = 0;
  vector<record> logs;

  while (pos + RECORD_HEADER_SIZE <= log_size) {

    /* Get header info */

    int filename_len;
    int offset;
    int len;
    memcpy(&filename_len, &buffer[pos], 4);
    memcpy(&offset, &buffer[pos + 4], 4);
    memcpy(&len, &buffer[pos + 8], 4);

    /* Check for bad record */

    if ((filename_len < 1) || (filename_len > MAX_FILENAME_LEN) ||
        (offset < 0) || (len < 0)) {
      break;
    }

    int record_size = RECORD_HEADER_SIZE + filename_len + len + 1;
    if ((pos + record_size > log_size) ||
        (unsigned char)buffer[pos + record_size - 1] != TAIL_BYTE) {
      break;
    }

    /* Create record */

    int data_pos = pos + RECORD_HEADER_SIZE + filename_len;
    logs.push_back(std::move(record(
        string(buffer.data() + pos + RECORD_HEADER_SIZE, filename_len), offset,
        vector<char>(buffer.begin() + data_pos,
                     buffer.begin() + data_pos + len))));

    pos += record_size;
  }
  return logs;
}

bool apply_records_to_files(gtfs_t *gtfs, vector<record> &records, int n) {

  /* Use negative n for total log clean and positive n for partial log clean */

  unordered_map<string, int> open_fds;
  int bytes_applied = 0;
  bool ok = true;

  for (auto &record : records) {

    /* Get number of bytes to write to file for record */

    int bytes = record.data.size();
    if (n >= 0) {
      int bytes_left =
          n - bytes_applied - RECORD_HEADER_SIZE - record.filename.length();
      if (bytes_left <= 0) {
        break;
      }
      bytes = min(bytes, bytes_left);
      bytes_applied += RECORD_HEADER_SIZE + record.filename.length() +
                       record.data.size() + 1;
    }

    /* Get file descriptor to write to */

    int fd = -1;
    if (open_fds.count(record.filename)) {
      fd = open_fds[record.filename];
    } else {
      fd = open(GTFS_FILE_PATH(gtfs->dirname, record.filename).c_str(), O_RDWR);
      if (fd == -1) {
        ok = false;
        continue;
      }
      open_fds[record.filename] = fd;
    }

    /* Write to file */

    if ((bytes > 0) &&
        !(pwrite(fd, record.data.data(), bytes, record.offset) == bytes)) {
      ok = false;
    }
  }

  /* Close opened file descriptors and persist changes to disk */

  for (auto &[key, val] : open_fds) {
    fsync(val);
    close(val);
  }
  return ok;
}

/*
 * Reduces the size of the file system logs by applying and persisting the
 * logged changes to the files in the directory. After gtfs_clean returns, the
 * total size of the files returned by gtfs_log_files must be smaller than
 * before the call (if the logs held any record), and all synced data must still
 * be readable. On success returns 0, else -1.
 */

int gtfs_clean(gtfs_t *gtfs) {

  /* Error Checking */

  if (gtfs) {
    VERBOSE_PRINT(do_verbose, "Cleaning up GTFileSystem inside directory "
                                  << gtfs->dirname << "\n");
  } else {
    VERBOSE_PRINT(do_verbose, "GTFileSystem does not exist\n");
    return -1;
  }

  flock(gtfs->directory_log_fd, LOCK_EX);
  auto records = parse_log(gtfs);
  if (!apply_records_to_files(gtfs, records, -1) ||
      (ftruncate(gtfs->directory_log_fd, 0) == -1)) {
    flock(gtfs->directory_log_fd, LOCK_UN);
    return -1;
  }
  fsync(gtfs->directory_log_fd);
  flock(gtfs->directory_log_fd, LOCK_UN);

  VERBOSE_PRINT(do_verbose, "Success\n");
  return 0;
}

/*
 * Returns the path of the log file
 */

vector<string> gtfs_log_files(gtfs_t *gtfs) {

  /* Error Checking */

  if (gtfs) {
    VERBOSE_PRINT(do_verbose,
                  "Listing log files of GTFileSystem inside directory "
                      << gtfs->dirname << "\n");
  } else {
    VERBOSE_PRINT(do_verbose, "GTFileSystem does not exist\n");
    return {};
  }

  return {GTFS_LOG_PATH(gtfs->dirname)};
}

bool is_filename_valid(const string &filename) {

  /* A file name is valid if it is 1 to MAX_FILENAME_LEN characters long */

  if (filename.empty() || filename.length() > MAX_FILENAME_LEN) {
    VERBOSE_PRINT(
        do_verbose,
        "Filename must be between 1 and MAX_FILENAME_LEN characters long\n");
    return false;
  }

  /* A file name must contain no / */

  if (!(filename.find('/') == string::npos)) {
    VERBOSE_PRINT(do_verbose, "Filename must contain no /\n");
    return false;
  }

  /* A file name must not be . or .. */

  if (filename == "." || filename == "..") {
    VERBOSE_PRINT(do_verbose, "Filename cannot be . or ..\n");
    return false;
  }

  /* A file name does not end in .gtfs_log */

  string gtfs_log = GTFS_LOG;
  if (filename.length() >= gtfs_log.length() &&
      filename.compare(filename.length() - gtfs_log.length(), gtfs_log.length(),
                       gtfs_log) == 0) {
    VERBOSE_PRINT(do_verbose, "Filename cannot end with .gtfs_log\n");
    return false;
  }

  return true;
}

int number_of_files(gtfs_t *gtfs) {

  /* Count number of files to check if it exceeds MAX_NUM_FILES_PER_DIR */

  std::error_code error_code;
  std::string file_directory = GTFS_FILE_DIR_PATH(gtfs->dirname);
  std::filesystem::directory_iterator it(file_directory, error_code);
  if (error_code) {
    VERBOSE_PRINT(do_verbose,
                  "[number_of_files] Cannot get number of files because of: "
                      << error_code.message() << "\n");
    return -1;
  }
  return std::distance(it, std::filesystem::directory_iterator{});
}

/*
 * Opens file for given gtfs instance.
 * Creates file with memory segment if not already present in directory
 */

file_t *gtfs_open_file(gtfs_t *gtfs, string filename, int file_length) {
  file_t *fl = NULL;

  /* Error Checking */

  if (gtfs) {
    VERBOSE_PRINT(do_verbose, "Opening file " << filename
                                              << " inside directory "
                                              << gtfs->dirname << "\n");
  } else {
    VERBOSE_PRINT(do_verbose, "GTFileSystem does not exist\n");
    return NULL;
  }

  if (is_filename_valid(filename) == false) {
    return NULL;
  }

  if (file_length < 0) {
    VERBOSE_PRINT(do_verbose, "file_length cannot be negative\n");
    return NULL;
  }

  /* Apply lock for concurrency */

  if (flock(gtfs->directory_log_fd, LOCK_EX) == -1) {
    VERBOSE_PRINT(do_verbose,
                  "Cannot lock directory " << gtfs->dirname << "\n");
    return NULL;
  }

  /* Checks if file exists already */

  std::string full_file_path = GTFS_FILE_PATH(gtfs->dirname, filename);
  std::error_code error_code;
  bool does_file_exist = std::filesystem::exists(full_file_path, error_code);

  if (error_code) {
    VERBOSE_PRINT(do_verbose, "Cannot check if file exists because of error: "
                                  << error_code.message() << "\n");
    flock(gtfs->directory_log_fd, LOCK_UN);
    return NULL;
  }

  /* Checks if file would exceed max number of files in directory */

  if (does_file_exist == false &&
      number_of_files(gtfs) >= MAX_NUM_FILES_PER_DIR) {
    VERBOSE_PRINT(do_verbose, "Directory cannot have more than "
                                  << MAX_NUM_FILES_PER_DIR << " files\n");
    flock(gtfs->directory_log_fd, LOCK_UN);
    return NULL;
  }

  /* Create file and corresponding memory segment with length file_length */

  int fd = open(full_file_path.c_str(), O_RDWR | O_CREAT, S_IRUSR | S_IWUSR);

  if (fd == -1) {
    VERBOSE_PRINT(do_verbose, "Cannot open file " << full_file_path << "\n");
    flock(gtfs->directory_log_fd, LOCK_UN);
    return NULL;
  }

  /* A file can be open in only one place at a time.
   * Opening a file that is already open, in another process or in the same
   * process, fails
   */

  if (flock(fd, LOCK_EX | LOCK_NB) == -1) {
    VERBOSE_PRINT(
        do_verbose,
        "File is already open in another process or in the same process\n");
    close(fd);
    flock(gtfs->directory_log_fd, LOCK_UN);
    return NULL;
  }

  /* Get file_size and compare with file_length */

  uintmax_t current_file_length =
      std::filesystem::file_size(full_file_path, error_code);
  if (error_code) {
    VERBOSE_PRINT(do_verbose,
                  "Cannot get file size: " << error_code.message() << "\n");
    close(fd);
    flock(gtfs->directory_log_fd, LOCK_UN);
    return NULL;
  }

  /* If file_length is smaller than the existing file length, the operation is
   * not permitted */

  if (current_file_length > (uintmax_t)file_length) {
    VERBOSE_PRINT(do_verbose,
                  "Operation not allowed because of data loss concern\n");
    close(fd);
    flock(gtfs->directory_log_fd, LOCK_UN);
    return NULL;
  }

  /* If the file exists but is shorter than file_length, extend it */

  if (current_file_length < (uintmax_t)file_length) {
    std::filesystem::resize_file(full_file_path, file_length, error_code);
    if (error_code) {
      VERBOSE_PRINT(do_verbose, "Cannot extend file: "
                                    << full_file_path << "because of error: "
                                    << error_code.message() << "\n");
      close(fd);
      flock(gtfs->directory_log_fd, LOCK_UN);
      return NULL;
    }
  }

  /* Create and fill memory segment up with most up-to-date file data */

  std::vector<char> memory_segment(file_length, 0);
  pread(fd, memory_segment.data(), file_length, 0);

  auto records = parse_log(gtfs);
  for (auto &record : records) {
    if (record.filename == filename) {
      copy(record.data.begin(), record.data.end(),
           memory_segment.begin() + record.offset);
    }
  }

  flock(gtfs->directory_log_fd, LOCK_UN);

  /* Create new file object */

  fl = new file(filename, file_length, std::move(memory_segment), fd, gtfs);

  VERBOSE_PRINT(do_verbose, "Success\n");
  return fl;
}

/*
 * Closes the file and updates the file system metadata.
 * Writes that were not synced before the close are discarded.
 * The file_t stays valid after the close, so it can be passed to
 * gtfs_remove_file.
 */

int gtfs_close_file(gtfs_t *gtfs, file_t *fl) {

  /* Error Checking */

  if (gtfs && fl) {
    VERBOSE_PRINT(do_verbose, "Closing file " << fl->filename
                                              << " inside directory "
                                              << gtfs->dirname << "\n");
  } else {
    VERBOSE_PRINT(do_verbose, "GTFileSystem or file does not exist\n");
    return -1;
  }

  if (fl->file_fd == -1) {
    VERBOSE_PRINT(do_verbose,
                  "Cannot close file since it's currently not open\n");
    return -1;
  }

  /* Release the memory segment */

  fl->memory_segment = std::vector<char>();

  /* Set unsynced writes to not pending and clear the pending writes vector */

  for (write_t *write : fl->pending_writes) {
    write->is_pending = false;
  }
  fl->pending_writes.clear();

  /* Close file */

  close(fl->file_fd);
  fl->file_fd = -1;

  VERBOSE_PRINT(do_verbose, "Success\n");
  return 0;
}

/*
 * Removes the file and updates the file system metadata.
 * This operation is not permitted on a file that is open,
 * in this process or in another one, or on a file that was already removed.
 * Opening a file with the same name afterwards creates a new, empty file.
 */

int gtfs_remove_file(gtfs_t *gtfs, file_t *fl) {

  /* Error Checking */

  if (gtfs && fl) {
    VERBOSE_PRINT(do_verbose, "Removing file " << fl->filename
                                               << " inside directory "
                                               << gtfs->dirname << "\n");
  } else {
    VERBOSE_PRINT(do_verbose, "GTFileSystem or file does not exist\n");
    return -1;
  }

  /* Apply lock for concurrency */

  if (flock(gtfs->directory_log_fd, LOCK_EX) == -1) {
    VERBOSE_PRINT(do_verbose,
                  "Cannot lock directory " << gtfs->dirname << "\n");
    return -1;
  }

  string full_file_path = GTFS_FILE_PATH(gtfs->dirname, fl->filename);
  int fd = open(full_file_path.c_str(), O_RDWR, S_IRUSR | S_IWUSR);

  /* Check if file is already removed */

  if (fd == -1) {
    VERBOSE_PRINT(do_verbose, "File does not exist\n");
    flock(gtfs->directory_log_fd, LOCK_UN);
    return -1;
  }

  /* Check if the file is open in this process or another process */

  if (flock(fd, LOCK_EX | LOCK_NB) == -1) {
    VERBOSE_PRINT(
        do_verbose,
        "File is already open in another process or in the same process\n");
    close(fd);
    flock(gtfs->directory_log_fd, LOCK_UN);
    return -1;
  }

  auto records = parse_log(gtfs);
  if (!apply_records_to_files(gtfs, records, -1) ||
      (ftruncate(gtfs->directory_log_fd, 0) == -1)) {
    close(fd);
    flock(gtfs->directory_log_fd, LOCK_UN);
    return -1;
  }
  fsync(gtfs->directory_log_fd);

  if (unlink(full_file_path.c_str()) == -1) {
    close(fd);
    flock(gtfs->directory_log_fd, LOCK_UN);
    return -1;
  }

  close(fd);
  flock(gtfs->directory_log_fd, LOCK_UN);

  VERBOSE_PRINT(do_verbose, "Success\n");
  return 0;
}

/*
 * Returns a pointer to the most recent data of an open file,
 * from offset up to offset+length, followed by a terminating '\0'.
 * The most recent data includes writes that are not synced yet.
 * If nothing was written at that offset, returns a pointer to an empty string
 * "". A read outside the file (negative offset or length, or offset+length
 * larger than the file length) fails. A read of length 0 inside the file,
 * including at offset equal to the file length, is valid and returns "". On
 * success returns a pointer to the data read, else NULL.
 */

char *gtfs_read_file(gtfs_t *gtfs, file_t *fl, int offset, int length) {
  char *ret_data = NULL;

  /* Error Checking */

  if (gtfs && fl) {
    VERBOSE_PRINT(do_verbose, "Reading "
                                  << length << " bytes starting from offset "
                                  << offset << " inside file " << fl->filename
                                  << "\n");
  } else {
    VERBOSE_PRINT(do_verbose, "GTFileSystem or file does not exist\n");
    return NULL;
  }

  if (fl->file_fd == -1) {
    VERBOSE_PRINT(do_verbose,
                  "Cannot read file since it's currently not open\n");
    return ret_data;
  }

  if (offset < 0 || length < 0 || offset > fl->file_length ||
      length > fl->file_length - offset) {
    VERBOSE_PRINT(do_verbose, "Cannot read outside the file\n");
    return ret_data;
  }

  /* Read of length 0 inside the file, including at offset == file length, is
   * validand returns empty string */

  if (length == 0) {
    ret_data = new char[1];
    *ret_data = '\0';
    return ret_data;
  }

  /* Return most recent data */

  ret_data = new char[length + 1];
  auto start = fl->memory_segment.begin() + offset;
  copy(start, start + length, ret_data);
  ret_data[length] = '\0';

  VERBOSE_PRINT(do_verbose, "Success\n");
  return ret_data;
}

/*
 * Starts a write of data into an open file at offset and updates the in-memory
 * metadata, so that the unmodified file contents can be restored after a crash.
 * A write outside the file (same rule as for reads) fails; a write of length 0
 * inside the file is valid. The write uses exactly the first length bytes of
 * data: the buffer may be longer, and it need not end in '\0'. The call copies
 * data: the caller may reuse or free its buffer as soon as the call returns. On
 * success returns a pointer to the write operation, so that it can later be
 * synced or aborted, else NULL.
 */

write_t *gtfs_write_file(gtfs_t *gtfs, file_t *fl, int offset, int length,
                         const char *data) {

  /* Error Checking */

  if (gtfs && fl) {
    VERBOSE_PRINT(do_verbose, "Writing "
                                  << length << " bytes starting from offset "
                                  << offset << " inside file " << fl->filename
                                  << "\n");
  } else {
    VERBOSE_PRINT(do_verbose, "GTFileSystem or file does not exist\n");
    return NULL;
  }

  if (!data) {
    VERBOSE_PRINT(do_verbose, "Data to write does not exist\n");
    return NULL;
  }

  /* Checks if the file is open and if the bounds are inside of file */

  if (fl->file_fd == -1) {
    VERBOSE_PRINT(do_verbose,
                  "Cannot write into file since it's currently not open\n");
    return NULL;
  }

  if (offset < 0 || length < 0 || offset > fl->file_length ||
      length > fl->file_length - offset) {
    VERBOSE_PRINT(do_verbose, "Cannot write outside the file\n");
    return NULL;
  }

  /* Create write object with new/old data for redo/undo */

  write_t *write_id = new write_t(fl, offset, length, data);

  /* Apply write to memory segment and add write to pending writes */

  copy(data, data + length, fl->memory_segment.begin() + offset);
  fl->pending_writes.push_back(write_id);

  VERBOSE_PRINT(do_verbose, "Success\n");
  return write_id;
}

vector<char> serialize_record(write_t *w) {
  int filename_len = w->current_file->filename.length();
  int offset = w->offset;
  int len = w->length;

  /* RECORD FORMAT
   * File Name Len (4 bytes)
   * Write Offset (4 bytes)
   * Write Len (4 bytes)
   * File Name (variable)
   * Write Content (variable)
   * Tail Byte (1 byte)
   */

  vector<char> record(RECORD_HEADER_SIZE);
  memcpy(&record[0], &filename_len, 4);
  memcpy(&record[4], &offset, 4);
  memcpy(&record[8], &len, 4);
  record.insert(record.end(), w->current_file->filename.begin(),
                w->current_file->filename.end());
  record.insert(record.end(), w->data.begin(), w->data.end());
  record.push_back(TAIL_BYTE);
  return record;
}

int append_records_to_log(gtfs_t *gtfs, vector<write_t *> &writes, int n) {

  /* Use negative n for total sync and positive n for partial sync */

  vector<char> out;
  int num_logs = 0;

  /* Aggregates all pending writes */

  for (int i = 0; i < writes.size(); i++) {
    auto record = serialize_record(writes[i]);
    out.insert(out.end(), record.begin(),
               record.begin() +
                   min((n < 0) ? record.size() : n, record.size()));
    if ((n >= 0) && (n < record.size())) {
      break;
    }
    n -= record.size();
    num_logs++;
  }

  /* Writes output to log and disk */

  return ((::write(gtfs->directory_log_fd, out.data(), out.size()) ==
           out.size()) &&
          !fsync(gtfs->directory_log_fd))
             ? num_logs
             : -1;
}

int find_write(write_t *w) {

  /* Find index of given write in pending write vector */

  for (int i = 0; i < w->current_file->pending_writes.size(); i++) {
    if (w == w->current_file->pending_writes[i]) {
      return i;
    }
  }
  return -1;
}

/*
 * Finalizes the write started by the corresponding gtfs_write_file() call.
 * It must persist enough information to disk that the data can be restored
 * after the program crashes. On success returns the number of bytes written,
 * else -1.
 */

int gtfs_sync_write_file(write_t *write_id) {
  int ret = -1;

  /* Error Checking */

  if (write_id) {
    VERBOSE_PRINT(do_verbose, "Persisting write of "
                                  << write_id->length
                                  << " bytes starting from offset "
                                  << write_id->offset << " inside file "
                                  << write_id->current_file->filename << "\n");
  } else {
    VERBOSE_PRINT(do_verbose, "Write operation does not exist\n");
    return ret;
  }

  if (!write_id->is_pending) {
    VERBOSE_PRINT(do_verbose, "Cannot sync a non-pending write\n");
    return ret;
  }

  /* Gets all writes that must be synced */

  int index = find_write(write_id);
  auto &pending_writes = write_id->current_file->pending_writes;
  auto &gtfs = write_id->current_file->gtfs;
  vector<write_t *> writes(pending_writes.begin(),
                           pending_writes.begin() + index + 1);

  /* Writes to log under lock */

  flock(gtfs->directory_log_fd, LOCK_EX);
  int applied = append_records_to_log(gtfs, writes, -1);
  flock(gtfs->directory_log_fd, LOCK_UN);

  if (applied < 0) {
    return ret;
  }

  /* Removes synced writes and sets pending to false */

  for (auto &w : writes) {
    w->is_pending = false;
  }
  pending_writes.erase(pending_writes.begin(),
                       pending_writes.begin() + index + 1);

  ret = write_id->length;
  VERBOSE_PRINT(do_verbose, "Success\n");
  return ret;
}

/*
 * Restores the file contents to what they were before the gtfs_write_file()
 * call. On success returns 0, else -1.
 */

int gtfs_abort_write_file(write_t *write_id) {
  /* Error Checking */

  if (write_id) {
    VERBOSE_PRINT(do_verbose, "Aborting write of "
                                  << write_id->length
                                  << " bytes starting from offset "
                                  << write_id->offset << " inside file "
                                  << write_id->current_file->filename << "\n");
  } else {
    VERBOSE_PRINT(do_verbose, "Write operation does not exist\n");
    return -1;
  }

  if (write_id->is_pending == false) {
    VERBOSE_PRINT(do_verbose, "Cannot abort a non-pending write\n");
    return -1;
  }

  /* Gets index of last write to be aborted */

  auto &file = write_id->current_file;
  int index = find_write(write_id);

  /* Undoes the writes from present to given write, removes aborted writes, and
   * sets pending to false */

  for (int i = file->pending_writes.size() - 1; i >= index; i--) {
    auto &w = file->pending_writes[i];
    copy(w->old_value.begin(), w->old_value.end(),
         file->memory_segment.begin() + w->offset);
    w->is_pending = false;
  }
  file->pending_writes.resize(index);

  VERBOSE_PRINT(do_verbose, "Success.\n");
  return 0;
}

/*
 * Cleans only n bytes in order to simulate a crash
 */

int gtfs_clean_n_bytes(gtfs_t *gtfs, int bytes) {

  /* Error Checking */

  if (gtfs) {
    VERBOSE_PRINT(do_verbose, "Cleaning up [ "
                                  << bytes
                                  << " bytes ] GTFileSystem inside directory "
                                  << gtfs->dirname << "\n");
  } else {
    VERBOSE_PRINT(do_verbose, "GTFileSystem does not exist\n");
    return -1;
  }

  if (bytes < 0) {
    return -1;
  }

  /* Clean log */

  flock(gtfs->directory_log_fd, LOCK_EX);
  auto records = parse_log(gtfs);

  /* For cleaning, log includes metadata, so we also have to include it */
  uint64_t total_log_bytes = 0;
  for (auto &record : records) {
    total_log_bytes +=
        RECORD_HEADER_SIZE + record.filename.size() + record.data.size() + 1;
  }

  bool ok = apply_records_to_files(gtfs, records, bytes);

  if (ok && bytes >= total_log_bytes) {
    ok = (ftruncate(gtfs->directory_log_fd, 0) == 0) &&
         (fsync(gtfs->directory_log_fd) == 0);
  }

  flock(gtfs->directory_log_fd, LOCK_UN);

  if (!ok) {
    return -1;
  }

  VERBOSE_PRINT(do_verbose, "Success\n");
  return 0;
}

/*
 * Syncs only n bytes in order to simulate a crash
 */

int gtfs_sync_write_file_n_bytes(write_t *write_id, int bytes) {

  /* Error Checking */

  if (write_id) {
    VERBOSE_PRINT(do_verbose, "Persisting [ "
                                  << bytes << " bytes ] write of "
                                  << write_id->length
                                  << " bytes starting from offset "
                                  << write_id->offset << " inside file "
                                  << write_id->current_file->filename << "\n");
  } else {
    VERBOSE_PRINT(do_verbose, "Write operation does not exist\n");
    return -1;
  }

  if (!write_id->is_pending || (bytes < 0)) {
    return -1;
  }

  /* Gets all writes that must be synced */

  int index = find_write(write_id);
  auto &pending_writes = write_id->current_file->pending_writes;
  auto &gtfs = write_id->current_file->gtfs;
  vector<write_t *> writes(pending_writes.begin(),
                           pending_writes.begin() + index + 1);

  /* Writes to log under lock */

  flock(gtfs->directory_log_fd, LOCK_EX);
  int applied = append_records_to_log(gtfs, writes, bytes);
  flock(gtfs->directory_log_fd, LOCK_UN);

  if (applied < 0) {
    return -1;
  }

  /* Removes synced writes and sets pending to false */

  for (int i = 0; i < applied; i++) {
    pending_writes[i]->is_pending = false;
  }
  pending_writes.erase(pending_writes.begin(),
                       pending_writes.begin() + applied);

  VERBOSE_PRINT(do_verbose, "Success\n");
  return 0;
}
