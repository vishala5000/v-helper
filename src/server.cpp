#include <winsock2.h>
#include <ws2tcpip.h>
#include "server.hpp"
#include "util.hpp"
#include "app_msgs.hpp"
#include <iphlpapi.h>
#include <cstdio>
namespace srv {
using namespace u;
static volatile LONG g_run=0;
static SOCKET g_listen=INVALID_SOCKET;
static HWND g_notify=NULL;
static const char* PAGE=R"HTML(<!doctype html><html><head><meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1">
<title>V Helper - Send to PC</title>
<style>
body{font-family:system-ui,Segoe UI,Roboto,sans-serif;margin:0;background:#0f172a;color:#e2e8f0}
header{padding:18px;background:linear-gradient(135deg,#1e40af,#7c3aed);font-size:20px;font-weight:700}
main{padding:16px;max-width:560px;margin:auto}
.card{background:#1e293b;border-radius:14px;padding:16px;margin-bottom:14px}
input[type=file]{width:100%;margin:10px 0}
button{width:100%;padding:14px;border:0;border-radius:10px;background:#2563eb;color:#fff;font-size:16px;font-weight:600}
button:disabled{opacity:.5}
.bar{height:10px;background:#334155;border-radius:6px;overflow:hidden;margin-top:10px}
.bar>div{height:100%;width:0;background:#22c55e}
#st{margin-top:10px;font-size:14px;color:#94a3b8;word-break:break-all}
textarea{width:100%;box-sizing:border-box;height:80px;border-radius:8px;border:1px solid #334155;background:#0f172a;color:#e2e8f0;padding:8px}
li{font-size:13px;color:#94a3b8;word-break:break-all}
</style></head><body>
<header>V Helper - Send to PC</header><main>
<div class="card"><b>1. Pick photos / videos / any files</b>
<input id="f" type="file" multiple>
<button id="b" onclick="send()">Send to PC</button>
<div class="bar"><div id="p"></div></div><div id="st">Ready.</div><ul id="ok"></ul></div>
<div class="card"><b>Or send text / a link</b>
<textarea id="t" placeholder="Paste text or link..."></textarea>
<button onclick="sendText()" style="margin-top:8px">Send text</button></div>
<div style="text-align:center;font-size:12px;color:#64748b">Files save to Documents\VHelper Received on the PC. Same Wi-Fi required.</div>
</main><script>
function el(id){return document.getElementById(id)}
async function send(){
 var fs=el("f").files; if(!fs.length){el("st").textContent="Pick files first.";return}
 el("b").disabled=true;
 for(var i=0;i<fs.length;i++){
  var f=fs[i]; el("st").textContent="Sending "+(i+1)+"/"+fs.length+": "+f.name;
  try{ await up(f); var li=document.createElement("li"); li.textContent="Sent: "+f.name; el("ok").appendChild(li); }
  catch(e){ el("st").textContent="Failed: "+f.name+" ("+e+")"; el("b").disabled=false; return; }
 }
 el("p").style.width="100%"; el("st").textContent="All files sent to PC."; el("b").disabled=false;
}
function up(f){return new Promise(function(res,rej){
 var x=new XMLHttpRequest();
 x.open("POST","/upload?name="+encodeURIComponent(f.name));
 x.upload.onprogress=function(e){ if(e.lengthComputable) el("p").style.width=(100*e.loaded/e.total)+"%"; };
 x.onload=function(){ x.status==200?res():rej(x.status) };
 x.onerror=function(){rej("network")};
 x.send(f);
})}
async function sendText(){
 var t=el("t").value; if(!t)return;
 var r=await fetch("/text",{method:"POST",body:new Blob([t],{type:"text/plain"})});
 if(r.ok){el("t").value="";alert("Text sent to PC.");}else alert("Failed.");
}
fetch("/ping").then(function(r){if(r.ok)el("st").textContent="Connected to PC. Ready.";});
</script></body></html>)HTML";
std::wstring receiveDir(){ return join(documentsDir(),L"VHelper Received"); }
bool running(){ return g_run!=0; }
std::vector<std::wstring> localIPs(){
  std::vector<std::wstring> v;
  ULONG sz=16000;
  std::vector<unsigned char> buf(sz);
  ULONG r=GetAdaptersAddresses(AF_INET,GAA_FLAG_SKIP_ANYCAST|GAA_FLAG_SKIP_MULTICAST|GAA_FLAG_SKIP_DNS_SERVER,
    NULL,(IP_ADAPTER_ADDRESSES*)buf.data(),&sz);
  if(r==ERROR_BUFFER_OVERFLOW){
    buf.resize(sz);
    r=GetAdaptersAddresses(AF_INET,GAA_FLAG_SKIP_ANYCAST|GAA_FLAG_SKIP_MULTICAST|GAA_FLAG_SKIP_DNS_SERVER,
      NULL,(IP_ADAPTER_ADDRESSES*)buf.data(),&sz);
  }
  if(r!=NO_ERROR) return v;
  for(auto* a=(IP_ADAPTER_ADDRESSES*)buf.data();a;a=a->Next){
    if(a->IfType==IF_TYPE_SOFTWARE_LOOPBACK||a->OperStatus!=IfOperStatusUp) continue;
    for(auto* u2=a->FirstUnicastAddress;u2;u2=u2->Next){
      if(u2->Address.lpSockaddr->sa_family!=AF_INET) continue;
      sockaddr_in* sa=(sockaddr_in*)u2->Address.lpSockaddr;
      wchar_t b[64];
      if(InetNtopW(AF_INET,&sa->sin_addr,b,64)){
        std::wstring ip=b;
        if(ip.compare(0,4,L"169.")!=0) v.push_back(ip);
      }
    }
  }
  return v;
}
static void sendAll(SOCKET s,const std::string& d){
  size_t off=0;
  while(off<d.size()){
    int n=send(s,d.data()+off,(int)std::min((size_t)65536,d.size()-off),0);
    if(n<=0) break;
    off+=n;
  }
}
static void respond(SOCKET s,const char* status,const char* type,const std::string& body){
  std::string h=std::string("HTTP/1.1 ")+status+"\r\nContent-Type: "+type+
    "\r\nContent-Length: "+std::to_string(body.size())+
    "\r\nCache-Control: no-store\r\nConnection: close\r\n\r\n";
  sendAll(s,h);
  sendAll(s,body);
}
static std::string pctDecode(const std::string& s){
  std::string r;
  for(size_t i=0;i<s.size();i++){
    if(s[i]=='%'&&i+2<s.size()){
      auto hex=[](char c)->int{
        if(c>='0'&&c<='9') return c-'0';
        if(c>='a'&&c<='f') return c-'a'+10;
        if(c>='A'&&c<='F') return c-'A'+10;
        return -1;
      };
      int a=hex(s[i+1]),b=hex(s[i+2]);
      if(a>=0&&b>=0){ r+=(char)(a*16+b); i+=2; continue; }
    }
    if(s[i]=='+') r+=' '; else r+=s[i];
  }
  return r;
}
struct ClientArg{ SOCKET s; };
static DWORD WINAPI clientThread(LPVOID p){
  ClientArg* ca=(ClientArg*)p;
  SOCKET s=ca->s;
  delete ca;
  DWORD to=30000;
  setsockopt(s,SOL_SOCKET,SO_RCVTIMEO,(const char*)&to,sizeof to);
  setsockopt(s,SOL_SOCKET,SO_SNDTIMEO,(const char*)&to,sizeof to);
  std::string head;
  size_t hdrEnd=std::string::npos;
  char buf[65536];
  while((hdrEnd=head.find("\r\n\r\n"))==std::string::npos){
    int n=recv(s,buf,sizeof buf,0);
    if(n<=0){ closesocket(s); return 0; }
    head.append(buf,n);
    if(head.size()>131072){ closesocket(s); return 0; }
  }
  size_t le=head.find("\r\n");
  std::string line=head.substr(0,le);
  size_t sp1=line.find(' '),sp2=line.find(' ',sp1+1);
  if(sp1==std::string::npos||sp2==std::string::npos){ closesocket(s); return 0; }
  std::string method=line.substr(0,sp1),target=line.substr(sp1+1,sp2-sp1-1);
  std::string path=target,q;
  size_t qm=target.find('?');
  if(qm!=std::string::npos){ path=target.substr(0,qm); q=target.substr(qm+1); }
  std::string low=head;
  for(auto&c:low) c=(char)tolower((unsigned char)c);
  long long clen=0;
  size_t cl=low.find("\r\ncontent-length:");
  if(cl!=std::string::npos) clen=_atoi64(head.c_str()+cl+17);
  std::string extra=head.substr(hdrEnd+4);
  if(method=="GET"&&path=="/"){
    respond(s,"200 OK","text/html; charset=utf-8",PAGE);
  }else if(method=="GET"&&path=="/ping"){
    respond(s,"200 OK","text/plain","pong");
  }else if(method=="GET"&&path=="/favicon.ico"){
    sendAll(s,"HTTP/1.1 204 No Content\r\nConnection: close\r\n\r\n");
  }else if(method=="POST"&&path=="/upload"){
    if(clen<=0){ respond(s,"411 Length Required","text/plain","need length"); closesocket(s); return 0; }
    std::string name="file.bin";
    size_t np=q.find("name=");
    if(np!=std::string::npos){
      std::string raw=q.substr(np+5);
      size_t amp=raw.find('&');
      if(amp!=std::string::npos) raw=raw.substr(0,amp);
      std::wstring w=sanitizeName(utf8toW(pctDecode(raw)));
      if(!w.empty()) name=wtoUtf8(w);
    }
    ensureDir(receiveDir());
    std::wstring dst=uniquePath(receiveDir(),utf8toW(name));
    FILE* f=_wfopen(dst.c_str(),L"wb");
    if(!f){ respond(s,"500 Internal Server Error","text/plain","disk error"); closesocket(s); return 0; }
    long long remain=clen;
    size_t take=(size_t)std::min((long long)extra.size(),remain);
    if(take){ fwrite(extra.data(),1,take,f); remain-=take; }
    bool failed=false;
    while(remain>0){
      int n=recv(s,buf,(int)std::min((long long)sizeof buf,remain),0);
      if(n<=0){ failed=true; break; }
      if(fwrite(buf,1,n,f)!=(size_t)n){ failed=true; break; }
      remain-=n;
    }
    fclose(f);
    if(failed){
      DeleteFileW(dst.c_str());
      respond(s,"500 Internal Server Error","text/plain","transfer interrupted");
    }else{
      respond(s,"200 OK","application/json","{\"ok\":true}");
      if(g_notify) PostMessageW(g_notify,WM_APP_RX,0,(LPARAM)new std::wstring(dst));
    }
  }else if(method=="POST"&&path=="/text"){
    if(clen<0||clen>1048576){ respond(s,"400 Bad Request","text/plain","bad size"); closesocket(s); return 0; }
    std::string body=extra.substr(0,(size_t)std::min((long long)extra.size(),clen));
    while((long long)body.size()<clen){
      int n=recv(s,buf,(int)std::min((long long)sizeof buf,clen-(long long)body.size()),0);
      if(n<=0) break;
      body.append(buf,n);
    }
    std::wstring w=utf8toW(body);
    SYSTEMTIME st; GetLocalTime(&st);
    wchar_t ts[64];
    swprintf(ts,64,L"[%04d-%02d-%02d %02d:%02d:%02d]\r\n",st.wYear,st.wMonth,st.wDay,st.wHour,st.wMinute,st.wSecond);
    ensureDir(receiveDir());
    std::string rec=wtoUtf8(std::wstring(ts)+w+L"\r\n\r\n");
    FILE* f=_wfopen(join(receiveDir(),L"received-text.txt").c_str(),L"ab");
    if(f){ fwrite(rec.data(),1,rec.size(),f); fclose(f); }
    respond(s,"200 OK","application/json","{\"ok\":true}");
    if(g_notify) PostMessageW(g_notify,WM_APP_TEXT,0,(LPARAM)new std::wstring(std::wstring(ts)+w));
  }else{
    respond(s,"404 Not Found","text/plain","not found");
  }
  closesocket(s);
  return 0;
}
struct StartArg{ int port; std::wstring ip; };
static DWORD WINAPI serverThread(LPVOID p){
  StartArg* sa=(StartArg*)p;
  int port=sa->port;
  std::wstring ip=sa->ip;
  delete sa;
  SOCKET ls=INVALID_SOCKET;
  int bound=0;
  for(int tryp=port;tryp<port+20;tryp++){
    ls=socket(AF_INET,SOCK_STREAM,IPPROTO_TCP);
    if(ls==INVALID_SOCKET) break;
    sockaddr_in a{};
    a.sin_family=AF_INET;
    a.sin_addr.s_addr=INADDR_ANY;
    a.sin_port=htons((u_short)tryp);
    if(bind(ls,(sockaddr*)&a,sizeof a)==0){ bound=tryp; break; }
    closesocket(ls);
    ls=INVALID_SOCKET;
  }
  if(!bound){
    InterlockedExchange(&g_run,0);
    if(g_notify) PostMessageW(g_notify,WM_APP_SRV,0,(LPARAM)new std::wstring(L"ERROR: could not open any port."));
    return 0;
  }
  listen(ls,8);
  g_listen=ls;
  if(ip.empty()){
    auto ips=localIPs();
    ip=ips.empty()?L"127.0.0.1":ips[0];
  }
  std::wstring url=L"http://"+ip+L":"+std::to_wstring(bound)+L"/";
  if(g_notify) PostMessageW(g_notify,WM_APP_SRV,1,(LPARAM)new std::wstring(url));
  while(g_run){
    SOCKET c=accept(ls,NULL,NULL);
    if(c==INVALID_SOCKET){
      if(!g_run) break;
      Sleep(50);
      continue;
    }
    ClientArg* ca=new ClientArg{c};
    HANDLE t=CreateThread(NULL,0,clientThread,ca,0,NULL);
    if(t) CloseHandle(t);
    else closesocket(c);
  }
  if(g_listen!=INVALID_SOCKET){ closesocket(g_listen); g_listen=INVALID_SOCKET; }
  InterlockedExchange(&g_run,0);
  if(g_notify) PostMessageW(g_notify,WM_APP_SRV,0,(LPARAM)new std::wstring(L""));
  return 0;
}
bool start(HWND notify,int port,const std::wstring& qrIp){
  if(g_run) return false;
  if(port<1||port>65535) port=8080;
  g_notify=notify;
  ensureDir(receiveDir());
  InterlockedExchange(&g_run,1);
  StartArg* sa=new StartArg{port,qrIp};
  HANDLE t=CreateThread(NULL,0,serverThread,sa,0,NULL);
  if(!t){ InterlockedExchange(&g_run,0); delete sa; return false; }
  CloseHandle(t);
  return true;
}
void stop(){
  InterlockedExchange(&g_run,0);
  SOCKET ls=g_listen;
  if(ls!=INVALID_SOCKET) closesocket(ls);
}
}
