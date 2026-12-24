#pragma once
#include <algorithm>
#include <cstddef>
#include <fstream>
#include <string>
#include <vector>

// Numbers about the running process, used by the client and server metrics files.
namespace ProcessStats {

    // Reads one "Vm..." line of /proc/self/status in MiB. Returns 0 where /proc does not exist.
    inline double readStatusMiB(const std::string& key) {
        std::ifstream status("/proc/self/status");
        std::string word;
        while (status >> word) {
            if (word == key + ":") {
                double kib = 0;
                status >> kib;
                return kib / 1024.0;
            }
        }
        return 0;
    }
    inline double residentMiB() { return readStatusMiB("VmRSS"); }
    inline double peakResidentMiB() { return readStatusMiB("VmHWM"); }

    // fraction 0.5 is the median, 0.99 is the value that 99% of the samples stay under.
    inline double percentile(std::vector<double> samples, double fraction) {
        if (samples.empty()) return 0;
        const size_t index = std::min(samples.size() - 1, static_cast<size_t>(fraction * samples.size()));
        std::nth_element(samples.begin(), samples.begin() + index, samples.end());
        return samples[index];
    }

}
