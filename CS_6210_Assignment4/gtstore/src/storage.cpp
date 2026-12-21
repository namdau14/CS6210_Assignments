#include "gtstore.hpp"

/* Constructor */

GTStoreStorage::GTStoreStorage(string server_id)
    : server_id(std::move(server_id)),
      manager(Manager::NewStub(
          CreateChannel(MANAGER_ADDRESS, InsecureChannelCredentials()))) {};

void GTStoreStorage::register_with_manager() {

  /* Registers server ID with manager */

  while (true) {
    ClientContext ctx;
    ctx.set_deadline(system_clock::now() + milliseconds(RPC_TIMEOUT));
    NodeId req;
    req.set_server_id(server_id);
    Empty resp;
    if (manager->Register(&ctx, req, &resp).ok()) {
      break;
    }
    this_thread::sleep_for(milliseconds(100));
  }

  /* Gets membership information from manager */

  while (true) {
    ClientContext ctx;
    ctx.set_deadline(system_clock::now() + milliseconds(RPC_TIMEOUT));
    Membership resp;
    Empty req;
    if (manager->GetMembership(&ctx, req, &resp).ok()) {

      /* Sets live_nodes and creates hash ring */

      live_nodes =
          vector<string>(resp.live_nodes().begin(), resp.live_nodes().end());
      lock_guard<mutex> lock(ring_m);
      ring = Ring(live_nodes, resp.k());
      return;
    }
    this_thread::sleep_for(milliseconds(100));
  }
}

/* Get gRPC call */

grpc::Status GTStoreStorage::Get(ServerContext *, const GetReq *req,
                                 GetResp *resp) {

  /* Get primary server for key */

  string primary;
  resp->set_status(NOT_FOUND);

  {
    lock_guard<mutex> lock(ring_m);
    primary = ring.primary(req->key());
  }

  /* See if this is the key's primary server */

  if (primary != server_id) {
    resp->set_status(NOT_PRIMARY);
    return grpc::Status::OK;
  }

  lock_guard<mutex> lock(store_m);

  /* Populate response with the value */

  if (store.count(req->key())) {
    resp->set_status(OK);
    resp->set_server_id(server_id);
    for (auto &val : store[req->key()].first) {
      resp->add_value(val);
    }
  }

  return grpc::Status::OK;
}

/* Put gRPC call */

grpc::Status GTStoreStorage::Put(ServerContext *, const PutReq *req,
                                 PutResp *resp) {

  /* Get preferred storage servers to store key in */

  vector<string> pref;

  {
    lock_guard<mutex> lock(ring_m);
    pref = ring.preference_list(req->key());
  }

  /* See if this is the key's primary server */

  if (pref.empty() || (pref[0] != server_id)) {
    resp->set_status(NOT_PRIMARY);
    return grpc::Status::OK;
  }

  /* Populate message for replication */

  ReplicateReq rep_req;
  for (auto &val : req->value()) {
    rep_req.add_value(val);
  }
  rep_req.set_key(req->key());

  /* Store key-value pair in memory */

  {
    lock_guard<mutex> lock(store_m);
    rep_req.set_version(store.count(req->key()) ? store[req->key()].second + 1
                                                : 1);
    store[req->key()] = {val_t(rep_req.value().begin(), rep_req.value().end()),
                         rep_req.version()};
  }

  /* Replicate key-value pair to preferred storage servers */

  for (size_t i = 1; i < pref.size(); i++) {
    /* check if replicate actually succeeds */
    if (!replicate_to(pref[i], rep_req)) {
      return grpc::Status(grpc::StatusCode::UNAVAILABLE, "failed to replicate to " + pref[i]);
    }
  }

  resp->set_status(OK);
  resp->set_server_id(server_id);

  return grpc::Status::OK;
}

/* Replicate gRPC call */

grpc::Status GTStoreStorage::Replicate(ServerContext *, const ReplicateReq *req,
                                       Empty *) {

  lock_guard<mutex> lock(store_m);
  val_t value(req->value().begin(), req->value().end());

  /* Only replicate if key doesn't exist in the store, incoming version is
   * newer, or (if tie-break is needed) incoming value is lexographically first
   */

  if (!store.count(req->key()) || (req->version() > store[req->key()].second) ||
      ((req->version() == store[req->key()].second) &&
       (value > store[req->key()].first))) {
    store[req->key()] = {value, req->version()};
  }
  return grpc::Status::OK;
}

bool GTStoreStorage::replicate_to(string target, ReplicateReq &req) {

  ClientContext ctx;
  ctx.set_deadline(system_clock::now() + milliseconds(RPC_TIMEOUT));
  Empty resp;

  Storage::Stub *target_stub;

  {
    std::lock_guard<std::mutex> lock(peer_m);
    if (peer_stubs.count(target)) {
      target_stub = peer_stubs[target].get();
    } else {
      auto stub =
          Storage::NewStub(CreateChannel(target, InsecureChannelCredentials()));
      target_stub = stub.get();
      peer_stubs[target] = std::move(stub);
    }
  }

  grpc::Status replicate_status = target_stub->Replicate(&ctx, req, &resp);
  if (!replicate_status.ok()) {
    cerr << "replicating " << req.key() << " to " << target << " on server_id " << server_id << " failed with error message " << replicate_status.error_message() << "\n";
  }

  return replicate_status.ok();
}

void GTStoreStorage::repair(Ring &old_ring) {
  Ring new_ring;
  {
    lock_guard<mutex> lock(ring_m);
    new_ring = ring;
  }

  /* Find key-value pairs that have this node as primary (whether it was the
   * primary before or it's new) */

  vector<pair<string, pair<val_t, uint64_t>>> my_pairs;
  {
    lock_guard<mutex> lock(store_m);
    for (auto &pair : store) {
      if (new_ring.primary(pair.first) == server_id) {
        my_pairs.push_back(pair);
      }
    }
  }

  for (auto &[key, value] : my_pairs) {
    auto new_pref = new_ring.preference_list(key);
    auto old_pref = old_ring.preference_list(key);
    set<string> old_set(old_pref.begin(), old_pref.end());

    /* Populate message for replication */

    ReplicateReq req;
    req.set_key(key);
    req.set_version(value.second);
    for (auto &val : value.first) {
      req.add_value(val);
    }

    /* Only replicate to nodes that are newly in the key's preference list */

    for (auto &target : new_pref) {
      if (!old_set.count(target)) {
        replicate_to(target, req);
        cerr << "Pushed key " << key << " to node " << target << "\n";
      }
    }
  }
}

/* Checks to see if list of live nodes has changed */

bool live_nodes_changed(vector<string> &curr, vector<string> &new_nodes) {
  unordered_map<string, int> freq;
  if (curr.size() == new_nodes.size()) {
    for (size_t i = 0; i < curr.size(); i++) {
      freq[curr[i]]++;
      freq[new_nodes[i]]--;
    }

    for (auto &[node, val] : freq) {
      if (val) {
        return true;
      }
    }
    return false;
  }
  return true;
}

void GTStoreStorage::heartbeat_loop() {
  while (true) {
    this_thread::sleep_for(milliseconds(HEARTBEAT_MS));

    /* Send heartbeat to manager */

    NodeId heartbeat_req;
    heartbeat_req.set_server_id(server_id);
    ClientContext heartbeat_ctx;
    heartbeat_ctx.set_deadline(system_clock::now() + milliseconds(RPC_TIMEOUT));
    Empty heartbeat_resp;
    manager->Heartbeat(&heartbeat_ctx, heartbeat_req, &heartbeat_resp);
  }
}

void GTStoreStorage::membership_loop() {

  while (true) {
    this_thread::sleep_for(milliseconds(HEARTBEAT_MS));
    /* Get membership from manager */

    Empty req;
    Membership resp;
    ClientContext ctx;
    ctx.set_deadline(system_clock::now() + milliseconds(RPC_TIMEOUT));
    if (manager->GetMembership(&ctx, req, &resp).ok()) {

      /* If live nodes changed, start repairs */

      vector<string> new_nodes(resp.live_nodes().begin(),
                               resp.live_nodes().end());
      if (live_nodes_changed(live_nodes, new_nodes)) {
        Ring old_ring;
        {
          lock_guard<mutex> lock(ring_m);
          old_ring = ring;
          ring = Ring(new_nodes, resp.k());
        }
        repair(old_ring);
        live_nodes = new_nodes;
      }
    }
  }
}

int main(int argc, char **argv) {

  /* Parse Argument */

  int port = STORAGE_BASE_PORT;

  for (int i = 1; i + 1 < argc; i++) {
    if (string(argv[i]) == "--port") {
      port = atoi(argv[i + 1]);
    }
  }

  auto server_id = "localhost:" + to_string(port);
  GTStoreStorage storage(server_id);

  /* Create and Start gRPC Server */

  ServerBuilder builder;
  builder.AddListeningPort(server_id, InsecureServerCredentials());
  builder.RegisterService(&storage);
  auto server = builder.BuildAndStart();

  if (!server) {
    cerr << "Storage failed with server_id " << server_id << "\n";
    return 1;
  }

  cerr << "Storage node " << server_id << " listening, manager at "
       << MANAGER_ADDRESS << "\n";

  /* Start with Registering with Manager */

  storage.register_with_manager();

  cerr << "Storage node " << server_id << " registered\n";

  /* Start heartbeat thread */

  thread heartbeat(&GTStoreStorage::heartbeat_loop, &storage);
  thread membership(&GTStoreStorage::membership_loop, &storage);

  server->Wait();
  return 0;
}
