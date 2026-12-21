#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>
#include <sys/ipc.h>
#include <sys/msg.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>
#include <vector>

#include "tinyfile.h"

using namespace std;
using namespace filesystem;

/* Input Variables */

string file;
bool multiFiles = false;
bool isSync = true;
string output_dir = ".";
int freqs = 1;

/* Checks for errors and exits on failure */

void error_check(bool condition, string s) {
  if (condition) {
    cerr << "ERROR: " << s << endl;
    exit(1);
  }
}

/* Populates input variables given arguments */

void parse_args(int argc, char *argv[]) {
  for (int i = 1; i < argc; i++) {
    if ((string(argv[i]) == "--file") && (i + 1 < argc)) {
      file = argv[++i];
      multiFiles = false;
    } else if ((string(argv[i]) == "--files") && (i + 1 < argc)) {
      file = argv[++i];
      multiFiles = true;
    } else if ((string(argv[i]) == "--state") && (i + 1 < argc)) {
      isSync = (string(argv[++i]) != "ASYNC");
      error_check((string(argv[i]) != "SYNC") && (string(argv[i]) != "ASYNC"),
                  "state must be SYNC|ASYNC");
    } else if ((string(argv[i]) == "--output_dir") && (i + 1 < argc)) {
      output_dir = argv[++i];
    } else if ((string(argv[i]) == "--freqs") && (i + 1 < argc)) {
      freqs = atoi(argv[++i]);
      error_check(freqs <= 0, "freqs must be positive");
    } else {
      cerr << "usage: --file <F>|--files <F> --state <SYNC|ASYNC> --output_dir "
              "<D> --freqs <W>"
           << endl;
      exit(1);
    }
  }

  error_check(file.empty(), "Input must have file");
}

/* Extracts input files for the client */

void get_input_files(vector<string> &files) {
  if (multiFiles) {
    ifstream list(file);
    error_check(!list.is_open(), "Could not open file");
    string line;
    while (getline(list, line)) {
      files.push_back(line);
    }
  } else {
    files.push_back(file);
  }
}

/* Writes compressed file into output directory */

void write_output(string &input_file, string &output_dir,
                  vector<char> &compressed) {
  create_directories(output_dir);
  path out_path =
      path(output_dir) / (path(input_file).filename().string() + ".snappy");
  ofstream out(out_path, ios::binary);
  out.write(compressed.data(), compressed.size());
}

/* Prints CST line with time of operation */

void print_cst_line(string &file, double seconds) {
  string file_name = path(file).filename().string();
  cout << "TINYFILE_CST|file=" << file_name
       << "|mode=" << (isSync ? "SYNC" : "ASYNC") << "|seconds=" << seconds
       << endl;
}

int main(int argc, char *argv[]) {

  parse_args(argc, argv);

  error_check(!tinyfile_init(freqs),
              "TinyFile service couldn't be initialized");

  vector<string> files;
  get_input_files(files);

  if (isSync) {

    /* Calls TinyFile SYNC API for each file */

    for (int i = 0; i < files.size(); i++) {
      TinyfileResult output = tinyfile_call_sync(files[i]);
      write_output(files[i], output_dir, output.data);
      print_cst_line(files[i], output.cst_in_seconds);
    }
  } else {

    /* Calls TinyFile ASYNC API for each file and gets handles */

    vector<int> handles;
    for (int i = 0; i < files.size(); i++) {
      handles.push_back(tinyfile_call_async(files[i]));
    }

    /* ASYNC doesn't block so work can be done here */
    /* Calls TinyFile WAIT API for each file and gets output */

    for (int i = 0; i < files.size(); i++) {
      TinyfileResult output = tinyfile_wait(handles[i]);
      write_output(files[i], output_dir, output.data);
      print_cst_line(files[i], output.cst_in_seconds);
    }
  }

  tinyfile_teardown();

  return 0;
}
