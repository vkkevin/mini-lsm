#ifndef MINI_LSM_LSM_STORAGE_HPP
#define MINI_LSM_LSM_STORAGE_HPP

#include <deque>
#include <utility>
#include <shared_mutex>
#include <ranges>
#include <filesystem>
#include <thread>
#include <any>
#include <set>

#include "fmt/format.h"
#include "mini-lsm/kv.hpp"
#include "mini-lsm/lsm_state.hpp"
#include "mini-lsm/mem_table.hpp"
#include "mini-lsm/table.hpp"
#include "mini-lsm/table/builder.hpp"
#include "mini-lsm/lsm_iterator.hpp"
#include "mini-lsm/compact.hpp"
#include "mini-lsm/manifest.hpp"

namespace casual {

struct new_memtable_manifest_record {
    const std::string_view type = "new_memtable";
    uint32_t id;

    bool from_json(const nlohmann::json& record) {
        if (record["type"] != type) return false;
        id = record["id"];
        return true;
    }

    nlohmann::json to_json() const {
        return nlohmann::json({
            { "type", type },
            { "id", id },
        });
    }
};

struct flush_manifest_record {
    const std::string_view type = "flush";
    uint32_t sst_id;

    bool from_json(const nlohmann::json& record) {
        if (record["type"] != type) return false;
        sst_id = record["sst_id"];
        return true;
    }

    nlohmann::json to_json() const {
        return nlohmann::json({
            { "type", type },
            { "sst_id", sst_id },
        });
    }
};

struct compaction_manifest_record {
    const std::string_view type = "compaction";
    lsm_compaction_task task;
    std::vector<uint32_t> new_sst_ids;

    bool from_json(const nlohmann::json& record) {
        if (record["type"] != type) return false;
        if (task.from_json(record["task"])) {
            new_sst_ids = record["new_sst_ids"].get<decltype(new_sst_ids)>();
            return true;
        }
        return false;
    }

    nlohmann::json to_json() const {
        return nlohmann::json({
            { "type", type },
            { "task", task.to_json() },
            { "new_sst_ids", new_sst_ids }
        });
    }
};

struct lsm_storage_options {
    uint32_t block_size = 0;
    uint32_t target_sst_size = 0;
    uint32_t num_memtable_limit = 0;
    lsm_compaction_options compaction_options;
    bool enable_wal = false;
};

class lsm_storage {
public:
    using key_type = lsm_key;
    using data_type = lsm_data;
    using payload_type = lsm_data::payload_type;
    using kv_pair = lsm_kv_pair;
    using const_iterator = lsm_const_iterator;
    using state_type = lsm_state;
    using block_cache_type = typename ss_table::block_cache_type;

private:
    static constexpr std::size_t s_block_cache_size = 20;

    static std::string path_of_sst_static(const std::string& path, uint32_t id) {
        return fmt::format("{}/{:05}.sst", path, id);
    }

    static std::string path_of_wal_static(const std::string& path, uint32_t id) {
        return fmt::format("{}/{:05}.wal", path, id);
    }

    static std::string path_of_manifest_static(const std::string& path) {
        return fmt::format("{}/MANIFEST", path);
    }

public:
    lsm_storage(const std::string& path, const lsm_storage_options& options)
        : m_path(path), m_options(options), 
        m_block_cache(s_block_cache_size), 
        m_controller(options.compaction_options) {}
    ~lsm_storage() {}

    bool init() {
        if (!std::filesystem::exists(m_path)) {
            if (!std::filesystem::create_directories(m_path)) {
                return false;
            }
        }

        switch (m_options.compaction_options.strategy)
        {
        case lsm_compaction_strategy::NONE:
        case lsm_compaction_strategy::FORCE_FULL: {
            m_state.levels.resize(2); // l0, l1
            break;
        }
        case lsm_compaction_strategy::SIMPLE:{
            auto&& options = std::any_cast<const simple_leveled_compaction_options&>(
                m_options.compaction_options.data
            );
            m_state.levels.resize(options.max_levels);
            break;
        }
        case lsm_compaction_strategy::LEVELED: {
            auto&& options = std::any_cast<const leveled_compaction_options&>(
                m_options.compaction_options.data
            );
            m_state.levels.resize(options.max_levels);
            break;
        }
        case lsm_compaction_strategy::TIERED: {
            m_state.levels.resize(1); // l0
            break;
        }
        }

        // 初始化 manifest 文件
        std::string manifest_path = path_of_manifest();
        if (!std::filesystem::exists(manifest_path)) {
            // 初始化 memtable
            m_state.memtable = create_memtable(next_sst_id());
            // 创建 manifest
            if (!m_manifest.create(manifest_path)) {
                return false;
            }
            m_manifest.add_record_when_init(new_memtable_manifest_record{
                .id = m_state.memtable->id()
            });
        } else {
            // 恢复 manifest
            auto res = m_manifest.recovery(manifest_path);
            if (!res.first) { return false; }
            std::set<uint32_t> memtables;
            for (auto&& _record: res.second) {
                auto& type = _record["type"];
                if (type == "new_memtable") {
                    new_memtable_manifest_record record;
                    if (record.from_json(_record)) {
                        m_next_sst_id = std::max(m_next_sst_id, record.id);
                        memtables.insert(record.id);
                    }
                } else if (type == "flush") {
                    flush_manifest_record record;
                    if (record.from_json(_record)) {
                        auto res = memtables.erase(record.sst_id);
                        assert(res != 0);
                        if (m_controller.flush_to_l0()) {
                            m_state.levels[0].push_back(record.sst_id);
                        } else {
                            m_state.levels.insert(m_state.levels.begin() + 1, {record.sst_id});
                        }
                        m_next_sst_id = std::max(m_next_sst_id, record.sst_id);
                    }
                } else if (type == "compaction") {
                    compaction_manifest_record record;
                    if (record.from_json(_record)) {
                        if (record.task.strategy == lsm_compaction_strategy::FORCE_FULL) {
                            if (m_options.compaction_options.strategy != lsm_compaction_strategy::NONE &&
                                m_options.compaction_options.strategy != lsm_compaction_strategy::FORCE_FULL) {
                                continue;
                            }
                            lsm_compaction_controller controller(lsm_compaction_options{
                                .strategy = lsm_compaction_strategy::FORCE_FULL,
                                .data = force_full_compaction_options{}
                            });
                            controller.apply_compaction_result(m_state, record.task, record.new_sst_ids, true);
                        } else {
                            m_controller.apply_compaction_result(m_state, record.task, record.new_sst_ids, true);
                        }
                        m_next_sst_id = std::max(m_next_sst_id,
                            *std::max_element(record.new_sst_ids.begin(), record.new_sst_ids.end())
                        );
                    }
                }
            }

            // 加载 ssts
            for (auto& sst_ids: m_state.levels) {
                for (auto sst_id: sst_ids) {
                    auto sst = ss_table::open(
                        sst_id, &m_block_cache, path_of_sst(sst_id)
                    );
                    if (sst == nullptr) {
                        return false;
                    }
                    m_state.sstables.emplace(sst_id, sst);
                }
            }

            // 如果是分级合并策略，需要对 levels 进行排序
            if (m_options.compaction_options.strategy == lsm_compaction_strategy::LEVELED) {
                for (int i = 1; i < m_state.levels.size(); ++i) {
                    std::sort(m_state.levels[i].begin(), m_state.levels[i].end(), 
                        [this](auto& sst_id1, auto& sst_id2) {
                            return m_state.sstables.at(sst_id1)->first_key() < 
                                m_state.sstables.at(sst_id2)->first_key();
                        }
                    );
                }
            }

            ++m_next_sst_id;

            // 恢复 immtable
            if (m_options.enable_wal) {
                for (auto id: memtables) {
                    auto wal_path = path_of_wal(id);
                    auto memtable = mem_table::recover_from_wal(id, wal_path);
                    if (memtable) {
                        if (!memtable->empty()) {
                            m_state.immutables.push_back(memtable);
                        } else {
                            std::filesystem::remove(wal_path);
                        }
                    }
                }
            }
            // 初始化 memtable
            m_state.memtable = create_memtable(next_sst_id());
            m_manifest.add_record_when_init(new_memtable_manifest_record{
                .id = m_state.memtable->id()
            });
        }
        return true;
    }

    const lsm_storage_options& options() const {
        return m_options;
    }

    std::string path_of_sst(uint32_t id) const {
        return lsm_storage::path_of_sst_static(m_path, id);
    }

    std::string path_of_wal(uint32_t id) const {
        return lsm_storage::path_of_wal_static(m_path, id);
    }

    std::string path_of_manifest() const {
        return path_of_manifest_static(m_path);
    }

    uint32_t next_sst_id() { return m_next_sst_id++; }

    const_iterator cbegin() const {
        std::shared_lock<std::shared_mutex> lock(
            const_cast<lsm_storage*>(this)->m_state_mutex
        );
        std::vector<std::pair<
            mem_table::const_iterator, mem_table::const_iterator
        >> mem_iters;
        mem_iters.emplace_back(m_state.memtable->cbegin(), m_state.memtable->cend());
        for (auto&& table: m_state.immutables | std::views::reverse) {
            mem_iters.emplace_back(table->cbegin(), table->cend());
        }
        std::vector<std::pair<
            ss_table::const_iterator, ss_table::const_iterator
        >> l0_iters;
        for (auto sst_id: m_state.levels[0]) {
            auto&& table = m_state.sstables.at(sst_id);
            l0_iters.emplace_back(table->cbegin(), table->cend());
        }

        std::vector<concat_iterator> level_iters;
        for (int i = 1; i < m_state.levels.size(); ++i) {
            std::vector<std::shared_ptr<ss_table>> tables;
            for (auto sst_id: m_state.levels[i]) {
                tables.push_back(m_state.sstables.at(sst_id));
            }
            if (!tables.empty()) {
                level_iters.emplace_back(tables, 0);
            }
        }

        return const_iterator(lsm_const_iterator_inner(
            binary_merge_iterator(
                merge_iterator(mem_iters),
                merge_iterator(l0_iters)
            ),
            merge_iterator(level_iters)
        ));
    }

    const_iterator cfind(const key_type& key) const {
        for (auto iter = this->cbegin(); iter.is_valid(); ++iter) {
            if (iter->first == key) {
                return iter;
            }
        }
        return const_iterator();
    }

    std::optional<data_type> get(const key_type& key) {
        std::shared_lock<std::shared_mutex> lock(m_state_mutex);
        auto mem_iter = m_state.memtable->cfind(key);
        if (mem_iter != m_state.memtable->cend()) {
            return (*mem_iter).second;
        }

        for (auto&& table: m_state.immutables | std::views::reverse) {
            mem_iter = table->cfind(key);
            if (mem_iter != table->cend()) {
                return (*mem_iter).second;
            }
        }

        // 查询 SST
        std::vector<std::pair<
            typename ss_table::const_iterator,
            typename ss_table::const_iterator
        >> l0_iters;
        l0_iters.reserve(m_state.levels[0].size());
        for (auto&& sst_id: m_state.levels[0]) {
            auto&& table = m_state.sstables[sst_id];
            if (table->may_contain(key)) {
                if (auto l0_iter = table->cfind(key); l0_iter != table->cend()) {
                    l0_iters.emplace_back(l0_iter, table->cend());
                }
            }
        }
        std::vector<concat_iterator> level_iters;
        level_iters.reserve(m_state.levels.size() - 1);
        for (int i = 1; i < m_state.levels.size(); ++i) {
            std::vector<std::shared_ptr<ss_table>> tables;
            for (auto&& sst_id: m_state.levels[i]) {
                auto&& table = m_state.sstables[sst_id];
                if (table->may_contain(key)) {
                    tables.push_back(table);
                }
            }
            // 查找对应 key 的迭代器
            auto table_iter = std::lower_bound(tables.begin(), tables.end(), key, 
                [](auto&& table, auto&& key) { return table->last_key() < key; }
            );
            if (table_iter != tables.end()) {
                auto key_iter = (*table_iter)->cfind(key);
                if (key_iter != (*table_iter)->cend()) {
                    int idx = std::distance(tables.begin(), table_iter);
                    level_iters.emplace_back(std::move(tables), idx, key_iter);
                }
            }
        }
        auto levels_iter = binary_merge_iterator(
            merge_iterator<typename ss_table::const_iterator>(l0_iters), 
            merge_iterator<concat_iterator>(level_iters)
        );
        if (levels_iter.is_valid() &&  (*levels_iter).first == key) {
            return (*levels_iter).second;
        }
        return std::nullopt;
    }

    bool put(const key_type& key, const payload_type& data) {
        bool res = false;
        {
            std::shared_lock<std::shared_mutex> lock(m_state_mutex);
            res = m_state.memtable->put(key, data);
        }
        if (res) {
            return try_freeze_memtable();
        }
        return res;
    }
    
    bool put(const std::vector<std::pair<key_type, payload_type>>& data) {
        bool res = true;
        for (auto&& [key, value]: data) {
            {
                std::shared_lock<std::shared_mutex> lock(m_state_mutex);
                res = m_state.memtable->put(key, value);
            }
            if (res) {
                if (!try_freeze_memtable()) {
                    return false;
                }
            }
            else return false;
        }
        return res;
    }

    bool remove(const std::string& key) {
        std::shared_lock<std::shared_mutex> lock(m_state_mutex);
        return m_state.memtable->remove(key);
    }

    bool sync() {
        std::shared_lock<std::shared_mutex> lock(m_state_mutex);
        return m_state.memtable->sync_wal();
    }

    bool try_freeze_memtable() {
        std::lock_guard<std::shared_mutex> lock(m_state_mutex);
        if (m_state.memtable->approximate_size() >= m_options.target_sst_size) {
            return force_freeze_memtable_inner();
        }
        return true;
    }

    bool force_freeze_memtable() {
        std::lock_guard<std::shared_mutex> lock(m_state_mutex);
        if (!m_state.memtable->empty()) {
            return force_freeze_memtable_inner();
        }
        return true;
    }

    bool force_flush_next_imm_memtable() {
        std::shared_ptr<mem_table> flush_immutable;
        {
            std::shared_lock<std::shared_mutex> lock(m_state_mutex);
            if (m_state.immutables.empty()) {
                return true;
            }
            flush_immutable = m_state.immutables.front();
        }

        ss_table_builder builder(m_options.block_size);
        if (!flush_immutable->flush(&builder)) {
            return false;
        }
        uint32_t sst_id = flush_immutable->id();
        auto table = builder.build(sst_id, &m_block_cache, path_of_sst(sst_id));

        {
            std::lock_guard<std::shared_mutex> lock(m_state_mutex);
            m_state.sstables[table->sst_id()] = table;
            if (m_controller.flush_to_l0()) {
                m_state.levels[0].push_back(table->sst_id());
            } else {
                m_state.levels.insert(m_state.levels.begin() + 1, {table->sst_id()});
            }
            m_state.immutables.pop_front();
        }

        // 如果有 WAL 文件，则删除 flush_immutabl 的 WAL 文件
        if (m_options.enable_wal) {
            std::filesystem::remove(path_of_wal(sst_id));
        }
        // 写 manifest 文件
        if (!m_manifest.add_record(flush_manifest_record{
            .sst_id = sst_id
        })) {
            return false;
        }
        // 同步磁盘
        return true;
    }

    std::jthread spawn_flush_thread() {
        return std::jthread([this](std::stop_token stop_token) {
            while (!stop_token.stop_requested()) {
                trigger_flush();
                std::this_thread::sleep_for(std::chrono::milliseconds(50));
            }
        });
    }

    /* compaction begin */
    bool force_full_compaction() {
        if (m_options.compaction_options.strategy != lsm_compaction_strategy::NONE &&
            m_options.compaction_options.strategy != lsm_compaction_strategy::FORCE_FULL) {
            throw std::logic_error("full compaction can only be called with compaction is not enabled");
            return false;
        }

        lsm_compaction_controller controller(lsm_compaction_options{
            .strategy = lsm_compaction_strategy::FORCE_FULL,
            .data = force_full_compaction_options{}
        });
        return do_compaction(&controller);
    }

    std::jthread spawn_compaction_thread() {
        return std::jthread([this](std::stop_token stop_token) {
            while (!stop_token.stop_requested()) {
                trigger_compaction();
                std::this_thread::sleep_for(std::chrono::milliseconds(50));
            }
        });
    }
    /* compaction end */

private:
    std::shared_ptr<mem_table> create_memtable(uint32_t id) {
        if (m_options.enable_wal) {
            return mem_table::create_with_wal(
                id, path_of_wal(id)
            );
        }
        return mem_table::create(id);
    }

    // 外部必须上锁
    bool force_freeze_memtable_inner() {
        auto memtable_id = next_sst_id();
        auto memtable = create_memtable(memtable_id);
        auto freeze_memtable = std::exchange(m_state.memtable, memtable);
        m_state.immutables.push_back(freeze_memtable);
        if (!freeze_memtable->sync_wal()) {
            return false;
        }
        // 写 manifest 文件
        if (!m_manifest.add_record(new_memtable_manifest_record{
            .id = memtable_id
        })) {
            return false;
        }
        // 同步磁盘
        return true;
    }

    bool trigger_flush() {
        bool is_flush = ({
            std::shared_lock<std::shared_mutex> lock(m_state_mutex);
            m_state.immutables.size() >= m_options.num_memtable_limit;
        });
        if (is_flush) {
            return force_flush_next_imm_memtable();
        }
        return true;
    }

    /* compaction begin */
    template <storage_iterator _Iterator>
    std::vector<std::shared_ptr<ss_table>>
    compact_generate_sst_from_iter(_Iterator& iter, bool compact_to_bottom_level) {
        std::vector<std::shared_ptr<ss_table>> ssts;
        
        ss_table_builder builder(m_options.block_size);
        int count = 0;
        while (iter.is_valid()) {
            auto&& [key, data] = *iter;
            if (compact_to_bottom_level) {
                if (!data.is_deletion()) {
                    builder.add(key, data);
                }
            } else {
                builder.add(key, data);
            }
            ++iter;

            if (builder.calc_estimated_size() >= m_options.target_sst_size) {
                uint32_t sst_id = next_sst_id();
                auto sst = builder.build(sst_id, &m_block_cache, path_of_sst(sst_id));
                builder = ss_table_builder(m_options.block_size);
                if (sst != nullptr) {
                    ssts.push_back(sst);
                }
            }
        }
        if (builder.calc_estimated_size() > 0) {
            uint32_t sst_id = next_sst_id();
            auto sst = builder.build(sst_id, &m_block_cache, path_of_sst(sst_id));
            if (sst != nullptr) {
                ssts.push_back(sst);
            }
        }
        return ssts;
    }

    std::vector<std::shared_ptr<ss_table>>
    compact(const lsm_compaction_task& task) {
        switch (task.strategy)
        {
        case lsm_compaction_strategy::FORCE_FULL: {
            auto get_compaction_iter = [this](const auto& task_data) {
                std::shared_lock<std::shared_mutex> lock(m_state_mutex);
                // l0
                std::vector<std::pair<ss_table::const_iterator, ss_table::const_iterator>> l0_iters;
                l0_iters.reserve(task_data.l0_sst_ids.size());
                for (auto sst_id: task_data.l0_sst_ids) {
                    auto&& table = m_state.sstables.at(sst_id);
                    l0_iters.emplace_back(table->cbegin(), table->cend());
                }
                // l1
                std::vector<std::shared_ptr<ss_table>> l1_ssts;
                l1_ssts.reserve(task_data.l1_sst_ids.size());
                for (auto sst_id: task_data.l1_sst_ids) {
                    l1_ssts.push_back(m_state.sstables.at(sst_id));
                }
                // merge
                return binary_merge_iterator<
                    merge_iterator<ss_table::const_iterator>,
                    concat_iterator
                >(
                    merge_iterator<ss_table::const_iterator>(std::move(l0_iters)),
                    concat_iterator(std::move(l1_ssts), 0)
                );
            };

            auto&& task_data = std::any_cast<const force_full_compaction_task&>(task.data);
            auto iter = get_compaction_iter(task_data);
            return compact_generate_sst_from_iter(iter, task_data.compact_to_bottom_level());
        }
        case lsm_compaction_strategy::SIMPLE: 
        case lsm_compaction_strategy::LEVELED: {
            auto get_compaction_iter_l0 = [this](const auto& task_data) {
                std::shared_lock<std::shared_mutex> lock(m_state_mutex);
                // l0
                std::vector<std::pair<ss_table::const_iterator, ss_table::const_iterator>> upper_iters;
                upper_iters.reserve(task_data.upper_level_sst_ids.size());
                for (auto sst_id: task_data.upper_level_sst_ids) {
                    auto&& table = m_state.sstables.at(sst_id);
                    upper_iters.emplace_back(table->cbegin(), table->cend());
                }
                // l1
                std::vector<std::shared_ptr<ss_table>> lower_ssts;
                lower_ssts.reserve(task_data.lower_level_sst_ids.size());
                for (auto sst_id: task_data.lower_level_sst_ids) {
                    lower_ssts.push_back(m_state.sstables.at(sst_id));
                }
                // merge
                return binary_merge_iterator<
                    merge_iterator<ss_table::const_iterator>,
                    concat_iterator
                >(
                    merge_iterator<ss_table::const_iterator>(std::move(upper_iters)),
                    concat_iterator(std::move(lower_ssts), 0)
                );
            };
            auto get_compaction_iter_ln = [this](const auto& task_data) {
                std::shared_lock<std::shared_mutex> lock(m_state_mutex);
                // upper
                std::vector<std::shared_ptr<ss_table>> upper_ssts;
                upper_ssts.reserve(task_data.upper_level_sst_ids.size());
                for (auto sst_id: task_data.upper_level_sst_ids) {
                    upper_ssts.push_back(m_state.sstables.at(sst_id));
                }
                // lower
                std::vector<std::shared_ptr<ss_table>> lower_ssts;
                lower_ssts.reserve(task_data.lower_level_sst_ids.size());
                for (auto sst_id: task_data.lower_level_sst_ids) {
                    lower_ssts.push_back(m_state.sstables.at(sst_id));
                }
                // merge
                return binary_merge_iterator<concat_iterator, concat_iterator>(
                    concat_iterator(std::move(upper_ssts), 0),
                    concat_iterator(std::move(lower_ssts), 0)
                );
            };

            if (task.strategy == lsm_compaction_strategy::SIMPLE) {
                auto&& task_data = std::any_cast<const simple_leveled_compaction_task&>(task.data);
                if (task_data.upper_level == 0) { // l0
                    auto iter = get_compaction_iter_l0(task_data);
                    return compact_generate_sst_from_iter(iter, task_data.compact_to_bottom_level());
                } else { // ln
                    auto iter = get_compaction_iter_ln(task_data);
                    return compact_generate_sst_from_iter(iter, task_data.compact_to_bottom_level());
                }
            } else {
                auto&& task_data = std::any_cast<const leveled_compaction_task&>(task.data);
                if (task_data.upper_level == 0) { // l0
                    auto iter = get_compaction_iter_l0(task_data);
                    return compact_generate_sst_from_iter(iter, task_data.compact_to_bottom_level());
                } else { // ln
                    auto iter = get_compaction_iter_ln(task_data);
                    return compact_generate_sst_from_iter(iter, task_data.compact_to_bottom_level());
                }
            }
        }
        case lsm_compaction_strategy::TIERED: {
            auto get_compaction_iter = [this](const auto& task_data) {
                std::shared_lock<std::shared_mutex> lock(m_state_mutex);
                std::vector<concat_iterator> iters;
                for (auto&& sst_ids: task_data.tiers) {
                    std::vector<std::shared_ptr<ss_table>> ssts;
                    ssts.reserve(sst_ids.size());
                    for (auto sst_id: sst_ids) {
                        ssts.push_back(m_state.sstables.at(sst_id));
                    }
                    iters.emplace_back(ssts, 0);
                }
                return merge_iterator<concat_iterator>(iters);
            };

            auto&& task_data = std::any_cast<const tiered_compaction_task&>(task.data);
            auto iter = get_compaction_iter(task_data);
            return compact_generate_sst_from_iter(iter, task_data.compact_to_bottom_level());
        }
        default: break;
        }
        return {};
    }

    bool do_compaction(lsm_compaction_controller* controller) {
        lsm_compaction_task task;
        {
            std::shared_lock<std::shared_mutex> lock(m_state_mutex);
            auto res = controller->generate_compaction_task(m_state);
            if (!res.has_value()) {
                return true;
            }
            task = std::move(res.value());
        }

        auto ssts = compact(task);
        std::vector<uint32_t> new_sst_ids;
        new_sst_ids.reserve(ssts.size());
        for (auto& sst: ssts) {
            new_sst_ids.push_back(sst->sst_id());
        }

        std::vector<std::shared_ptr<ss_table>> ssts_to_remove;
        {
            std::lock_guard<std::shared_mutex> lock(m_state_mutex);
            for (auto& sst: ssts) {
                m_state.sstables.emplace(sst->sst_id(), sst);
            }

            auto remove_sst_ids = controller->apply_compaction_result(
                m_state, task, new_sst_ids, false
            );
            ssts_to_remove.reserve(remove_sst_ids.size());
            for (auto sst_id: remove_sst_ids) {
                ssts_to_remove.push_back(m_state.sstables.at(sst_id));
                m_state.sstables.erase(sst_id);
            }
        }

        // 同步磁盘变更
        // if (!this->sync_dir()) {
        //     return false;
        // }

        // manifest
        if (!m_manifest.add_record(compaction_manifest_record{
            .task = task, .new_sst_ids = new_sst_ids
        })) {
            return false;
        }

        // 移除 sstable 对应的文件
        for (auto& sst: ssts_to_remove) {
            std::filesystem::remove(path_of_sst(sst->sst_id()));
        }
        // return this->sync_dir();
        return true;
    }

    bool trigger_compaction() {
        return do_compaction(&m_controller);
    }
    /* compaction end */

private:
    std::string m_path;
    uint32_t m_next_sst_id = 0;
    state_type m_state;
    std::shared_mutex m_state_mutex;
    block_cache_type m_block_cache;
    lsm_storage_options m_options;
    lsm_compaction_controller m_controller;
    manifest m_manifest;
};

} // namespace casual

#endif /* MINI_LSM_LSM_STORAGE_HPP */