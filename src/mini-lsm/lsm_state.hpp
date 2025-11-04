#ifndef MINI_LSM_STATE_HPP
#define MINI_LSM_STATE_HPP

#include "mini-lsm/mem_table.hpp"
#include "mini-lsm/table.hpp"

#include <cstdint>
#include <memory>
#include <deque>
#include <vector>
#include <unordered_map>

namespace casual {

struct lsm_state {
    // memtables
    std::shared_ptr<mem_table> memtable = nullptr;
    std::deque<std::shared_ptr<mem_table>> immutables;
    // sstables
    std::vector<std::vector<uint32_t>> levels; // L0 -> L_max
    std::unordered_map<uint32_t, std::shared_ptr<ss_table>> sstables;
};

} // namespace casual

#endif /* MINI_LSM_STATE_HPP */