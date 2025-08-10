#ifndef GAUDI_H
#define GAUDI_H

#include "synapse_api.h"
#include <memory>
#include <stdexcept>
#include <string>
#include <iostream>
#include <utility>
#include <fcntl.h>
#include "hlthunk.h"

// Debug logging macro
#ifdef DEBUG
#define DEBUG_LOG(msg) std::cout << "[DEBUG] " << msg << std::endl
#else
#define DEBUG_LOG(msg) do {} while(0)
#endif

// C++11 compatible make_unique implementation
namespace std {
#if __cplusplus < 201402L
    template<typename T, typename... Args>
    std::unique_ptr<T> make_unique(Args&&... args) {
        return std::unique_ptr<T>(new T(std::forward<Args>(args)...));
    }
#endif
}

// Custom exception for Gaudi operations
class GaudiException : public std::runtime_error {
public:
    GaudiException(const std::string& msg, synStatus status) 
        : std::runtime_error(msg + " (status: " + std::to_string(status) + ")") {}
};

// Utility function to check synStatus and throw on error
inline void check_syn_status(synStatus status, const std::string& operation) {
    if (status != synSuccess) {
        throw GaudiException("Failed to " + operation, status);
    }
}

// RAII Device Handle wrapper
class GaudiDevice {
public:
    GaudiDevice();
    ~GaudiDevice();
    
    // Non-copyable, but moveable
    GaudiDevice(const GaudiDevice&) = delete;
    GaudiDevice& operator=(const GaudiDevice&) = delete;
    GaudiDevice(GaudiDevice&& other) noexcept;
    GaudiDevice& operator=(GaudiDevice&& other) noexcept;
    
    // Getters
    synDeviceId handle() const noexcept { return device_handle_; }
    int fd() const noexcept { return device_fd_; }
    const synDeviceInfoV2& info() const noexcept { return device_info_; }
    bool is_valid() const noexcept { return device_fd_ >= 0; }
    
private:
    synDeviceId device_handle_ = 0;
    int device_fd_ = -1;
    synDeviceInfoV2 device_info_;
    
    void cleanup() noexcept;
};

// RAII Stream wrapper
class GaudiStream {
public:
    explicit GaudiStream(const GaudiDevice& device);
    ~GaudiStream();
    
    // Non-copyable, but moveable
    GaudiStream(const GaudiStream&) = delete;
    GaudiStream& operator=(const GaudiStream&) = delete;
    GaudiStream(GaudiStream&& other) noexcept;
    GaudiStream& operator=(GaudiStream&& other) noexcept;
    
    synStreamHandle handle() const noexcept { return stream_handle_; }
    void synchronize() const;
    
private:
    synStreamHandle stream_handle_ = nullptr;
    void cleanup() noexcept;
};

// RAII Device Memory wrapper
class DeviceMemory {
public:
    DeviceMemory(const GaudiDevice& device, size_t size);
    ~DeviceMemory();
    
    // Non-copyable, but moveable
    DeviceMemory(const DeviceMemory&) = delete;
    DeviceMemory& operator=(const DeviceMemory&) = delete;
    DeviceMemory(DeviceMemory&& other) noexcept;
    DeviceMemory& operator=(DeviceMemory&& other) noexcept;
    
    uint64_t address() const noexcept { return device_address_; }
    size_t size() const noexcept { return size_; }
    int dmabuf_fd() const noexcept { return dmabuf_fd_; }
    bool has_dmabuf() const noexcept { return dmabuf_fd_ >= 0; }
    
    // Export device memory as dmabuf (if not already exported)
    void export_dmabuf(uint64_t offset = 0);
    
private:
    synDeviceId device_handle_;
    int device_fd_;
    const synDeviceInfoV2* device_info_;
    uint64_t device_address_ = 0;
    size_t size_;
    int dmabuf_fd_ = -1;
    
    void cleanup() noexcept;
};

// RAII Host Memory wrapper
class HostMemory {
public:
    HostMemory(const GaudiDevice& device, size_t size);
    ~HostMemory();
    
    // Non-copyable, but moveable  
    HostMemory(const HostMemory&) = delete;
    HostMemory& operator=(const HostMemory&) = delete;
    HostMemory(HostMemory&& other) noexcept;
    HostMemory& operator=(HostMemory&& other) noexcept;
    
    void* data() const noexcept { return host_buffer_; }
    size_t size() const noexcept { return size_; }
    
private:
    synDeviceId device_handle_;
    void* host_buffer_ = nullptr;
    size_t size_;
    
    void cleanup() noexcept;
};

// High-level memory operations
class MemoryTransfer {
public:
    static void copy_host_to_device(
        const GaudiStream& stream,
        const HostMemory& src, 
        const DeviceMemory& dst,
        size_t size = 0  // 0 means copy all
    );
    
    static void copy_device_to_host(
        const GaudiStream& stream,
        const DeviceMemory& src,
        const HostMemory& dst, 
        size_t size = 0
    );
};

// Factory class for easier object creation
class GaudiContext {
public:
    GaudiContext() = default;
    
    // Create device and stream together
    std::pair<std::unique_ptr<GaudiDevice>, std::unique_ptr<GaudiStream>> 
    create_device_and_stream();
    
    // Convenience method for memory allocation
    template<typename T>
    std::unique_ptr<DeviceMemory> allocate_device_memory(
        const GaudiDevice& device, size_t count = 1) {
        return std::make_unique<DeviceMemory>(device, sizeof(T) * count);
    }
    
    template<typename T>
    std::unique_ptr<HostMemory> allocate_host_memory(
        const GaudiDevice& device, size_t count = 1) {
        return std::make_unique<HostMemory>(device, sizeof(T) * count);
    }
};

#endif // GAUDI_H