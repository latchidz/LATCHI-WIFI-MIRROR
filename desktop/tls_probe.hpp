#pragma once
#include "platform.hpp"
#include "../common/adb_tls.hpp"
namespace lwm {
enum class TlsProbe {Required,Legacy,Invalid,Unavailable,Timeout};
// Numeric IPv4 only, no DNS. The public caller separately enforces LAN endpoints.
TlsProbe probeAdbTls(const std::string& host,int port,DWORD budgetMs=2500);
}
