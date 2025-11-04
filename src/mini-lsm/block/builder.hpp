#ifndef MINI_LSM_BLOCK_BUILDER_HPP
#define MINI_LSM_BLOCK_BUILDER_HPP

#include <cstdint>
#include <vector>
#include <utility>

#include "mini-lsm/block.hpp"

namespace casual {

// ----------------------------------------------------------------------------------------------------
// |             Data Section             |              Offset Section             |      Extra      |
// ----------------------------------------------------------------------------------------------------
// | Entry #1 | Entry #2 | ... | Entry #N | Offset #1 | Offset #2 | ... | Offset #N | num_of_elements |
// ----------------------------------------------------------------------------------------------------

// --------------------------------------------------------------------------------------------
// |                                     Entry #1                                       | ... |
// --------------------------------------------------------------------------------------------
// | key_len (2B) | key (keylen) | state (2B) | payload_len (2B) | payload (payloadlen) | ... |
// --------------------------------------------------------------------------------------------

class block_builder {
public:
    using key_type = typename block::key_type;
    using data_type = typename block::data_type;
    using kv_pair = typename block::kv_pair;

    block_builder(std::size_t block_size): m_block_size(block_size) {}
    block_builder(const block_builder&) = delete;
    block_builder(block_builder&& other) = default;
    ~block_builder() {}

    block_builder& operator=(const block_builder&) = delete;
    block_builder& operator=(block_builder&& other) = default;

    std::size_t block_size() const { return m_block_size; }

    std::size_t calc_estimated_size() const {
        return m_data.size() * sizeof(uint8_t) + 
            m_offsets.size() * sizeof(uint16_t) + sizeof(uint16_t);
    }

    bool add(const key_type& key, const data_type& data) {
        if (calc_estimated_size() + key.size() + data.size() + sizeof(uint16_t) * 3 > m_block_size) {
            // Fix: 如果数据本身超了 block_size 如何处理
            return false;
        }
        // 写入偏移信息
        m_offsets.push_back(m_data.size());
        std::size_t offset = m_data.size();
        // 扩大数据大小
        m_data.resize(m_data.size() + key.size() + data.size() + sizeof(uint16_t) * 2);
        // 写入 key
        uint16_t key_size = key.size();
        ::memcpy(m_data.data() + offset, &key_size, sizeof(uint16_t));
        offset += sizeof(uint16_t);
        ::memcpy(m_data.data() + offset, key.data(), key_size);
        offset += key_size;
        // 写入 data
        ::memcpy(m_data.data() + offset, &data.state, sizeof(uint16_t));
        offset += sizeof(uint16_t);
        uint16_t payload_size = data.payload.size();
        ::memcpy(m_data.data() + offset, &payload_size, sizeof(uint16_t));
        offset += sizeof(uint16_t);
        ::memcpy(m_data.data() + offset, data.payload.data(), payload_size);
        return true;
    }

    bool empty() const { return m_offsets.empty(); }

    std::shared_ptr<block> build() {
        auto blk = std::make_shared<block>();
        blk->m_data = std::move(m_data);
        blk->m_offsets = std::move(m_offsets);
        return blk;
    }

private:
    std::vector<uint8_t> m_data;
    std::vector<uint16_t> m_offsets;
    std::size_t m_block_size = 0;
};

} // namespace casual

#endif /* MINI_LSM_BLOCK_BUILDER_HPP */