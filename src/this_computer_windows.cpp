// clang-format off: winsock2.h has to come before the other Windows headers.
#include <winsock2.h>
#include <ws2tcpip.h>
#include <iphlpapi.h>
// clang-format on

#include <array>
#include <vector>

#include "this_computer.hpp"

std::string computer_name() {
    std::array<char, 256> name{};
    DWORD size = static_cast<DWORD>(name.size());
    ::GetComputerNameExA(ComputerNameDnsHostname, name.data(), &size);
    return name.data();
}

// Looks for the router of the cable or Wi-Fi connection that Windows prefers.
// A VPN usually shows up as another type and is skipped, because the VPN's own
// gateway says nothing about the network at home.
std::optional<std::string> find_router() {
    const ULONG flags = GAA_FLAG_INCLUDE_GATEWAYS | GAA_FLAG_SKIP_ANYCAST | GAA_FLAG_SKIP_MULTICAST |
                        GAA_FLAG_SKIP_DNS_SERVER;
    ULONG size = 32 * 1024;
    std::vector<IP_ADAPTER_ADDRESSES> buffer;
    ULONG result = ERROR_BUFFER_OVERFLOW;
    for (int i = 0; i < 3 && result == ERROR_BUFFER_OVERFLOW; ++i) {
        buffer.resize(size / sizeof(IP_ADAPTER_ADDRESSES) + 1);
        result = ::GetAdaptersAddresses(AF_INET, flags, nullptr, buffer.data(), &size);
    }
    if (result != NO_ERROR) return std::nullopt;

    std::optional<std::string> best;
    ULONG best_metric = 0;
    for (const auto* adapter = buffer.data(); adapter; adapter = adapter->Next) {
        const bool cable_or_wifi =
            adapter->IfType == IF_TYPE_ETHERNET_CSMACD || adapter->IfType == IF_TYPE_IEEE80211;
        if (adapter->OperStatus != IfOperStatusUp || !cable_or_wifi || !adapter->FirstGatewayAddress)
            continue;
        if (best && adapter->Ipv4Metric >= best_metric) continue;
        const auto* gateway =
            reinterpret_cast<const sockaddr_in*>(adapter->FirstGatewayAddress->Address.lpSockaddr);
        std::array<char, INET_ADDRSTRLEN> text{};
        if (!::inet_ntop(AF_INET, &gateway->sin_addr, text.data(), text.size())) continue;
        best = text.data();
        best_metric = adapter->Ipv4Metric;
    }
    return best;
}
