#pragma once
#include <algorithm>
#include <cstdint>
#include <cstring>
#include <string>
#include <type_traits>
#include <vector>

// Writes and reads messages and files value by value. All supported computers are little-endian, so
// the bytes of a value are stored as they are in memory.
class ByteWriter {
    public:

        template <typename T>
        void write(const T& value) {
            static_assert(std::is_trivially_copyable_v<T>);
            const auto* data = reinterpret_cast<const uint8_t*>(&value);
            bytes.insert(bytes.end(), data, data + sizeof(T));
        }
        // At most 255 characters; anything longer is cut off.
        void writeString(const std::string& text) {
            const uint8_t length = static_cast<uint8_t>(std::min<size_t>(text.size(), 255));
            write(length);
            bytes.insert(bytes.end(), text.begin(), text.begin() + length);
        }
        void writeBytes(const uint8_t* data, size_t length) { bytes.insert(bytes.end(), data, data + length); }

        std::vector<uint8_t> bytes;
};

// Never reads past the end. After the first failure everything reads as zero and hasFailed stays true,
// so a caller can read a whole message and check once at the end.
class ByteReader {
    public:

        ByteReader(const uint8_t* data, size_t length) : data(data), remaining(length) {}

        template <typename T>
        T read() {
            static_assert(std::is_trivially_copyable_v<T>);
            T value{};
            if (const uint8_t* source = take(sizeof(T))) std::memcpy(static_cast<void*>(&value), source, sizeof(T));
            return value;
        }
        std::string readString() {
            const uint8_t length = read<uint8_t>();
            const uint8_t* source = take(length);
            return source ? std::string(source, source + length) : std::string();
        }
        // Null when fewer bytes are left.
        const uint8_t* take(size_t length) {
            if (failed || length > remaining) {
                failed = true;
                return nullptr;
            }
            const uint8_t* start = data;
            data += length;
            remaining -= length;
            return start;
        }

        bool hasFailed() const { return failed; }
        // Everything was read and nothing is left over.
        bool isComplete() const { return !failed && remaining == 0; }

    private:

        const uint8_t* data;
        size_t remaining;
        bool failed = false;
};
