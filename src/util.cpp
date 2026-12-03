#include "util.hpp"
#include <shlobj.h>
#include <algorithm>
#include <cstdio>
namespace u {
std::wstring utf8toW(const std::string& s){
  if(s.empty()) return L"";
  int n=MultiByteToWideChar(CP_UTF8,0,s.data(),(int)s.size(),NULL,0);
  std::wstring w(n,0);
  MultiByteToWideChar(CP_UTF8,0,s.data(),(int)s.size(),&w[0],n);
  return w;
}
std::string wtoUtf8(const std::wstring& w){
  if(w.empty()) return "";
  int n=WideCharToMultiByte(CP_UTF8,0,w.data(),(int)w.size(),NULL,0,NULL,NULL);
  std::string s(n,0);
  WideCharToMultiByte(CP_UTF8,0,w.data(),(int)w.size(),&s[0],n,NULL,NULL);
  return s;
}
std::wstring lower(std::wstring s){ for(auto&c:s) c=(wchar_t)towlower(c); return s; }
bool endsWith(const std::wstring& s,const std::wstring& suf){
  return s.size()>=suf.size() && s.compare(s.size()-suf.size(),suf.size(),suf)==0;
}
bool hasExt(const std::wstring& p,const std::wstring& list){
  std::wstring f=lower(fileName(p));
  size_t i=0;
  while(i<list.size()){
    size_t j=list.find(L';',i); if(j==std::wstring::npos) j=list.size();
    if(j>i && endsWith(f,L"."+list.substr(i,j-i))) return true;
    i=j+1;
  }
  return false;
}
std::wstring fileName(const std::wstring& p){
  size_t a=p.find_last_of(L"\\/");
  return a==std::wstring::npos?p:p.substr(a+1);
}
std::wstring parentDir(const std::wstring& p){
  size_t a=p.find_last_of(L"\\/");
  return a==std::wstring::npos?L".":p.substr(0,a);
}
std::wstring stem(const std::wstring& p){
  std::wstring f=fileName(p);
  size_t d=f.rfind(L'.');
  return d==std::wstring::npos?f:f.substr(0,d);
}
std::wstring join(const std::wstring& a,const std::wstring& b){
  if(a.empty()) return b;
  if(a.back()==L'\\'||a.back()==L'/') return a+b;
  return a+L"\\"+b;
}
bool fileExists(const std::wstring& p){
  DWORD a=GetFileAttributesW(p.c_str());
  return a!=INVALID_FILE_ATTRIBUTES && !(a&FILE_ATTRIBUTE_DIRECTORY);
}
long long fileSize(const std::wstring& p){
  WIN32_FILE_ATTRIBUTE_DATA d{};
  if(!GetFileAttributesExW(p.c_str(),GetFileExInfoStandard,&d)) return -1;
  return ((long long)d.nFileSizeHigh<<32)|d.nFileSizeLow;
}
bool readBytes(const std::wstring& p,std::string& out){
  FILE* f=_wfopen(p.c_str(),L"rb");
  if(!f) return false;
  _fseeki64(f,0,SEEK_END); long long n=_ftelli64(f); _fseeki64(f,0,SEEK_SET);
  if(n<0){ fclose(f); return false; }
  out.resize((size_t)n);
  size_t rd=n?fread(&out[0],1,(size_t)n,f):0;
  fclose(f);
  return rd==(size_t)n;
}
bool writeBytes(const std::wstring& p,const void* d,size_t n){
  FILE* f=_wfopen(p.c_str(),L"wb");
  if(!f) return false;
  size_t wr=n?fwrite(d,1,n,f):0;
  fclose(f);
  return wr==n;
}
bool ensureDir(const std::wstring& p){
  if(p.empty()) return false;
  int r=SHCreateDirectoryExW(NULL,p.c_str(),NULL);
  return r==ERROR_SUCCESS||r==ERROR_ALREADY_EXISTS||r==ERROR_FILE_EXISTS;
}
std::wstring uniquePath(const std::wstring& dir,const std::wstring& name){
  std::wstring p=join(dir,name);
  if(!fileExists(p)) return p;
  std::wstring s=stem(name),e;
  size_t d=name.rfind(L'.');
  if(d!=std::wstring::npos) e=name.substr(d);
  for(int i=2;i<10000;i++){
    p=join(dir,s+L" ("+std::to_wstring(i)+L")"+e);
    if(!fileExists(p)) return p;
  }
  return join(dir,std::to_wstring(GetTickCount())+L"_"+name);
}
std::vector<std::wstring> listDir(const std::wstring& dir){
  std::vector<std::wstring> v;
  WIN32_FIND_DATAW fd{};
  HANDLE h=FindFirstFileW(join(dir,L"*").c_str(),&fd);
  if(h==INVALID_HANDLE_VALUE) return v;
  do{
    std::wstring n=fd.cFileName;
    if(n!=L"."&&n!=L".."&&!(fd.dwFileAttributes&FILE_ATTRIBUTE_DIRECTORY)) v.push_back(n);
  }while(FindNextFileW(h,&fd));
  FindClose(h);
  std::sort(v.begin(),v.end());
  return v;
}
std::wstring documentsDir(){
  wchar_t b[MAX_PATH];
  if(SUCCEEDED(SHGetFolderPathW(NULL,CSIDL_MYDOCUMENTS,NULL,0,b))) return b;
  GetTempPathW(MAX_PATH,b);
  return b;
}
std::wstring makeTempDir(){
  wchar_t tp[MAX_PATH]; GetTempPathW(MAX_PATH,tp);
  static LONG seq=0;
  std::wstring d=join(tp,L"vhelper-"+std::to_wstring(GetCurrentProcessId())+L"-"+
    std::to_wstring(GetTickCount())+L"-"+std::to_wstring(InterlockedIncrement(&seq)));
  if(!ensureDir(d)) return L"";
  return d;
}
void removeDirTree(const std::wstring& dir){
  WIN32_FIND_DATAW fd{};
  HANDLE h=FindFirstFileW(join(dir,L"*").c_str(),&fd);
  if(h!=INVALID_HANDLE_VALUE){
    do{
      std::wstring n=fd.cFileName;
      if(n==L"."||n==L"..") continue;
      std::wstring p=join(dir,n);
      if(fd.dwFileAttributes&FILE_ATTRIBUTE_DIRECTORY) removeDirTree(p);
      else{ SetFileAttributesW(p.c_str(),FILE_ATTRIBUTE_NORMAL); DeleteFileW(p.c_str()); }
    }while(FindNextFileW(h,&fd));
    FindClose(h);
  }
  RemoveDirectoryW(dir.c_str());
}
std::wstring sanitizeName(const std::wstring& n){
  std::wstring r;
  for(wchar_t c:n){
    if(c<32||wcschr(L"\\/:*?\"<>|",c)) r+=L'_'; else r+=c;
  }
  while(!r.empty()&&(r.back()==L'.'||r.back()==L' ')) r.pop_back();
  if(r.empty()) r=L"file";
  if(r.size()>180) r=r.substr(0,180);
  return r;
}
std::wstring quoteArg(const std::wstring& a){ return L"\""+a+L"\""; }
bool runProcess(const std::wstring& cmd,DWORD& ec,std::string& out,volatile LONG* cancel,DWORD timeoutMs){
  wchar_t tp[MAX_PATH],tf[MAX_PATH];
  GetTempPathW(MAX_PATH,tp);
  if(!GetTempFileNameW(tp,L"vh",0,tf)) return false;
  SECURITY_ATTRIBUTES sa{sizeof(sa),NULL,TRUE};
  HANDLE h=CreateFileW(tf,GENERIC_WRITE,FILE_SHARE_READ,&sa,CREATE_ALWAYS,FILE_ATTRIBUTE_TEMPORARY,NULL);
  if(h==INVALID_HANDLE_VALUE){ DeleteFileW(tf); return false; }
  STARTUPINFOW si{}; si.cb=sizeof(si);
  si.dwFlags=STARTF_USESTDHANDLES; si.hStdOutput=h; si.hStdError=h; si.hStdInput=NULL;
  PROCESS_INFORMATION pi{};
  std::vector<wchar_t> buf(cmd.begin(),cmd.end()); buf.push_back(0);
  BOOL ok=CreateProcessW(NULL,buf.data(),NULL,NULL,TRUE,CREATE_NO_WINDOW,NULL,NULL,&si,&pi);
  CloseHandle(h);
  if(!ok){ DeleteFileW(tf); return false; }
  DWORD start=GetTickCount(); bool killed=false;
  for(;;){
    DWORD w=WaitForSingleObject(pi.hProcess,150);
    if(w==WAIT_OBJECT_0) break;
    if((cancel&&*cancel)||GetTickCount()-start>timeoutMs){
      TerminateProcess(pi.hProcess,1); killed=true;
      WaitForSingleObject(pi.hProcess,3000); break;
    }
  }
  GetExitCodeProcess(pi.hProcess,&ec);
  CloseHandle(pi.hThread); CloseHandle(pi.hProcess);
  readBytes(tf,out);
  DeleteFileW(tf);
  return !killed;
}
std::wstring fmtSize(long long b){
  wchar_t buf[64];
  if(b>=1024*1024) swprintf(buf,64,L"%.2f MB",(double)b/(1024.0*1024.0));
  else swprintf(buf,64,L"%.1f KB",(double)b/1024.0);
  return buf;
}
std::vector<std::wstring> splitLines(const std::wstring& t){
  std::vector<std::wstring> v; std::wstring cur;
  for(wchar_t c:t){
    if(c==L'\r') continue;
    if(c==L'\n'||c==L'\f'){ v.push_back(cur); cur.clear(); }
    else cur+=c;
  }
  v.push_back(cur);
  return v;
}
std::wstring trim(const std::wstring& s){
  size_t a=0,b=s.size();
  while(a<b&&(s[a]==L' '||s[a]==L'\t')) a++;
  while(b>a&&(s[b-1]==L' '||s[b-1]==L'\t')) b--;
  return s.substr(a,b-a);
}
}
