#ifndef RING_H
#define RING_H

#include <cstdint>
#include <functional>
#include <string>
#include <utility>
#include <vector>

/* Number of virtual tokens per node */

#define VIRTUAL_TOKENS (1024)

using namespace std;

/* Wrapper for standard hash function (in case we need custom hash) */

inline size_t hash_key(const string &s) { return hash<string>{}(s); }

class Ring {
public:
  /* Constructors */

  Ring() = default;
  Ring(vector<string> live_nodes, int K);

  /* Functions to get primary and replica storage nodes */

  vector<string> preference_list(const string &key) const;
  string primary(const string &key) const;

private:
  /* Positions of all tokens on the ring */

  vector<pair<uint64_t, string>> tokens;

  /* Number of replicas */

  int K = 1;

  /* Number of live storage nodes */

  int live_count = 0;
};

#endif // RING_H
