#include <algorithm>
#include <set>

#include "ring.hpp"

Ring::Ring(vector<string> live_nodes, int K) {

  /* Get total ordering of storage nodes */

  sort(live_nodes.begin(), live_nodes.end());

  /* Define ring fields */

  live_count = live_nodes.size();
  this->K = K;

  /* Populates tokens with mapping between hashed values and nodes */

  for (auto &server_id : live_nodes) {
    for (int i = 0; i < VIRTUAL_TOKENS; i++) {
      tokens.push_back({hash_key(server_id + "#" + to_string(i)), server_id});
    }
  }

  /* Sorts tokens by hash so that we can lower_bound() into the ring to get a
   * primary node */

  sort(tokens.begin(), tokens.end());
}

vector<string> Ring::preference_list(const string &key) const {
  vector<string> pref;

  if (tokens.empty()) {
    return pref;
  }

  /* If live_count is less than number of replicas, then we want all nodes to
   * have replicas */

  int nodes_needed = min(K, live_count);
  auto key_hashed = hash_key(key);

  /* Get the nearest (greater than or equal to) token to the key */

  auto it =
      lower_bound(tokens.begin(), tokens.end(), make_pair(key_hashed, string()));

  set<string> visited;
  for (int i = 0; pref.size() < (size_t)nodes_needed; i++) {

    /* Gets K distinct nodes after the lower bound */

    auto server_id = tokens[((it - tokens.begin()) + i) % tokens.size()].second;
    if (visited.insert(server_id).second) {
      pref.push_back(server_id);
    }
  }

  return pref;
}

string Ring::primary(const string &key) const {
  auto pref = preference_list(key);
  return pref.empty() ? "" : pref[0];
}
