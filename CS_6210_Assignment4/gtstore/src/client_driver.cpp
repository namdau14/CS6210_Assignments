#include "gtstore.hpp"

// Client driver: performs a single GET or PUT.
//   ./bin/client --put <key> --val <value>   prints  OK, <server_id>
//   ./bin/client --get <key>                 prints  <key>, <value>,
//   <server_id>
// See the Interface section of doc/project_4_description.md.
int main(int argc, char **argv) {
  string key, value;
  bool put = false;
  bool get = false;
  bool value_exists = false;

  for (int i = 1; i + 1 < argc; i += 2) {
    string arg = argv[i];
    if (arg == "--put") {
      key = argv[i + 1];
      put = true;
    } else if (arg == "--get") {
      key = argv[i + 1];
      get = true;
    } else if (arg == "--val") {
      value = argv[i + 1];
      value_exists = true;
    }
  }

  // Don't proceed if there is a put with no value, or if user tries both put
  // and get (or tries neither)
  if (key.empty() || (put && !value_exists) || (put == get)) {
    cerr << "usage: " << argv[0]
         << " --put <key> --val <value> | --get <key>\n";
    return 1;
  }

  // check if key and value size meets the limit

  if (key.size() > MAX_KEY_BYTE_PER_REQUEST || value.size() > MAX_VALUE_BYTE_PER_REQUEST) {
    cerr << "key must be below " << MAX_KEY_BYTE_PER_REQUEST << " bytes, and value must be below " << MAX_VALUE_BYTE_PER_REQUEST << " bytes\n";
    return 1;
  }

  GTStoreClient client(getpid());

  // * Exit status: 0 on success. Not 0 for a `get` of a key that was never
  // stored.
  int exit_status = 0;

  if (put) {
    bool put_status = client.put(key, val_t{value});
    if (put_status == true) {
      cout << "OK, " << client.last_server_id() << endl;
    } else {
      // if put fails, return 1
      exit_status = 1;
    }
  } else {
    val_t get_value = client.get(key);
    // if key is not stored, return exit status 1
    if (!get_value.empty()) {
      cout << key << ", " << get_value[0] << ", " << client.last_server_id()
           << endl;
    } else {
      exit_status = 1;
    }
  }

  client.finalize();
  return exit_status;
}
