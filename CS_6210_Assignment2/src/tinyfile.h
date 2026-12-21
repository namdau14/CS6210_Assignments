#ifndef TINYFILE_H
#define TINYFILE_H

#include <cstdio>
#include <sys/ipc.h>
#include <sys/types.h>
#include <vector>

#define MTYPE (1L)

using namespace std;

/* Used to determine the type of message between client and server */

typedef enum message_type {
  REGISTER = 1, // Client tells server that it exists and gives freqs
  REGISTER_OK,  // Server tells client that it can request service
  REQUEST,      // Client tells server that it wants to compress a file
  GRANT,        // Server gives a segment of shared memory to client
  CHUNK,        // Client tells server that it copied a chunk of file to memory
  RESULT_CHUNK, // Server tells client that it can copy the compressed memory
  ACK,          // Client tells server that it can reuse the chunk
  DONE,         // Server tells client that copying is done
  UNREGISTER,   // Client tells server to unregister it for QoS purposes
  SHUTDOWN      // Client informs outbox to stop the listener thread
} msg_type;

/* The message that is being sent between client and server */

struct Message {
  long mtype = 0;
  msg_type type = REGISTER;
  int pid = 0;
  int req_id = 0;
  int seg_id = 0;
  int offset = 0;
  int len = 0;
  int total_len = 0;
  int freqs = 0;
  int n_sms = 0;
  int sms_size = 0;

  Message() = default;

  /* UNREGISTER (client -> server) */

  Message(long mtype, msg_type type, int pid)
      : mtype(mtype), type(type), pid(pid) {}

  /* SHUTDOWN (client -> listener) */

  Message(long mtype, msg_type type) : mtype(mtype), type(type) {}

  /* REGISTER (client -> server) */

  Message(long mtype, msg_type type, int pid, int freqs)
      : mtype(mtype), type(type), pid(pid), freqs(freqs) {}

  /* REGISTER_OK (server -> client) */

  Message(long mtype, int n, int size, msg_type type)
      : mtype(mtype), type(type), n_sms(n), sms_size(size) {}

  /* DONE (server -> client) */

  Message(long mtype, int req_id, msg_type type)
      : mtype(mtype), type(type), req_id(req_id) {}

  /* REQUEST (client -> server) */

  Message(long mtype, msg_type type, int pid, int req_id, int total_len)
      : mtype(mtype), type(type), pid(pid), req_id(req_id),
        total_len(total_len) {}

  /* CHUNK and ACK (client -> server) */

  Message(long mtype, msg_type type, int pid, int req_id, int seg_id,
          int offset, int len)
      : mtype(mtype), type(type), pid(pid), req_id(req_id), seg_id(seg_id),
        offset(offset), len(len) {}

  /* GRANT (server -> client) */

  Message(long mtype, int req_id, int seg_id, int offset, int len,
          msg_type type)
      : mtype(mtype), type(type), req_id(req_id), seg_id(seg_id),
        offset(offset), len(len) {}

  /* RESULT_CHUNK (server -> client) */

  Message(long mtype, int req_id, int seg_id, int offset, int len,
          int total_len, msg_type type)
      : mtype(mtype), type(type), req_id(req_id), seg_id(seg_id),
        offset(offset), len(len), total_len(total_len) {}
};

/* define the message body size (which excludes mtype
 * (https://tldp.org/LDP/lpg/node35.html))
 */

#define MSG_SIZE (sizeof(Message) - sizeof(Message::mtype))

/* Gets keys for messaging and accessing shared memory */

key_t get_inbox_key();
key_t get_outbox_key();
key_t get_segment_key(int seg_id);

/* Struct to store the result of tiny file retrieval and also the Client-side
 * Service Time (CST) in seconds for the stdout log
 */

struct TinyfileResult {
  vector<char> data;
  double cst_in_seconds = 0.0;
};

/* TinyFile API Functions */

bool tinyfile_init(int freqs);
void tinyfile_teardown(void);
TinyfileResult tinyfile_call_sync(const string &file);
int tinyfile_call_async(const string &file);
TinyfileResult tinyfile_wait(int handle);

#endif // TINYFILE_H
