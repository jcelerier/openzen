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

#include <chrono>
#include <cstring>
#include <future>
#include <memory>
#include <mutex>
#include <string>
#include <thread>

#include "SensorClient.h"
#include "SensorManager.h"
#include "io/IoManager.h"

namespace
{
    constexpr const char* sensorName = "SensorDiscoveryTest sensor";

    struct Listing
    {
        std::promise<void> started;
        std::promise<void> finish;
    };

    // Lists one sensor. The next listing can be made to last until the test
    // ends it, as a Bluetooth inquiry which is still running when the
    // application quits.
    class FakeIoSystem : public zen::IIoSystem
    {
    public:
        static FakeIoSystem& get()
        {
            static FakeIoSystem* system = [] {
                // Only this system: no search on the real hardware
                zen::IoManager::head = nullptr;
                auto s = std::make_unique<FakeIoSystem>();
                auto* p = s.get();
                zen::IoManager::get().registerIoSystem("FakeTest", std::move(s));
                return p;
            }();
            return *system;
        }

        std::shared_ptr<Listing> holdNextListing()
        {
            std::lock_guard<std::mutex> lock(m_mutex);
            return m_next = std::make_shared<Listing>();
        }

        bool available() override { return true; }

        ZenError listDevices(std::vector<ZenSensorDesc>& outDevices) override
        {
            std::shared_ptr<Listing> listing;
            {
                std::lock_guard<std::mutex> lock(m_mutex);
                listing.swap(m_next);
            }
            if (listing)
            {
                listing->started.set_value();
                listing->finish.get_future().wait();
            }

            ZenSensorDesc desc{};
            std::strncpy(desc.name, sensorName, sizeof(desc.name) - 1);
            outDevices.push_back(desc);
            return ZenError_None;
        }

        nonstd::expected<std::unique_ptr<zen::IIoInterface>, ZenSensorInitError> obtain(const ZenSensorDesc&, zen::IIoDataSubscriber&) noexcept override
        {
            return nonstd::make_unexpected(ZenSensorInitError_ConnectFailed);
        }

    private:
        std::mutex m_mutex;
        std::shared_ptr<Listing> m_next;
    };

    // The names of the sensors found until the end of the search
    std::vector<std::string> search(zen::SensorClient& client)
    {
        std::vector<std::string> found;
        const auto end = std::chrono::steady_clock::now() + std::chrono::seconds(20);
        while (std::chrono::steady_clock::now() < end)
        {
            auto event = client.pollNextEvent();
            if (!event)
                std::this_thread::sleep_for(std::chrono::milliseconds(1));
            else if (event->eventType == ZenEventType_SensorFound)
                found.push_back(event->data.sensorFound.name);
            else if (event->eventType == ZenEventType_SensorListingProgress && event->data.sensorListingProgress.complete)
                return found;
        }
        ADD_FAILURE() << "the search did not end";
        return found;
    }
}

TEST(SensorDiscovery, clientDestroyedDuringTheSearch)
{
    const std::vector<std::string> expected{ sensorName };
    auto listing = FakeIoSystem::get().holdNextListing();

    auto leaving = std::make_unique<zen::SensorClient>(1);
    auto staying = std::make_unique<zen::SensorClient>(2);
    leaving->listSensorsAsync();
    listing->started.get_future().wait();
    staying->listSensorsAsync();

    // Does not wait for the end of the search either
    leaving.reset();
    listing->finish.set_value();

    // The other client still gets the result, and a new search works
    EXPECT_EQ(search(*staying), expected);
    staying->listSensorsAsync();
    EXPECT_EQ(search(*staying), expected);
}
