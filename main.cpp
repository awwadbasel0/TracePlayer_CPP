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

void track_hits(bool hit, bool &chain_broken, std::size_t &miss,
                std::size_t &hits) {
  if (!hit) {
    chain_broken = true;
    miss++;
  } else if (chain_broken) {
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
  LRU_Store infinimKore;
  TracePlayer TP(argv[1]);

  const Trace *T = TP.step();
  std::size_t infinite_hit = 0, unique_blocks = 0, ignored;
  while (T) {
    int prev_id = -1;
    std::size_t curr_seq_length = 0;
    auto hashids = T->hash_ids;
    bool infinite_chain_broken = false;
    for (auto id : hashids) {

      track_hits(infinimKore.query(id), infinite_chain_broken, unique_blocks,
                 infinite_hit);
    }
    for (auto id : hashids) {
      infinimKore.insert_or_update(id, T->timestamp, curr_seq_length, prev_id);
      curr_seq_length++;
      prev_id = id;
    }
    T = TP.step();
  }

  TP.reInit();
  T = TP.step();
  LRU_Store lruStore;
  LFU_Store lfuStore;
  LengthAware_Store lAStore;
  Mooncake_LengthAware_Store mKStore;
  std::size_t lru_hit = 0, lru_miss = 0, lfu_hit = 0, lfu_miss = 0, lA_hit = 0,
              lA_miss = 0, mK_hit = 0, mK_miss = 0;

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
      mKStore = Mooncake_LengthAware_Store(size);
    } catch (std::exception e) {
      std::cout << "Size must be >=0\n";
      return 1;
    }

  while (T) {

    int prev_id = -1;
    std::size_t curr_seq_length = 0;
    auto hashids = T->hash_ids;
    bool lru_chain_broken = false, lfu_chain_broken = false,
         lA_chain_broken = false, mK_chain_broken = false;
    for (int i; auto id : hashids) {

      track_hits(lruStore.query(id), lru_chain_broken, lru_miss, lru_hit);
      track_hits(lfuStore.query(id), lfu_chain_broken, lfu_miss, lfu_hit);
      track_hits(lAStore.query(id), lA_chain_broken, lA_miss, lA_hit);
      track_hits(mKStore.query(id), mK_chain_broken, mK_miss, mK_hit);
    }
    for (auto id : hashids) {
      lruStore.insert_or_update(id, T->timestamp, curr_seq_length, prev_id);
      lfuStore.insert_or_update(id, T->timestamp, curr_seq_length, prev_id);
      lAStore.insert_or_update(id, T->timestamp, curr_seq_length, prev_id);
      mKStore.insert_or_update(id, T->timestamp, curr_seq_length, prev_id);
      curr_seq_length++;
      prev_id = id;
    }
    T = TP.step();
  }
  auto total_blocks = static_cast<float>(infinite_hit + unique_blocks);
  std::print("LRU: [ real_hit:{}%, non_mandatory_miss:{}% ] \n",
             lru_hit * 100 / total_blocks,
             (lru_miss - unique_blocks) * 100 / total_blocks);
  std::print("LFU: [ real_hit:{}%, non_mandatory_miss:{}% ] \n",
             lfu_hit * 100 / total_blocks,
             (lfu_miss - unique_blocks) * 100 / total_blocks);
  std::print("Pure LengthAware: [ real_hit:{}%, non_mandatory_miss:{}% ] \n",
             lA_hit * 100 / total_blocks,
             (lA_miss - unique_blocks) * 100 / total_blocks);
  std::print(
      "Mooncake LengthAware: [ real_hit:{}%, non_mandatory_miss:{}% ] \n",
      mK_hit * 100 / total_blocks,
      (mK_miss - unique_blocks) * 100 / total_blocks);
  return 0;
}