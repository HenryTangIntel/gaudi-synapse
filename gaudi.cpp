#include "gaudi.h"
#include <iostream>
#include <cstring>
#include <unistd.h>
#include <fcntl.h>

// GaudiDevice implementation
GaudiDevice::GaudiDevice() {
    DEBUG_LOG("GaudiDevice::GaudiDevice() - Starting device initialization");
    check_syn_status(synInitialize(), "initialize Synapse API");
    DEBUG_LOG("Synapse API initialized successfully");
    
    check_syn_status(synDeviceAcquire(&device_handle_, nullptr), "acquire device");
    DEBUG_LOG("Device acquired, handle: " << device_handle_);
    
    check_syn_status(synDeviceGetInfoV2(device_handle_, &device_info_), "get device info");
    DEBUG_LOG("Device info retrieved, device type: " << device_info_.deviceType);
    
    // Get device file descriptor from device info
    device_fd_ = device_info_.fd;
    DEBUG_LOG("Device file descriptor from info: " << device_fd_);
}

GaudiDevice::~GaudiDevice() {
    DEBUG_LOG("GaudiDevice::~GaudiDevice() - Cleaning up device " << device_handle_);
    cleanup();
}

GaudiDevice::GaudiDevice(GaudiDevice&& other) noexcept
    : device_handle_(other.device_handle_), device_fd_(other.device_fd_), device_info_(other.device_info_) {
    other.device_handle_ = 0;
    other.device_fd_ = -1;
}

GaudiDevice& GaudiDevice::operator=(GaudiDevice&& other) noexcept {
    if (this != &other) {
        cleanup();
        device_handle_ = other.device_handle_;
        device_fd_ = other.device_fd_;
        device_info_ = other.device_info_;
        other.device_handle_ = 0;
        other.device_fd_ = -1;
    }
    return *this;
}

void GaudiDevice::cleanup() noexcept {
    if (device_fd_ >= 0) {
        DEBUG_LOG("Releasing device handle: " << device_handle_);
        synDeviceRelease(device_handle_);
        device_handle_ = 0;
        device_fd_ = -1;
    }
    DEBUG_LOG("Destroying Synapse API");
    synDestroy();
}

// GaudiStream implementation
GaudiStream::GaudiStream(const GaudiDevice& device) {
    DEBUG_LOG("GaudiStream::GaudiStream() - Creating stream for device " << device.handle());
    check_syn_status(synStreamCreateGeneric(&stream_handle_, device.handle(), 0), "create stream");
    DEBUG_LOG("Stream created successfully, handle: " << stream_handle_);
}

GaudiStream::~GaudiStream() {
    DEBUG_LOG("GaudiStream::~GaudiStream() - Cleaning up stream " << stream_handle_);
    cleanup();
}

GaudiStream::GaudiStream(GaudiStream&& other) noexcept
    : stream_handle_(other.stream_handle_) {
    other.stream_handle_ = nullptr;
}

GaudiStream& GaudiStream::operator=(GaudiStream&& other) noexcept {
    if (this != &other) {
        cleanup();
        stream_handle_ = other.stream_handle_;
        other.stream_handle_ = nullptr;
    }
    return *this;
}

void GaudiStream::synchronize() const {
    DEBUG_LOG("Synchronizing stream " << stream_handle_);
    check_syn_status(synStreamSynchronize(stream_handle_), "synchronize stream");
    DEBUG_LOG("Stream synchronized successfully");
}

void GaudiStream::cleanup() noexcept {
    if (stream_handle_) {
        DEBUG_LOG("Destroying stream handle: " << stream_handle_);
        synStreamDestroy(stream_handle_);
        stream_handle_ = nullptr;
    }
}

// DeviceMemory implementation
DeviceMemory::DeviceMemory(const GaudiDevice& device, size_t size)
    : device_handle_(device.handle()), device_fd_(device.fd()), device_info_(&device.info()), size_(size) {
    DEBUG_LOG("DeviceMemory::DeviceMemory() - Allocating " << size << " bytes on device " << device_handle_ 
              << " (fd: " << device_fd_ << ")");
    check_syn_status(synDeviceMalloc(device_handle_, size_, 0, 0, &device_address_), 
                    "allocate device memory");
    DEBUG_LOG("Device memory allocated at address: 0x" << std::hex << device_address_ << std::dec 
              << " - use export_dmabuf() to export as needed");
}

DeviceMemory::~DeviceMemory() {
    DEBUG_LOG("DeviceMemory::~DeviceMemory() - Cleaning up device memory at 0x" << std::hex << device_address_ << std::dec);
    cleanup();
}

DeviceMemory::DeviceMemory(DeviceMemory&& other) noexcept
    : device_handle_(other.device_handle_), device_fd_(other.device_fd_), device_info_(other.device_info_),
      device_address_(other.device_address_), size_(other.size_), dmabuf_fd_(other.dmabuf_fd_) {
    other.device_address_ = 0;
    other.device_handle_ = 0;
    other.device_fd_ = -1;
    other.device_info_ = nullptr;
    other.dmabuf_fd_ = -1;
}

DeviceMemory& DeviceMemory::operator=(DeviceMemory&& other) noexcept {
    if (this != &other) {
        cleanup();
        device_handle_ = other.device_handle_;
        device_fd_ = other.device_fd_;
        device_info_ = other.device_info_;
        device_address_ = other.device_address_;
        size_ = other.size_;
        dmabuf_fd_ = other.dmabuf_fd_;
        other.device_address_ = 0;
        other.device_handle_ = 0;
        other.device_fd_ = -1;
        other.device_info_ = nullptr;
        other.dmabuf_fd_ = -1;
    }
    return *this;
}

void DeviceMemory::export_dmabuf(uint64_t offset) {
    if (dmabuf_fd_ >= 0) {
        DEBUG_LOG("Device memory already has dmabuf fd: " << dmabuf_fd_);
        return;
    }
    
    if (!device_address_ || device_fd_ < 0) {
        throw std::runtime_error("Cannot export dmabuf: device memory not allocated or invalid device fd");
    }
    
    DEBUG_LOG("Exporting device memory to dmabuf - fd: " << device_fd_ 
              << ", globalHbmBaseAddress: 0x" << std::hex << device_info_->globalHbmBaseAddress << std::dec 
              << ", size: 4096, offset: " << offset);
    
    int result = hlthunk_device_mapped_memory_export_dmabuf_fd(
        device_fd_, device_info_->globalHbmBaseAddress, 4096, offset, (O_RDWR | O_CLOEXEC));
    
    if (result < 0) {
        throw std::runtime_error("Failed to export device memory as dmabuf: " + std::to_string(result));
    }
    
    dmabuf_fd_ = result;
    DEBUG_LOG("Successfully exported dmabuf with fd: " << dmabuf_fd_);
}

void DeviceMemory::cleanup() noexcept {
    if (dmabuf_fd_ >= 0) {
        DEBUG_LOG("Closing dmabuf fd: " << dmabuf_fd_);
        close(dmabuf_fd_);
        dmabuf_fd_ = -1;
    }
    
    if (device_address_ && device_fd_ >= 0) {
        DEBUG_LOG("Freeing device memory at address: 0x" << std::hex << device_address_ << std::dec);
        synDeviceFree(device_handle_, device_address_, 0);
        device_address_ = 0;
    }
}

// HostMemory implementation
HostMemory::HostMemory(const GaudiDevice& device, size_t size)
    : device_handle_(device.handle()), size_(size) {
    DEBUG_LOG("HostMemory::HostMemory() - Allocating " << size << " bytes of host memory");
    host_buffer_ = std::malloc(size_);
    if (!host_buffer_) {
        DEBUG_LOG("Host memory allocation failed");
        throw std::bad_alloc();
    }
    DEBUG_LOG("Host memory allocated at: " << host_buffer_);
    
    try {
        DEBUG_LOG("Mapping host memory to device " << device_handle_);
        check_syn_status(synHostMap(device_handle_, size_, host_buffer_), "map host memory");
        DEBUG_LOG("Host memory mapped successfully");
    } catch (...) {
        std::free(host_buffer_);
        throw;
    }
}

HostMemory::~HostMemory() {
    DEBUG_LOG("HostMemory::~HostMemory() - Cleaning up host memory at " << host_buffer_);
    cleanup();
}

HostMemory::HostMemory(HostMemory&& other) noexcept
    : device_handle_(other.device_handle_), host_buffer_(other.host_buffer_), size_(other.size_) {
    other.host_buffer_ = nullptr;
    other.device_handle_ = 0;
}

HostMemory& HostMemory::operator=(HostMemory&& other) noexcept {
    if (this != &other) {
        cleanup();
        device_handle_ = other.device_handle_;
        host_buffer_ = other.host_buffer_;
        size_ = other.size_;
        other.host_buffer_ = nullptr;
        other.device_handle_ = 0;
    }
    return *this;
}

void HostMemory::cleanup() noexcept {
    if (host_buffer_ && device_handle_) {
        DEBUG_LOG("Unmapping host memory at " << host_buffer_);
        synHostUnmap(device_handle_, host_buffer_);
    }
    if (host_buffer_) {
        DEBUG_LOG("Freeing host memory at " << host_buffer_);
        std::free(host_buffer_);
        host_buffer_ = nullptr;
    }
}

// MemoryTransfer implementation
void MemoryTransfer::copy_host_to_device(
    const GaudiStream& stream,
    const HostMemory& src,
    const DeviceMemory& dst,
    size_t size) {
    
    size_t copy_size = (size == 0) ? std::min(src.size(), dst.size()) : size;
    
    DEBUG_LOG("MemoryTransfer::copy_host_to_device() - Copying " << copy_size << " bytes");
    DEBUG_LOG("Source: " << src.data() << ", Dest: 0x" << std::hex << dst.address() << std::dec);
    
    if (copy_size > src.size() || copy_size > dst.size()) {
        DEBUG_LOG("Copy size validation failed: copy_size=" << copy_size << ", src_size=" << src.size() << ", dst_size=" << dst.size());
        throw std::invalid_argument("Copy size exceeds buffer size");
    }
    
    check_syn_status(
        synMemCopyAsync(stream.handle(), 
                       reinterpret_cast<uint64_t>(src.data()), 
                       copy_size, 
                       dst.address(), 
                       HOST_TO_DRAM),
        "copy host to device memory"
    );
    
    stream.synchronize();
    DEBUG_LOG("Host to device copy completed");
}

void MemoryTransfer::copy_device_to_host(
    const GaudiStream& stream,
    const DeviceMemory& src,
    const HostMemory& dst,
    size_t size) {
    
    size_t copy_size = (size == 0) ? std::min(src.size(), dst.size()) : size;
    
    DEBUG_LOG("MemoryTransfer::copy_device_to_host() - Copying " << copy_size << " bytes");
    DEBUG_LOG("Source: 0x" << std::hex << src.address() << std::dec << ", Dest: " << dst.data());
    
    if (copy_size > src.size() || copy_size > dst.size()) {
        DEBUG_LOG("Copy size validation failed: copy_size=" << copy_size << ", src_size=" << src.size() << ", dst_size=" << dst.size());
        throw std::invalid_argument("Copy size exceeds buffer size");
    }
    
    check_syn_status(
        synMemCopyAsync(stream.handle(), 
                       src.address(), 
                       copy_size, 
                       reinterpret_cast<uint64_t>(dst.data()), 
                       DRAM_TO_HOST),
        "copy device to host memory"
    );
    
    stream.synchronize();
    DEBUG_LOG("Device to host copy completed");
}

// GaudiContext implementation
std::pair<std::unique_ptr<GaudiDevice>, std::unique_ptr<GaudiStream>> 
GaudiContext::create_device_and_stream() {
    auto device = std::make_unique<GaudiDevice>();
    auto stream = std::make_unique<GaudiStream>(*device);
    return {std::move(device), std::move(stream)};
}

// Example usage in main
int main() {
    try {
        DEBUG_LOG("=== Starting Gaudi Memory Transfer Test ===");
        GaudiContext context;
        auto device_stream_pair = context.create_device_and_stream();
        auto& device = device_stream_pair.first;
        auto& stream = device_stream_pair.second;
        
        DEBUG_LOG("Device handle after creation: " << device->handle());
        DEBUG_LOG("Device fd after creation: " << device->fd());
        DEBUG_LOG("Device is_valid: " << (device->is_valid() ? "true" : "false"));
        
        // Example: allocate memory for 1024 floats
        DEBUG_LOG("Allocating memory buffers");
        auto host_mem = context.allocate_host_memory<float>(*device, 1024);
        auto device_mem = context.allocate_device_memory<float>(*device, 1024);
        
        // Export device memory as dmabuf after allocation
        DEBUG_LOG("Exporting device memory as dmabuf");
        DEBUG_LOG("Device handle before export: " << device->handle());
        DEBUG_LOG("Device memory device_handle before export: " << device_mem->address());
        device_mem->export_dmabuf(0); // offset = 0
        
        // Demonstrate dmabuf functionality
        if (device_mem->has_dmabuf()) {
            DEBUG_LOG("Device memory exported with dmabuf fd: " << device_mem->dmabuf_fd());
        } else {
            DEBUG_LOG("Device memory does not have dmabuf export");
        }
        
        // Fill host memory with test data
        DEBUG_LOG("Filling host memory with test data");
        float* data = static_cast<float*>(host_mem->data());
        for (size_t i = 0; i < 1024; ++i) {
            data[i] = static_cast<float>(i);
        }
        
        // Transfer to device
        DEBUG_LOG("Starting host to device transfer");
        MemoryTransfer::copy_host_to_device(*stream, *host_mem, *device_mem);
        
        // Clear host memory to verify transfer back
        DEBUG_LOG("Clearing host memory for verification");
        std::memset(data, 0, 1024 * sizeof(float));
        
        // Transfer back from device
        DEBUG_LOG("Starting device to host transfer");
        MemoryTransfer::copy_device_to_host(*stream, *device_mem, *host_mem);
        
        // Verify data integrity
        DEBUG_LOG("Verifying data integrity");
        bool success = true;
        for (size_t i = 0; i < 1024; ++i) {
            if (data[i] != static_cast<float>(i)) {
                DEBUG_LOG("Data mismatch at index " << i << ": expected " << i << ", got " << data[i]);
                success = false;
                break;
            }
        }
        
        std::cout << "Memory transfer test " << (success ? "PASSED" : "FAILED") << std::endl;
        DEBUG_LOG("=== Test completed ===");
        
    } catch (const GaudiException& e) {
        std::cerr << "Gaudi error: " << e.what() << std::endl;
        return -1;
    } catch (const std::exception& e) {
        std::cerr << "Error: " << e.what() << std::endl;
        return -1;
    }
    
    return 0;
}