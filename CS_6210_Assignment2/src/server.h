#ifndef SERVER_H
#define SERVER_H

#include <deque>

#include "tinyfile.h"

/* Shared memory segment structure */

struct Segment {
  int shmid = 0;
  void *shmptr = nullptr;
  int owner_pid = 0;

  Segment() = default;
  Segment(int id, void *ptr, int pid)
      : shmid(id), shmptr(ptr), owner_pid(pid) {}
};

/* Holds input and compressed output file */

struct ServerRequest {
  int req_id = 0;
  int total_size = 0;
  vector<char> input_buf;
  vector<char> output_buf;
  int bytes_acked = 0;

  ServerRequest() = default;

  ServerRequest(int id, int size) : req_id(id), total_size(size) {}
};

/* Represents a client and its requests */

struct Client {
  int pid = 0;
  int freqs = 0;
  long long pass = 0;
  bool segment_busy = false;
  deque<ServerRequest> pending;

  Client() = default;
  Client(int id, int freq) : pid(id), freqs(freq) {}
};

#endif // SERVER_H
