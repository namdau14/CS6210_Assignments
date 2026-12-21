#include "gtstore.hpp"

/* Constructor */

GTStoreManager::GTStoreManager(int expected_nodes, int K)
    : expected_nodes(expected_nodes), K(K) {};

/* Registers a storage node with the manager */

grpc::Status GTStoreManager::Register(ServerContext *, const NodeId *req,
                                      Empty *) {
  lock_guard<mutex> lock(m);

  if (live.insert(req->server_id()).second) {
    cerr << "Node " << req->server_id() << " registered\n";
  }

  last_seen[req->server_id()] = steady_clock::now();

  if (!ready && live.size() == (size_t)expected_nodes) {
    ready = true;
    /* reset the nodes's last seen time to prevent nodes from being declared dead if time window exceeds */
    auto current_time = steady_clock::now();
    for (auto &l : live) {
      last_seen[l] = current_time;
    }
    cerr << "All " << expected_nodes << " nodes registered\n";
  }

  return grpc::Status::OK;
}

/* Completes a heartbeat with live nodes */

grpc::Status GTStoreManager::Heartbeat(ServerContext *, const NodeId *req,
                                       Empty *) {

  lock_guard<mutex> lock(m);
  if (live.count(req->server_id())) {
    last_seen[req->server_id()] = steady_clock::now();
  } else {
    cerr << "Heartbeat from unknown node " << req->server_id() << endl;
  }

  return grpc::Status::OK;
}

/* Gives the membership of the storage nodes to client */

grpc::Status GTStoreManager::GetMembership(ServerContext *, const Empty *,
                                           Membership *resp) {

  lock_guard<mutex> lock(m);
  if (!ready) {
    return grpc::Status(grpc::StatusCode::UNAVAILABLE, "Membership Not Ready");
  }

  resp->set_k(K);
  for (auto &server_id : live) {
    resp->add_live_nodes(server_id);
  }

  return grpc::Status::OK;
}

/* Erases dead nodes from the live node list */

void GTStoreManager::detect_failures() {
  while (true) {
    this_thread::sleep_for(milliseconds(DETECTOR_SCAN));
    lock_guard<mutex> lock(m);
    if (ready) {
      auto time = steady_clock::now();
      vector<string> dead;

      for (auto &server_id : live) {
        if (duration_cast<milliseconds>(time - last_seen[server_id]).count() >
            FAIL_TIMEOUT) {
          dead.push_back(server_id);
        }
      }

      for (auto &server_id : dead) {
        last_seen.erase(server_id);
        live.erase(server_id);
        cerr << "Node " << server_id << " is dead\n";
      }
    }
  }
}

int main(int argc, char **argv) {

  /* Parse Arguments */

  int N = 1;
  int K = 1;

  for (int i = 1; i + 1 < argc; i++) {
    if (string(argv[i]) == "--nodes") {
      N = atoi(argv[i + 1]);
    }
    if (string(argv[i]) == "--rep") {
      K = atoi(argv[i + 1]);
    }
  }

  GTStoreManager manager(N, K);

  /* Create and Start gRPC Server */

  ServerBuilder builder;
  builder.AddListeningPort(MANAGER_ADDRESS, InsecureServerCredentials());
  builder.RegisterService(&manager);
  auto server = builder.BuildAndStart();
  if (!server) {
    cerr << "Manager failed to connect on " << MANAGER_ADDRESS << "\n";
    return 1;
  }

  cerr << "Manager listening on " << MANAGER_ADDRESS << ", waiting for " << N
       << " nodes, rep factor " << K << "\n";

  /* Start Failure Detection Thread */

  thread detector(&GTStoreManager::detect_failures, &manager);
  server->Wait();

  return 0;
}
