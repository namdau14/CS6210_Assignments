#include "gtstore.hpp"

#include <atomic>
#include <random>

extern bool print_client_verbose;

void single_set_get(int client_id) {
  cout << "Testing single set-get for GTStore by client " << client_id << ".\n";

  GTStoreClient client(client_id);

  string key = to_string(client_id);
  vector<string> value;
  value.push_back("phone");
  value.push_back("phone_case");

  client.put(key, value);
  client.get(key);

  client.finalize();
}

void throughput_test(int total_operations, int number_of_threads) {
  /* Initialize the clients */
  vector<unique_ptr<GTStoreClient>> clients;
  for (int i = 0; i < number_of_threads; i++) {
    clients.push_back(make_unique<GTStoreClient>(i));
  }

  vector<thread> threads;

  /* put every key in first to make sure get always read from an existing key */

  for (int t = 0; t < number_of_threads; t++) {
    threads.emplace_back([&, t]() {
      GTStoreClient &client = *clients[t];
      /* we write each key to each thread */
      /* we will originally start with 20k puts */
      for (int k = t; k < 20000; k += number_of_threads) {
        client.put("k" + to_string(k), val_t{"init_client"});
      }
    });
  }

  /* join the threads to end first run */
  for (auto &t : threads) {
    t.join();
  }

  threads.clear();

  /* run the 200k operations and time it */
  atomic<long> failed_runs{0};
  auto start_time = steady_clock::now();

  for (int t = 0; t < number_of_threads; t++) {
    threads.emplace_back([&, t]() {
      GTStoreClient &client = *clients[t];
      /* use a random number generator, choosing seed as the number of threads + 1 to ensure uniqueness between threads */
      mt19937 rng(t + 1);
      /* confine the key into the same 20k original puts */
      uniform_int_distribution<int> randomize(0, 20000 - 1);
      long i = 0;
      for (long operation = t; operation < total_operations; operation += number_of_threads) {
        /* select randomized key */
        string key = "k" + to_string(randomize(rng));
        bool ok = false;
        if (i % 2 == 0) {
          ok = client.put(key, val_t{"v" + to_string(operation)});
        } else {
          ok = !client.get(key).empty();
        }

        if (ok == false) {
          failed_runs += 1;
        }
        i++;
      }
    });
  }
  /* join the threads to end second run */
    for (auto &t : threads) {
      t.join();
    }

    auto end_time = steady_clock::now(); 
    double total_time = duration<double>(end_time - start_time).count();

    /* finalize the clients */
    for (auto &c : clients) {
      c->finalize();
    }

    /* print a line to use for benchmark and plotting */
    double operations_per_second = total_operations / total_time;
    cout << "throughput," << total_operations << "," << number_of_threads << "," << total_time << "," << operations_per_second << "," << failed_runs.load() << endl;
}

void load_balance_test(int total_operations, int number_of_threads) {
  mutex load_balance_mutex;
  map<string, long> counts;
  atomic<long> failed_puts{0};
  vector<thread> threads;

  for (int t = 0; t < number_of_threads; t++) {
    threads.emplace_back([&, t]() {
      GTStoreClient client(t);
      map<string, long> current_count;

      for (long operation = t; operation < total_operations; operation += number_of_threads) {
        string key = "key" + to_string(operation);
        bool ok = client.put(key, val_t{"v" + to_string(operation)});
        if (ok) {
          std::string last_server = client.last_server_id();
          current_count[last_server]++;
        } else {
          failed_puts++;
        }
      }

      client.finalize();

      lock_guard<mutex> lock(load_balance_mutex);
      for (auto &cur : current_count) {
        counts[cur.first] += cur.second;
      } 
    });
  }

  /* join the threads to end run */
  for (auto &t : threads) {
    t.join();
  }

   
  cout << "node,keys\n";
  for (auto &c : counts) {
    cout << c.first << "," << c.second << endl;
  }
  if (failed_puts) {
    cerr << failed_puts.load() << " puts failed\n";
  }
}

int main(int argc, char **argv) {
  string test = string(argv[1]);
  

  string test1 = "single_set_get";
  string test2 = "throughput_test";
  string test3 = "load_balance_test";
  if (string(argv[1]) == test1) {
    int client_id = atoi(argv[2]);
    single_set_get(client_id);
  }

  /* run these tests with 8 threads */
  print_client_verbose = false;

  if (string(argv[1]) == test2) {
    throughput_test(200000, 8);
  } else if (string(argv[1]) == test3) {
    load_balance_test(100000, 8);
  }

  return 0;
}

