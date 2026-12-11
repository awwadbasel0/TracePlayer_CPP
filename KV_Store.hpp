
#pragma once
#include <cstddef>
#include <functional>
#include <iostream>
#include <iterator>
#include <limits>
#include <list>
#include <mutex>
#include <optional>
#include <set>
#include <shared_mutex>
#include <stdexcept>
#include <unordered_map>
#include <utility>
#include <vector>

class KV_Block {
public:
  int init_ts;
  int last_accessed;
  std::size_t access_count;
  std::size_t sequence_depth;
  int parent_id;
  std::optional<std::list<int>::iterator> list_iterator;
};

class LRU_Store {
public:
  std::unordered_map<int, KV_Block> Store;
  std::size_t cache_size;
  std::list<int> LRU_list;
  LRU_Store(std::size_t size) : Store(size), cache_size(size) {}
  LRU_Store() : cache_size(std::numeric_limits<std::size_t>::max()) {}

  std::vector<std::pair<int, KV_Block>> evict(std::size_t N) {
    std::vector<std::pair<int, KV_Block>> result;
    while ((!LRU_list.empty() && result.size() < N)) {
      auto it = LRU_list.back();
      LRU_list.pop_back();
      result.insert(result.end(), 1,
                    std::pair<int, KV_Block>(it, Store.at(it)));
      Store.erase(it);
    }
    return result;
  }

  void on_access(int id, KV_Block &block) {
    if (block.list_iterator.has_value()) {
      LRU_list.erase(block.list_iterator.value());
    }
    LRU_list.push_front(id);
    block.list_iterator = LRU_list.begin();
  }
  bool query(int id) { return Store.contains(id); }
  bool insert_or_update(int id, int ts, std::size_t sequence_depth,
                        int parent_id = -1) {
    auto it = Store.find(id);
    bool hit;
    if (it != Store.end()) {
      hit = true;
      auto *block = &it->second;
      block->access_count++;
      block->last_accessed = ts;
    } else {
      hit = false;
      if (Store.size() == cache_size)
        evict(1);
      it = Store
               .insert(std::pair<int, KV_Block>(
                   id, {ts, ts, 1, sequence_depth, parent_id}))
               .first;
    }
    on_access(id, it->second);
    return hit;
  }
  ~LRU_Store() {}
};

class LFU_Block {
public:
  int init_ts;
  int last_accessed;
  std::size_t access_count;
  std::size_t sequence_depth;
  int parent_id;
  std::list<std::size_t>::iterator list_it;
};

class LFU_Store {
public:
  std::unordered_map<int, LFU_Block> Store;
  std::unordered_map<int, std::list<std::size_t>> Freq_map;
  int min_freq = 1;
  std::size_t cache_size;
  LFU_Store(std::size_t cache_size)
      : cache_size(cache_size), Store(cache_size) {}
  LFU_Store() : cache_size(std::numeric_limits<std::size_t>::max()) {}
  std::vector<std::pair<int, LFU_Block>> evict(std::size_t N) {
    std::vector<std::pair<int, LFU_Block>> result;
    while (!Store.empty() && result.size() < N) {
      auto it = Freq_map.find(min_freq);
      if (it == Freq_map.end() || it->second.empty()) {
        min_freq++;
        continue;
      }

      auto &curr_freq = it->second;
      while (!curr_freq.empty() && result.size() < N) {
        int id = curr_freq.back();
        result.push_back(std::pair<int, LFU_Block>(id, Store.at(id)));
        Store.erase(id);
        curr_freq.pop_back();
      }
      if (curr_freq.empty())
        min_freq++;
    }
    return result;
  }
  bool query(int id) { return Store.contains(id); }
  bool insert_or_update(int id, int ts, std::size_t sequence_depth,
                        int parent_id = -1) {
    auto it = Store.find(id);
    if (it != Store.end()) {
      auto *block = &it->second;
      Freq_map.at(block->access_count).erase(block->list_it);
      if (block->access_count == min_freq && Freq_map.at(min_freq).empty()) {
        min_freq++;
      }
      block->access_count++;
      block->last_accessed = ts;

      if (!Freq_map.contains(block->access_count))
        Freq_map.insert(std::pair<int, std::list<std::size_t>>(
            block->access_count, std::list<std::size_t>()));

      auto &next_freq = Freq_map.at(block->access_count);
      block->list_it = next_freq.insert(next_freq.begin(), id);
      return true;
    } else {
      if (Store.size() == cache_size)
        evict(1);
      min_freq = 1;
      if (!Freq_map.contains(1))
        Freq_map.insert(std::pair<int, std::list<std::size_t>>(
            1, std::list<std::size_t>()));
      auto &next_freq = Freq_map.at(1);
      auto it = next_freq.insert(next_freq.begin(), id);
      Store.insert(std::pair<int, LFU_Block>(
          id, {ts, ts, 1, sequence_depth, parent_id, it}));
      return false;
    }
  }
};

class LengthAware_Store {
public:
  std::unordered_map<int, LFU_Block> Store;
  std::unordered_map<int, std::list<std::size_t>> SequenceDepth_Map;
  int max_depth = 0;
  std::size_t cache_size;
  LengthAware_Store(std::size_t cache_size)
      : cache_size(cache_size), Store(cache_size) {}
  LengthAware_Store() : cache_size(std::numeric_limits<std::size_t>::max()) {}

  // evicts N or Store.size() (which ever is bigger) evicting only leaf nodes.
  // returns: eviction list (id,details)
  std::vector<std::pair<int, LFU_Block>> evict(std::size_t N) {
    std::vector<std::pair<int, LFU_Block>> result;
    while (!Store.empty() && result.size() < N) {
      auto it = SequenceDepth_Map.find(max_depth);
      if (it == SequenceDepth_Map.end() || it->second.empty()) {
        max_depth--;
        continue;
      }

      auto &curr_depth = it->second;
      while (!curr_depth.empty() && result.size() < N) {
        int id = curr_depth.back();
        result.push_back(std::pair<int, LFU_Block>(id, Store.at(id)));
        Store.erase(id);
        curr_depth.pop_back();
      }
      if (curr_depth.empty())
        max_depth--;
    }
    return result;
  }

  LFU_Block *query(int id) {
    auto pair = Store.find(id);
    if (pair != Store.end())
      return &pair->second;
    return NULL;
  }

  bool insert_or_update(int id, int ts, std::size_t sequence_depth,
                        int parent_id = -1) {
    auto it = Store.find(id);
    if (it != Store.end()) {
      auto *block = &it->second;
      block->access_count++;
      block->last_accessed = ts;
      return true;
    } else {
      if (Store.size() == cache_size)
        evict(1);

      if (max_depth < static_cast<int>(sequence_depth))
        max_depth = sequence_depth;

      if (!SequenceDepth_Map.contains(sequence_depth))
        SequenceDepth_Map.insert(std::pair<int, std::list<std::size_t>>(
            sequence_depth, std::list<std::size_t>()));
      auto &depth = SequenceDepth_Map.at(sequence_depth);
      auto it = depth.insert(depth.begin(), id);
      Store.insert(std::pair<int, LFU_Block>(
          id, {ts, ts, 1, sequence_depth, parent_id, it}));
      return false;
    }
  }
};

// implementation based off of the description: "similar to LFU but prioritizing
// cache blocks occurring later in requests" in arXiv:2407.00079
class depth_b {
public:
  std::unordered_map<std::size_t, std::list<int>> bucket;
  int max_depth = 0;

  void push(int id, std::size_t seq_depth) {
    if (seq_depth > max_depth)
      max_depth = seq_depth;
    bucket[seq_depth].push_front(id);
  }
  int pop() {
    while (max_depth > 0) {
      auto it = bucket.find(max_depth);
      if (it != bucket.end() && !it->second.empty()) {
        int res = it->second.back();
        it->second.pop_back();
        return res;
      }
      max_depth--;
    }
    // Check depth 0 if 0 is a valid seq_depth
    auto it = bucket.find(0);
    if (it != bucket.end() && !it->second.empty()) {
      int res = it->second.back();
      it->second.pop_back();
      return res;
    }
    return -1;
  }
  bool pop(int id, std::size_t seq_depth) {
    bool res = false;
    if (bucket.contains(seq_depth))
      if (bucket.at(seq_depth).remove_if(
              [&id](const int &a) { return a == id; }))
        res = true;
    return res;
  }
  bool empty() {
    for (auto it = bucket.begin(); it != bucket.end(); it++)
      if (it->second.empty()) {
        return false;
      }
    return true;
  }
};

class Mooncake_LengthAware_Store {
public:
  std::unordered_map<int, LFU_Block> Store;
  std::unordered_map<int, depth_b> Freq_map;
  int min_freq = std::numeric_limits<int>::max();
  std::size_t cache_size;
  Mooncake_LengthAware_Store(std::size_t cache_size)
      : cache_size(cache_size), Store(cache_size) {}
  Mooncake_LengthAware_Store()
      : cache_size(std::numeric_limits<std::size_t>::max()) {}
  std::vector<std::pair<int, LFU_Block>> evict(std::size_t N) {
    std::vector<std::pair<int, LFU_Block>> result;
    while (!Store.empty() && result.size() < N) {
      auto it = Freq_map.find(min_freq);
      if (it == Freq_map.end() || it->second.empty()) {
        min_freq++;
        continue;
      }

      auto &curr_freq = it->second;
      while (!curr_freq.empty() && result.size() < N) {
        int id = curr_freq.pop();
        result.push_back(std::pair<int, LFU_Block>(id, Store.at(id)));
        Store.erase(id);
      }
      if (curr_freq.empty())
        min_freq++;
    }
    return result;
  }
  bool query(int id) { return Store.contains(id); }
  bool insert_or_update(int id, int ts, std::size_t sequence_depth,
                        int parent_id = -1) {
    auto it = Store.find(id);
    if (it != Store.end()) {
      auto *block = &it->second;
      Freq_map.at(block->access_count).pop(id, block->sequence_depth);

      if (block->access_count == min_freq && Freq_map.at(min_freq).empty()) {
        min_freq++;
      }
      block->access_count++;
      block->last_accessed = ts;
      Freq_map[block->access_count].push(id, sequence_depth);
      return true;
    } else {
      if (Store.size() == cache_size)
        evict(1);
      min_freq = 1;
      if (!Freq_map.contains(1))
        Freq_map.insert(std::pair<int, depth_b>(1, depth_b()));
      auto &next_freq = Freq_map.at(1);
      next_freq.push(id, sequence_depth);
      Store.insert(
          std::pair<int, LFU_Block>(id, {ts, ts, 1, sequence_depth, parent_id,
                                         std::list<std::size_t>::iterator()}));
      return false;
    }
  }
};