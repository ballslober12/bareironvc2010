#include "StdAfx.h"
#include <stdio.h>
#include <string.h>
#include <errno.h>
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <time.h>

#include "globals.h"
#include "varnum.h"
#include "procedures.h"
#include "tools.h"

static uint64_t htonll(uint64_t value) {
    return ((uint64_t)htonl((uint32_t)(value >> 32))) |
           ((uint64_t)htonl((uint32_t)(value & 0xFFFFFFFF)) << 32);
}

uint64_t total_bytes_received = 0;

ssize_t recv_all(int client_fd, void* buf, size_t n, uint8_t require_first) {
    char* p = (char*)buf;
    size_t total = 0;
    int64_t last_update_time = get_program_time();

    if (require_first) {
        ssize_t r = recv(client_fd, p, 1, MSG_PEEK);
        if (r <= 0) {
            if (r < 0 && WSAGetLastError() == WSAEWOULDBLOCK) {
                return 0;
            }
            return -1;
        }
    }

    while (total < n) {
        ssize_t r = recv(client_fd, p + total, (int)(n - total), 0);
        if (r < 0) {
            int err = WSAGetLastError();
            if (err == WSAEWOULDBLOCK) {
                if (get_program_time() - last_update_time > NETWORK_TIMEOUT_TIME) {
                    disconnectClient(&client_fd, -1);
                    return -1;
                }
                task_yield();
                continue;
            } else {
                total_bytes_received += total;
                return -1;
            }
        } else if (r == 0) {
            total_bytes_received += total;
            return total;
        }
        total += r;
        last_update_time = get_program_time();
    }

    total_bytes_received += total;
    return total;
}

ssize_t send_all(int client_fd, const void* buf, ssize_t len) {
    const char* p = (const char*)buf;
    ssize_t sent = 0;
    int64_t last_update_time = get_program_time();

    while (sent < len) {
        ssize_t n = send(client_fd, p + sent, (int)(len - sent), 0);
        if (n > 0) {
            sent += n;
            last_update_time = get_program_time();
            continue;
        }
        if (n == 0) {
            WSASetLastError(WSAECONNRESET);
            return -1;
        }
        int err = WSAGetLastError();
        if (err == WSAEWOULDBLOCK || err == WSAEINTR) {
            if (get_program_time() - last_update_time > NETWORK_TIMEOUT_TIME) {
                disconnectClient(&client_fd, -2);
                return -1;
            }
            task_yield();
            continue;
        }
        return -1;
    }

    return sent;
}

void discard_all(int client_fd, size_t remaining, uint8_t require_first) {
    while (remaining > 0) {
        size_t recv_n = remaining > MAX_RECV_BUF_LEN ? MAX_RECV_BUF_LEN : remaining;
        ssize_t received = recv_all(client_fd, recv_buffer, recv_n, require_first);
        if (received < 0) return;
        if (received > (ssize_t)remaining) return;
        remaining -= received;
        require_first = false;
    }
}

ssize_t writeByte(int client_fd, uint8_t byte) {
    return send_all(client_fd, &byte, 1);
}

ssize_t writeUint16(int client_fd, uint16_t num) {
    uint16_t be = htons(num);
    return send_all(client_fd, &be, sizeof(be));
}

ssize_t writeUint32(int client_fd, uint32_t num) {
    uint32_t be = htonl(num);
    return send_all(client_fd, &be, sizeof(be));
}

ssize_t writeUint64(int client_fd, uint64_t num) {
    uint64_t be = htonll(num);
    return send_all(client_fd, &be, sizeof(be));
}

ssize_t writeFloat(int client_fd, float num) {
    uint32_t bits;
    memcpy(&bits, &num, sizeof(bits));
    bits = htonl(bits);
    return send_all(client_fd, &bits, sizeof(bits));
}

ssize_t writeDouble(int client_fd, double num) {
    uint64_t bits;
    memcpy(&bits, &num, sizeof(bits));
    bits = htonll(bits);
    return send_all(client_fd, &bits, sizeof(bits));
}

uint8_t readByte(int client_fd) {
    recv_count = recv_all(client_fd, recv_buffer, 1, false);
    return recv_buffer[0];
}

uint16_t readUint16(int client_fd) {
    recv_count = recv_all(client_fd, recv_buffer, 2, false);
    return ((uint16_t)recv_buffer[0] << 8) | recv_buffer[1];
}

int16_t readInt16(int client_fd) {
    recv_count = recv_all(client_fd, recv_buffer, 2, false);
    return ((int16_t)recv_buffer[0] << 8) | (int16_t)recv_buffer[1];
}

uint32_t readUint32(int client_fd) {
    recv_count = recv_all(client_fd, recv_buffer, 4, false);
    return ((uint32_t)recv_buffer[0] << 24) |
           ((uint32_t)recv_buffer[1] << 16) |
           ((uint32_t)recv_buffer[2] << 8) |
           ((uint32_t)recv_buffer[3]);
}

uint64_t readUint64(int client_fd) {
    recv_count = recv_all(client_fd, recv_buffer, 8, false);
    return ((uint64_t)recv_buffer[0] << 56) |
           ((uint64_t)recv_buffer[1] << 48) |
           ((uint64_t)recv_buffer[2] << 40) |
           ((uint64_t)recv_buffer[3] << 32) |
           ((uint64_t)recv_buffer[4] << 24) |
           ((uint64_t)recv_buffer[5] << 16) |
           ((uint64_t)recv_buffer[6] << 8) |
           ((uint64_t)recv_buffer[7]);
}

int64_t readInt64(int client_fd) {
    recv_count = recv_all(client_fd, recv_buffer, 8, false);
    return ((int64_t)recv_buffer[0] << 56) |
           ((int64_t)recv_buffer[1] << 48) |
           ((int64_t)recv_buffer[2] << 40) |
           ((int64_t)recv_buffer[3] << 32) |
           ((int64_t)recv_buffer[4] << 24) |
           ((int64_t)recv_buffer[5] << 16) |
           ((int64_t)recv_buffer[6] << 8) |
           ((int64_t)recv_buffer[7]);
}

float readFloat(int client_fd) {
    uint32_t bytes = readUint32(client_fd);
    float output;
    memcpy(&output, &bytes, sizeof(output));
    return output;
}

double readDouble(int client_fd) {
    uint64_t bytes = readUint64(client_fd);
    double output;
    memcpy(&output, &bytes, sizeof(output));
    return output;
}

ssize_t readLengthPrefixedData(int client_fd) {
    uint32_t length = readVarInt(client_fd);
    if (length >= MAX_RECV_BUF_LEN) {
        printf("ERROR: Received length (%lu) exceeds maximum (%u)\n", length, MAX_RECV_BUF_LEN);
        disconnectClient(&client_fd, -1);
        recv_count = 0;
        return 0;
    }
    return recv_all(client_fd, recv_buffer, length, false);
}

void readString(int client_fd) {
    recv_count = readLengthPrefixedData(client_fd);
    recv_buffer[recv_count] = '\0';
}

void readStringN(int client_fd, uint32_t max_length) {
    if (max_length >= MAX_RECV_BUF_LEN) {
        readString(client_fd);
        return;
    }
    uint32_t length = readVarInt(client_fd);
    if (max_length > length) {
        recv_count = recv_all(client_fd, recv_buffer, length, false);
        recv_buffer[recv_count] = '\0';
        return;
    }
    recv_count = recv_all(client_fd, recv_buffer, max_length, false);
    recv_buffer[recv_count] = '\0';
    uint8_t dummy;
    for (uint32_t i = max_length; i < length; i++) {
        recv_all(client_fd, &dummy, 1, false);
    }
}

uint32_t fast_rand() {
    rng_seed ^= rng_seed << 13;
    rng_seed ^= rng_seed >> 17;
    rng_seed ^= rng_seed << 5;
    return rng_seed;
}

uint64_t splitmix64(uint64_t state) {
    uint64_t z = state + 0x9e3779b97f4a7c15ULL;
    z = (z ^ (z >> 30)) * 0xbf58476d1ce4e5b9ULL;
    z = (z ^ (z >> 27)) * 0x94d049bb133111ebULL;
    return z ^ (z >> 31);
}

int64_t get_program_time() {
    static LARGE_INTEGER freq;
    static int freq_initialized = 0;
    LARGE_INTEGER counter;

    if (!freq_initialized) {
        QueryPerformanceFrequency(&freq);
        freq_initialized = 1;
    }

    QueryPerformanceCounter(&counter);
    return (int64_t)((counter.QuadPart * 1000000LL) / freq.QuadPart);
}