#pragma once
#include <windows.h>
#include <string>
#include <vector>
namespace srv {
bool start(HWND notify,int port,const std::wstring& qrIp);
void stop();
bool running();
std::vector<std::wstring> localIPs();
std::wstring receiveDir();
}
