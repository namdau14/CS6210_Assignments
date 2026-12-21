#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <mutex>
#include <string>
#include <sys/ipc.h>
#include <sys/msg.h>
#include <sys/shm.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <thread>
#include <unistd.h>
#include <unordered_map>
#include <vector>

#include "tinyfile.h"

/* Key Constants & Functions */

#define FTOK_PATH "/"
#define INBOX_PROJ_ID 'I'
#define OUTBOX_PROJ_ID 'O'
#define SEGMENT_PROJ_ID 'S'

key_t get_inbox_key() { return ftok(FTOK_PATH, INBOX_PROJ_ID); }

key_t get_outbox_key() { return ftok(FTOK_PATH, OUTBOX_PROJ_ID); }

key_t get_segment_key(int seg_id) {
  return ftok(FTOK_PATH, seg_id + SEGMENT_PROJ_ID);
}

/* Global Variables */

static int g_inbox_id = -1;
static int g_outbox_id = -1;
static int g_freqs = 1;
bool g_init = false;
int g_n_sms = 0;
int g_sms_size = 0;

/* Global mutex for async operations */

std::mutex g_mutex;

/* Global condition variable */

std::condition_variable g_condition_variable;

/* Global id handle to keep track of the next request id */

std::atomic<int> g_handle{1};

/* Global listener thread */

std::thread *g_listener = nullptr;

/* Global list of shared memory segments */

std::vector<char *> g_shared_memory_segments;

enum class ReqState { PROCESSING, DONE, FAILED };

/* Represents a pending request */

struct PendingRequest {
  std::vector<char> input;
  std::vector<char> output;

  ReqState request_state = ReqState::PROCESSING;

  std::chrono::steady_clock::time_point t_start;
  std::chrono::steady_clock::time_point t_end;
};

std::unordered_map<int, PendingRequest> g_pending_request_table;

/* Sends message to server */

bool send_message(int queue_id, Message &message) {
  if (msgsnd(queue_id, &message, MSG_SIZE, 0) == -1) {
    cerr << "ERROR: send message with msgsend failed due to error: "
         << std::strerror(errno) << endl;
    return false;
  }
  return true;
}

/* Reads input file to send to server */

bool read_file(const string &path, std::vector<char> &out) {
  if (!std::filesystem::is_regular_file(path)) {
    return false;
  }

  /* Read the file and move the pointer towards the end to get the size */

  std::ifstream in(path, std::ios::binary | std::ios::ate);
  if (in.is_open()) {
    std::streamsize size = in.tellg();
    out.resize(size);

    in.seekg(0, std::ios::beg);

    in.read(out.data(), size);
    return in.gcount() == size;
  }

  return false;
}

/* Record results in the TinyFileResult structure */

TinyfileResult
record_result(std::unordered_map<int, PendingRequest>::iterator it) {
  TinyfileResult result;
  if (it->second.request_state == ReqState::DONE) {
    result.data = std::move(it->second.output);
  }
  result.cst_in_seconds =
      std::chrono::duration<double>(it->second.t_end - it->second.t_start)
          .count();

  g_pending_request_table.erase(it);
  return result;
}

/* If the server no longer exists, we will fail all remaining pending request */

void fail_remaining_requests() {
  std::lock_guard<std::mutex> lock(g_mutex);
  auto end_time = std::chrono::steady_clock::now();

  for (auto &[id, pending_request] : g_pending_request_table) {
    if (pending_request.request_state == ReqState::PROCESSING) {
      pending_request.request_state = ReqState::FAILED;
      pending_request.t_end = end_time;
    }
  }

  g_condition_variable.notify_all();
}

/* Thread that sends and receives messages to and fro server */

void listener_thread() {
  Message message;
  while (true) {
    if (msgrcv(g_outbox_id, &message, MSG_SIZE, getpid(), 0) == -1) {

      /* If the call is interrupted by a signal, we just wait for the next try
       */

      if (errno == EINTR) {
        continue;
      }
      cerr << "ERROR: lost connection to server: " << std::strerror(errno)
           << endl;
      fail_remaining_requests();
      return;
    }

    switch (message.type) {
    case GRANT: {

      /* Received shared memory segment to start copying input file to */
      {
        std::lock_guard<std::mutex> lock(g_mutex);
        auto it = g_pending_request_table.find(message.req_id);
        if (it == g_pending_request_table.end()) {
          cerr << "ERROR: [listener_thread] GRANT for unknown request "
               << message.req_id << endl;
          break;
        }

        std::memcpy(g_shared_memory_segments[message.seg_id],
                    it->second.input.data() + message.offset, message.len);
      }

      /* Send CHUNK message to server that there is data in shared memory */

      Message reply(MTYPE, CHUNK, getpid(), message.req_id, message.seg_id,
                    message.offset, message.len);
      send_message(g_inbox_id, reply);
      break;
    }
    case RESULT_CHUNK: {

      /* Server tells client that it can copy compressed output data */

      if (message.offset + message.len > message.total_len) {
        cerr << "ERROR: [listener_thread] RESULT_CHUNK segment out of bounds "
             << message.req_id << endl;
        break;
      }
      {
        std::lock_guard<std::mutex> lock(g_mutex);
        auto it = g_pending_request_table.find(message.req_id);
        if (it == g_pending_request_table.end()) {
          cerr << "ERROR: [listener_thread] RESULT_CHUNK for unknown request "
               << message.req_id << endl;
          break;
        }

        std::vector<char> &output = it->second.output;
        output.resize(message.total_len);
        std::memcpy(output.data() + message.offset,
                    g_shared_memory_segments[message.seg_id], message.len);
      }

      /* Send ACK to server that memory has been copied */

      Message reply(MTYPE, ACK, getpid(), message.req_id, message.seg_id,
                    message.offset, message.len);
      send_message(g_inbox_id, reply);
      break;
    }
    case DONE: {

      /* Server is done sending compressed output data */

      {
        std::lock_guard<std::mutex> lock(g_mutex);
        auto it = g_pending_request_table.find(message.req_id);
        if (it != g_pending_request_table.end()) {
          it->second.request_state = ReqState::DONE;
          it->second.t_end = std::chrono::steady_clock::now();
        }
      }
      g_condition_variable.notify_all();
      break;
    }
    case SHUTDOWN:
      return;
    default:
      cerr << "ERROR: [listener_thread] unexpected message type "
           << message.type << endl;
      break;
    }
  }
}

/* Initializes listener thread and registers client with server */

bool tinyfile_init(int freqs) {
  if (g_init == true) {
    return g_init;
  }
  g_freqs = freqs;

  g_inbox_id = msgget(get_inbox_key(), 0);
  g_outbox_id = msgget(get_outbox_key(), 0);
  if (g_inbox_id == -1 || g_outbox_id == -1) {
    cerr << "ERROR: server is not running (msgget failed)" << endl;
    return false;
  }

  /* Send REGISTER message to server */

  Message register_message(MTYPE, REGISTER, getpid(), g_freqs);
  if (!send_message(g_inbox_id, register_message)) {
    return false;
  }

  /* Block for receiving REGISTER_OK message */

  Message register_ok;
  if ((msgrcv(g_outbox_id, &register_ok, MSG_SIZE, getpid(), 0) == -1) ||
      (register_ok.type != REGISTER_OK)) {
    cerr << "ERROR: TinyFile server did not answer REGISTER" << endl;
    return false;
  }

  g_n_sms = register_ok.n_sms;
  g_sms_size = register_ok.sms_size;

  /* Perform eager attachment to memory segments */

  g_shared_memory_segments.assign(g_n_sms, nullptr);
  for (int i = 0; i < g_n_sms; i++) {
    int shmid = shmget(get_segment_key(i), 0, 0);
    if (shmid == -1) {
      cerr << "ERROR: segment " << i << " not found: " << std::strerror(errno)
           << endl;
      return false;
    }

    void *segment = shmat(shmid, nullptr, 0);
    if (segment == (void *)-1) {
      cerr << "ERROR: cannot attach segment " << i << ": "
           << std::strerror(errno) << endl;
      return false;
    }
    g_shared_memory_segments[i] = static_cast<char *>(segment);
  }

  /* Start the listener thread */

  g_listener = new std::thread(listener_thread);
  g_init = true;

  return g_init;
}

/* Checks to see if there are any requests in flight */

static bool has_requests_in_flight() {
  for (auto &[id, request] : g_pending_request_table) {
    if (request.request_state == ReqState::PROCESSING) {
      return true;
    }
  }
  return false;
}

/* Tears down tinyfile connection and unregisters client */

void tinyfile_teardown() {
  if (g_init == false) {
    cerr << "ERROR: [tinyfile_teardown] cannot be executed before initializing "
            "the process"
         << endl;
    return;
  }

  {
    std::unique_lock<std::mutex> lock(g_mutex);
    while (has_requests_in_flight() == true) {
      g_condition_variable.wait(lock);
    }

    g_pending_request_table.clear();
  }

  /* Send SHUTDOWN message to listener */

  Message stop_listener(getpid(), SHUTDOWN);
  msgsnd(g_outbox_id, &stop_listener, MSG_SIZE, IPC_NOWAIT);
  if (g_listener) {
    g_listener->join();
    delete g_listener;
    g_listener = nullptr;
  }

  /* Send UNREGISTER message to server */

  Message unregister_message(MTYPE, UNREGISTER, getpid());
  msgsnd(g_inbox_id, &unregister_message, MSG_SIZE, IPC_NOWAIT);

  /* Detach memory segments */

  for (char *p : g_shared_memory_segments) {
    shmdt(p);
  }

  g_shared_memory_segments.clear();
  g_init = false;
}

/* TinyFile SYNC API call which wraps ASYNC + WAIT call */

TinyfileResult tinyfile_call_sync(const string &file) {
  int handle = tinyfile_call_async(file);
  if (handle == -1) {
    return {};
  }
  return tinyfile_wait(handle);
}

/* TinyFile ASYNC API call which creates request for a file */

int tinyfile_call_async(const string &file) {
  if (g_init == false) {
    cerr << "ERROR: [tinyfile_call_async] cannot be executed before "
            "initializing the process"
         << endl;
    return -1;
  }

  // read the file
  PendingRequest pending_request;
  if (read_file(file, pending_request.input) == false) {
    cerr << "ERROR: [tinyfile_call_async] error reading the file " << file
         << endl;
    return -1;
  }

  /* Assign a request and start time */

  int current_handle = g_handle++;
  int size = pending_request.input.size();
  pending_request.t_start = std::chrono::steady_clock::now();

  /* Insert into the pending-request table (storing fp) */
  {
    std::lock_guard<std::mutex> lock(g_mutex);
    g_pending_request_table.emplace(current_handle, std::move(pending_request));
  }

  /* Send REQUEST message to server */

  Message current_request(MTYPE, REQUEST, getpid(), current_handle, size);
  if (send_message(g_inbox_id, current_request) == false) {
    std::lock_guard<std::mutex> lock(g_mutex);
    g_pending_request_table.erase(current_handle);
    return -1;
  }

  /* Return the handle (req_id) right away */

  return current_handle;
}

/* TinyFile WAIT API call which blocks for completed output */

TinyfileResult tinyfile_wait(int handle) {
  std::unique_lock<std::mutex> lock(g_mutex);

  auto it = g_pending_request_table.find(handle);
  if (it == g_pending_request_table.end()) {
    cerr << "ERROR: [tinyfile_wait] handle not found or already-collected "
         << handle << endl;
    return {};
  }

  /* block on the request record's condition variable until the listener thread
   * marks it COMPLETE
   */

  while (it != g_pending_request_table.end() &&
         it->second.request_state == ReqState::PROCESSING) {
    g_condition_variable.wait(lock);
    it = g_pending_request_table.find(handle);
  }

  if (it == g_pending_request_table.end()) {
    cerr << "ERROR: [tinyfile_wait] handle result was already retrieved for "
            "handle "
         << handle << endl;
    return {};
  }

  return record_result(it);
}
