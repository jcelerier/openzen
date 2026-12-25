//===========================================================================//
//
// Copyright (C) 2020 LP-Research Inc.
//
// This file is part of OpenZen, under the MIT License.
// See https://bitbucket.org/lpresearch/openzen/src/master/LICENSE for details
// SPDX-License-Identifier: MIT
//
//===========================================================================//

// The Linux Bluetooth connection, on a local socket pair in the place of the
// RFCOMM socket (the test program is linked with --wrap=socket,connect).

#include <gtest/gtest.h>

#include <array>
#include <atomic>
#include <chrono>
#include <memory>
#include <thread>
#include <vector>

#include <dirent.h>
#include <sys/resource.h>
#include <sys/select.h>
#include <sys/socket.h>
#include <unistd.h>

#include "utility/bluetooth-serial-port/BTSerialPortBinding.h"
#include "utility/bluetooth-serial-port/BluetoothException.h"
#include "utility/bluetooth-serial-port/linux/LibBluetooth.h"

namespace
{
    int g_peer = -1;
    bool g_refuse = false;

    int openDescriptors()
    {
        int n = 0;
        if (DIR* dir = opendir("/proc/self/fd"))
        {
            while (readdir(dir))
                ++n;
            closedir(dir);
        }
        return n;
    }

    std::unique_ptr<BTSerialPortBinding> binding()
    {
        return std::unique_ptr<BTSerialPortBinding>(BTSerialPortBinding::Create("00:11:22:33:44:55", 1));
    }
}

extern "C"
{
    int __real_socket(int, int, int);
    int __real_connect(int, const sockaddr*, socklen_t);

    int __wrap_socket(int domain, int type, int protocol)
    {
        if (domain != AF_BLUETOOTH)
            return __real_socket(domain, type, protocol);

        int fds[2];
        if (socketpair(AF_UNIX, SOCK_STREAM, 0, fds) != 0)
            return -1;
        g_peer = fds[1];
        return fds[0];
    }

    int __wrap_connect(int fd, const sockaddr* addr, socklen_t length)
    {
        if (addr->sa_family != AF_BLUETOOTH)
            return __real_connect(fd, addr, length);
        return g_refuse ? -1 : 0;
    }
}

class BluetoothClose : public ::testing::Test
{
protected:
    void SetUp() override
    {
        if (!zen::bluez::LibBluetooth::instance().available())
            GTEST_SKIP() << "libbluetooth is not installed";
        g_refuse = false;
    }
};

TEST_F(BluetoothClose, closingWakesTheReaderAndLeavesNoDescriptor)
{
    const int before = openDescriptors();
    for (int i = 0; i < 50; i++)
    {
        auto device = binding();
        device->Connect();
        ASSERT_EQ(write(g_peer, "abc", 3), 3);

        std::atomic_int received{0};
        std::atomic_bool left{false};
        std::thread reader([&] {
            std::array<char, 16> buffer;
            try
            {
                while (int n = device->Read(buffer.data(), int(buffer.size())))
                    received += n;
            }
            catch (const BluetoothException&)
            {
                // Closed before this read started
            }
            left = true;
        });
        while (received < 3 && !left)
            std::this_thread::yield();
        EXPECT_EQ(received, 3);
        if (i % 2)
            std::this_thread::sleep_for(std::chrono::milliseconds(1));

        device->Close();
        reader.join();

        std::array<char, 16> buffer;
        EXPECT_THROW(device->Read(buffer.data(), int(buffer.size())), BluetoothException);
        EXPECT_THROW(device->Write("a", 1), BluetoothException);
        close(g_peer);
    }
    EXPECT_EQ(openDescriptors(), before);
}

TEST_F(BluetoothClose, connectsAgainAfterClose)
{
    const int before = openDescriptors();
    auto device = binding();
    for (int i = 0; i < 3; i++)
    {
        device->Connect();
        device->Write("abc", 3);
        std::array<char, 16> buffer;
        EXPECT_EQ(read(g_peer, buffer.data(), buffer.size()), 3);
        close(g_peer);
        device->Close();
    }
    EXPECT_EQ(openDescriptors(), before);
}

TEST_F(BluetoothClose, refusedConnectionLeavesNoDescriptor)
{
    const int before = openDescriptors();
    g_refuse = true;
    auto device = binding();
    EXPECT_THROW(device->Connect(), BluetoothException);
    close(g_peer);
    device.reset();
    EXPECT_EQ(openDescriptors(), before);
}

TEST_F(BluetoothClose, readsWithMoreDescriptorsThanSelectCanTake)
{
    rlimit limit{};
    ASSERT_EQ(getrlimit(RLIMIT_NOFILE, &limit), 0);
    const rlimit old = limit;
    if (limit.rlim_cur < FD_SETSIZE + 64)
    {
        if (limit.rlim_max < FD_SETSIZE + 64)
            GTEST_SKIP() << "too few descriptors allowed";
        limit.rlim_cur = FD_SETSIZE + 64;
        ASSERT_EQ(setrlimit(RLIMIT_NOFILE, &limit), 0);
    }

    std::vector<int> used;
    do
        used.push_back(dup(0));
    while (used.back() != -1 && used.back() < FD_SETSIZE);

    if (used.back() != -1)
    {
        auto device = binding();
        device->Connect();
        EXPECT_EQ(write(g_peer, "abc", 3), 3);
        std::array<char, 16> buffer;
        EXPECT_EQ(device->Read(buffer.data(), int(buffer.size())), 3);
        close(g_peer);
    }
    else
        ADD_FAILURE() << "cannot open enough descriptors";

    for (int fd : used)
        close(fd);
    setrlimit(RLIMIT_NOFILE, &old);
}
