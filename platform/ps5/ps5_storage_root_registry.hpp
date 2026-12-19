#pragma once

#include "mtp_explorer/posix_filesystem_provider.hpp"

#include <vector>

class Ps5StorageRootRegistry {
public:
    Ps5StorageRootRegistry() = default;
    ~Ps5StorageRootRegistry();

    Ps5StorageRootRegistry(const Ps5StorageRootRegistry&) = delete;
    Ps5StorageRootRegistry& operator=(const Ps5StorageRootRegistry&) = delete;

    mtp_explorer::Status discover();
    const std::vector<mtp_explorer::PosixStorageRootConfig>& configs() const noexcept {
        return configs_;
    }

private:
    void clear() noexcept;
    std::vector<int> owned_descriptors_;
    std::vector<mtp_explorer::PosixStorageRootConfig> configs_;
};
