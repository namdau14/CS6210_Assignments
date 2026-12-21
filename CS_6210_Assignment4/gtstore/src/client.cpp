#include "gtstore.hpp"

bool print_client_verbose = true;

GTStoreClient::GTStoreClient(int id)
    : client_id(id), manager(Manager::NewStub(CreateChannel(
                         MANAGER_ADDRESS, InsecureChannelCredentials()))) {
  cerr << "Initializing client " << id << "\n";
  refresh_membership();
}

bool GTStoreClient::refresh_membership() {
  ClientContext ctx;
  ctx.set_deadline(system_clock::now() + milliseconds(RPC_TIMEOUT));

  /* Get the membership to see which one is alive to rebuild the ring */

  Membership resp;
  Empty req;

  grpc::Status membership_status = manager->GetMembership(&ctx, req, &resp);

  if (membership_status.ok()) {
    ring =
        Ring(vector<string>(resp.live_nodes().begin(), resp.live_nodes().end()),
             resp.k());
    return true;
  }

  cerr << "client " << client_id
       << " calling GetMembership failed because of error: "
       << membership_status.error_message() << "\n";
  return false;
}

Storage::Stub *GTStoreClient::stub_for(string &target) {
  auto &stub = replicas[target];
  if (!stub) {
    stub =
        Storage::NewStub(CreateChannel(target, InsecureChannelCredentials()));
  }
  return stub.get();
}

val_t GTStoreClient::get(string key) {
  auto end = system_clock::now() + milliseconds(CLIENT_TIMEOUT);
  val_t value;

  while (system_clock::now() < end) {
    string primary = ring.primary(key);

    if (!primary.empty()) {
      GetReq req;
      req.set_key(key);
      GetResp resp;
      ClientContext ctx;
      ctx.set_deadline(
          min(end, system_clock::now() + milliseconds(RPC_TIMEOUT)));
      grpc::Status rpc_status = stub_for(primary)->Get(&ctx, req, &resp);

      if (rpc_status.ok() && resp.status() == OK) {
        if (resp.server_id().empty()) {
          server_id = primary;
        } else {
          server_id = resp.server_id();
        }
        if (print_client_verbose) {
          cerr << "Inside GTStoreClient::get() for client: " << client_id
             << " key: " << key << "\n";
        }
        value.assign(resp.value().begin(), resp.value().end());
        return value;
      }
      if (rpc_status.ok() && resp.status() == NOT_FOUND) {
        cerr << "Inside GTStoreClient::get() for client: " << client_id
             << " key: " << key << " not found on " << primary << "\n";
        return value;
      }

      if (!rpc_status.ok()) {
        cerr << "Inside GTStoreClient::get() for client: " << client_id
             << " key: " << key
             << " failed because of error: " << rpc_status.error_message()
             << "\n";
      }
    }

    this_thread::sleep_for(milliseconds(RETRY_WAIT));
    refresh_membership();
  }

  cerr << "Inside GTStoreClient::get() for client: " << client_id
       << " key: " << key << " times out at " << CLIENT_TIMEOUT << "\n";
  return value;
}

bool GTStoreClient::put(string key, val_t value) {
  auto end = system_clock::now() + milliseconds(CLIENT_TIMEOUT);

  string print_value = "";
  if (print_client_verbose) {
    for (uint i = 0; i < value.size(); i++) {
      print_value += value[i] + " ";
    }
    cerr << "Inside GTStoreClient::put() for client: " << client_id
        << " key: " << key << " value: " << print_value << "\n";
  }

  PutReq request;
  request.set_key(key);
  for (auto &v : value) {
    request.add_value(v);
  }

  while (system_clock::now() < end) {
    string primary = ring.primary(key);

    if (!primary.empty()) {
      PutResp resp;
      ClientContext ctx;
      ctx.set_deadline(
          min(end, system_clock::now() + milliseconds(RPC_TIMEOUT)));
      grpc::Status rpc_status = stub_for(primary)->Put(&ctx, request, &resp);

      if (rpc_status.ok() && resp.status() == OK) {
        if (resp.server_id().empty()) {
          server_id = primary;
        } else {
          server_id = resp.server_id();
        }
        if (print_client_verbose) {
          cerr << "Inside GTStoreClient::put() for client: " << client_id
              << " key: " << key << " value: " << print_value << " to "
              << server_id << "\n";
        }
        return true;
      }
      if (!rpc_status.ok()) {
        cerr << "Inside GTStoreClient::put() for client: " << client_id
             << " key: " << key
             << " failed because of error: " << rpc_status.error_message()
             << "\n";
      }
    }

    this_thread::sleep_for(milliseconds(RETRY_WAIT));
    refresh_membership();
  }

  cerr << "Inside GTStoreClient::put() for client: " << client_id
       << " key: " << key << " times out at " << CLIENT_TIMEOUT << "\n";
  return false;
}

string GTStoreClient::last_server_id() { return server_id; }

void GTStoreClient::finalize() {
  cerr << "Inside GTStoreClient::finalize() for client " << client_id << "\n";
}
