#include "../src/gtfs.hpp"

#include <sys/stat.h>

/* Assumes files are located within the current directory */

string directory;
int verbose;

/* Test 1: Testing that data written by one process is then successfully read by
 * another process */

void writer() {
  gtfs_t *gtfs = gtfs_init(directory, verbose);
  string filename = "test1.txt";
  file_t *fl = gtfs_open_file(gtfs, filename, 100);

  string str = "Hi, I'm the writer.\n";
  write_t *wrt = gtfs_write_file(gtfs, fl, 10, str.length(), str.c_str());
  gtfs_sync_write_file(wrt);

  gtfs_close_file(gtfs, fl);
}

void reader() {
  gtfs_t *gtfs = gtfs_init(directory, verbose);
  string filename = "test1.txt";
  file_t *fl = gtfs_open_file(gtfs, filename, 100);

  string str = "Hi, I'm the writer.\n";
  char *data = gtfs_read_file(gtfs, fl, 10, str.length());
  if (data != NULL) {
    str.compare(string(data)) == 0 ? cout << PASS : cout << FAIL;
  } else {
    cout << FAIL;
  }
  gtfs_close_file(gtfs, fl);
}

void test_write_read() {
  int pid;
  pid = fork();
  if (pid < 0) {
    perror("fork");
    exit(-1);
  }
  if (pid == 0) {
    writer();
    exit(0);
  }
  waitpid(pid, NULL, 0);
  reader();
}

/* Test 2: Testing that aborting a write returns the file to its original
 * contents */

void test_abort_write() {

  gtfs_t *gtfs = gtfs_init(directory, verbose);
  string filename = "test2.txt";
  file_t *fl = gtfs_open_file(gtfs, filename, 100);

  string str = "Testing string.\n";
  write_t *wrt1 = gtfs_write_file(gtfs, fl, 0, str.length(), str.c_str());
  gtfs_sync_write_file(wrt1);

  write_t *wrt2 = gtfs_write_file(gtfs, fl, 20, str.length(), str.c_str());
  gtfs_abort_write_file(wrt2);

  /* First write was synced so reading should be successful */

  char *data1 = gtfs_read_file(gtfs, fl, 0, str.length());

  /* Second write was aborted and there was no string written at that offset */

  char *data2 = gtfs_read_file(gtfs, fl, 20, str.length());
  if (data1 != NULL && str.compare(string(data1)) == 0 && data2 != NULL &&
      string(data2).compare("") == 0) {
    cout << PASS;
  } else {
    cout << FAIL;
  }
  gtfs_close_file(gtfs, fl);
}

/* Test 3: Testing that the logs are truncated */

/* Total size in bytes of the files returned by gtfs_log_files */

long log_size(gtfs_t *gtfs) {
  long total = 0;
  for (const string &path : gtfs_log_files(gtfs)) {
    struct stat st;
    if (stat(path.c_str(), &st) == 0) {
      total += st.st_size;
    }
  }
  return total;
}

void test_truncate_log() {

  gtfs_t *gtfs = gtfs_init(directory, verbose);
  string filename = "test3.txt";
  file_t *fl = gtfs_open_file(gtfs, filename, 100);

  string str = "Testing string.\n";
  write_t *wrt1 = gtfs_write_file(gtfs, fl, 0, str.length(), str.c_str());
  gtfs_sync_write_file(wrt1);

  write_t *wrt2 = gtfs_write_file(gtfs, fl, 20, str.length(), str.c_str());
  gtfs_sync_write_file(wrt2);

  cout << "Before GTFS cleanup\n";
  system("ls -l .");
  long before = log_size(gtfs);

  int ret = gtfs_clean(gtfs);

  cout << "After GTFS cleanup\n";
  system("ls -l .");
  long after = log_size(gtfs);

  cout << "Log size before: " << before << " bytes, after: " << after
       << " bytes\n";

  /* The synced data must still be there after the cleanup */

  char *data = gtfs_read_file(gtfs, fl, 20, str.length());
  if (ret == 0 && after < before && data != NULL &&
      str.compare(string(data)) == 0) {
    cout << PASS;
  } else {
    cout << FAIL;
  }

  gtfs_close_file(gtfs, fl);
}

/* Test 4: Testing that crash recovery mechanism works */

void crash_test_reader(string crash_recovery_directory, string filename,
                       string synced_string, string unsynced_string) {
  gtfs_t *gtfs = gtfs_init(crash_recovery_directory, verbose);
  auto log_after_recovery = log_size(gtfs);
  file_t *fl = gtfs_open_file(gtfs, filename, 100);

  char *data1 = gtfs_read_file(gtfs, fl, 0, synced_string.length());
  char *data2 = gtfs_read_file(gtfs, fl, 50, unsynced_string.length());

  /* Synced write must be recovered, while unsynced write is not */

  if (!(log_after_recovery) && (data1) &&
      !(synced_string.compare(string(data1))) && (data2) &&
      !(string(data2).compare(""))) {
    cout << PASS;
  } else {
    cout << FAIL;
  }

  /* Remove the file for next test */

  gtfs_close_file(gtfs, fl);
  gtfs_remove_file(gtfs, fl);
}

void test_crash_recovery() {
  string crash_recovery_directory = directory + "/test_crash_recovery";

  /* Create a new directory to test crash recovery */

  mkdir(crash_recovery_directory.c_str(), S_IRWXU);

  string filename = "crash_recovery.txt";
  string synced_string = "this write is synced.";
  string unsynced_string = "this write is not synced.";

  int pid;
  pid = fork();
  if (pid < 0) {
    perror("fork");
    exit(-1);
  }
  if (pid == 0) {
    gtfs_t *gtfs = gtfs_init(crash_recovery_directory, verbose);
    file_t *fl = gtfs_open_file(gtfs, filename, 100);

    /* Sync this write */

    write_t *wrt1 = gtfs_write_file(gtfs, fl, 0, synced_string.length(),
                                    synced_string.c_str());
    gtfs_sync_write_file(wrt1);

    /* Don't sync this write */

    gtfs_write_file(gtfs, fl, 50, unsynced_string.length(),
                    unsynced_string.c_str());

    /* Abort and crash writes */

    abort();
  }

  waitpid(pid, NULL, 0);
  crash_test_reader(crash_recovery_directory, filename, synced_string,
                    unsynced_string);
}

/* Test 5: Testing that crash recovery with n-bytes clean function works as
 * intended */

void test_crash_during_clean() {
  string dir = directory + "/test_crash_clean";

  /* Create a new directory to test crash recovery */

  mkdir(dir.c_str(), S_IRWXU);

  string filename = "clean.txt";
  string A = "AAA";
  string B = "BB";
  string C = "C";

  int pid = fork();
  if (pid < 0) {
    perror("fork");
    exit(-1);
  }
  if (pid == 0) {

    /* Child Process */

    auto gtfs = gtfs_init(dir, verbose);
    auto fl = gtfs_open_file(gtfs, filename, 100);

    gtfs_sync_write_file(gtfs_write_file(gtfs, fl, 0, A.length(), A.c_str()));
    gtfs_sync_write_file(gtfs_write_file(gtfs, fl, 1, B.length(), B.c_str()));
    gtfs_close_file(gtfs, fl);

    /* Clean whole record A and partial record B */

    gtfs_clean_n_bytes(gtfs, 2 * RECORD_HEADER_SIZE + 2 * filename.size() +
                                 A.length() + 1 + B.length() / 2);
    abort();
  }

  /* Parent Process */

  waitpid(pid, NULL, 0);

  auto gtfs = gtfs_init(dir, verbose);
  auto log_after_recovery = log_size(gtfs);
  auto fl = gtfs_open_file(gtfs, filename, 100);
  auto data1 = gtfs_read_file(gtfs, fl, 0, A.length());
  gtfs_sync_write_file(gtfs_write_file(gtfs, fl, 2, C.length(), C.c_str()));

  auto data2 = gtfs_read_file(gtfs, fl, 0, A.length());
  auto data3 = gtfs_read_file(gtfs, fl, A.length(), 100 - A.length());
  if (!(log_after_recovery) && (data1) && !(string(data1).compare("ABB")) &&
      (data2) && !(string(data2).compare("ABC")) && (data3) &&
      !(string(data3).compare(""))) {
    cout << PASS;
  } else {
    cout << FAIL;
  }
  gtfs_close_file(gtfs, fl);
  gtfs_remove_file(gtfs, fl);
}

/* Test 6: Testing that crash recovery with n-bytes sync function works as
 * intended */

void test_crash_during_sync() {
  string dir = directory + "/test_crash_sync";

  /* Create a new directory to test crash recovery */

  mkdir(dir.c_str(), S_IRWXU);

  string filename = "sync.txt";
  string A = "first write";
  string B = "second write";
  string C = "third write";

  int pid = fork();
  if (pid < 0) {
    perror("fork");
    exit(-1);
  }
  if (pid == 0) {

    /* Child Process */

    auto gtfs = gtfs_init(dir, verbose);
    auto fl = gtfs_open_file(gtfs, filename, 100);

    /* Sync A normally */

    gtfs_sync_write_file(gtfs_write_file(gtfs, fl, 0, A.length(), A.c_str()));

    /* Let B and C be pending */

    gtfs_write_file(gtfs, fl, 20, B.length(), B.c_str());
    auto write_C = gtfs_write_file(gtfs, fl, 40, C.length(), C.c_str());

    /* Sync B but don't complete C */

    gtfs_sync_write_file_n_bytes(write_C, 2 * RECORD_HEADER_SIZE +
                                              2 * filename.size() + B.length() +
                                              1 + C.length() / 2);
    abort();
  }

  /* Parent Process */

  waitpid(pid, NULL, 0);

  auto gtfs = gtfs_init(dir, verbose);
  auto log_after_recovery = log_size(gtfs);
  auto fl = gtfs_open_file(gtfs, filename, 100);

  auto data1 = gtfs_read_file(gtfs, fl, 0, A.length());
  auto data2 = gtfs_read_file(gtfs, fl, 20, B.length());
  auto data3 = gtfs_read_file(gtfs, fl, 40, C.length());
  if (!(log_after_recovery) && (data1) && !(string(data1).compare(A)) &&
      (data2) && !(string(data2).compare(B)) && (data3) &&
      !(string(data3).compare(""))) {
    cout << PASS;
  } else {
    cout << FAIL;
  }
  gtfs_close_file(gtfs, fl);
  gtfs_remove_file(gtfs, fl);
}

/* Test 7: Testing multiple concurrent operations */

void test_concurrent_operations() {
  string dir = directory + "/test_concurrent";
  int N = 50;

  /* Create a new directory to test crash recovery */

  mkdir(dir.c_str(), S_IRWXU);

  int pid1 = fork();
  if (pid1 < 0) {
    perror("fork");
    exit(-1);
  }
  if (pid1 == 0) {

    /* Writer Child Process */

    auto gtfs = gtfs_init(dir, verbose);
    auto fl = gtfs_open_file(gtfs, "concurrent.txt", 10 * N);

    /* Sync N strings */

    for (int i = 0; i < N; i++) {
      string str = "write " + to_string(1000 + i);
      gtfs_sync_write_file(gtfs_write_file(gtfs, fl, 10 * i, 10, str.c_str()));
    }
    abort();
  }

  int pid2 = fork();
  if (pid2 < 0) {
    perror("fork");
    exit(-1);
  }
  if (pid2 == 0) {

    /* Cleaner Child Process */

    auto gtfs = gtfs_init(dir, verbose);

    /* Clean gtfs */

    for (int i = 0; i < N; i++) {
      gtfs_clean(gtfs);
    }
    _exit(0);
  }

  /* Parent Process */

  waitpid(pid1, NULL, 0);
  waitpid(pid2, NULL, 0);

  auto gtfs = gtfs_init(dir, verbose);
  auto fl = gtfs_open_file(gtfs, "concurrent.txt", 10 * N);

  bool ok = (fl != NULL);
  for (int i = 0; ok && i < N; i++) {
    auto data = gtfs_read_file(gtfs, fl, 10 * i, 10);
    ok =
        (data != NULL) && !string(data).compare("write " + to_string(1000 + i));
  }
  cout << (ok ? PASS : FAIL);
  gtfs_close_file(gtfs, fl);
  gtfs_remove_file(gtfs, fl);
}

int main(int argc, char **argv) {
  if (argc < 2)
    printf("Usage: ./test verbose_flag\n");
  else
    verbose = strtol(argv[1], NULL, 10);

  /* Get current directory path */

  char cwd[256];
  if (getcwd(cwd, sizeof(cwd)) != NULL) {
    directory = string(cwd);
  } else {
    cout << "[cwd] Something went wrong.\n";
  }

  /* Call tests */

  cout << "================== Test 1 ==================\n";
  cout << "Testing that data written by one process is then successfully read "
          "by another process.\n";
  test_write_read();

  cout << "================== Test 2 ==================\n";
  cout << "Testing that aborting a write returns the file to its original "
          "contents.\n";
  test_abort_write();

  cout << "================== Test 3 ==================\n";
  cout << "Testing that the logs are truncated.\n";
  test_truncate_log();

  cout << "================== Test 4 ==================\n";
  cout << "Testing that crash recovery mechanism works.\n";
  test_crash_recovery();

  cout << "================== Test 5 ==================\n";
  cout << "Testing that crash recovery during clean works.\n";
  test_crash_during_clean();

  cout << "================== Test 6 ==================\n";
  cout << "Testing that crash recovery during sync works.\n";
  test_crash_during_sync();

  cout << "================== Test 7 ==================\n";
  cout << "Testing that concurrent writes and cleans persist the data.\n";
  test_concurrent_operations();
}
