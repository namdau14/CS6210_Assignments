#ifndef GTSTORE
#define GTSTORE

#include <chrono>
#include <cstdlib>
#include <grpcpp/grpcpp.h>
#include <iostream>
#include <map>
#include <memory>
#include <mutex>
#include <set>
#include <string>
#include <thread>
#include <unistd.h>
#include <unordered_map>
#include <vector>

#include "gtstore.grpc.pb.h"
#include "ring.hpp"

/* Defined Constants */

#define MANAGER_ADDRESS "localhost:8560"
#define STORAGE_BASE_PORT (8561)
#define HEARTBEAT_MS (200)
#define FAIL_TIMEOUT (1500)
#define RPC_TIMEOUT (2000)
#define CLIENT_TIMEOUT (10000)
#define RETRY_WAIT (200)
#define DETECTOR_SCAN (100)

#define MAX_KEY_BYTE_PER_REQUEST (20)
#define MAX_VALUE_BYTE_PER_REQUEST (1000)

using namespace std;
using namespace chrono;
using namespace gtstore;

using grpc::ClientContext;
using grpc::CreateChannel;
using grpc::InsecureChannelCredentials;
using grpc::InsecureServerCredentials;
using grpc::ServerBuilder;
using grpc::ServerContext;

typedef vector<string> val_t;

class GTStoreClient {
private:
  int client_id;
  string server_id;
  Ring ring;
  unique_ptr<Manager::Stub> manager;
  unordered_map<string, unique_ptr<Storage::Stub>> replicas;

  bool refresh_membership();
  Storage::Stub *stub_for(string &target);

public:
  GTStoreClient(int id);

  void finalize();
  val_t get(string key);
  bool put(string key, val_t value);

  string last_server_id();
};

class GTStoreManager : public Manager::Service {
private:
  /* Number of nodes the manager expects */

  int expected_nodes;

  /* Number of copies needed for a key-value pair */

  int K;

  /* Used to lock shared data */

  mutex m;

  /* Set of all live storage nodes */

  set<string> live;

  /* Maps server to its last heartbeat */

  map<string, steady_clock::time_point> last_seen;

  /* Tells whether cluster is all initialized and ready to accept values */

  bool ready = false;

public:
  GTStoreManager(int expected_nodes, int K);

  /* gRPC functions */

  grpc::Status Register(ServerContext *, const NodeId *req, Empty *) override;
  grpc::Status Heartbeat(ServerContext *, const NodeId *req, Empty *) override;
  grpc::Status GetMembership(ServerContext *, const Empty *,
                             Membership *resp) override;

  /* Detects storage server failures and erases them from live nodes list */

  void detect_failures();
};

class GTStoreStorage : public Storage::Service {
private:
  /* Unique ID for storage node */

  string server_id;

  /* Manager that storage node must communicate to */

  unique_ptr<Manager::Stub> manager;

  /* Used to lock shared ring data */

  mutex ring_m;

  /* Used to lock shared in-memory store data */

  mutex store_m;

  /* Used to lock shared peer communication data */

  mutex peer_m;

  /* Hashing ring used to put keys */

  Ring ring;

  /* In-memory store (maps key to value and version) for this node */

  unordered_map<string, pair<val_t, uint64_t>> store;

  /* Map between server ID and its stub */

  unordered_map<string, unique_ptr<Storage::Stub>> peer_stubs;

  /* Live nodes from last heartbeat */

  vector<string> live_nodes;

  /* Runs the repair */

  void repair(Ring &old_ring);

  /* Replicates a key-value pair to target node */

  bool replicate_to(string target, ReplicateReq &req);

public:
  GTStoreStorage(string server_id);

  grpc::Status Put(ServerContext *, const PutReq *req, PutResp *resp) override;
  grpc::Status Get(ServerContext *, const GetReq *req, GetResp *resp) override;
  grpc::Status Replicate(ServerContext *, const ReplicateReq *req,
                         Empty *) override;

  /* Registers storage server with manager */

  void register_with_manager();

  /* Runs heartbeat loop and membership to manager */

  void heartbeat_loop();
  void membership_loop();
};

#endif
