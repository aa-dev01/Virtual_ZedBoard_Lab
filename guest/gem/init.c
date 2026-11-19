// SPDX-License-Identifier: MIT
#define _DEFAULT_SOURCE
#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <net/if.h>
#include <netinet/in.h>
#include <poll.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/mount.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

static void fail(const char* assertion) {
    printf("VZLAB FAIL GEM-LINUX {\"result\":\"FAIL\",\"assertion\":\"%s\",\"errno\":%d}\n",
           assertion, errno);
    for (;;) {
        pause();
    }
}

static void check(int value, const char* what) {
    if (!value) {
        fail(what);
    }
}

static uint64_t monotonic_us(void) {
    struct timespec ts;
    check(clock_gettime(CLOCK_MONOTONIC, &ts) == 0, "clock_gettime");
    return (uint64_t)ts.tv_sec * 1000000ULL + (uint64_t)ts.tv_nsec / 1000ULL;
}

static void sleep_ms(int ms) {
    if (ms <= 0) {
        return;
    }
    const uint64_t deadline = monotonic_us() + (uint64_t)ms * 1000ULL;
    for (;;) {
        const uint64_t now = monotonic_us();
        if (now >= deadline) {
            break;
        }
        const uint64_t rem_ms = (deadline - now + 999ULL) / 1000ULL;
        const int timeout = rem_ms > 60000ULL ? 60000 : (int)rem_ms;
        int rc = poll(NULL, 0, timeout);
        if (rc == 0) {
            break;
        }
        if (rc < 0 && errno != EINTR) {
            fail("poll_sleep");
        }
    }
}

static void read_sysfs_line(const char* path, char* out, size_t out_sz) {
    int fd = open(path, O_RDONLY | O_CLOEXEC);
    check(fd >= 0, path);
    ssize_t n = read(fd, out, out_sz - 1u);
    close(fd);
    check(n > 0, "read_sysfs");
    out[n] = '\0';
    for (ssize_t i = 0; i < n; ++i) {
        if (out[i] == '\n' || out[i] == '\r') {
            out[i] = '\0';
            break;
        }
    }
}

static uint16_t inet_checksum(const uint8_t* data, size_t len) {
    uint32_t sum = 0u;
    for (size_t i = 0u; i + 1u < len; i += 2u) {
        sum += ((uint32_t)data[i] << 8u) | (uint32_t)data[i + 1u];
    }
    if ((len & 1u) != 0u) {
        sum += (uint32_t)data[len - 1u] << 8u;
    }
    while ((sum >> 16u) != 0u) {
        sum = (sum & 0xFFFFu) + (sum >> 16u);
    }
    return (uint16_t)(~sum & 0xFFFFu);
}

static void configure_eth0(void) {
    int sock = socket(AF_INET, SOCK_DGRAM | SOCK_CLOEXEC, 0);
    check(sock >= 0, "cfg_socket");

    struct ifreq ifr;
    memset(&ifr, 0, sizeof(ifr));
    snprintf(ifr.ifr_name, sizeof(ifr.ifr_name), "%s", "eth0");

    struct sockaddr_in* sin = (struct sockaddr_in*)(void*)&ifr.ifr_addr;
    sin->sin_family = AF_INET;
    check(inet_pton(AF_INET, "10.0.2.15", &sin->sin_addr) == 1, "inet_pton_ip");
    check(ioctl(sock, SIOCSIFADDR, &ifr) == 0, "SIOCSIFADDR");

    memset(&ifr.ifr_addr, 0, sizeof(ifr.ifr_addr));
    sin->sin_family = AF_INET;
    check(inet_pton(AF_INET, "255.255.255.0", &sin->sin_addr) == 1, "inet_pton_mask");
    check(ioctl(sock, SIOCSIFNETMASK, &ifr) == 0, "SIOCSIFNETMASK");

    check(ioctl(sock, SIOCGIFFLAGS, &ifr) == 0, "SIOCGIFFLAGS");
    ifr.ifr_flags |= (short)(IFF_UP | IFF_RUNNING);
    check(ioctl(sock, SIOCSIFFLAGS, &ifr) == 0, "SIOCSIFFLAGS");

    const uint64_t deadline = monotonic_us() + 5000000ULL;
    while (monotonic_us() < deadline) {
        char carrier[16] = {0};
        int fd = open("/sys/class/net/eth0/carrier", O_RDONLY | O_CLOEXEC);
        if (fd >= 0) {
            ssize_t n = read(fd, carrier, sizeof(carrier) - 1u);
            close(fd);
            if (n > 0 && carrier[0] == '1') {
                close(sock);
                printf("VZLAB GEM LINK eth0=up\n");
                return;
            }
        }
        sleep_ms(10);
    }
    close(sock);
    errno = ETIMEDOUT;
    fail("eth0_carrier");
}

static void bring_eth1_up(void) {
    int sock = socket(AF_INET, SOCK_DGRAM | SOCK_CLOEXEC, 0);
    check(sock >= 0, "eth1_socket");

    struct ifreq ifr;
    memset(&ifr, 0, sizeof(ifr));
    snprintf(ifr.ifr_name, sizeof(ifr.ifr_name), "%s", "eth1");
    check(ioctl(sock, SIOCGIFFLAGS, &ifr) == 0, "eth1_SIOCGIFFLAGS");
    ifr.ifr_flags |= (short)(IFF_UP | IFF_RUNNING);
    check(ioctl(sock, SIOCSIFFLAGS, &ifr) == 0, "eth1_SIOCSIFFLAGS");
    check(ioctl(sock, SIOCGIFFLAGS, &ifr) == 0 && (ifr.ifr_flags & IFF_UP) != 0, "eth1_up");
    close(sock);
}

static uint64_t ping_gateway(void) {
    int raw = socket(AF_INET, SOCK_RAW | SOCK_CLOEXEC, IPPROTO_ICMP);
    check(raw >= 0, "icmp_raw_socket");

    struct sockaddr_in dst;
    memset(&dst, 0, sizeof(dst));
    dst.sin_family = AF_INET;
    check(inet_pton(AF_INET, "10.0.2.2", &dst.sin_addr) == 1, "ping_dst_ip");

    const char payload[] = "vzlab-gem-ping";
    uint8_t pkt[8u + sizeof(payload) - 1u];
    memset(pkt, 0, sizeof(pkt));
    pkt[0] = 8u;
    pkt[1] = 0u;
    pkt[4] = 0x5Au;
    pkt[5] = 0x01u;
    memcpy(pkt + 8u, payload, sizeof(payload) - 1u);

    const uint64_t t0 = monotonic_us();
    for (uint16_t seq = 1u; seq <= 5u; ++seq) {
        pkt[2] = 0u;
        pkt[3] = 0u;
        pkt[6] = (uint8_t)(seq >> 8u);
        pkt[7] = (uint8_t)(seq & 0xFFu);
        const uint16_t csum = inet_checksum(pkt, sizeof(pkt));
        pkt[2] = (uint8_t)(csum >> 8u);
        pkt[3] = (uint8_t)(csum & 0xFFu);

        ssize_t sent = sendto(raw, pkt, sizeof(pkt), 0, (const struct sockaddr*)&dst, sizeof(dst));
        check(sent == (ssize_t)sizeof(pkt), "icmp_sendto");

        struct pollfd pfd = {raw, POLLIN, 0};
        for (int tries = 0; tries < 5; ++tries) {
            int pr = poll(&pfd, 1, 1000);
            if (pr <= 0) {
                break;
            }
            uint8_t rx[512];
            struct sockaddr_in from;
            socklen_t from_len = sizeof(from);
            ssize_t rlen = recvfrom(raw, rx, sizeof(rx), 0, (struct sockaddr*)&from, &from_len);
            if (rlen < 28) {
                continue;
            }
            const size_t ihl = (size_t)(rx[0] & 0x0Fu) * 4u;
            if (ihl < 20u || (size_t)rlen < ihl + sizeof(pkt)) {
                continue;
            }
            const uint8_t* icmp = rx + ihl;
            if (from.sin_addr.s_addr == dst.sin_addr.s_addr &&
                icmp[0] == 0u && icmp[1] == 0u &&
                icmp[4] == 0x5Au && icmp[5] == 0x01u &&
                icmp[6] == (uint8_t)(seq >> 8u) && icmp[7] == (uint8_t)(seq & 0xFFu) &&
                memcmp(icmp + 8u, payload, sizeof(payload) - 1u) == 0 &&
                inet_checksum(icmp, (size_t)rlen - ihl) == 0u) {
                const uint64_t rtt = monotonic_us() - t0;
                close(raw);
                return rtt;
            }
        }
    }
    close(raw);
    fail("icmp_echo_timeout");
    return 0u;
}

int main(void) {
    setvbuf(stdout, NULL, _IONBF, 0);
    mkdir("/proc", 0755);
    mkdir("/sys", 0755);
    mkdir("/dev", 0755);
    check(mount("proc", "/proc", "proc", 0, NULL) == 0, "mount_proc");
    check(mount("sysfs", "/sys", "sysfs", 0, NULL) == 0, "mount_sysfs");
    check(mount("devtmpfs", "/dev", "devtmpfs", 0, NULL) == 0, "mount_devtmpfs");

    char mac0[32] = {0};
    char mac1[32] = {0};
    read_sysfs_line("/sys/class/net/eth0/address", mac0, sizeof(mac0));
    read_sysfs_line("/sys/class/net/eth1/address", mac1, sizeof(mac1));
    check(strcmp(mac0, "00:0a:35:00:01:22") == 0, "eth0_mac");
    check(strcmp(mac1, "00:0a:35:00:01:23") == 0, "eth1_mac");
    printf("VZLAB GEM PROBED eth0=%s eth1=%s\n", mac0, mac1);
    fflush(stdout);
    sleep_ms(200);

    if (access("/proc/cmdline", R_OK) == 0) {
        configure_eth0();
        bring_eth1_up();
        const uint64_t rtt_raw = ping_gateway();
        const uint64_t rtt_us = rtt_raw > 0u ? rtt_raw : 1u;
        printf("VZLAB PASS GEM-LINUX {\"result\":\"PASS\",\"eth0\":\"up\",\"eth1\":\"up\",\"eth0_mac\":\"%s\",\"eth1_mac\":\"%s\",\"ping\":\"10.0.2.2\",\"rtt_us\":%llu}\n",
               mac0, mac1, (unsigned long long)rtt_us);
    }

    for (;;) {
        sleep_ms(1000);
    }
}
