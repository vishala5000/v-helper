#pragma once
#include <windows.h>
#include <string>
#include <vector>
namespace app {
struct Job{
  int tool=0;
  std::vector<std::wstring> files;
  std::wstring outDir;
  int dpi=150;
  int pageMode=0;      // 0 fit image, 1 A4, 2 Letter
  double target=0;     // bytes (KB/MB) or pixels for resize; 0 = no limit
  int mode=0;          // 0 smart, 1 lossless
  std::wstring ranges;
  int angle=90;
  int fmt=0;           // 0 JPG, 1 PNG, 2 BMP
  volatile LONG* cancel=nullptr;
  void (*progress)(int permille)=nullptr;
  void (*log)(const std::wstring&)=nullptr;
};
enum { F_DPI=1, F_PAGE=2, F_TARGET=4, F_MODE=8, F_RANGES=16, F_ANGLE=32, F_FMT=64 };
struct ToolDef{ const wchar_t* name; const wchar_t* desc; const wchar_t* exts; unsigned flags; };
extern const ToolDef TOOLS[];
extern const int TOOL_COUNT;
bool runJob(const Job& j,std::wstring& summary);
}
