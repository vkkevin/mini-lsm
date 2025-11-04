#ifndef MINI_LSM_SIMPLE_LEVELED_COMPACTION_HPP
#define MINI_LSM_SIMPLE_LEVELED_COMPACTION_HPP

#include <cstdint>
#include <vector>
#include <optional>

#include "mini-lsm/lsm_state.hpp"
#include "mini-lsm/table.hpp"

namespace casual {

struct simple_leveled_compaction_options {
    // 除 l0 层外，其余层 下层/上层 的比例限制
    // 下层/上层 < 该阈值，表示上层过大，需要合并上层 
    std::size_t size_ratio_percent = 0;
    // 针对 l0 层的 sst 数量限制
    std::size_t level0_file_num_compaction_trigger = 0;
    // 支持的最大层次，包含 l0
    uint32_t max_levels = 0;
};

struct simple_leveled_compaction_task {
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

class simple_leveled_compaction_controller {
public:
    using state_type = lsm_state;
    using options_type = simple_leveled_compaction_options;

public:
    simple_leveled_compaction_controller(const options_type& options)
        : m_options(options) {}
    ~simple_leveled_compaction_controller() {}

    bool flush_to_l0() const { return true; }

    std::optional<simple_leveled_compaction_task>
    generate_compaction_task(const state_type& state) {
        if (m_options.max_levels == 1) {
            return std::nullopt;
        }
        if (state.levels[0].size() >= m_options.level0_file_num_compaction_trigger) {
            return simple_leveled_compaction_task{
                .upper_level = 0,
                .upper_level_sst_ids = state.levels[0],
                .lower_level = 1,
                .lower_level_sst_ids = state.levels[1],
                .is_lower_level_bottom_level = (m_options.max_levels == 2)
            };
        }
        std::vector<std::size_t> level_sizes;
        level_sizes.resize(state.levels.size(), 0);
        for (uint32_t i = 1; i < state.levels.size(); ++i) {
            level_sizes[i] = state.levels[i].size();
        }
        for (uint32_t i = 1; i < level_sizes.size(); ++i) {
            uint32_t lower_level = i + 1;
            double size_ratio = static_cast<double>(level_sizes[lower_level]) / level_sizes[i];
            if (size_ratio < static_cast<double>(m_options.size_ratio_percent) / 100) {
                return simple_leveled_compaction_task{
                    .upper_level = i,
                    .upper_level_sst_ids = state.levels[i],
                    .lower_level = lower_level,
                    .lower_level_sst_ids = state.levels[lower_level],
                    .is_lower_level_bottom_level = (m_options.max_levels == (lower_level + 1))
                };
            }
        }
        return std::nullopt;
    }

    std::vector<uint32_t> apply_compaction_result(
        state_type& state, const simple_leveled_compaction_task& task,
        const std::vector<uint32_t>& output, bool is_recovery
    ) {
        std::vector<uint32_t> sst_ids_to_remove;
        if (task.upper_level == 0) {
            sst_ids_to_remove = task.upper_level_sst_ids;
            for (auto&& sst_id: task.upper_level_sst_ids) {
                state.levels[0].erase(std::find(
                    state.levels[0].begin(), state.levels[0].end(), sst_id
                ));
            }
        } else {
            sst_ids_to_remove.swap(state.levels[task.upper_level]);
        }
        auto& lower_level = state.levels[task.lower_level];
        sst_ids_to_remove.insert(sst_ids_to_remove.end(), lower_level.begin(), lower_level.end());
        state.levels[task.lower_level] = output;
        return sst_ids_to_remove;
    }

private:
    options_type m_options;
};

} // casual

#endif /* MINI_LSM_SIMPLE_LEVELED_COMPACTION_HPP */