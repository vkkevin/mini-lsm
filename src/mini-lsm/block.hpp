#ifndef MINI_LSM_BLOCK_HPP
#define MINI_LSM_BLOCK_HPP

#include <cstdint>
#include <string>
#include <cstring>
#include <vector>
#include <memory>
#include <algorithm>

#include "mini-lsm/kv.hpp"
#include "mini-lsm/block/iterator.hpp"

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

class block: public std::enable_shared_from_this<block> {
    friend class block_builder;
    friend class block_const_iterator<block>;

public:
    using key_type = lsm_key;
    using data_type = lsm_data;
    using kv_pair = lsm_kv_pair;
    using value_type = lsm_kv_pair;
    using const_iterator = block_const_iterator<block>;

public:
    block() {}
    ~block() {}

    const_iterator cbegin() {
        return const_iterator(weak_from_this(), 0);
    }
    const_iterator cend() {
        return const_iterator(weak_from_this(), m_offsets.size());
    }
    const_iterator cfind(const key_type& key) {
        auto iter = std::lower_bound(m_offsets.begin(), m_offsets.end(), key, 
            [this](auto&& offset, auto&& key) -> bool {
                uint16_t _key_size = *reinterpret_cast<const uint16_t*>(
                    m_data.data() + offset
                );
                key_type _key(reinterpret_cast<const char*>(
                    m_data.data() + offset + sizeof(uint16_t)
                ), _key_size);
                return _key < key;
            }
        );
        if (iter != m_offsets.end()) {
            uint16_t _key_size = *reinterpret_cast<const uint16_t*>(
                m_data.data() + *iter
            );
            key_type _key(reinterpret_cast<const char*>(
                m_data.data() + *iter + sizeof(uint16_t)
            ), _key_size);
            if (_key == key) {
                return const_iterator(weak_from_this(), std::distance(m_offsets.begin(), iter));
            }
        }
        return this->cend();
    }

    std::vector<uint8_t> encode() {
        std::size_t data_size = m_data.size() * sizeof(uint8_t);
        std::size_t offsets_size = m_offsets.size() * sizeof(uint16_t);
        std::size_t buf_size = data_size + offsets_size + sizeof(uint16_t);
        std::vector<uint8_t> buf(buf_size);
        ::memcpy(buf.data(), m_data.data(), data_size);
        ::memcpy(buf.data() + data_size, m_offsets.data(), offsets_size);
        uint16_t num_of_elements = m_offsets.size();
        ::memcpy(buf.data() + data_size + offsets_size, &num_of_elements, sizeof(uint16_t));
        return buf;
    }

    static std::shared_ptr<block> decode(const std::vector<uint8_t>& buf) {
        auto blk = std::make_shared<block>();
        uint16_t num_of_elements = *reinterpret_cast<const uint16_t*>(
            buf.data() + buf.size() - sizeof(uint16_t)
        );
        blk->m_offsets.resize(num_of_elements);
        std::size_t offsets_offset = buf.size() - sizeof(uint16_t) - num_of_elements * sizeof(uint16_t);
        ::memcpy(blk->m_offsets.data(), buf.data() + offsets_offset, num_of_elements * sizeof(uint16_t));
        blk->m_data.resize(offsets_offset);
        ::memcpy(blk->m_data.data(), buf.data(), offsets_offset);
        return blk;
    }

protected:
    bool load(uint32_t idx, kv_pair& kv) {
        if (idx >= m_offsets.size()) {
            return false;
        }
        auto offset = m_offsets[idx];
        uint16_t key_size = *reinterpret_cast<const uint16_t*>(
            m_data.data() + offset
        );
        offset += sizeof(uint16_t);
        kv.first = key_type(
            reinterpret_cast<const char*>(m_data.data() + offset), 
            key_size
        );
        offset += key_size;
        kv.second.state = *reinterpret_cast<const uint16_t*>(
            m_data.data() + offset
        );
        offset += sizeof(uint16_t);
        uint16_t payload_size = *reinterpret_cast<const uint16_t*>(
            m_data.data() + offset
        );
        offset += sizeof(uint16_t);
        kv.second.payload = data_type::payload_type(
            reinterpret_cast<const char*>(m_data.data() + offset), 
            payload_size
        );
        return true;
    }

private:
    std::vector<uint8_t> m_data; // Data Section
    std::vector<uint16_t> m_offsets; // Offset Section
};

} // namespace casual

#endif /* MINI_LSM_BLOCK_HPP */