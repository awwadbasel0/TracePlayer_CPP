#if __cplusplus < 202302L
#error "this code requires std C++23 or higher."
#endif

#include "./KV_Store.hpp"
#include "./trace_replayer.hpp"
#include <cstddef>
#include <cstdio>
#include <cstdlib>
#include <exception>
#include <fstream>
#include <limits>
#include <print>
#include <stdexcept>
#include <string>
#include <system_error>
#include <vector>

void track_hits(bool hit, bool &chain_broken, int &dead_weight_hit, int &miss,
                int &hits) {
  if (!hit) {
    chain_broken = true;
    miss++;
  } else if (chain_broken) {
    dead_weight_hit++;
    miss++;
  } else {
    hits++;
  }
}

int main(int argc, char **argv) {
  if (argc <= 1 || !std::fstream(argv[1]).good()) {
    std::cout << "Input valid Path to jsonl trace file as argument";
    return 1;
  }
  TracePlayer TP(argv[1]);

  const Trace *T = TP.step();
  LRU_Store lruStore;
  LFU_Store lfuStore;
  LengthAware_Store lAStore;
  int lru_hit = 0, lru_miss = 0, lru_dead_weight_hit = 0, lfu_hit = 0,
      lfu_miss = 0, lfu_dead_weight_hit = 0, lA_hit = 0, lA_miss = 0,
      lA_dead_weight_hit = 0;

  int size;
  if (argv[2])
    try {
      size = std::stoi(argv[2]);
      std::cout << "cache_size: " << size << "\n";
      if (size <= 0)
        throw std::invalid_argument("");
      lruStore = LRU_Store(size);
      lfuStore = LFU_Store(size);
      lAStore = LengthAware_Store(size);
    } catch (std::exception e) {
      std::cout << "Size must be >=0\n";
      return 1;
    }

  while (T) {

    int prev_id = -1;
    std::size_t curr_seq_length = 0;
    auto hashids = T->hash_ids;
    bool lru_chain_broken = false, lfu_chain_broken = false,
         lA_chain_broken = false;
    for (auto id : hashids) {

      track_hits(lruStore.query(id), lru_chain_broken, lru_dead_weight_hit,
                 lru_miss, lru_hit);
      track_hits(lfuStore.query(id), lfu_chain_broken, lfu_dead_weight_hit,
                 lfu_miss, lfu_hit);
      track_hits(lAStore.query(id), lA_chain_broken, lA_dead_weight_hit,
                 lA_miss, lA_hit);
    }
    for (auto id : hashids) {
      lruStore.insert_or_update(id, T->timestamp, curr_seq_length, prev_id);
      lfuStore.insert_or_update(id, T->timestamp, curr_seq_length, prev_id);
      lAStore.insert_or_update(id, T->timestamp, curr_seq_length, prev_id);
      curr_seq_length++;
      prev_id = id;
    }
    T = TP.step();
  }
  std::print("LRU : [ hit:{} miss:{} dead_weight_hit: {} ]\nLFU : [ hit:{} "
             "miss:{} dead_weight_hit: {} ]\nLength_Aware "
             ": [ hit:{} miss:{} dead_weight_hit: {} ]\n",
             lru_hit, lru_miss, lru_dead_weight_hit, lfu_hit, lfu_miss,
             lfu_dead_weight_hit, lA_hit, lA_miss, lA_dead_weight_hit);
  return 0;
}