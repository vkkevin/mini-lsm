#ifndef MINI_LSM_LEVELED_COMPACTION_HPP
#define MINI_LSM_LEVELED_COMPACTION_HPP

#include <cstdint>
#include <vector>
#include <queue>
#include <optional>

#include "mini-lsm/lsm_state.hpp"
#include "mini-lsm/table.hpp"

namespace casual {

struct leveled_compaction_options {
    std::size_t level_size_multiplier = 0;
    // 针对 l0 层的 sst 数量限制
    std::size_t level0_file_num_compaction_trigger = 0;
    // 支持的最大层次，包含 l0
    uint32_t max_levels = 0;
    std::size_t base_level_size_mb = 0;
};

struct leveled_compaction_task {
    uint32_t upper_level = 0;
    std::vector<uint32_t> upper_level_sst_ids;
    uint32_t lower_level = 0;
    std::vector<uint32_t> lower_level_sst_ids;
    bool is_lower_level_bottom_level = false;

    bool compact_to_bottom_level() const {
        return is_lower_level_bottom_level;
    }

    void from_json(const nlohmann::json& json) {
        upper_level = json["upper_level"];
        upper_level_sst_ids = json["upper_level_sst_ids"].get<
            decltype(upper_level_sst_ids)
        >();
        lower_level = json["lower_level"];
        lower_level_sst_ids = json["lower_level_sst_ids"].get<
            decltype(lower_level_sst_ids)
        >();
        is_lower_level_bottom_level = json["is_lower_level_bottom_level"];
    }

    nlohmann::json to_json() const {
        return nlohmann::json({
            { "upper_level", upper_level },
            { "upper_level_sst_ids", upper_level_sst_ids },
            { "lower_level", lower_level },
            { "lower_level_sst_ids", lower_level_sst_ids },
            { "is_lower_level_bottom_level", is_lower_level_bottom_level }
        });
    }
};

class leveled_compaction_controller {
public:
    using state_type = lsm_state;
    using options_type = leveled_compaction_options;
    using key_type = typename ss_table::key_type;

public:
    leveled_compaction_controller(const options_type& options)
        : m_options(options) {}
    ~leveled_compaction_controller() {}

    bool flush_to_l0() const { return true; }

    std::optional<leveled_compaction_task>
    generate_compaction_task(const state_type& state) {
        std::vector<std::size_t> real_level_size(m_options.max_levels, 0);
        for (int i = 1; i < m_options.max_levels; ++i) {
            for (auto sst_id: state.levels[i]) {
                real_level_size[i] += state.sstables.at(sst_id)->table_size();
            }
        }

        uint32_t base_level = m_options.max_levels - 1;
        std::size_t base_level_size_bytes = m_options.base_level_size_mb << 20;
        std::vector<std::size_t> target_level_size(m_options.max_levels, 0);
        target_level_size[m_options.max_levels - 1] = std::max(
            real_level_size[m_options.max_levels - 1], base_level_size_bytes
        );
        for (int i = m_options.max_levels - 2; i >= 1; --i) {
            std::size_t next_level_size = target_level_size[i + 1];
            std::size_t this_level_size = next_level_size / m_options.level_size_multiplier;
            if (next_level_size > base_level_size_bytes) {
                target_level_size[i] = this_level_size;
            }
            if (target_level_size[i] > 0) {
                base_level = i;
            }
        }

        if (state.levels[0].size() >= m_options.level0_file_num_compaction_trigger) {
            return leveled_compaction_task{
                .upper_level = 0,
                .upper_level_sst_ids = state.levels[0],
                .lower_level = base_level,
                .lower_level_sst_ids = find_overlapping_ssts(
                    state, state.levels[0], base_level
                ),
                .is_lower_level_bottom_level = (m_options.max_levels == (base_level + 1))
            };
        }

        // 非 l0 层，需要选出一个 sst
        struct cmp_item {
            double prio;
            uint32_t level;
            std::partial_ordering operator<=>(const cmp_item& other) const {
                std::partial_ordering res = this->prio <=> other.prio;
                if (res == std::partial_ordering::equivalent || 
                    res == std::partial_ordering::unordered) {
                    return this->level <=> other.level;
                }
                return res;
            }
        };
        std::priority_queue<
            cmp_item, std::vector<cmp_item>, std::greater<cmp_item>
        > priorities;
        for (int i = 1; i < m_options.max_levels; ++i) {
            double prio = static_cast<double>(real_level_size[i]) / target_level_size[i];
            if (prio > 1.0) {
                priorities.emplace(prio, i);
            }
        }
        if (!priorities.empty()) {
            auto&& [_, level] = priorities.top();
            auto iter = std::min_element(
                state.levels[level].begin(), state.levels[level].end()
            );
            if (iter != state.levels[level].end()) {
                return leveled_compaction_task{
                    .upper_level = level,
                    .upper_level_sst_ids = {*iter},
                    .lower_level = level + 1,
                    .lower_level_sst_ids = find_overlapping_ssts(
                        state, {*iter}, level + 1
                    ),
                    .is_lower_level_bottom_level = (m_options.max_levels == (level + 2))
                };
            }
        }
        return std::nullopt;
    }

    std::vector<uint32_t> apply_compaction_result(
        state_type& state, 
        const leveled_compaction_task& task,
        const std::vector<uint32_t>& output,
        bool is_recovery
    ) {
        std::vector<uint32_t> sst_ids_to_remove;
        std::merge(
            task.upper_level_sst_ids.begin(),
            task.upper_level_sst_ids.end(),
            task.lower_level_sst_ids.begin(),
            task.lower_level_sst_ids.end(),
            std::back_inserter(sst_ids_to_remove)
        );
        auto& upper_sst_ids = state.levels[task.lower_level];
        for (auto sst_id: task.upper_level_sst_ids) {
            upper_sst_ids.erase(std::find(
                upper_sst_ids.begin(), upper_sst_ids.end(), sst_id
            ));
        }
        auto& lower_sst_ids = state.levels[task.lower_level];
        for (auto sst_id: task.lower_level_sst_ids) {
            lower_sst_ids.erase(std::find(
                lower_sst_ids.begin(), lower_sst_ids.end(), sst_id
            ));
        }
        lower_sst_ids.insert(
            lower_sst_ids.end(), output.begin(), output.end()
        );
        // sort
        if (!is_recovery) {
            std::sort(lower_sst_ids.begin(), lower_sst_ids.end(), 
                [&state](auto& sst_id1, auto& sst_id2) {
                    return state.sstables.at(sst_id1)->first_key() < 
                        state.sstables.at(sst_id2)->first_key();
                }
            );
        }
        return sst_ids_to_remove;
    }

private:
    std::vector<uint32_t> find_overlapping_ssts(
        const state_type& state, 
        const std::vector<uint32_t>& sst_ids, 
        uint32_t in_level
    ) {
        key_type begin_key, end_key;
        for (auto sst_id: sst_ids) {
            auto& sst = state.sstables.at(sst_id);
            begin_key = std::min(begin_key, sst->first_key());
            end_key = std::max(end_key, sst->last_key());
        }
        std::vector<uint32_t> overlap_sst_ids;
        for (auto sst_id: state.levels[in_level]) {
            auto& sst = state.sstables.at(sst_id);
            if (lsm_range_overlap(begin_key, end_key, sst->first_key(), sst->last_key())) {
                overlap_sst_ids.push_back(sst_id);
            }
        }
        return overlap_sst_ids;
    }

private:
    options_type m_options;
};

} // casual

#endif /* MINI_LSM_LEVELED_COMPACTION_HPP */