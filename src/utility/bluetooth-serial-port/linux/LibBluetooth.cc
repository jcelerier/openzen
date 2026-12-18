#include "LibBluetooth.h"

#include <dlfcn.h>

namespace zen::bluez
{
namespace
{
template <typename F>
bool resolve(void* handle, F& fun, const char* name) noexcept
{
  fun = reinterpret_cast<F>(dlsym(handle, name));
  return fun != nullptr;
}
}

LibBluetooth::LibBluetooth(const char* soname) noexcept
    : m_handle{dlopen(soname, RTLD_NOW | RTLD_LOCAL)}
{
  if(!m_handle)
    return;

#define ZEN_BLUEZ_RESOLVE(name) ok &= resolve(m_handle, name, #name)
  bool ok = true;
  ZEN_BLUEZ_RESOLVE(ba2str);
  ZEN_BLUEZ_RESOLVE(str2ba);
  ZEN_BLUEZ_RESOLVE(hci_get_route);
  ZEN_BLUEZ_RESOLVE(hci_open_dev);
  ZEN_BLUEZ_RESOLVE(hci_inquiry);
  ZEN_BLUEZ_RESOLVE(hci_read_remote_name);
  ZEN_BLUEZ_RESOLVE(sdp_connect);
  ZEN_BLUEZ_RESOLVE(sdp_close);
  ZEN_BLUEZ_RESOLVE(sdp_uuid16_create);
  ZEN_BLUEZ_RESOLVE(sdp_list_append);
  ZEN_BLUEZ_RESOLVE(sdp_list_free);
  ZEN_BLUEZ_RESOLVE(sdp_service_search_attr_req);
  ZEN_BLUEZ_RESOLVE(sdp_get_access_protos);
  ZEN_BLUEZ_RESOLVE(sdp_uuid_to_proto);
  ZEN_BLUEZ_RESOLVE(sdp_record_free);
#undef ZEN_BLUEZ_RESOLVE
  m_available = ok;
}

LibBluetooth::~LibBluetooth()
{
  if(m_handle)
    dlclose(m_handle);
}

const LibBluetooth& LibBluetooth::instance() noexcept
{
  static const LibBluetooth* const lib = new LibBluetooth{"libbluetooth.so.3"};
  return *lib;
}
}
