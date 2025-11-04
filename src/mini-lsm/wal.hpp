#ifndef MINI_LSM_WAL_HPP
#define MINI_LSM_WAL_HPP

#include <string>
#include <fstream>
#include <mutex>

#include "mini-lsm/kv.hpp"
#include "mini-lsm/crc32.hpp"

namespace casual {

template <typename _Map>
class wal {
public:
    using key_type = lsm_key;
    using data_type = lsm_data;
    using map_type = _Map;

    static_assert(std::is_same_v<key_type, typename map_type::key_type>);
    static_assert(std::is_same_v<data_type, typename map_type::data_type>);

public:
    wal() {}
    ~wal() {}

    bool create(const std::string& path) {
        std::lock_guard<std::mutex> lock(m_mutex);
        m_file.open(path, std::ios::binary | std::ios::in | std::ios::out | std::ios::trunc);
        m_file_size = 0;
        return m_file.is_open();
    }

    std::pair<bool, uint32_t> recovery(const std::string& path, map_type& map) {
        std::vector<uint8_t> buf;
        {
            std::lock_guard<std::mutex> lock(m_mutex);
            m_file.open(path, std::ios::binary | std::ios::in | std::ios::out);
            if (!m_file.is_open()) {
                return { false, 0 };
            }
            m_file_size = get_file_size();
            buf.resize(m_file_size, 0);
            if (!this->read(buf.data(), 0, m_file_size)) {
                m_file.close();
                m_file_size = 0;
                return { false, 0 };
            }
        }
        uint32_t approximate_size = 0;
        const uint8_t* buf_ptr = buf.data();
        const uint8_t* buf_end = buf.data() + buf.size();
        while ((buf_ptr + sizeof(uint16_t)) < buf_end) {
            auto kv_ptr = buf_ptr;
            uint16_t key_size = *reinterpret_cast<const uint16_t*>(buf_ptr);
            buf_ptr += sizeof(uint16_t);
            auto key_ptr = std::exchange(buf_ptr, buf_ptr + key_size);
            if (buf_ptr + sizeof(uint16_t) + sizeof(uint16_t) > buf_end) {
                break;
            }
            uint16_t state = *reinterpret_cast<const uint16_t*>(buf_ptr);
            uint16_t payload_size = *reinterpret_cast<const uint16_t*>(
                buf_ptr + sizeof(uint16_t)
            );
            buf_ptr += sizeof(uint16_t) + sizeof(uint16_t);
            auto payload_ptr = std::exchange(buf_ptr, buf_ptr + payload_size);
            if (buf_ptr + sizeof(uint32_t) > buf_end) {
                break;
            }
            uint32_t checksum = *reinterpret_cast<const uint32_t*>(buf_ptr);
            if (checksum == calc_crc32(0, kv_ptr, buf_ptr - kv_ptr)) {
                map.emplace(
                    key_type(reinterpret_cast<const char*>(key_ptr), key_size),
                    data_type{.state = state, .payload = data_type::payload_type(
                        reinterpret_cast<const char*>(payload_ptr), payload_size
                    )}
                );
                approximate_size += (buf_ptr - kv_ptr);
            }
            buf_ptr += sizeof(uint32_t);
        }
        return { true, approximate_size };
    }

    bool put(const key_type& key, const data_type& data) {
        uint16_t key_size = key.size();
        uint16_t payload_size = data.payload.size();
        std::vector<uint8_t> buf(
            sizeof(uint16_t) * 2 + key_size + data.size() + sizeof(uint32_t)
        );
        auto buf_ptr = buf.data();
        ::memcpy(buf_ptr, &key_size, sizeof(uint16_t));
        buf_ptr += sizeof(uint16_t);
        ::memcpy(buf_ptr, key.data(), key_size);
        buf_ptr += key_size;
        ::memcpy(buf_ptr, &data.state, sizeof(uint16_t));
        buf_ptr += sizeof(uint16_t);
        ::memcpy(buf_ptr, &payload_size, sizeof(uint16_t));
        buf_ptr += sizeof(uint16_t);
        ::memcpy(buf_ptr, data.payload.data(), payload_size);
        buf_ptr += payload_size;
        uint32_t checksum = calc_crc32(0, buf.data(), buf_ptr - buf.data());
        ::memcpy(buf_ptr, &checksum, sizeof(uint32_t));

        std::lock_guard<std::mutex> lock(m_mutex);
        if (!this->write(buf.data(), m_file_size, buf.size())) {
            return false;
        }
        m_file_size += buf.size();
        return true;
    }

    bool sync() {
        std::lock_guard<std::mutex> lock(m_mutex);
        return m_file.flush().good();
    }

private:
    uint64_t get_file_size() {
        if (m_file.seekg(0, std::ios::end).good()) {
            return m_file.tellg();
        }
        return 0;
    }

    bool read(void* buf, uint64_t offset, uint64_t size) {
        if (m_file.seekg(offset).good()) {
            return m_file.read(static_cast<char*>(buf), size).good();
        }
        return false;
    }

    bool write(const void* buf, uint64_t offset, uint64_t size) {
        if (m_file.seekp(offset).good()) {
            return m_file.write(static_cast<const char*>(buf), size).good();
        }
        return false;
    }

private:
    std::fstream m_file;
    std::mutex m_mutex;
    uint64_t m_file_size = 0;
};

} // namespace casual

#endif /* MINI_LSM_WAL_HPP */