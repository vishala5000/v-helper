#include <winsock2.h>
#include <windows.h>
#include <shlobj.h>
#include <commctrl.h>
#include <commdlg.h>
#include <shellapi.h>
#include <string>
#include <vector>
#include <algorithm>
#include "tools.hpp"
#include "util.hpp"
#include "server.hpp"
#include "app_msgs.hpp"
#include "qrcodegen.hpp"
using namespace u;
using app::Job;
using app::TOOLS;
enum{
 IDC_TAB=100,
 IDC_TOOL=101,IDC_DESC=102,IDC_FILES=103,IDC_ADD=104,IDC_ADDDIR=105,IDC_REMOVE=106,IDC_CLEAR=107,
 IDC_OUT=108,IDC_BROWSE=109,IDC_OPENOUT=110,IDC_DPI=111,IDC_PAGE=112,IDC_TARGET=113,IDC_UNIT=114,
 IDC_MODE=115,IDC_RANGES=116,IDC_ANGLE=117,IDC_FMT=118,IDC_RUN=119,IDC_CANCEL=120,IDC_PROG=121,
 IDC_STATUS=122,IDC_LOG=123,
 IDC_SRV=201,IDC_IP=202,IDC_PORT=203,IDC_URL=204,IDC_QR=205,IDC_RX=206,IDC_OPENRX=207,IDC_RXTEXT=208,
 IDC_TITLE=301,IDC_ABOUT=302,IDC_SRC=303,IDC_LIC=304
};
static HINSTANCE g_inst;
static HWND g_main,g_font,g_fontTitle,g_tab;
static HWND g_tool,g_desc,g_files,g_out,g_dpi,g_page,g_target,g_unit,g_mode,g_ranges,g_angle,g_fmt,
 g_run,g_cancelBtn,g_prog,g_status,g_log,g_srv,g_ip,g_port,g_url,g_qr,g_rx,g_rxText;
static std::vector<HWND> g_pages[3];
static int g_curPage=-1;
static HANDLE g_jobThread=NULL;
static volatile LONG g_running=0,g_cancel=0;
static int g_qrN=0;
static std::vector<unsigned char> g_qrBits;
static const wchar_t* REPO_URL=L"https://github.com/vishala5000/v-helper";
static HWND mk(const wchar_t* cls,const wchar_t* txt,DWORD style,int x,int y,int w,int h,int id){
  HWND hw=CreateWindowExW(0,cls,txt,WS_CHILD|style,x,y,w,h,g_main,(HMENU)(INT_PTR)id,g_inst,NULL);
  SendMessageW(hw,WM_SETFONT,(WPARAM)g_font,TRUE);
  if(g_curPage>=0) g_pages[g_curPage].push_back(hw);
  return hw;
}
static std::wstring txt(HWND h){
  int n=GetWindowTextLengthW(h);
  std::wstring s(n+1,0);
  GetWindowTextW(h,&s[0],n+1);
  s.resize(wcslen(s.c_str()));
  return s;
}
static void setTxt(HWND h,const std::wstring& s){ SetWindowTextW(h,s.c_str()); }
static int sel(HWND h){ return (int)SendMessageW(h,CB_GETCURSEL,0,0); }
static void logLine(const std::wstring& s){
  int len=GetWindowTextLengthW(g_log);
  if(len>150000){ SetWindowTextW(g_log,L""); len=0; }
  SendMessageW(g_log,EM_SETSEL,len,len);
  std::wstring t=s+L"\r\n";
  SendMessageW(g_log,EM_REPLACESEL,FALSE,(LPARAM)t.c_str());
}
static void cbLog(const std::wstring& s){ PostMessageW(g_main,WM_APP_LOG,0,(LPARAM)new std::wstring(s)); }
static void cbProg(int p){ PostMessageW(g_main,WM_APP_PROG,(WPARAM)p,0); }
static void showPage(int i){
  for(int p=0;p<3;p++)
    for(HWND h:g_pages[p]) ShowWindow(h,p==i?SW_SHOW:SW_HIDE);
}
static void updateTool(){
  int t=sel(g_tool);
  if(t<0) return;
  const auto& d=TOOLS[t];
  setTxt(g_desc,d.desc);
  unsigned f=d.flags;
  EnableWindow(g_dpi,(f&app::F_DPI)!=0);
  EnableWindow(g_page,(f&app::F_PAGE)!=0);
  EnableWindow(g_target,(f&app::F_TARGET)!=0);
  EnableWindow(g_unit,(f&app::F_TARGET)!=0);
  EnableWindow(g_mode,(f&app::F_MODE)!=0);
  EnableWindow(g_ranges,(f&app::F_RANGES)!=0);
  EnableWindow(g_angle,(f&app::F_ANGLE)!=0);
  EnableWindow(g_fmt,(f&app::F_FMT)!=0);
  if(t==7){ setTxt(g_target,L"20"); SendMessageW(g_unit,CB_SETCURSEL,1,0); }
  else if(t==12){ setTxt(g_target,L"500"); SendMessageW(g_unit,CB_SETCURSEL,0,0); }
  else if(t==13){ setTxt(g_target,L"1920"); SendMessageW(g_unit,CB_SETCURSEL,2,0); EnableWindow(g_unit,FALSE); }
  else if(t==0||t==1){ setTxt(g_target,L""); SendMessageW(g_unit,CB_SETCURSEL,0,0); }
  if(t==10&&txt(g_ranges).empty()) setTxt(g_ranges,L"1-3");
}
static void addPaths(const std::vector<std::wstring>& v){
  int t=sel(g_tool);
  if(t<0) return;
  int added=0,skipped=0;
  for(const auto& p:v){
    if(hasExt(p,TOOLS[t].exts)){ SendMessageW(g_files,LB_ADDSTRING,0,(LPARAM)p.c_str()); added++; }
    else skipped++;
  }
  wchar_t b[128];
  swprintf(b,128,L"Added %d file(s), skipped %d",added,skipped);
  setTxt(g_status,b);
}
static void addFolder(const std::wstring& dir,int depth){
  if(depth>6) return;
  int t=sel(g_tool);
  WIN32_FIND_DATAW fd{};
  HANDLE h=FindFirstFileW(join(dir,L"*").c_str(),&fd);
  if(h==INVALID_HANDLE_VALUE) return;
  do{
    std::wstring n=fd.cFileName;
    if(n==L"."||n==L"..") continue;
    std::wstring p=join(dir,n);
    if(fd.dwFileAttributes&FILE_ATTRIBUTE_DIRECTORY) addFolder(p,depth+1);
    else if(hasExt(p,TOOLS[t].exts)) SendMessageW(g_files,LB_ADDSTRING,0,(LPARAM)p.c_str());
  }while(FindNextFileW(h,&fd));
  FindClose(h);
}
static void pickFiles(){
  int t=sel(g_tool);
  if(t<0) return;
  std::wstring filt;
  auto push=[&](const std::wstring& s){ filt+=s; filt+=L'\0'; };
  std::wstring pats,list=TOOLS[t].exts;
  size_t i=0;
  while(i<list.size()){
    size_t j=list.find(L';',i);
    if(j==std::wstring::npos) j=list.size();
    if(!pats.empty()) pats+=L";";
    pats+=L"*."+list.substr(i,j-i);
    i=j+1;
  }
  push(L"Supported files"); push(pats);
  push(L"All files"); push(L"*.*");
  filt+=L'\0';
  std::vector<wchar_t> buf(65536,0);
  OPENFILENAMEW of{};
  of.lStructSize=sizeof of;
  of.hwndOwner=g_main;
  of.lpstrFilter=filt.c_str();
  of.lpstrFile=buf.data();
  of.nMaxFile=(DWORD)buf.size();
  of.Flags=OFN_EXPLORER|OFN_ALLOWMULTISELECT|OFN_FILEMUSTEXIST|OFN_NOCHANGEDIR;
  if(!GetOpenFileNameW(&of)) return;
  std::vector<std::wstring> v;
  wchar_t* p=buf.data();
  std::wstring first=p;
  wchar_t* next=p+first.size()+1;
  if(*next==0) v.push_back(first);
  else{
    while(*next){
      v.push_back(join(first,next));
      next+=wcslen(next)+1;
    }
  }
  addPaths(v);
}
static std::wstring browseFolder(const wchar_t* title){
  BROWSEINFOW bi{};
  bi.hwndOwner=g_main;
  bi.lpszTitle=title;
  bi.ulFlags=BIF_RETURNONLYFSDIRS|BIF_NEWDIALOGSTYLE;
  PIDLIST_ABSOLUTE pid=SHBrowseForFolderW(&bi);
  if(!pid) return L"";
  wchar_t b[MAX_PATH];
  SHGetPathFromIDListW(pid,b);
  CoTaskMemFree(pid);
  return b;
}
static DWORD WINAPI jobThread(LPVOID p){
  Job* j=(Job*)p;
  std::wstring sum;
  bool ok=app::runJob(*j,sum);
  PostMessageW(g_main,WM_APP_DONE,ok,(LPARAM)new std::wstring(sum));
  delete j;
  return 0;
}
static void startJob(){
  if(g_running) return;
  int n=(int)SendMessageW(g_files,LB_GETCOUNT,0,0);
  if(n==0){ MessageBoxW(g_main,L"Add some files first (Add files / Add folder / drag and drop).",L"V Helper",MB_ICONINFORMATION); return; }
  Job* j=new Job();
  j->tool=sel(g_tool);
  for(int i=0;i<n;i++){
    wchar_t b[1024];
    SendMessageW(g_files,LB_GETTEXT,i,(LPARAM)b);
    j->files.push_back(b);
  }
  j->outDir=txt(g_out);
  if(j->outDir.empty()) j->outDir=join(documentsDir(),L"VHelper Output");
  j->dpi=_wtoi(txt(g_dpi).c_str());
  if(j->dpi<20) j->dpi=150;
  j->pageMode=sel(g_page);
  j->fmt=sel(g_fmt);
  j->angle=_wtoi(txt(g_angle).c_str());
  if(j->angle!=90&&j->angle!=180&&j->angle!=270) j->angle=90;
  double v=_wtof(txt(g_target).c_str());
  int unit=sel(g_unit);
  j->target=unit==1?v*1024*1024:(unit==2?v:v*1024);
  j->mode=sel(g_mode);
  j->ranges=txt(g_ranges);
  j->cancel=&g_cancel;
  j->progress=cbProg;
  j->log=cbLog;
  InterlockedExchange(&g_cancel,0);
  InterlockedExchange(&g_running,1);
  EnableWindow(g_run,FALSE);
  EnableWindow(g_cancelBtn,TRUE);
  SendMessageW(g_prog,PBM_SETPOS,0,0);
  setTxt(g_status,L"Working...");
  logLine(L"=== "+std::wstring(TOOLS[j->tool].name)+L" ===");
  g_jobThread=CreateThread(NULL,0,jobThread,j,0,NULL);
  if(!g_jobThread){
    delete j;
    InterlockedExchange(&g_running,0);
    EnableWindow(g_run,TRUE);
    EnableWindow(g_cancelBtn,FALSE);
  }
}
static void buildQR(const std::wstring& url){
  g_qrN=0; g_qrBits.clear();
  try{
    std::string u8=wtoUtf8(url);
    qrcodegen::QrCode qr=qrcodegen::QrCode::encodeText(u8.c_str(),qrcodegen::QrCode::Ecc::MEDIUM);
    g_qrN=qr.getSize();
    g_qrBits.resize((size_t)g_qrN*g_qrN);
    for(int y=0;y<g_qrN;y++)
      for(int x=0;x<g_qrN;x++)
        g_qrBits[(size_t)y*g_qrN+x]=qr.getModule(x,y)?1:0;
  }catch(...){ g_qrN=0; }
  InvalidateRect(g_qr,NULL,TRUE);
}
static void drawQR(LPDRAWITEMSTRUCT di){
  FillRect(di->hDC,&di->rcItem,(HBRUSH)GetStockObject(WHITE_BRUSH));
  int sw=di->rcItem.right-di->rcItem.left,sh=di->rcItem.bottom-di->rcItem.top;
  if(g_qrN==0){
    SetBkMode(di->hDC,TRANSPARENT);
    DrawTextW(di->hDC,L"Start server to show QR",-1,&di->rcItem,DT_CENTER|DT_VCENTER|DT_SINGLELINE);
    return;
  }
  int total=g_qrN+8;
  int sc=std::min(sw,sh)/total;
  if(sc<1) sc=1;
  int ox=di->rcItem.left+(sw-sc*total)/2+sc*4;
  int oy=di->rcItem.top+(sh-sc*total)/2+sc*4;
  HBRUSH bk=(HBRUSH)GetStockObject(BLACK_BRUSH);
  for(int y=0;y<g_qrN;y++)
    for(int x=0;x<g_qrN;x++)
      if(g_qrBits[(size_t)y*g_qrN+x]){
        RECT r{ox+x*sc,oy+y*sc,ox+(x+1)*sc,oy+(y+1)*sc};
        FillRect(di->hDC,&r,bk);
      }
}
static void createControls(){
  g_font=(HWND)CreateFontW(-15,0,0,0,FW_NORMAL,0,0,0,DEFAULT_CHARSET,OUT_DEFAULT_PRECIS,
    CLIP_DEFAULT_PRECIS,CLEARTYPE_QUALITY,DEFAULT_PITCH,L"Segoe UI");
  g_fontTitle=(HWND)CreateFontW(-28,0,0,0,FW_BOLD,0,0,0,DEFAULT_CHARSET,OUT_DEFAULT_PRECIS,
    CLIP_DEFAULT_PRECIS,CLEARTYPE_QUALITY,DEFAULT_PITCH,L"Segoe UI");
  g_tab=CreateWindowExW(0,WC_TABCONTROLW,L"",WS_CHILD|WS_VISIBLE|WS_CLIPSIBLINGS,
    6,6,928,648,g_main,(HMENU)IDC_TAB,g_inst,NULL);
  SendMessageW(g_tab,WM_SETFONT,(WPARAM)g_font,TRUE);
  const wchar_t* tabs[]={L"  Convert && Compress  ",L"  Mobile -> PC  ",L"  About  "};
  for(int i=0;i<3;i++){
    TCITEMW ti{};
    ti.mask=TCIF_TEXT;
    ti.pszText=(LPWSTR)tabs[i];
    SendMessageW(g_tab,TCM_INSERTITEMW,i,(LPARAM)&ti);
  }
  // page 0
  g_curPage=0;
  mk(L"STATIC",L"Tool:",WS_VISIBLE,16,48,44,20,0);
  g_tool=mk(L"COMBOBOX",L"",WS_VISIBLE|CBS_DROPDOWNLIST|WS_VSCROLL,60,44,400,300,IDC_TOOL);
  for(int i=0;i<app::TOOL_COUNT;i++) SendMessageW(g_tool,CB_ADDSTRING,0,(LPARAM)TOOLS[i].name);
  SendMessageW(g_tool,CB_SETCURSEL,0,0);
  g_desc=mk(L"STATIC",L"",WS_VISIBLE,476,44,444,44,IDC_DESC);
  g_files=mk(L"LISTBOX",L"",WS_VISIBLE|WS_VSCROLL|WS_HSCROLL|LBS_NOINTEGRALHEIGHT|LBS_EXTENDEDSEL|WS_BORDER,16,96,560,208,IDC_FILES);
  SendMessageW(g_files,LB_SETHORIZONTALEXTENT,2000,0);
  mk(L"BUTTON",L"Add files...",WS_VISIBLE|BS_PUSHBUTTON,588,96,150,28,IDC_ADD);
  mk(L"BUTTON",L"Add folder...",WS_VISIBLE|BS_PUSHBUTTON,588,130,150,28,IDC_ADDDIR);
  mk(L"BUTTON",L"Remove selected",WS_VISIBLE|BS_PUSHBUTTON,588,164,150,28,IDC_REMOVE);
  mk(L"BUTTON",L"Clear list",WS_VISIBLE|BS_PUSHBUTTON,588,198,150,28,IDC_CLEAR);
  mk(L"STATIC",L"Tip: you can drag && drop files or folders anywhere on this window. Double-click a file to open it.",WS_VISIBLE,588,236,332,68,0);
  mk(L"STATIC",L"Output:",WS_VISIBLE,16,320,60,20,0);
  g_out=mk(L"EDIT",L"",WS_VISIBLE|ES_AUTOHSCROLL|WS_BORDER,76,316,650,24,IDC_OUT);
  mk(L"BUTTON",L"Browse...",WS_VISIBLE|BS_PUSHBUTTON,734,315,90,26,IDC_BROWSE);
  mk(L"BUTTON",L"Open",WS_VISIBLE|BS_PUSHBUTTON,830,315,90,26,IDC_OPENOUT);
  mk(L"STATIC",L"DPI:",WS_VISIBLE,16,356,40,20,0);
  g_dpi=mk(L"COMBOBOX",L"",WS_VISIBLE|CBS_DROPDOWNLIST,56,352,80,200,IDC_DPI);
  for(const wchar_t* d:{L"72",L"96",L"150",L"200",L"300"}) SendMessageW(g_dpi,CB_ADDSTRING,0,(LPARAM)d);
  SendMessageW(g_dpi,CB_SETCURSEL,2,0);
  mk(L"STATIC",L"Page:",WS_VISIBLE,150,356,46,20,0);
  g_page=mk(L"COMBOBOX",L"",WS_VISIBLE|CBS_DROPDOWNLIST,196,352,130,200,IDC_PAGE);
  for(const wchar_t* d:{L"Fit to image",L"A4",L"Letter"}) SendMessageW(g_page,CB_ADDSTRING,0,(LPARAM)d);
  SendMessageW(g_page,CB_SETCURSEL,0,0);
  mk(L"STATIC",L"Format:",WS_VISIBLE,340,356,60,20,0);
  g_fmt=mk(L"COMBOBOX",L"",WS_VISIBLE|CBS_DROPDOWNLIST,400,352,90,200,IDC_FMT);
  for(const wchar_t* d:{L"JPG",L"PNG",L"BMP"}) SendMessageW(g_fmt,CB_ADDSTRING,0,(LPARAM)d);
  SendMessageW(g_fmt,CB_SETCURSEL,0,0);
  mk(L"STATIC",L"Rotate:",WS_VISIBLE,504,356,56,20,0);
  g_angle=mk(L"COMBOBOX",L"",WS_VISIBLE|CBS_DROPDOWNLIST,560,352,80,200,IDC_ANGLE);
  for(const wchar_t* d:{L"90",L"180",L"270"}) SendMessageW(g_angle,CB_ADDSTRING,0,(LPARAM)d);
  SendMessageW(g_angle,CB_SETCURSEL,0,0);
  mk(L"STATIC",L"Mode:",WS_VISIBLE,654,356,50,20,0);
  g_mode=mk(L"COMBOBOX",L"",WS_VISIBLE|CBS_DROPDOWNLIST,704,352,216,200,IDC_MODE);
  SendMessageW(g_mode,CB_ADDSTRING,0,(LPARAM)L"Smart (best quality under target)");
  SendMessageW(g_mode,CB_ADDSTRING,0,(LPARAM)L"Lossless (no quality loss)");
  SendMessageW(g_mode,CB_SETCURSEL,0,0);
  mk(L"STATIC",L"Target:",WS_VISIBLE,16,392,50,20,0);
  g_target=mk(L"EDIT",L"",WS_VISIBLE|ES_AUTOHSCROLL|WS_BORDER,66,388,90,24,IDC_TARGET);
  g_unit=mk(L"COMBOBOX",L"",WS_VISIBLE|CBS_DROPDOWNLIST,162,388,70,200,IDC_UNIT);
  for(const wchar_t* d:{L"KB",L"MB",L"px"}) SendMessageW(g_unit,CB_ADDSTRING,0,(LPARAM)d);
  SendMessageW(g_unit,CB_SETCURSEL,0,0);
  mk(L"STATIC",L"Pages/ranges:",WS_VISIBLE,250,392,100,20,0);
  g_ranges=mk(L"EDIT",L"",WS_VISIBLE|ES_AUTOHSCROLL|WS_BORDER,352,388,290,24,IDC_RANGES);
  g_run=mk(L"BUTTON",L"RUN",WS_VISIBLE|BS_PUSHBUTTON,16,428,170,36,IDC_RUN);
  g_cancelBtn=mk(L"BUTTON",L"Cancel",WS_VISIBLE|BS_PUSHBUTTON|WS_DISABLED,196,428,110,36,IDC_CANCEL);
  g_prog=mk(PROGRESS_CLASSW,L"",WS_VISIBLE|PBS_SMOOTH,320,436,480,20,IDC_PROG);
  SendMessageW(g_prog,PBM_SETRANGE32,0,1000);
  g_status=mk(L"STATIC",L"Ready",WS_VISIBLE,812,436,108,24,IDC_STATUS);
  g_log=mk(L"EDIT",L"",WS_VISIBLE|ES_MULTILINE|ES_READONLY|WS_VSCROLL|ES_AUTOVSCROLL|WS_BORDER,16,476,904,140,IDC_LOG);
  // page 1
  g_curPage=1;
  g_srv=mk(L"BUTTON",L"Start server",WS_VISIBLE|BS_PUSHBUTTON,16,48,190,34,IDC_SRV);
  mk(L"STATIC",L"IP:",WS_VISIBLE,222,56,28,20,0);
  g_ip=mk(L"COMBOBOX",L"",WS_VISIBLE|CBS_DROPDOWNLIST,250,52,220,300,IDC_IP);
  auto ips=srv::localIPs();
  for(const auto& ip:ips) SendMessageW(g_ip,CB_ADDSTRING,0,(LPARAM)ip.c_str());
  if(ips.empty()) SendMessageW(g_ip,CB_ADDSTRING,0,(LPARAM)L"127.0.0.1");
  SendMessageW(g_ip,CB_SETCURSEL,0,0);
  mk(L"STATIC",L"Port:",WS_VISIBLE,486,56,38,20,0);
  g_port=mk(L"EDIT",L"8080",WS_VISIBLE|ES_AUTOHSCROLL|WS_BORDER,524,52,70,24,IDC_PORT);
  g_url=mk(L"EDIT",L"",WS_VISIBLE|ES_READONLY|ES_AUTOHSCROLL|WS_BORDER,16,96,600,24,IDC_URL);
  mk(L"STATIC",L"1) Phone and PC must be on the same Wi-Fi.\r\n2) Scan the QR with the phone camera, pick files, tap Send.\r\n3) First start: click Allow in Windows Firewall (Private networks).",WS_VISIBLE,16,132,600,60,0);
  g_qr=mk(L"STATIC",L"",WS_VISIBLE|SS_OWNERDRAW|WS_BORDER,648,48,272,272,IDC_QR);
  mk(L"STATIC",L"Received files (double-click to open):",WS_VISIBLE,16,204,400,20,0);
  g_rx=mk(L"LISTBOX",L"",WS_VISIBLE|WS_VSCROLL|WS_HSCROLL|LBS_NOINTEGRALHEIGHT|WS_BORDER,16,224,600,180,IDC_RX);
  SendMessageW(g_rx,LB_SETHORIZONTALEXTENT,2000,0);
  mk(L"BUTTON",L"Open receive folder",WS_VISIBLE|BS_PUSHBUTTON,16,412,190,28,IDC_OPENRX);
  mk(L"STATIC",L"Received text:",WS_VISIBLE,16,452,200,20,0);
  g_rxText=mk(L"EDIT",L"",WS_VISIBLE|ES_MULTILINE|ES_READONLY|WS_VSCROLL|ES_AUTOVSCROLL|WS_BORDER,16,472,904,144,IDC_RXTEXT);
  // page 2
  g_curPage=2;
  HWND title=mk(L"STATIC",L"V Helper 1.0.0 - free, offline, no ads",WS_VISIBLE,16,48,900,40,IDC_TITLE);
  SendMessageW(title,WM_SETFONT,(WPARAM)g_fontTitle,TRUE);
  std::wstring about=
   L"V Helper is completely free software (AGPL-3.0). It works fully offline on\r\n"
   L"Windows 7 SP1, 8, 8.1, 10 and 11 - both 32-bit and 64-bit (one universal 32-bit app).\r\n\r\n"
   L"PDF engine: MuPDF (AGPL, Artifex Software) - embedded, extracted on first PDF use.\r\n"
   L"Images: stb (public domain). QR: Nayuki QR-Code-generator (MIT). Inflate: puff (zlib license).\r\n\r\n"
   L"Honest notes:\r\n"
   L"- PDF to Word/Excel keeps the TEXT, not the exact layout (real .docx / .xlsx files).\r\n"
   L"- Size targets: Lossless mode never loses quality; if the target is physically impossible\r\n"
   L"  losslessly, Smart mode keeps the best quality that fits and tells you in the log.\r\n"
   L"- Compress PDF (Smart) re-renders pages as images to reach very small targets.\r\n"
   L"- Phone transfer works on normal home Wi-Fi. If your router isolates clients, use a\r\n"
   L"  phone hotspot instead. Anyone with the link on your Wi-Fi can send files.\r\n"
   L"- Image tools read PNG, JPG, BMP, GIF, TGA. Phone HEIC files transfer fine but must be\r\n"
   L"  converted to JPG on the phone first for image tools.\r\n\r\n"
   L"Source code: "+std::wstring(REPO_URL)+L"\r\n";
  mk(L"EDIT",about.c_str(),WS_VISIBLE|ES_MULTILINE|ES_READONLY|WS_VSCROLL|WS_BORDER,16,96,904,470,IDC_ABOUT);
  mk(L"BUTTON",L"Source code (GitHub)",WS_VISIBLE|BS_PUSHBUTTON,16,576,220,32,IDC_SRC);
  mk(L"BUTTON",L"MuPDF source && license",WS_VISIBLE|BS_PUSHBUTTON,248,576,220,32,IDC_LIC);
  g_curPage=-1;
  setTxt(g_out,join(documentsDir(),L"VHelper Output"));
  updateTool();
  showPage(0);
}
static LRESULT CALLBACK wndProc(HWND h,UINT m,WPARAM w,LPARAM l){
  switch(m){
    case WM_CREATE:
      g_main=h;
      createControls();
      DragAcceptFiles(h,TRUE);
      return 0;
    case WM_CTLCOLORSTATIC:{
      HDC dc=(HDC)w;
      SetBkMode(dc,TRANSPARENT);
      return (LRESULT)GetSysColorBrush(COLOR_BTNFACE);
    }
    case WM_DRAWITEM:{
      LPDRAWITEMSTRUCT di=(LPDRAWITEMSTRUCT)l;
      if(di->CtlID==IDC_QR){ drawQR(di); return TRUE; }
      break;
    }
    case WM_NOTIFY:{
      NMHDR* nh=(NMHDR*)l;
      if(nh->idFrom==IDC_TAB&&nh->code==TCN_SELCHANGE)
        showPage((int)SendMessageW(g_tab,TCM_GETCURSEL,0,0));
      break;
    }
    case WM_DROPFILES:{
      HDROP hd=(HDROP)w;
      UINT n=DragQueryFileW(hd,0xFFFFFFFF,NULL,0);
      std::vector<std::wstring> files;
      for(UINT i=0;i<n;i++){
        wchar_t b[1024];
        DragQueryFileW(hd,i,b,1024);
        std::wstring p=b;
        DWORD a=GetFileAttributesW(p.c_str());
        if(a!=INVALID_FILE_ATTRIBUTES&&(a&FILE_ATTRIBUTE_DIRECTORY)) addFolder(p,0);
        else files.push_back(p);
      }
      DragFinish(hd);
      addPaths(files);
      return 0;
    }
    case WM_COMMAND:{
      int id=LOWORD(w),code=HIWORD(w);
      if(id==IDC_TOOL&&code==CBN_SELCHANGE){ updateTool(); return 0; }
      if(id==IDC_ADD){ pickFiles(); return 0; }
      if(id==IDC_ADDDIR){
        std::wstring d=browseFolder(L"Choose a folder to add matching files from");
        if(!d.empty()) addFolder(d,0);
        return 0;
      }
      if(id==IDC_REMOVE){
        int n=(int)SendMessageW(g_files,LB_GETCOUNT,0,0);
        for(int i=n-1;i>=0;i--)
          if(SendMessageW(g_files,LB_GETSEL,i,0)) SendMessageW(g_files,LB_DELETESTRING,i,0);
        return 0;
      }
      if(id==IDC_CLEAR){ SendMessageW(g_files,LB_RESETCONTENT,0,0); return 0; }
      if(id==IDC_BROWSE){
        std::wstring d=browseFolder(L"Choose output folder");
        if(!d.empty()) setTxt(g_out,d);
        return 0;
      }
      if(id==IDC_OPENOUT){
        std::wstring d=txt(g_out);
        ensureDir(d);
        ShellExecuteW(h,L"open",d.c_str(),NULL,NULL,SW_SHOW);
        return 0;
      }
      if(id==IDC_RUN){ startJob(); return 0; }
      if(id==IDC_CANCEL){
        InterlockedExchange(&g_cancel,1);
        setTxt(g_status,L"Cancelling...");
        return 0;
      }
      if(id==IDC_FILES&&code==LBN_DBLCLK){
        int i=(int)SendMessageW(g_files,LB_GETCURSEL,0,0);
        if(i>=0){
          wchar_t b[1024];
          SendMessageW(g_files,LB_GETTEXT,i,(LPARAM)b);
          ShellExecuteW(h,L"open",b,NULL,NULL,SW_SHOW);
        }
        return 0;
      }
      if(id==IDC_SRV){
        if(srv::running()){ srv::stop(); EnableWindow(g_srv,FALSE); }
        else{
          EnableWindow(g_srv,FALSE);
          setTxt(g_srv,L"Starting...");
          int port=_wtoi(txt(g_port).c_str());
          if(!srv::start(h,port,txt(g_ip))){
            EnableWindow(g_srv,TRUE);
            setTxt(g_srv,L"Start server");
          }
        }
        return 0;
      }
      if(id==IDC_OPENRX){
        std::wstring d=srv::receiveDir();
        ensureDir(d);
        ShellExecuteW(h,L"open",d.c_str(),NULL,NULL,SW_SHOW);
        return 0;
      }
      if(id==IDC_RX&&code==LBN_DBLCLK){
        int i=(int)SendMessageW(g_rx,LB_GETCURSEL,0,0);
        if(i>=0){
          wchar_t b[1024];
          SendMessageW(g_rx,LB_GETTEXT,i,(LPARAM)b);
          ShellExecuteW(h,L"open",b,NULL,NULL,SW_SHOW);
        }
        return 0;
      }
      if(id==IDC_SRC){ ShellExecuteW(h,L"open",REPO_URL,NULL,NULL,SW_SHOW); return 0; }
      if(id==IDC_LIC){ ShellExecuteW(h,L"open",L"https://github.com/ArtifexSoftware/mupdf",NULL,NULL,SW_SHOW); return 0; }
      break;
    }
    case WM_APP_LOG:{
      std::wstring* s=(std::wstring*)l;
      logLine(*s);
      delete s;
      return 0;
    }
    case WM_APP_PROG:
      SendMessageW(g_prog,PBM_SETPOS,w,0);
      return 0;
    case WM_APP_DONE:{
      std::wstring* s=(std::wstring*)l;
      logLine(*s);
      setTxt(g_status,w?L"Done":L"Finished (see log)");
      SendMessageW(g_prog,PBM_SETPOS,w?1000:SendMessageW(g_prog,PBM_GETPOS,0,0),0);
      delete s;
      if(g_jobThread){ CloseHandle(g_jobThread); g_jobThread=NULL; }
      InterlockedExchange(&g_running,0);
      EnableWindow(g_run,TRUE);
      EnableWindow(g_cancelBtn,FALSE);
      return 0;
    }
    case WM_APP_RX:{
      std::wstring* s=(std::wstring*)l;
      SendMessageW(g_rx,LB_ADDSTRING,0,(LPARAM)s->c_str());
      int n=(int)SendMessageW(g_rx,LB_GETCOUNT,0,0);
      SendMessageW(g_rx,LB_SETTOPINDEX,n-1,0);
      delete s;
      return 0;
    }
    case WM_APP_TEXT:{
      std::wstring* s=(std::wstring*)l;
      std::wstring cur=txt(g_rxText);
      if(cur.size()>100000) cur.clear();
      setTxt(g_rxText,cur+(cur.empty()?L"":L"\r\n\r\n")+*s);
      delete s;
      return 0;
    }
    case WM_APP_SRV:{
      std::wstring* s=(std::wstring*)l;
      EnableWindow(g_srv,TRUE);
      if(w){
        setTxt(g_srv,L"Stop server");
        setTxt(g_url,*s);
        EnableWindow(g_ip,FALSE);
        EnableWindow(g_port,FALSE);
        buildQR(*s);
        logLine(L"Transfer server running at "+*s);
      }else{
        setTxt(g_srv,L"Start server");
        EnableWindow(g_ip,TRUE);
        EnableWindow(g_port,TRUE);
        g_qrN=0;
        InvalidateRect(g_qr,NULL,TRUE);
        if(!s->empty()){ setTxt(g_url,*s); logLine(*s); }
        else setTxt(g_url,L"");
      }
      delete s;
      return 0;
    }
    case WM_CLOSE:
      InterlockedExchange(&g_cancel,1);
      srv::stop();
      DestroyWindow(h);
      return 0;
    case WM_DESTROY:
      if(g_jobThread){
        WaitForSingleObject(g_jobThread,5000);
        CloseHandle(g_jobThread);
        g_jobThread=NULL;
      }
      WSACleanup();
      PostQuitMessage(0);
      return 0;
  }
  return DefWindowProcW(h,m,w,l);
}
int WINAPI wWinMain(HINSTANCE inst,HINSTANCE,LPWSTR,int show){
  g_inst=inst;
  CoInitializeEx(NULL,COINIT_APARTMENTTHREADED);
  WSADATA wd;
  WSAStartup(MAKEWORD(2,2),&wd);
  INITCOMMONCONTROLSEX ic{sizeof ic,ICC_WIN95_CLASSES};
  InitCommonControlsEx(&ic);
  WNDCLASSW wc{};
  wc.lpfnWndProc=wndProc;
  wc.hInstance=inst;
  wc.hCursor=LoadCursorW(NULL,IDC_ARROW);
  wc.hIcon=LoadIconW(inst,MAKEINTRESOURCEW(1));
  wc.hbrBackground=(HBRUSH)(COLOR_BTNFACE+1);
  wc.lpszClassName=L"VHelperMain";
  RegisterClassW(&wc);
  RECT r{0,0,940,660};
  DWORD style=WS_OVERLAPPED|WS_CAPTION|WS_SYSMENU|WS_MINIMIZEBOX;
  AdjustWindowRect(&r,style,FALSE);
  HWND h=CreateWindowExW(0,L"VHelperMain",L"V Helper - PDF, Image && Office Tools + Mobile Transfer",
    style,CW_USEDEFAULT,CW_USEDEFAULT,r.right-r.left,r.bottom-r.top,NULL,NULL,inst,NULL);
  ShowWindow(h,show);
  UpdateWindow(h);
  MSG msg;
  while(GetMessageW(&msg,NULL,0,0)>0){
    if(!IsDialogMessageW(h,&msg)){
      TranslateMessage(&msg);
      DispatchMessageW(&msg);
    }
  }
  return (int)msg.wParam;
}
