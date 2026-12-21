#include <csignal>
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <string>
#include <sys/ipc.h>
#include <sys/msg.h>
#include <sys/shm.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>
#include <unordered_map>
#include <vector>

#include "server.h"

extern "C" {
#include "snappy.h"
#include <climits>
}

#define STRIDE (720720)

/* Input Variables */

int n_sms = 0;
int sms_size = 0;
bool server_go = true;

/* Checks for errors and exits on failure */

void error_check(bool condition, string s) {
  if (condition) {
    cerr << "ERROR: " << s << endl;
    exit(1);
  }
}

/* Populates input variables given arguments */

void parse_args(int argc, char *argv[]) {
  error_check(argc != 5, "Wrong # of args");

  for (int i = 1; i < argc; i++) {
    if ((string(argv[i]) == "--n_sms") && (i + 1 < argc)) {
      n_sms = atoi(argv[++i]);
    } else if ((string(argv[i]) == "--sms_size") && (i + 1 < argc)) {
      sms_size = atoi(argv[++i]);
    } else {
      cerr << "usage: --n_sms <N> --sms_size <size>" << endl;
      exit(1);
    }
  }

  error_check((n_sms <= 0) || (sms_size <= 0), "Input must be positive");
}

/* SIGINT & SIGTERM handler that stops dispatch loop */

void handler(int signal) { server_go = false; }

/* Initializes and creates shared memory segment pool */

void create_segment_pool(deque<int> &freelist, vector<Segment *> &segments) {
  for (int i = 0; i < n_sms; i++) {
    freelist.push_back(i);
    int shmid = shmget(get_segment_key(i), sms_size, IPC_CREAT | 0666);
    error_check(shmid == -1, "shmget failed for segment " + to_string(i));
    auto shmptr = shmat(shmid, nullptr, 0);
    error_check(shmptr == (void *)-1,
                "shmat failed for segment " + to_string(i));
    segments.push_back(new Segment(shmid, shmptr, -1));
  }
}

/* Destroys shared memory segment pool */

bool destruct_segment_pool(vector<Segment *> &segments) {
  bool fail = false;
  for (auto &segment : segments) {
    fail |= shmdt(segment->shmptr) | shmctl(segment->shmid, IPC_RMID, nullptr);
    delete segment;
  }
  return !fail;
}

/* Determines if a client requires a memory segment */

bool needs_segment(Client &client) {
  if (client.pending.empty()) {
    return false;
  }

  ServerRequest request = client.pending.front();
  return (request.input_buf.size() < request.total_size) ||
         ((!request.output_buf.empty()) &&
          (request.bytes_acked < request.output_buf.size()));
}

/* Lets client catch up to other clients in terms of pass */

long long min_active_pass(unordered_map<int, Client> &clients) {
  long long min_pass = LLONG_MAX;
  for (auto &[pid, client] : clients) {
    if (needs_segment(client)) {
      min_pass = min(min_pass, client.pass);
    }
  }
  return min_pass;
}

/* Sends and receives messages to and fro TinyFile */

void dispatch(Message &msg, unordered_map<int, Client> &clients,
              vector<Segment *> &segments, deque<int> &freelist, int inbox_id,
              int outbox_id) {
  switch (msg.type) {
  case REGISTER: {

    /* Add client to map and send REGISTER_OK back to client */

    clients[msg.pid] = Client(msg.pid, msg.freqs);
    Message response = Message(msg.pid, n_sms, sms_size, REGISTER_OK);
    msgsnd(outbox_id, &response, MSG_SIZE, 0);
    break;
  }
  case REQUEST: {

    /* Add request to client's deqeue */

    clients[msg.pid].pending.push_back(
        ServerRequest(msg.req_id, msg.total_len));
    if (clients[msg.pid].pending.size() == 1) {
      clients[msg.pid].pass =
          max(clients[msg.pid].pass, min_active_pass(clients));
    }
    break;
  }
  case CHUNK: {

    /* Gets file chunk from memory segment */

    ServerRequest &request = clients[msg.pid].pending.front();
    char *src = static_cast<char *>(segments[msg.seg_id]->shmptr);

    /* Append file chunk to buffer */

    request.input_buf.insert(request.input_buf.end(), src, src + msg.len);

    /* Free segment */

    segments[msg.seg_id]->owner_pid = -1;
    freelist.push_back(msg.seg_id);
    clients[msg.pid].segment_busy = false;

    /* Compress completed file */

    if (request.input_buf.size() == request.total_size) {
      struct snappy_env env;
      if (snappy_init_env(&env)) {
        cerr << "ERROR: Snappy initialization failed" << endl;
        return;
      }
      int max_output_size = snappy_max_compressed_length(request.total_size);
      request.output_buf.resize(max_output_size);
      size_t output_len = max_output_size;
      if (snappy_compress(&env, request.input_buf.data(),
                          (size_t)request.total_size, request.output_buf.data(),
                          &output_len)) {
        cerr << "ERROR: Snappy compression failed" << endl;
        snappy_free_env(&env);
        return;
      }
      snappy_free_env(&env);
      request.output_buf.resize(output_len);
      vector<char>().swap(request.input_buf);
    }
    break;
  }
  case ACK: {

    /* Client tells server that it is done copying compressed output data */

    ServerRequest &request = clients[msg.pid].pending.front();
    request.bytes_acked += msg.len;

    /* Free segment */

    segments[msg.seg_id]->owner_pid = -1;
    freelist.push_back(msg.seg_id);
    clients[msg.pid].segment_busy = false;

    /* Sends DONE message when entire file is copied over */

    if (!request.output_buf.empty() &&
        request.bytes_acked == request.output_buf.size()) {
      Message done(msg.pid, request.req_id, DONE);
      msgsnd(outbox_id, &done, MSG_SIZE, 0);
      clients[msg.pid].pending.pop_front();
    }
    break;
  }
  case UNREGISTER: {
    clients.erase(msg.pid);
    break;
  }
  default: {
    cerr << "WARNING: Unexpected message type" << endl;
  }
  }
}

/* Chooses client based on pass value */

Client *pick_next_client(unordered_map<int, Client> &clients) {
  Client *best_client = nullptr;
  for (auto &[pid, client] : clients) {
    if (!client.segment_busy && needs_segment(client) &&
        ((!best_client) || (client.pass < best_client->pass) ||
         ((client.pass == best_client->pass) &&
          (client.pid < best_client->pid)))) {
      best_client = &client;
    }
  }
  return best_client;
}

/* Grants memory or copies compressed output data to shared memory segment */

void grant_or_result_chunk(Client &client, int seg_id,
                           vector<Segment *> &segments, int outbox_id) {
  ServerRequest &request = client.pending.front();
  segments[seg_id]->owner_pid = client.pid;
  Message message;

  if (!request.output_buf.empty() &&
      (request.bytes_acked < request.output_buf.size())) {

    /* Sends RESULT_CHUNK message to client to let it know to start copying from
     * shared memory segment */

    message = Message(
        client.pid, request.req_id, seg_id, request.bytes_acked,
        min(sms_size, (int)request.output_buf.size() - request.bytes_acked),
        request.output_buf.size(), RESULT_CHUNK);
    memcpy(segments[seg_id]->shmptr, request.output_buf.data() + message.offset,
           message.len);
  } else {

    /* Sends GRANT message to give client memory segment */

    message = Message(
        client.pid, request.req_id, seg_id, request.input_buf.size(),
        min(sms_size, request.total_size - (int)request.input_buf.size()),
        GRANT);
  }

  msgsnd(outbox_id, &message, MSG_SIZE, 0);
  client.segment_busy = true;
}

int main(int argc, char *argv[]) {

  parse_args(argc, argv);

  /* Install Signal Handlers */

  struct sigaction siga = {};
  siga.sa_handler = handler;
  sigemptyset(&siga.sa_mask);
  error_check(sigaction(SIGINT, &siga, NULL) || sigaction(SIGTERM, &siga, NULL),
              "Signal handler setup failed");

  /* Segment Pool & Queue Creation */

  deque<int> freelist;
  vector<Segment *> segments;
  create_segment_pool(freelist, segments);

  int inbox_id = msgget(get_inbox_key(), IPC_CREAT | 0666);
  int outbox_id = msgget(get_outbox_key(), IPC_CREAT | 0666);
  error_check((inbox_id == -1) || (outbox_id == -1),
              "msgget failed for inbox/outbox queue");

  cout << "TINYFILE_READY" << endl;
  cout.flush();

  unordered_map<int, Client> clients;
  Message msg;
  int exit_code = 0;

  /* Dispatch loop */

  while (server_go) {
    if (msgrcv(inbox_id, &msg, MSG_SIZE, MTYPE, 0) == -1) {
      if (errno == EINTR) {
        continue;
      }
      cerr << "ERROR: msgrcv failed" << endl;
      exit_code = 1;
      break;
    }

    dispatch(msg, clients, segments, freelist, inbox_id, outbox_id);

    while (!freelist.empty()) {
      Client *c = pick_next_client(clients);
      if (!c) {
        break;
      }
      int seg_id = freelist.front();
      freelist.pop_front();
      grant_or_result_chunk(*c, seg_id, segments, outbox_id);
      c->pass += (STRIDE / c->freqs);
    }
  }

  /* Segment Pool & Queue Destruction */

  bool destroyed = destruct_segment_pool(segments) &
                   !msgctl(inbox_id, IPC_RMID, nullptr) &
                   !msgctl(outbox_id, IPC_RMID, nullptr);

  return (!destroyed || exit_code);
}
