#ifndef MINI_LSM_SS_TABLE_BUILDER_HPP
#define MINI_LSM_SS_TABLE_BUILDER_HPP

#include <vector>

#include "mini-lsm/table.hpp"

namespace casual {

class ss_table_builder {
public:
    using key_type = typename ss_table::key_type;
    using data_type = typename ss_table::data_type;
    using kv_pair = typename ss_table::kv_pair;
    using block_cache_type = typename ss_table::block_cache_type;

public:
    ss_table_builder(std::size_t block_size): m_block_builder(block_size) {}
    ss_table_builder(const ss_table_builder&) = delete;
    ss_table_builder(ss_table_builder&& other) = default;
    ~ss_table_builder() {}

    ss_table_builder& operator=(const ss_table_builder&) = delete;
    ss_table_builder& operator=(ss_table_builder&& other) = default;

    void add(const key_type& key, const data_type& data) {
        if (m_first_key.empty()) {
            m_first_key = key;
        }
        m_key_hashs.push_back(lsm_hash_key(key));
        if (m_block_builder.add(key, data)) {
            m_last_key = key;
            return;
        }
        // 当前 block 已满，需要保存当前数据，并创建新的 block builder
        finish_block();
        // 添加数据到新的 block builder 中
        bool res = m_block_builder.add(key, data);
        assert(res == true);
        m_first_key = key;
        m_last_key = key;
    }

    std::size_t calc_estimated_size() const {
        return m_data.size() + m_block_builder.calc_estimated_size();
    }

    std::shared_ptr<ss_table> build(uint32_t id, block_cache_type* block_cache, const std::string& filepath) {
        finish_block();

        uint32_t block_meta_offset = m_data.size();
        {
            auto buf = block_meta::encode(m_block_meta);
            m_data.resize(m_data.size() + buf.size() + sizeof(uint32_t));
            ::memcpy(m_data.data() + block_meta_offset, buf.data(), buf.size());
            ::memcpy(m_data.data() + block_meta_offset + buf.size(), &block_meta_offset, sizeof(uint32_t));
        }
        ss_table_bloom bloom;
        {
            if (!bloom.build(m_key_hashs, ss_table_bloom::bits_per_key(m_key_hashs.size(), 0.01))) {
                return nullptr;
            }
            auto buf = bloom.encode();
            uint32_t bloom_offset = m_data.size();
            m_data.resize(m_data.size() + buf.size() + sizeof(uint32_t));
            ::memcpy(m_data.data() + bloom_offset, buf.data(), buf.size());
            ::memcpy(m_data.data() + bloom_offset + buf.size(), &bloom_offset, sizeof(uint32_t));
        }
        auto table = ss_table::create(id, block_cache, filepath, m_data);
        table->m_first_key = m_block_meta.front().first_key;
        table->m_last_key = m_block_meta.back().last_key;
        table->m_block_meta = std::move(m_block_meta);
        table->m_block_meta_offset = block_meta_offset;
        table->m_bloom = std::move(bloom);

        std::vector<uint8_t>().swap(m_data);
        return table;
    }

private:
    void finish_block() {
        block_builder builder(std::move(m_block_builder));
        m_block_builder = block_builder(builder.block_size());
        m_block_meta.push_back(block_meta{ 
            .offset = static_cast<uint32_t>(m_data.size()),
            .first_key = std::move(m_first_key), 
            .last_key = std::move(m_last_key)
        });
        auto data = builder.build()->encode();
        m_data.insert(m_data.end(), data.begin(), data.end());
    }

private:
    block_builder m_block_builder;
    std::vector<uint8_t> m_data;
    std::vector<block_meta> m_block_meta;
    std::vector<uint32_t> m_key_hashs;
    key_type m_first_key;
    key_type m_last_key;
};

} // namespace casual

#endif /* MINI_LSM_SS_TABLE_BUILDER_HPP */