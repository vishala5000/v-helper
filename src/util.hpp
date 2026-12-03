#pragma once
#include <windows.h>
#include <string>
#include <vector>
namespace u {
std::wstring utf8toW(const std::string& s);
std::string wtoUtf8(const std::wstring& w);
std::wstring lower(std::wstring s);
bool endsWith(const std::wstring& s, const std::wstring& suf);
bool hasExt(const std::wstring& p, const std::wstring& semiList);
std::wstring stem(const std::wstring& p);
std::wstring fileName(const std::wstring& p);
std::wstring parentDir(const std::wstring& p);
std::wstring join(const std::wstring& a, const std::wstring& b);
bool fileExists(const std::wstring& p);
long long fileSize(const std::wstring& p);
bool readBytes(const std::wstring& p, std::string& out);
bool writeBytes(const std::wstring& p, const void* d, size_t n);
bool ensureDir(const std::wstring& p);
std::wstring uniquePath(const std::wstring& dir, const std::wstring& name);
std::vector<std::wstring> listDir(const std::wstring& dir);
std::wstring documentsDir();
std::wstring makeTempDir();
void removeDirTree(const std::wstring& dir);
std::wstring sanitizeName(const std::wstring& n);
std::wstring quoteArg(const std::wstring& a);
bool runProcess(const std::wstring& cmd, DWORD& ec, std::string& out, volatile LONG* cancel, DWORD timeoutMs);
std::wstring fmtSize(long long b);
std::vector<std::wstring> splitLines(const std::wstring& t);
std::wstring trim(const std::wstring& s);
}
