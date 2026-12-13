#include "ilyxa_vm.hpp"

#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>

uint64_t r[16] = {};
uint8_t ilyxa_stack[1 << 20] = {};

extern "C" {

uint64_t ilyxa_open(uint64_t path, uint64_t flags, uint64_t mode) {
    const int fd = ::open(reinterpret_cast<const char*>(static_cast<uintptr_t>(path)),
                          static_cast<int>(flags), static_cast<mode_t>(mode));
    return r[0] = static_cast<uint64_t>(static_cast<int64_t>(fd));
}

uint64_t ilyxa_read(uint64_t fd, uint64_t buffer, uint64_t count) {
    const ssize_t result = ::read(static_cast<int>(fd),
                                  reinterpret_cast<void*>(static_cast<uintptr_t>(buffer)),
                                  static_cast<size_t>(count));
    return r[0] = static_cast<uint64_t>(static_cast<int64_t>(result));
}

uint64_t ilyxa_write(uint64_t fd, uint64_t buffer, uint64_t count) {
    const ssize_t result = ::write(static_cast<int>(fd),
                                   reinterpret_cast<const void*>(static_cast<uintptr_t>(buffer)),
                                   static_cast<size_t>(count));
    return r[0] = static_cast<uint64_t>(static_cast<int64_t>(result));
}

uint64_t ilyxa_close(uint64_t fd) {
    return r[0] = static_cast<uint64_t>(static_cast<int64_t>(::close(static_cast<int>(fd))));
}

uint64_t ilyxa_malloc(uint64_t size) {
    void* pointer = ::malloc(static_cast<size_t>(size));
    return r[0] = static_cast<uint64_t>(reinterpret_cast<uintptr_t>(pointer));
}

uint64_t ilyxa_free(uint64_t pointer) {
    ::free(reinterpret_cast<void*>(static_cast<uintptr_t>(pointer)));
    return r[0] = 0;
}

void ilyxa_prints(void) {
    ::fputs(reinterpret_cast<const char*>(static_cast<uintptr_t>(r[0])), stdout);
}
void ilyxa_printi(void) {
    ::printf("%lld", static_cast<long long>(static_cast<int64_t>(r[0])));
}
void ilyxa_printc(void) {
    ::putchar(static_cast<int>(static_cast<unsigned char>(r[0])));
}
void ilyxa_printb(void) {
    ::fputs(r[0] ? "true" : "false", stdout);
}

} // extern "C"
