#pragma once

// libbluetooth (BlueZ) is opened at run time rather than linked: a program
// that embeds OpenZen must start on a system without BlueZ installed, and
// only lose Classic Bluetooth there.

extern "C" {
#include <bluetooth/bluetooth.h>
#include <bluetooth/hci.h>
#include <bluetooth/hci_lib.h>
#include <bluetooth/sdp.h>
#include <bluetooth/sdp_lib.h>
}

namespace zen::bluez
{
class LibBluetooth
{
public:
  // Opens the given library and resolves every entry point below. available()
  // is false if the library or any one of them is missing.
  explicit LibBluetooth(const char* soname) noexcept;
  ~LibBluetooth();
  LibBluetooth(const LibBluetooth&) = delete;
  LibBluetooth& operator=(const LibBluetooth&) = delete;

  // The process-wide instance, libbluetooth.so.3. Never unloaded: Bluetooth
  // threads may still be inside it while static destructors run.
  static const LibBluetooth& instance() noexcept;

  bool available() const noexcept { return m_available; }

  decltype(&::ba2str) ba2str{};
  decltype(&::str2ba) str2ba{};
  decltype(&::hci_get_route) hci_get_route{};
  decltype(&::hci_open_dev) hci_open_dev{};
  decltype(&::hci_inquiry) hci_inquiry{};
  decltype(&::hci_read_remote_name) hci_read_remote_name{};
  decltype(&::sdp_connect) sdp_connect{};
  decltype(&::sdp_close) sdp_close{};
  decltype(&::sdp_uuid16_create) sdp_uuid16_create{};
  decltype(&::sdp_list_append) sdp_list_append{};
  decltype(&::sdp_list_free) sdp_list_free{};
  decltype(&::sdp_service_search_attr_req) sdp_service_search_attr_req{};
  decltype(&::sdp_get_access_protos) sdp_get_access_protos{};
  decltype(&::sdp_uuid_to_proto) sdp_uuid_to_proto{};
  decltype(&::sdp_record_free) sdp_record_free{};

private:
  void* m_handle{};
  bool m_available{};
};
}
