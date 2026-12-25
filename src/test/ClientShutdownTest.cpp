//===========================================================================//
//
// Copyright (C) 2020 LP-Research Inc.
//
// This file is part of OpenZen, under the MIT License.
// See https://bitbucket.org/lpresearch/openzen/src/master/LICENSE for details
// SPDX-License-Identifier: MIT
//
//===========================================================================//

#include <gtest/gtest.h>

#include <atomic>
#include <chrono>
#include <thread>

#include "OpenZenCAPI.h"

// ZenShutdown at every moment of a wait: before it, at its start, during it
TEST(ClientShutdown, releasesTheThreadThatWaitsForAnEvent)
{
    for (int i = 0; i < 1000; i++)
    {
        ZenClientHandle_t client{};
        ASSERT_EQ(ZenInit(&client), ZenError_None);

        std::atomic_bool started{false};
        bool gotEvent = true;
        std::thread waiting([&] {
            started = true;
            ZenEvent event;
            gotEvent = ZenWaitForNextEvent(client, &event);
        });
        while (!started)
            std::this_thread::yield();
        std::this_thread::sleep_for(std::chrono::microseconds(i % 50));

        EXPECT_EQ(ZenShutdown(client), ZenError_None);
        waiting.join();
        EXPECT_FALSE(gotEvent);
    }
}
