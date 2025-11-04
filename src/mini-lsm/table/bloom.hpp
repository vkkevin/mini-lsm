#ifndef MINI_LSM_SS_TABLE_BLOOM_HPP
#define MINI_LSM_SS_TABLE_BLOOM_HPP

#include <vector>
#include <cstring>
#include <cmath>

#include "mini-lsm/crc32.hpp"

namespace casual {

class ss_table_bloom {
public:
    static std::size_t bits_per_key(std::size_t entries, double false_positive_rate) {
        double size = -1.0 * entries * log(false_positive_rate) / std::log(2.0);
        return static_cast<std::size_t>(std::ceil(size / entries));
    }

public:
    ss_table_bloom() {}
    ss_table_bloom(const ss_table_bloom& other) = default;
    ss_table_bloom(ss_table_bloom&& other)
        : m_filter(std::move(other.m_filter)), 
        m_k(std::exchange(other.m_k, 0)) {}
    ~ss_table_bloom() {}

    ss_table_bloom& operator=(const ss_table_bloom& other) = default;
    ss_table_bloom& operator=(ss_table_bloom&& other) {
        m_filter = std::move(other.m_filter); 
        m_k = std::exchange(other.m_k, 0);
        return *this;
    }

    bool build(const std::vector<uint32_t>& keys, std::size_t bits_per_key) {
        m_k = static_cast<uint8_t>(std::max(1.0, std::min(bits_per_key * 0.69, 30.0)));
        m_filter.resize(std::ceil((keys.size() * bits_per_key) / 8.0), 0);
        uint32_t bits_size = m_filter.size() * 8;
        for (uint32_t h: keys) {
            uint32_t delta = rotate_left(h);
            for (int i = 0; i < m_k; ++i) {
                auto bit_pos = h % bits_size;
                auto pos = bit_pos / m_filter.size();
                uint8_t mask = static_cast<uint8_t>(1) << (bit_pos & 0x07);
                m_filter[pos] |= mask;
                h += delta;
            }
        }
        return true;
    }

    bool decode(const std::vector<uint8_t>& buf) {
        uint32_t checksum = *reinterpret_cast<const uint32_t*>(buf.data() + buf.size() - sizeof(uint32_t));
        if (checksum != calc_crc32(0, buf.data(), buf.size() - sizeof(uint32_t))) {
            return false;
        }
        m_k = buf[buf.size() - sizeof(m_k) - sizeof(uint32_t)];
        m_filter.resize(buf.size() - sizeof(m_k) - sizeof(uint32_t));
        ::memcpy(m_filter.data(), buf.data(), m_filter.size());
        return true;
    }

    std::vector<uint8_t> encode() {
        std::vector<uint8_t> buf(m_filter.size() + sizeof(uint32_t) + sizeof(m_k));
        ::memcpy(buf.data(), m_filter.data(), m_filter.size());
        buf[m_filter.size()] = m_k;
        uint32_t checksum = calc_crc32(0, buf.data(), m_filter.size() + sizeof(m_k));
        *reinterpret_cast<uint32_t*>(buf.data() + m_filter.size() + sizeof(m_k)) = checksum;
        return buf;
    }

    bool may_contain(uint32_t h) {
        if (m_k > 30) {
            return true;
        }
        uint32_t delta = rotate_left(h);
        uint32_t bits_size = m_filter.size() * 8;
        for (int i = 0; i < m_k; ++i) {
            auto bit_pos = h % bits_size;
            auto pos = bit_pos / m_filter.size();
            uint8_t mask = static_cast<uint8_t>(1) << (bit_pos & 0x07);
            if ((m_filter[pos] & mask) == 0) {
                return false;
            }
            h += delta;
        }
        return true;
    }

private:
    uint32_t rotate_left(uint32_t h) {
        return (h << 15) | (h >> 17);
    }

private:
    std::vector<uint8_t> m_filter;
    uint8_t m_k = 0;
};

} // namespace casual

#endif /* MINI_LSM_SS_TABLE_BLOOM_HPP */