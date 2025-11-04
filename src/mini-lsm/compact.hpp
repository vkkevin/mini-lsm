#ifndef MINI_LSM_COMPACTION_HPP
#define MINI_LSM_COMPACTION_HPP

#include <variant>
#include <optional>

#include "mini-lsm/lsm_state.hpp"
#include "mini-lsm/compact/force_full.hpp"
#include "mini-lsm/compact/simple_leveled.hpp"
#include "mini-lsm/compact/leveled.hpp"
#include "mini-lsm/compact/tiered.hpp"
#include "nlohmann/json.hpp"

namespace casual {

template <typename _Record>
concept is_manifest_record = requires(_Record record) {
    { record.to_json() } -> std::same_as<nlohmann::json>;
};

template <typename _Record>
concept manifest_record = is_manifest_record<_Record>;

enum class lsm_compaction_strategy {
    NONE,
    FORCE_FULL, // 通常用于手动强制执行
    SIMPLE,
    LEVELED,
    TIERED,
};

struct lsm_compaction_options {
    lsm_compaction_strategy strategy;
    std::any data;
};

struct lsm_compaction_task {
    lsm_compaction_strategy strategy;
    std::any data;

    bool from_json(const nlohmann::json& json) {
        strategy = json["strategy"];
        switch (strategy) {
        case lsm_compaction_strategy::FORCE_FULL: {
            force_full_compaction_task task;
            task.from_json(json["data"]);
            data = std::move(task);
            return true;
        }
        case lsm_compaction_strategy::SIMPLE:{
            simple_leveled_compaction_task task;
            task.from_json(json["data"]);
            data = std::move(task);
            return true;
        }
        case lsm_compaction_strategy::LEVELED:{
            leveled_compaction_task task;
            task.from_json(json["data"]);
            data = std::move(task);
            return true;
        }
        case lsm_compaction_strategy::TIERED:{
            tiered_compaction_task task;
            task.from_json(json["data"]);
            data = std::move(task);
            return true;
        }
        default: break;
        }
        return false;
    }

    nlohmann::json to_json() const {
        auto data_to_json = [this]() -> nlohmann::json {
            switch (strategy) {
            case lsm_compaction_strategy::FORCE_FULL:
                return std::any_cast<const force_full_compaction_task&>(data).to_json();
            case lsm_compaction_strategy::SIMPLE:
                return std::any_cast<const simple_leveled_compaction_task&>(data).to_json();
            case lsm_compaction_strategy::LEVELED:
                return std::any_cast<const leveled_compaction_task&>(data).to_json();
            case lsm_compaction_strategy::TIERED:
                return std::any_cast<const tiered_compaction_task&>(data).to_json();
            default: break;
            }
            return nullptr;
        };
        return nlohmann::json({
            { "strategy", strategy },
            { "data", data_to_json() }
        });
    }
};

class lsm_compaction_controller {
public:
    using strategy_type = lsm_compaction_strategy;
    using state_type = lsm_state;
    using inner_type = std::variant<
        std::monostate,
        force_full_compaction_controller,
        simple_leveled_compaction_controller,
        leveled_compaction_controller,
        tiered_compaction_controller
    >;
    
public:
    lsm_compaction_controller(const lsm_compaction_options& options)
        : m_strategy(options.strategy) {
        switch (options.strategy) {
        case lsm_compaction_strategy::FORCE_FULL:
            m_inner = force_full_compaction_controller(
                std::any_cast<const force_full_compaction_options&>(options.data)
            );
            break;
        case lsm_compaction_strategy::SIMPLE:
            m_inner = simple_leveled_compaction_controller(
                std::any_cast<const simple_leveled_compaction_options&>(options.data)
            );
            break;
        case lsm_compaction_strategy::LEVELED:
            m_inner = leveled_compaction_controller(
                std::any_cast<const leveled_compaction_options&>(options.data)
            );
            break;
        case lsm_compaction_strategy::TIERED:
            m_inner = tiered_compaction_controller(
                std::any_cast<const tiered_compaction_options&>(options.data)
            );
            break;
        default:
            break;
        }
    }
    ~lsm_compaction_controller() {}

    bool flush_to_l0() const {
        if (m_strategy != lsm_compaction_strategy::NONE) {
            return std::visit([](auto&& inner) -> bool {
                if constexpr (std::is_same_v<std::decay_t<decltype(inner)>, std::monostate>) {
                    return true;
                } else {
                    return inner.flush_to_l0();
                }
            }, m_inner);
        }
        return true;
    }

    std::optional<lsm_compaction_task>
    generate_compaction_task(const state_type& state) {
        if (m_strategy != lsm_compaction_strategy::NONE) {
            auto res = std::visit([&state](auto&& inner) -> std::optional<std::any> {
                if constexpr (std::is_same_v<std::decay_t<decltype(inner)>, std::monostate>) {
                    return std::nullopt;
                } else {
                    auto res = inner.generate_compaction_task(state);
                    if (res.has_value()) {
                        return res.value();
                    }
                    return std::nullopt;
                }
            }, m_inner);
            if (res.has_value()) {
                return lsm_compaction_task{
                    .strategy = m_strategy,
                    .data = std::move(res.value())
                };
            }
        }
        return std::nullopt;
    }

    std::vector<uint32_t> apply_compaction_result(
        state_type& state, const lsm_compaction_task& task, 
        const std::vector<uint32_t>& output, bool is_recovery
    ) {
        if (m_strategy != lsm_compaction_strategy::NONE) {
            return std::visit([&state, &task, &output, &is_recovery](auto&& inner) -> std::vector<uint32_t> {
                if constexpr (
                    std::is_same_v<std::decay_t<decltype(inner)>, force_full_compaction_controller>
                ) {
                    return inner.apply_compaction_result(
                        state, std::any_cast<const force_full_compaction_task&>(task.data), 
                        output, is_recovery
                    );
                } else if constexpr (
                    std::is_same_v<std::decay_t<decltype(inner)>, simple_leveled_compaction_controller>
                ) {
                    return inner.apply_compaction_result(
                        state, std::any_cast<const simple_leveled_compaction_task&>(task.data), 
                        output, is_recovery
                    );
                } else if constexpr (
                    std::is_same_v<std::decay_t<decltype(inner)>, leveled_compaction_controller>
                ) {
                    return inner.apply_compaction_result(
                        state, std::any_cast<const leveled_compaction_task&>(task.data), 
                        output, is_recovery
                    );
                } else if constexpr (
                    std::is_same_v<std::decay_t<decltype(inner)>, tiered_compaction_controller>
                ) {
                    return inner.apply_compaction_result(
                        state, std::any_cast<const tiered_compaction_task&>(task.data), 
                        output, is_recovery
                    );
                } else {
                    return {};
                }
            }, m_inner);
        }
        return {};
    }

private:
    strategy_type m_strategy;
    inner_type m_inner;
};

} // namespace casual

#endif /* MINI_LSM_COMPACTION_HPP */