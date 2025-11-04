#ifndef MINI_LSM_HPP
#define MINI_LSM_HPP

#include <optional>

#include "mini-lsm/lsm_storage.hpp"

namespace casual {

class mini_lsm {
public:
    using key_type = typename lsm_storage::key_type;
    using data_type = typename lsm_storage::data_type;
    using payload_type = typename data_type::payload_type;
    using kv_pair = typename lsm_storage::kv_pair;
    using const_iterator = typename lsm_storage::const_iterator;

public:
    static std::shared_ptr<mini_lsm> open(const std::string& path, const lsm_storage_options& options) {
        auto lsm = std::make_shared<mini_lsm>(path, options);
        return lsm->open() ? lsm : nullptr;
    }

public:
    mini_lsm(const std::string& path, const lsm_storage_options& options)
        : m_inner(path, options) {}
    ~mini_lsm() {}

    bool open() {
        if (!m_inner.init()) {
            return false;
        }
        // m_compaction_thread = std::move(m_inner.spawn_compaction_thread());
        // m_flush_thread = std::move(m_inner.spawn_flush_thread());
        return true;
    }

    bool close() {
        if (m_compaction_thread.joinable()) {
            m_compaction_thread.request_stop();
            m_compaction_thread.join();
        }
        if (m_flush_thread.joinable()) {
            m_flush_thread.request_stop();
            m_flush_thread.join();
        }
        if (m_inner.options().enable_wal) {
            return m_inner.sync();
        }
        if (!m_inner.force_freeze_memtable()) {
            return false;
        }
        if (!m_inner.force_flush_next_imm_memtable()) {
            return false;
        }
        return true;
    }

    const_iterator cbegin() const { return m_inner.cbegin(); }

    const_iterator cfind(const key_type& key) const {
        return m_inner.cfind(key);
    }

    std::optional<data_type> get(const key_type& key) {
        return m_inner.get(key);
    }

    bool put(const key_type& key, const payload_type& data) {
        return m_inner.put(key, data);
    }

    bool remove(const key_type& key) {
        return m_inner.remove(key);
    }

    bool sync() {
        return m_inner.sync();
    }

    bool force_flush() {
        if (m_inner.force_freeze_memtable()) {
            return m_inner.force_flush_next_imm_memtable();
        }
        return false;
    }

    bool force_full_compaction() {
        return m_inner.force_full_compaction();
    }

private:
    lsm_storage m_inner;
    std::jthread m_flush_thread;
    std::jthread m_compaction_thread;
};

} // namesoace casual

#endif /* MINI_LSM_HPP */