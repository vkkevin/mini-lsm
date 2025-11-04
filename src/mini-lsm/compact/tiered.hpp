#ifndef MINI_LSM_TIERED_COMPACTION_HPP
#define MINI_LSM_TIERED_COMPACTION_HPP

#include <cstdint>
#include <vector>
#include <optional>

#include "mini-lsm/lsm_state.hpp"
#include "mini-lsm/table.hpp"

namespace casual {

struct tiered_compaction_options {
    std::size_t num_tiers;
    std::size_t max_size_amplification_percent;
    std::size_t size_ratio;
    std::size_t min_merge_width;
    std::size_t max_merge_width;
};

struct tiered_compaction_task {
    std::vector<std::vector<uint32_t>> tiers;
    bool bottom_tier_included;

    bool compact_to_bottom_level() const {
        return bottom_tier_included;
    }

    void from_json(const nlohmann::json& json) {
        tiers = json["tiers"].get<decltype(tiers)>();
        bottom_tier_included = json["bottom_tier_included"];
    }

    nlohmann::json to_json() const {
        return nlohmann::json({
            { "tiers", tiers },
            { "bottom_tier_included", bottom_tier_included }
        });
    }
};

class tiered_compaction_controller {
public:
    using state_type = lsm_state;
    using options_type = tiered_compaction_options;

public:
    tiered_compaction_controller(const options_type& options)
        : m_options(options) {}
    ~tiered_compaction_controller() {}

    bool flush_to_l0() const { return false; }

    std::optional<tiered_compaction_task>
    generate_compaction_task(const state_type& state) {
        if ((state.levels.size() - 1) < m_options.num_tiers) {
            return std::nullopt;
        }
        std::size_t size = 0;
        for (int i = 1; i < state.levels.size() - 1; ++i) {
            size += state.levels[i].size();
        }
        // 1. 由空间放大率触发
        double space_amp_ratio = (static_cast<double>(size) / state.levels.back().size()) * 100.0;
        if (space_amp_ratio >= m_options.max_size_amplification_percent) {
            return tiered_compaction_task{
                .tiers = {state.levels.begin() + 1, state.levels.end()},
                .bottom_tier_included = true
            };
        }
        // 2. 由大小比率触发
        double size_ratio_trigger = (100.0 + m_options.size_ratio) / 100.0;
        size = 0;
        for (int i = 1; i < state.levels.size() - 1; ++i) {
            size += state.levels[i].size();
            std::size_t next_level_size = state.levels[i + 1].size();
            double current_size_ratio = static_cast<double>(next_level_size) / size;
            if (current_size_ratio > size_ratio_trigger && i + 1 >= m_options.min_merge_width) {
                return tiered_compaction_task{
                    .tiers = {state.levels.begin() + 1, state.levels.begin() + i},
                    .bottom_tier_included = false
                };
            }
        }
        // 3. 减少排序运行
        std::size_t num_tiers_to_take = std::min(state.levels.size() - 1, m_options.max_merge_width);
        return tiered_compaction_task{
            .tiers = {state.levels.begin() + 1, state.levels.begin() + 1 + num_tiers_to_take},
            .bottom_tier_included = (state.levels.size() - 1) >= num_tiers_to_take
        };
    }

    std::vector<uint32_t> apply_compaction_result(
        state_type& state, const tiered_compaction_task& task,
        const std::vector<uint32_t>& output, bool is_recovery
    ) {
        std::vector<uint32_t> sst_ids_to_remove;
        for (auto&& sst_ids: task.tiers) {
            sst_ids_to_remove.insert(
                sst_ids_to_remove.end(), sst_ids.begin(), sst_ids.end()
            );
        }
        state.levels.erase(
            state.levels.begin() + 1, state.levels.begin() + task.tiers.size()
        );
        state.levels.insert(state.levels.begin() + 1, output);
        return sst_ids_to_remove;
    }

private:
    options_type m_options;
};

} // casual

#endif /* MINI_LSM_TIERED_COMPACTION_HPP */