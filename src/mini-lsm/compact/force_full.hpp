#ifndef MINI_LSM_FORCE_FULL_COMPACTION_HPP
#define MINI_LSM_FORCE_FULL_COMPACTION_HPP

#include <cstdint>
#include <vector>
#include <optional>

#include "mini-lsm/lsm_state.hpp"
#include "mini-lsm/table.hpp"
#include "nlohmann/json.hpp"

namespace casual {

struct force_full_compaction_options {};

struct force_full_compaction_task {
    std::vector<uint32_t> l0_sst_ids;
    std::vector<uint32_t> l1_sst_ids;

    bool compact_to_bottom_level() const { return true; }

    void from_json(const nlohmann::json& json) {
        l0_sst_ids = json["l0_sst_ids"].get<decltype(l0_sst_ids)>();
        l1_sst_ids = json["l1_sst_ids"].get<decltype(l1_sst_ids)>();
    }

    nlohmann::json to_json() const {
        return nlohmann::json({
            { "l0_sst_ids", l0_sst_ids },
            { "l1_sst_ids", l1_sst_ids }
        });
    }
};

class force_full_compaction_controller {
public:
    using state_type = lsm_state;
    using options_type = force_full_compaction_options;

public:
    force_full_compaction_controller(const options_type& options)
        : m_options(options) {}
    ~force_full_compaction_controller() {}

    bool flush_to_l0() const { return true; }

    std::optional<force_full_compaction_task>
    generate_compaction_task(const state_type& state) {
        return force_full_compaction_task{
            .l0_sst_ids = state.levels[0],
            .l1_sst_ids = state.levels[1]
        };
    }

    std::vector<uint32_t> apply_compaction_result(
        state_type& state, const force_full_compaction_task& task,
        const std::vector<uint32_t>& output, bool is_recovery
    ) {
        std::vector<uint32_t> sst_ids_to_remove = task.l0_sst_ids;
        sst_ids_to_remove.insert(sst_ids_to_remove.end(), task.l1_sst_ids.begin(), task.l1_sst_ids.end());
        for (auto&& sst_id: task.l0_sst_ids) {
            state.levels[0].erase(std::find(
                state.levels[0].begin(), state.levels[0].end(), sst_id
            ));
        }
        state.levels[1] = output;
        return sst_ids_to_remove;
    }

private:
    options_type m_options;
};

} // casual

#endif /* MINI_LSM_FORCE_FULL_COMPACTION_HPP */