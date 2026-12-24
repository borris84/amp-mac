/**
 * Copyright (C) 2026, Patrick Perdue, N2DYI
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program.  If not, see <https://www.gnu.org/licenses/>.
 */
#pragma once

#include <algorithm>
#include <atomic>
#include <cstdint>
#include <cstring>

namespace kc1fsz {

/**
 * Samples from one thread to another one without locks, so that it can be used on
 * CoreAudio's real-time threads. One thread writes and one reads.
 */
template<unsigned N> class SampleRing {
    static_assert((N & (N - 1)) == 0, "a power of two");
public:

    /** All or nothing */
    bool write(const int16_t* pcm, unsigned n) {
        const uint32_t w = _written.load(std::memory_order_relaxed);
        if (n > N - (w - _read.load(std::memory_order_acquire)))
            return false;
        const unsigned at = w & (N - 1), first = std::min(n, N - at);
        memcpy(_data + at, pcm, first * sizeof(int16_t));
        memcpy(_data, pcm + first, (n - first) * sizeof(int16_t));
        _written.store(w + n, std::memory_order_release);
        return true;
    }

    /** For the reader */
    unsigned available() const {
        return _written.load(std::memory_order_acquire) - _read.load(std::memory_order_relaxed);
    }

    /** All or nothing */
    bool read(int16_t* pcm, unsigned n) {
        if (n > available())
            return false;
        const uint32_t r = _read.load(std::memory_order_relaxed);
        const unsigned at = r & (N - 1), first = std::min(n, N - at);
        memcpy(pcm, _data + at, first * sizeof(int16_t));
        memcpy(pcm + first, _data, (n - first) * sizeof(int16_t));
        _read.store(r + n, std::memory_order_release);
        return true;
    }

    /** For the reader: drops the oldest n samples (that there are) */
    void skip(unsigned n) {
        _read.store(_read.load(std::memory_order_relaxed) + std::min(n, available()), 
            std::memory_order_release);
    }

private:

    int16_t _data[N];
    std::atomic<uint32_t> _written { 0 }, _read { 0 };
};

}
