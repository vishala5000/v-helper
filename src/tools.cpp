#include "tools.hpp"
#include "util.hpp"
#include "zipio.hpp"
#include <shlobj.h>
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#define STB_IMAGE_IMPLEMENTATION
#define STB_IMAGE_WRITE_IMPLEMENTATION
#define STB_IMAGE_RESIZE_IMPLEMENTATION
#include "stb_image.h"
#include "stb_image_write.h"
#include "stb_image_resize2.h"
namespace app {
using namespace u;
static const wchar_t* IMG_EXTS=L"png;jpg;jpeg;bmp;gif;tga";
const ToolDef TOOLS[]={
 {L"Images -> PDF (one merged PDF)",L"Merge all listed images into ONE PDF. Optional size limit.",IMG_EXTS,F_DPI|F_PAGE|F_TARGET|F_MODE},
 {L"Image -> PDF (one PDF per image)",L"One PDF per image. Optional size limit per PDF.",IMG_EXTS,F_DPI|F_PAGE|F_TARGET|F_MODE},
 {L"PDF -> PNG images",L"Render every PDF page to a PNG image at the chosen DPI.",L"pdf",F_DPI},
 {L"PDF -> JPG images",L"Render every PDF page to a JPG image at the chosen DPI.",L"pdf",F_DPI},
 {L"PDF -> Word (.docx)",L"Extract PDF text into a real Word file (text-faithful, not exact layout).",L"pdf",0},
 {L"PDF -> Excel (.xlsx)",L"Extract PDF text into Excel rows (columns split on wide gaps).",L"pdf",0},
 {L"PDF -> Text (.txt)",L"Extract all PDF text to UTF-8 .txt.",L"pdf",0},
 {L"Compress PDF (target size)",L"Tries lossless optimize first; if needed re-renders pages to hit your target.",L"pdf",F_TARGET|F_MODE},
 {L"Merge PDFs",L"Join all listed PDFs into one, in list order.",L"pdf",0},
 {L"Split PDF (every page)",L"Save every page as its own PDF.",L"pdf",0},
 {L"Extract PDF pages",L"Keep only listed pages. Example: 1,3,5-9  (N = last page).",L"pdf",F_RANGES},
 {L"Rotate PDF",L"Rotate every page clockwise by the chosen angle.",L"pdf",F_ANGLE},
 {L"Compress images (target KB)",L"Best quality under your target. Files already smaller are copied untouched.",IMG_EXTS,F_TARGET|F_MODE},
 {L"Resize images (max pixels)",L"Downscale so the longest side is at most the given pixels.",IMG_EXTS,F_TARGET},
 {L"Convert images (JPG/PNG/BMP)",L"Convert between JPG, PNG and BMP.",IMG_EXTS,F_FMT},
 {L"Word (.docx) -> PDF",L"Render .docx text into a clean A4 PDF.",L"docx",0},
 {L"Word (.docx) -> Text",L"Extract .docx text to .txt.",L"docx",0},
 {L"Excel (.xlsx) -> PDF",L"Render the first sheet into an A4 PDF table.",L"xlsx",0},
 {L"Excel (.xlsx) -> CSV",L"Convert the first sheet to CSV (UTF-8, Excel-friendly).",L"xlsx",0},
 {L"Text (.txt) -> PDF",L"Render a .txt file into a clean A4 PDF.",L"txt",0},
};
const int TOOL_COUNT=20;
// ---------- mutool engine (embedded, extracted on demand) ----------
std::wstring mutoolPath(){
  static std::wstring cached;
  if(!cached.empty()) return cached;
  HMODULE mod=GetModuleHandleW(NULL);
  HRSRC r=FindResourceW(mod,MAKEINTRESOURCEW(102),RT_RCDATA);
  if(!r) return L"";
  HGLOBAL g=LoadResource(mod,r);
  void* p=LockResource(g);
  DWORD n=SizeofResource(mod,r);
  if(!p||!n) return L"";
  wchar_t base[MAX_PATH];
  if(FAILED(SHGetFolderPathW(NULL,CSIDL_LOCAL_APPDATA,NULL,0,base))) GetTempPathW(MAX_PATH,base);
  std::wstring dir=join(join(base,L"VHelper"),L"bin");
  if(!ensureDir(dir)){ dir=makeTempDir(); if(dir.empty()) return L""; }
  std::wstring exe=join(dir,L"mutool.exe");
  if(fileSize(exe)!=(long long)n){
    if(!writeBytes(exe,p,n)) return L"";
  }
  cached=exe;
  return cached;
}
static bool runMutool(const std::wstring& args,std::string& out,volatile LONG* cancel){
  std::wstring exe=mutoolPath();
  if(exe.empty()) return false;
  DWORD ec=1;
  bool ok=runProcess(quoteArg(exe)+L" "+args,ec,out,cancel,15*60*1000);
  return ok&&ec==0;
}
struct Stage{
  std::wstring dir,in; bool ok=false;
  explicit Stage(const std::wstring& src){
    dir=makeTempDir();
    if(dir.empty()) return;
    in=join(dir,L"in.pdf");
    ok=CopyFileW(src.c_str(),in.c_str(),FALSE)!=0;
  }
  ~Stage(){ if(!dir.empty()) removeDirTree(dir); }
};
static std::string jsPath(const std::wstring& p){
  std::string s=wtoUtf8(p);
  for(auto&c:s) if(c=='\\') c='/';
  return s;
}
static int pageCount(const std::wstring& inAscii,volatile LONG* cancel){
  std::wstring js=join(parentDir(inAscii),L"count.js");
  std::string s="var d=new PDFDocument(\""+jsPath(inAscii)+"\");print(d.countPages());";
  writeBytes(js,s.data(),s.size());
  std::string out;
  if(!runMutool(L"run "+quoteArg(js),out,cancel)) return 0;
  return atoi(out.c_str());
}
static bool pdfText(const Stage& st,std::wstring& text,volatile LONG* cancel){
  std::wstring o=join(st.dir,L"out.txt");
  std::string log;
  if(!runMutool(L"draw -F text -o "+quoteArg(o)+L" "+quoteArg(st.in),log,cancel)) return false;
  std::string b;
  if(!readBytes(o,b)) return false;
  text=utf8toW(b);
  return true;
}
// ---------- images ----------
struct Img{ int w=0,h=0; std::vector<unsigned char> px; }; // RGBA
static void wcb(void* ctx,void* data,int len){ ((std::string*)ctx)->append((char*)data,len); }
static Img loadImg(const std::wstring& p){
  Img im; std::string b;
  if(!readBytes(p,b)) return im;
  int w,h,c;
  unsigned char* d=stbi_load_from_memory((const stbi_uc*)b.data(),(int)b.size(),&w,&h,&c,4);
  if(!d) return im;
  im.w=w; im.h=h; im.px.assign(d,d+(size_t)w*h*4);
  stbi_image_free(d);
  return im;
}
static std::vector<unsigned char> flatten(const Img& im){
  std::vector<unsigned char> rgb((size_t)im.w*im.h*3);
  for(size_t i=0;i<(size_t)im.w*im.h;i++){
    unsigned a=im.px[i*4+3];
    for(int c=0;c<3;c++) rgb[i*3+c]=(unsigned char)((im.px[i*4+c]*a+255*(255-a))/255);
  }
  return rgb;
}
static std::string encJpg(const unsigned char* rgb,int w,int h,int q){
  std::string out;
  stbi_write_jpg_to_func(wcb,&out,w,h,3,rgb,q);
  return out;
}
static std::string encPng(const unsigned char* px,int w,int h,int comp){
  std::string out;
  stbi_write_png_to_func(wcb,&out,w,h,comp,px,w*comp);
  return out;
}
static Img resizeImg(const Img& im,int nw,int nh){
  Img o; o.w=nw; o.h=nh; o.px.resize((size_t)nw*nh*4);
  stbir_resize_uint8_srgb(im.px.data(),im.w,im.h,0,o.px.data(),nw,nh,0,STBIR_RGBA);
  return o;
}
// ---------- minimal PDF writer ----------
struct PdfImg{ std::string data; int w=0,h=0; bool lossless=false; };
static std::string pngIdat(const std::string& png,int& w,int& h){
  auto be32=[&](size_t o){ return ((uint32_t)(unsigned char)png[o]<<24)|((uint32_t)(unsigned char)png[o+1]<<16)|
    ((uint32_t)(unsigned char)png[o+2]<<8)|(unsigned char)png[o+3]; };
  if(png.size()<8) return "";
  size_t p=8; std::string idat; bool ihdr=false;
  while(p+8<=png.size()){
    uint32_t len=be32(p);
    std::string type=png.substr(p+4,4);
    if(p+12+len>png.size()) break;
    if(type=="IHDR"){ w=(int)be32(p+8); h=(int)be32(p+12);
      if(png[p+16]!=8||png[p+17]!=2) return ""; ihdr=true; }
    else if(type=="IDAT") idat.append(png,p+8,len);
    else if(type=="IEND") break;
    p+=12+len;
  }
  return ihdr?idat:"";
}
static std::string buildPdf(const std::vector<PdfImg>& imgs,int pageMode,int dpi){
  if(imgs.empty()) return "";
  std::string b="%PDF-1.4\n%\xE2\xE3\xCF\xD3\n";
  std::vector<size_t> off(1,0);
  auto obj=[&](const std::string& s){
    off.push_back(b.size());
    b+=std::to_string(off.size()-1)+" 0 obj\n"+s+"\nendobj\n";
  };
  int n=(int)imgs.size();
  std::string kids;
  for(int i=0;i<n;i++) kids+=std::to_string(5+3*i)+" 0 R ";
  obj("<< /Type /Catalog /Pages 2 0 R >>");
  obj("<< /Type /Pages /Count "+std::to_string(n)+" /Kids ["+kids+"] >>");
  char num[256];
  for(int i=0;i<n;i++){
    const PdfImg& im=imgs[i];
    std::string hdr;
    if(im.lossless){
      snprintf(num,sizeof num,
        "<< /Type /XObject /Subtype /Image /Width %d /Height %d /ColorSpace /DeviceRGB /BitsPerComponent 8 /Filter /FlateDecode /DecodeParms << /Predictor 15 /Colors 3 /BitsPerComponent 8 /Columns %d >> /Length %u >>",
        im.w,im.h,im.w,(unsigned)im.data.size());
    }else{
      snprintf(num,sizeof num,
        "<< /Type /XObject /Subtype /Image /Width %d /Height %d /ColorSpace /DeviceRGB /BitsPerComponent 8 /Filter /DCTDecode /Length %u >>",
        im.w,im.h,(unsigned)im.data.size());
    }
    hdr=num;
    obj(hdr+"\nstream\n"+im.data+"\nendstream");
    double iw=im.w*72.0/dpi, ih=im.h*72.0/dpi, PW,PH;
    if(pageMode==1){ PW=595.28; PH=841.89; }
    else if(pageMode==2){ PW=612.0; PH=792.0; }
    else{ PW=iw; PH=ih; }
    double s=1.0,tx=0,ty=0;
    if(pageMode!=0){
      s=std::min((PW-36.0)/iw,(PH-36.0)/ih);
      tx=(PW-iw*s)/2.0; ty=(PH-ih*s)/2.0;
    }
    snprintf(num,sizeof num,"q\n%.2f 0 0 %.2f %.2f %.2f cm\n/Im0 Do\nQ\n",iw*s,ih*s,tx,ty);
    std::string cont=num;
    snprintf(num,sizeof num,"<< /Length %u >>",(unsigned)cont.size());
    obj(std::string(num)+"\nstream\n"+cont+"endstream");
    snprintf(num,sizeof num,
      "<< /Type /Page /Parent 2 0 R /MediaBox [0 0 %.2f %.2f] /Resources << /XObject << /Im0 %d 0 R >> /ProcSet [/PDF /ImageC] >> /Contents %d 0 R >>",
      PW,PH,3+3*i,4+3*i);
    obj(num);
  }
  size_t xref=b.size();
  b+="xref\n0 "+std::to_string(off.size())+"\n0000000000 65535 f \n";
  for(size_t i=1;i<off.size();i++){
    char e[32]; snprintf(e,sizeof e,"%010u 00000 n \n",(unsigned)off[i]);
    b+=e;
  }
  b+="trailer\n<< /Size "+std::to_string(off.size())+" /Root 1 0 R >>\nstartxref\n"+
     std::to_string(xref)+"\n%%EOF";
  return b;
}
static std::vector<PdfImg> pdfImgs(const std::vector<Img>& imgs,int q,bool lossless){
  std::vector<PdfImg> v;
  for(const auto& im:imgs){
    auto rgb=flatten(im);
    PdfImg p; p.w=im.w; p.h=im.h; p.lossless=lossless;
    if(lossless){
      std::string png=encPng(rgb.data(),im.w,im.h,3);
      int w,h; p.data=pngIdat(png,w,h);
      if(p.data.empty()){ p.lossless=false; p.data=encJpg(rgb.data(),im.w,im.h,90); }
    }else p.data=encJpg(rgb.data(),im.w,im.h,q);
    v.push_back(std::move(p));
  }
  return v;
}
// ---------- XML helpers ----------
static std::wstring xmlDecode(const std::wstring& s){
  std::wstring r;
  for(size_t i=0;i<s.size();i++){
    if(s[i]!=L'&'){ r+=s[i]; continue; }
    size_t sc=s.find(L';',i);
    if(sc==std::wstring::npos||sc-i>10){ r+=s[i]; continue; }
    std::wstring e=s.substr(i+1,sc-i-1);
    if(e==L"amp") r+=L'&';
    else if(e==L"lt") r+=L'<';
    else if(e==L"gt") r+=L'>';
    else if(e==L"quot") r+=L'"';
    else if(e==L"apos") r+=L'\'';
    else if(!e.empty()&&e[0]==L'#'){
      long v=(e.size()>1&&e[1]==L'x')?wcstol(e.c_str()+2,nullptr,16):wcstol(e.c_str()+1,nullptr,10);
      if(v>0&&v<0x10000) r+=(wchar_t)v;
    }
    else r+=s[i];
    if(e==L"amp"||e==L"lt"||e==L"gt"||e==L"quot"||e==L"apos"||(!e.empty()&&e[0]==L'#')) i=sc;
  }
  return r;
}
static std::wstring xmlEsc(const std::wstring& s){
  std::wstring r;
  for(wchar_t c:s){
    if(c==L'&') r+=L"&amp;";
    else if(c==L'<') r+=L"&lt;";
    else if(c==L'>') r+=L"&gt;";
    else if(c==L'"') r+=L"&quot;";
    else if(c<0x20&&c!=9&&c!=10&&c!=13) continue;
    else r+=c;
  }
  return r;
}
static bool tagIs(const std::string& xml,size_t lt,const char* name){
  size_t n=strlen(name);
  if(xml.compare(lt+1,n,name)!=0) return false;
  char c=xml[lt+1+n];
  return c==' '||c=='>'||c=='/'||c=='\t'||c=='\r'||c=='\n';
}
static std::vector<std::wstring> docxParagraphs(const std::string& bytes){
  std::vector<std::wstring> paras;
  zip::Reader r;
  if(!r.open(bytes)) return paras;
  std::string xml;
  if(!r.get("word/document.xml",xml)) return paras;
  std::wstring cur;
  size_t i=0;
  while(i<xml.size()){
    size_t lt=xml.find('<',i);
    if(lt==std::string::npos) break;
    size_t gt=xml.find('>',lt);
    if(gt==std::string::npos) break;
    std::string tag=xml.substr(lt+1,gt-lt-1);
    if(tag=="w:t"||tag.compare(0,4,"w:t ")==0){
      size_t end=xml.find("</w:t>",gt+1);
      if(end==std::string::npos) end=xml.size();
      cur+=xmlDecode(utf8toW(xml.substr(gt+1,end-gt-1)));
      i=end+6; continue;
    }
    if(tag=="/w:p"){ paras.push_back(cur); cur.clear(); }
    else if(tag=="w:tab/"||tag=="w:tab") cur+=L'\t';
    else if(tag=="w:br/"||tag=="w:br") cur+=L'\n';
    i=gt+1;
  }
  if(!cur.empty()) paras.push_back(cur);
  return paras;
}
static std::string getAttr(const std::string& a,const char* n){
  std::string key=std::string(n)+"=\"";
  size_t p=a.find(key);
  if(p==std::string::npos) return "";
  p+=key.size();
  size_t e=a.find('"',p);
  return e==std::string::npos?"":a.substr(p,e-p);
}
static int colIndex(const std::string& ref){
  int c=0;
  for(char ch:ref){
    if(ch>='A'&&ch<='Z') c=c*26+(ch-'A'+1);
    else if(ch>='a'&&ch<='z') c=c*26+(ch-'a'+1);
    else break;
  }
  return c>0?c-1:0;
}
static std::vector<std::vector<std::wstring>> xlsxGrid(const std::string& bytes){
  std::vector<std::vector<std::wstring>> g;
  zip::Reader r;
  if(!r.open(bytes)) return g;
  std::vector<std::wstring> ss;
  std::string sx;
  if(r.get("xl/sharedStrings.xml",sx)){
    size_t i=0;
    while((i=sx.find("<si",i))!=std::string::npos){
      if(!tagIs(sx,i,"si")){ i+=3; continue; }
      size_t end=sx.find("</si>",i);
      if(end==std::string::npos) break;
      std::string seg=sx.substr(i,end-i);
      std::wstring cur;
      size_t j=0;
      while((j=seg.find("<t",j))!=std::string::npos){
        if(!tagIs(seg,j,"t")){ j+=2; continue; }
        size_t gt=seg.find('>',j);
        if(gt==std::string::npos) break;
        size_t e=seg.find("</t>",gt);
        if(e==std::string::npos) break;
        cur+=xmlDecode(utf8toW(seg.substr(gt+1,e-gt-1)));
        j=e+4;
      }
      ss.push_back(cur);
      i=end+5;
    }
  }
  std::string sheet;
  if(!r.get("xl/worksheets/sheet1.xml",sheet)){
    for(const auto& n:r.names()){
      if(n.compare(0,16,"xl/worksheets/")==0&&n.size()>4&&n.compare(n.size()-4,4,".xml")==0){
        if(r.get(n,sheet)) break;
      }
    }
  }
  if(sheet.empty()) return g;
  size_t i=0; int lastRow=0;
  while((i=sheet.find("<c",i))!=std::string::npos){
    if(!tagIs(sheet,i,"c")){ i+=2; continue; }
    size_t gt=sheet.find('>',i);
    if(gt==std::string::npos) break;
    std::string tag=sheet.substr(i+1,gt-i-1);
    bool self=!tag.empty()&&tag.back()=='/';
    std::string ref=getAttr(tag,"r"),type=getAttr(tag,"t");
    int row=lastRow,col=0;
    if(!ref.empty()){
      col=colIndex(ref);
      row=atoi(ref.c_str()+std::to_string(col+1).size());
      row=0;
      for(char ch:ref){ if(ch>='0'&&ch<='9') row=row*10+(ch-'0'); else if(row) break; }
      if(row==0) row=lastRow;
    }else row=lastRow?lastRow:1;
    lastRow=row;
    std::wstring val;
    if(!self){
      size_t end=sheet.find("</c>",gt);
      if(end==std::string::npos) end=sheet.size();
      std::string inner=sheet.substr(gt+1,end-gt-1);
      if(type=="inlineStr"){
        size_t j=0;
        while((j=inner.find("<t",j))!=std::string::npos){
          if(!tagIs(inner,j,"t")){ j+=2; continue; }
          size_t g2=inner.find('>',j);
          if(g2==std::string::npos) break;
          size_t e=inner.find("</t>",g2);
          if(e==std::string::npos) break;
          val+=xmlDecode(utf8toW(inner.substr(g2+1,e-g2-1)));
          j=e+4;
        }
      }else{
        size_t v=inner.find("<v");
        if(v!=std::string::npos){
          size_t g2=inner.find('>',v);
          size_t e=inner.find("</v>",g2);
          if(g2!=std::string::npos&&e!=std::string::npos){
            std::wstring raw=xmlDecode(utf8toW(inner.substr(g2+1,e-g2-1)));
            if(type=="s"){
              int idx=_wtoi(raw.c_str());
              if(idx>=0&&idx<(int)ss.size()) val=ss[idx];
            }else val=raw;
          }
        }
      }
      i=end+4;
    }else i=gt+1;
    if(row<1||row>1048576||col>16383) continue;
    if((int)g.size()<row) g.resize(row);
    if((int)g[row-1].size()<col+1) g[row-1].resize(col+1);
    g[row-1][col]=val;
  }
  return g;
}
// ---------- docx / xlsx writers ----------
static std::wstring readTextSmart(const std::string& b){
  if(b.size()>=2&&(unsigned char)b[0]==0xFF&&(unsigned char)b[1]==0xFE)
    return std::wstring((const wchar_t*)(b.data()+2),(b.size()-2)/2);
  size_t off=0;
  if(b.size()>=3&&(unsigned char)b[0]==0xEF&&(unsigned char)b[1]==0xBB&&(unsigned char)b[2]==0xBF) off=3;
  std::string s=b.substr(off);
  if(s.empty()) return L"";
  int n=MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,s.data(),(int)s.size(),NULL,0);
  if(n>0){
    std::wstring w(n,0);
    MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,s.data(),(int)s.size(),&w[0],n);
    return w;
  }
  n=MultiByteToWideChar(CP_ACP,0,s.data(),(int)s.size(),NULL,0);
  std::wstring w(n,0);
  MultiByteToWideChar(CP_ACP,0,s.data(),(int)s.size(),&w[0],n);
  return w;
}
static bool writeDocx(const std::wstring& path,const std::vector<std::wstring>& paras){
  std::string body;
  for(const auto& p:paras){
    body+="<w:p><w:r><w:t xml:space=\"preserve\">"+wtoUtf8(xmlEsc(p))+"</w:t></w:r></w:p>";
  }
  std::string doc="<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?>"
    "<w:document xmlns:w=\"http://schemas.openxmlformats.org/wordprocessingml/2006/main\">"
    "<w:body>"+body+"<w:sectPr><w:pgSz w:w=\"11906\" w:h=\"16838\"/></w:sectPr></w:body></w:document>";
  zip::Writer z;
  z.add("[Content_Types].xml",
    "<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?>"
    "<Types xmlns=\"http://schemas.openxmlformats.org/package/2006/content-types\">"
    "<Default Extension=\"rels\" ContentType=\"application/vnd.openxmlformats-package.relationships+xml\"/>"
    "<Default Extension=\"xml\" ContentType=\"application/xml\"/>"
    "<Override PartName=\"/word/document.xml\" ContentType=\"application/vnd.openxmlformats-officedocument.wordprocessingml.document.main+xml\"/>"
    "</Types>");
  z.add("_rels/.rels",
    "<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?>"
    "<Relationships xmlns=\"http://schemas.openxmlformats.org/package/2006/relationships\">"
    "<Relationship Id=\"rId1\" Type=\"http://schemas.openxmlformats.org/officeDocument/2006/relationships/officeDocument\" Target=\"word/document.xml\"/>"
    "</Relationships>");
  z.add("word/document.xml",doc);
  std::string out=z.finish();
  return writeBytes(path,out.data(),out.size());
}
static std::string colName(int c){
  std::string s;
  c++;
  while(c>0){ int r=(c-1)%26; s=(char)('A'+r)+s; c=(c-1)/26; }
  return s;
}
static bool writeXlsx(const std::wstring& path,const std::vector<std::vector<std::wstring>>& g){
  std::string rows;
  for(size_t r=0;r<g.size();r++){
    rows+="<row r=\""+std::to_string(r+1)+"\">";
    for(size_t c=0;c<g[r].size();c++){
      if(g[r][c].empty()) continue;
      rows+="<c r=\""+colName((int)c)+std::to_string(r+1)+"\" t=\"inlineStr\"><is><t xml:space=\"preserve\">"+
            wtoUtf8(xmlEsc(g[r][c]))+"</t></is></c>";
    }
    rows+="</row>";
  }
  std::string sheet="<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?>"
    "<worksheet xmlns=\"http://schemas.openxmlformats.org/spreadsheetml/2006/main\">"
    "<sheetData>"+rows+"</sheetData></worksheet>";
  zip::Writer z;
  z.add("[Content_Types].xml",
    "<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?>"
    "<Types xmlns=\"http://schemas.openxmlformats.org/package/2006/content-types\">"
    "<Default Extension=\"rels\" ContentType=\"application/vnd.openxmlformats-package.relationships+xml\"/>"
    "<Default Extension=\"xml\" ContentType=\"application/xml\"/>"
    "<Override PartName=\"/xl/workbook.xml\" ContentType=\"application/vnd.openxmlformats-officedocument.spreadsheetml.sheet.main+xml\"/>"
    "<Override PartName=\"/xl/worksheets/sheet1.xml\" ContentType=\"application/vnd.openxmlformats-officedocument.spreadsheetml.worksheet+xml\"/>"
    "</Types>");
  z.add("_rels/.rels",
    "<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?>"
    "<Relationships xmlns=\"http://schemas.openxmlformats.org/package/2006/relationships\">"
    "<Relationship Id=\"rId1\" Type=\"http://schemas.openxmlformats.org/officeDocument/2006/relationships/officeDocument\" Target=\"xl/workbook.xml\"/>"
    "</Relationships>");
  z.add("xl/workbook.xml",
    "<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?>"
    "<workbook xmlns=\"http://schemas.openxmlformats.org/spreadsheetml/2006/main\" "
    "xmlns:r=\"http://schemas.openxmlformats.org/officeDocument/2006/relationships\">"
    "<sheets><sheet name=\"Sheet1\" sheetId=\"1\" r:id=\"rId1\"/></sheets></workbook>");
  z.add("xl/_rels/workbook.xml.rels",
    "<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?>"
    "<Relationships xmlns=\"http://schemas.openxmlformats.org/package/2006/relationships\">"
    "<Relationship Id=\"rId1\" Type=\"http://schemas.openxmlformats.org/officeDocument/2006/relationships/worksheet\" Target=\"worksheets/sheet1.xml\"/>"
    "</Relationships>");
  z.add("xl/worksheets/sheet1.xml",sheet);
  std::string out=z.finish();
  return writeBytes(path,out.data(),out.size());
}
// ---------- GDI text -> PDF pages ----------
static std::vector<std::wstring> splitOn(const std::wstring& s,wchar_t d){
  std::vector<std::wstring> v; std::wstring cur;
  for(wchar_t c:s){ if(c==d){ v.push_back(cur); cur.clear(); } else cur+=c; }
  v.push_back(cur);
  return v;
}
struct TextPdf{
  int W=1240,H=1754,M=90,LH=34,y=0;
  HDC dc=nullptr; HBITMAP bmp=nullptr; unsigned char* bits=nullptr; HFONT fo=nullptr;
  std::vector<PdfImg> pages;
  bool begin(){
    dc=CreateCompatibleDC(nullptr);
    if(!dc) return false;
    BITMAPINFO bi{};
    bi.bmiHeader.biSize=sizeof(BITMAPINFOHEADER);
    bi.bmiHeader.biWidth=W; bi.bmiHeader.biHeight=-H;
    bi.bmiHeader.biPlanes=1; bi.bmiHeader.biBitCount=32; bi.bmiHeader.biCompression=BI_RGB;
    bmp=CreateDIBSection(dc,&bi,DIB_RGB_COLORS,(void**)&bits,nullptr,0);
    if(!bmp){ DeleteDC(dc); dc=nullptr; return false; }
    SelectObject(dc,bmp);
    fo=CreateFontW(-24,0,0,0,FW_NORMAL,0,0,0,DEFAULT_CHARSET,OUT_OUTLINE_PRECIS,
      CLIP_DEFAULT_PRECIS,CLEARTYPE_QUALITY,DEFAULT_PITCH,L"Segoe UI");
    SelectObject(dc,fo);
    SetTextColor(dc,RGB(0,0,0));
    SetBkMode(dc,TRANSPARENT);
    newPage();
    return true;
  }
  void end(){
    if(fo) DeleteObject(fo);
    if(bmp) DeleteObject(bmp);
    if(dc) DeleteDC(dc);
    fo=nullptr; bmp=nullptr; dc=nullptr;
  }
  void newPage(){ PatBlt(dc,0,0,W,H,WHITENESS); y=M; }
  void flush(){
    std::vector<unsigned char> rgb((size_t)W*H*3);
    for(size_t i=0;i<(size_t)W*H;i++){
      rgb[i*3]=bits[i*4+2]; rgb[i*3+1]=bits[i*4+1]; rgb[i*3+2]=bits[i*4];
    }
    PdfImg p; p.w=W; p.h=H; p.data=encJpg(rgb.data(),W,H,3,85);
    pages.push_back(std::move(p));
  }
  int textW(const std::wstring& s){
    if(s.empty()) return 0;
    SIZE sz{};
    GetTextExtentPoint32W(dc,s.c_str(),(int)s.size(),&sz);
    return sz.cx;
  }
  std::vector<std::wstring> wrap(std::wstring s,int maxW){
    for(auto&c:s) if(c==L'\t') c=L' ';
    s=trim(s);
    std::vector<std::wstring> out;
    std::wstring cur;
    size_t i=0;
    while(i<s.size()){
      size_t j=s.find(L' ',i);
      if(j==std::wstring::npos) j=s.size();
      std::wstring word=s.substr(i,j-i);
      std::wstring cand=cur.empty()?word:cur+L" "+word;
      if(textW(cand)<=maxW) cur=cand;
      else{
        if(!cur.empty()){ out.push_back(cur); cur.clear(); }
        while(!word.empty()&&textW(word)>maxW){
          size_t k=1;
          while(k<word.size()&&textW(word.substr(0,k+1))<=maxW) k++;
          out.push_back(word.substr(0,k));
          word=word.substr(k);
        }
        cur=word;
      }
      i=j+1;
    }
    out.push_back(cur);
    return out;
  }
  void line(const std::wstring& s,int x){
    if(y+LH>H-M){ flush(); newPage(); }
    if(!s.empty()) TextOutW(dc,x,y,s.c_str(),(int)s.size());
    y+=LH;
  }
  void para(const std::wstring& s){
    for(const auto& p:splitOn(s,L'\n'))
      for(const auto& l:wrap(p,W-2*M)) line(l,M);
    y+=8;
  }
  void table(const std::vector<std::vector<std::wstring>>& g){
    if(g.empty()) return;
    size_t cols=0;
    for(const auto& r:g) cols=std::max(cols,r.size());
    if(!cols) return;
    std::vector<int> cw(cols,60);
    size_t lim=std::min(g.size(),(size_t)300);
    for(size_t r=0;r<lim;r++)
      for(size_t c=0;c<g[r].size();c++)
        cw[c]=std::max(cw[c],std::min(textW(g[r][c])+16,340));
    int avail=W-2*M,sum=0;
    for(int w:cw) sum+=w;
    if(sum>avail) for(auto& w:cw) w=std::max(40,(int)((long long)w*avail/sum));
    for(const auto& row:g){
      std::vector<std::vector<std::wstring>> cl(cols);
      int mh=1;
      for(size_t c=0;c<cols;c++){
        cl[c]=wrap(c<row.size()?row[c]:L"",std::max(30,cw[c]-12));
        mh=std::max(mh,(int)cl[c].size());
      }
      int rh=mh*LH+8;
      if(y+rh>H-M){ flush(); newPage(); }
      int x=M;
      for(size_t c=0;c<cols;c++){
        int yy=y;
        for(const auto& l:cl[c]){
          if(!l.empty()) TextOutW(dc,x,yy,l.c_str(),(int)l.size());
          yy+=LH;
        }
        x+=cw[c];
      }
      y+=rh;
    }
  }
  std::string finish(){ flush(); std::string p=buildPdf(pages,0,150); end(); return p; }
};
// ---------- tools ----------
static bool toolImagesToPdf(const Job& j,const std::vector<std::wstring>& files,const std::wstring& dst){
  std::vector<Img> imgs;
  for(const auto& f:files){
    Img im=loadImg(f);
    if(im.px.empty()){ j.log(L"Skipped (unreadable image): "+f); continue; }
    imgs.push_back(std::move(im));
  }
  if(imgs.empty()) return false;
  auto build=[&](const std::vector<Img>& v,int q,bool loss){
    return buildPdf(pdfImgs(v,q,loss),j.pageMode,j.dpi);
  };
  long long target=(long long)j.target;
  std::string pdf;
  if(j.mode==1){
    pdf=build(imgs,0,true);
    if(target>0&&(long long)pdf.size()>target)
      j.log(L"Note: lossless result is "+fmtSize((long long)pdf.size())+L" - target not reachable without quality loss.");
  }else if(target>0){
    std::vector<Img> cur=imgs;
    double sc=1.0;
    bool done=false;
    for(int att=0;att<10&&!done;att++){
      if(j.cancel&&*j.cancel) return false;
      std::string p=build(cur,92,false);
      if((long long)p.size()<=target){ pdf=p; done=true; break; }
      int lo=25,hi=92;
      while(hi-lo>6){
        int mid=(lo+hi)/2;
        p=build(cur,mid,false);
        if((long long)p.size()<=target){ lo=mid; pdf=p; done=true; }
        else hi=mid;
      }
      if(done) break;
      p=build(cur,lo,false);
      if((long long)p.size()<=target){ pdf=p; done=true; break; }
      sc*=0.85;
      cur.clear();
      for(const auto& im:imgs)
        cur.push_back(resizeImg(im,std::max(1,(int)(im.w*sc)),std::max(1,(int)(im.h*sc))));
    }
    if(!done){
      pdf=build(cur,25,false);
      j.log(L"Note: smallest achievable is "+fmtSize((long long)pdf.size())+L" at reduced scale.");
    }
  }else pdf=build(imgs,90,false);
  if(pdf.empty()) return false;
  bool ok=writeBytes(dst,pdf.data(),pdf.size());
  if(ok) j.log(L"Created: "+fileName(dst)+L"  ("+fmtSize((long long)pdf.size())+L")");
  return ok;
}
static bool toolPdfToImages(const Job& j,const std::wstring& file,bool jpg){
  Stage st(file);
  if(!st.ok) return false;
  std::wstring pat=join(st.dir,L"p-%04d.png");
  std::string log;
  if(!runMutool(L"draw -r "+std::to_wstring(j.dpi)+L" -o "+quoteArg(pat)+L" "+quoteArg(st.in),log,j.cancel)){
    j.log(L"Engine said: "+utf8toW(log.substr(0,400)));
    return false;
  }
  auto names=listDir(st.dir);
  int idx=0;
  for(const auto& n:names){
    if(j.cancel&&*j.cancel) break;
    if(n.compare(0,2,L"p-")!=0||!endsWith(n,L".png")) continue;
    idx++;
    wchar_t num[16]; swprintf(num,16,L"%03d",idx);
    std::wstring src=join(st.dir,n);
    std::wstring dst=uniquePath(j.outDir,stem(file)+L" - page "+num+(jpg?L".jpg":L".png"));
    if(!jpg){ MoveFileW(src.c_str(),dst.c_str()); }
    else{
      Img im=loadImg(src);
      if(im.px.empty()) continue;
      auto rgb=flatten(im);
      std::string d=encJpg(rgb.data(),im.w,im.h,90);
      writeBytes(dst,d.data(),d.size());
    }
  }
  j.log(L"Exported "+std::to_wstring(idx)+L" page image(s) from "+fileName(file));
  return idx>0;
}
static bool toolPdfTextBased(const Job& j,const std::wstring& file,int what){
  Stage st(file);
  if(!st.ok) return false;
  std::wstring text;
  if(!pdfText(st,text,j.cancel)) return false;
  auto lines=splitLines(text);
  if(what==0){
    std::wstring dst=uniquePath(j.outDir,stem(file)+L".docx");
    return writeDocx(dst,lines);
  }
  if(what==1){
    std::vector<std::vector<std::wstring>> g;
    for(const auto& ln:lines){
      std::vector<std::wstring> row;
      std::wstring cur;
      for(size_t i=0;i<ln.size();i++){
        if(ln[i]==L'\t'){ row.push_back(trim(cur)); cur.clear(); }
        else if(ln[i]==L' '&&i+1<ln.size()&&ln[i+1]==L' '){
          row.push_back(trim(cur)); cur.clear();
          while(i+1<ln.size()&&ln[i+1]==L' ') i++;
        }else cur+=ln[i];
      }
      row.push_back(trim(cur));
      if(row.size()==1&&row[0].empty()) row.clear();
      g.push_back(row);
    }
    std::wstring dst=uniquePath(j.outDir,stem(file)+L".xlsx");
    return writeXlsx(dst,g);
  }
  std::wstring dst=uniquePath(j.outDir,stem(file)+L".txt");
  std::string u8=wtoUtf8(text);
  std::string bom="\xEF\xBB\xBF";
  return writeBytes(dst,bom.data(),bom.size())&&
         (u8.empty()||writeBytes(dst,u8.data(),u8.size()))?true:false;
}
static bool writeFileAppend(const std::wstring& p,const std::string& d){
  FILE* f=_wfopen(p.c_str(),L"ab");
  if(!f) return false;
  fwrite(d.data(),1,d.size(),f);
  fclose(f);
  return true;
}
static bool toolCompressPdf(const Job& j,const std::wstring& file){
  long long target=(long long)j.target;
  Stage st(file);
  if(!st.ok) return false;
  std::wstring dst=uniquePath(j.outDir,stem(file)+L" - compressed.pdf");
  long long orig=fileSize(file);
  std::wstring clean=join(st.dir,L"clean.pdf");
  std::string log;
  bool cleanOk=runMutool(L"clean -gggg -z "+quoteArg(st.in)+L" "+quoteArg(clean),log,j.cancel);
  if(cleanOk&&(j.mode==1||target<=0||(long long)fileSize(clean)<=target)){
    MoveFileW(clean.c_str(),dst.c_str());
    j.log(fileName(file)+L": "+fmtSize(orig)+L" -> "+fmtSize(fileSize(dst))+L" (lossless optimize)");
    return true;
  }
  if(j.mode==1){
    j.log(L"Note: lossless optimize could not reach the target; kept lossless result.");
    return false;
  }
  const int dpis[]={150,120,96,72};
  const int qs[]={78,60,45,32};
  long long best=LLONG_MAX;
  std::string bestPdf;
  for(int dpi:dpis){
    if(j.cancel&&*j.cancel) return false;
    for(const auto& n:listDir(st.dir))
      if(n.compare(0,2,L"r-")==0) DeleteFileW(join(st.dir,n).c_str());
    std::wstring pat=join(st.dir,L"r-%04d.png");
    if(!runMutool(L"draw -r "+std::to_wstring(dpi)+L" -o "+quoteArg(pat)+L" "+quoteArg(st.in),log,j.cancel))
      return false;
    std::vector<std::wstring> pages;
    for(const auto& n:listDir(st.dir))
      if(n.compare(0,2,L"r-")==0&&endsWith(n,L".png")) pages.push_back(join(st.dir,n));
    if(pages.empty()) return false;
    for(int q:qs){
      if(j.cancel&&*j.cancel) return false;
      std::vector<PdfImg> imgs;
      for(const auto& p:pages){
        Img im=loadImg(p);
        if(im.px.empty()) continue;
        auto rgb=flatten(im);
        PdfImg pi; pi.w=im.w; pi.h=im.h;
        pi.data=encJpg(rgb.data(),im.w,im.h,q);
        imgs.push_back(std::move(pi));
      }
      std::string pdf=buildPdf(imgs,0,dpi);
      if(pdf.empty()) continue;
      if((long long)pdf.size()<best){ best=(long long)pdf.size(); bestPdf=pdf; }
      if((long long)pdf.size()<=target){
        writeBytes(dst,pdf.data(),pdf.size());
        j.log(fileName(file)+L": "+fmtSize(orig)+L" -> "+fmtSize(best)+L" ("+std::to_wstring(dpi)+L" DPI, quality "+std::to_wstring(q)+L", pages rasterized)");
        return true;
      }
    }
  }
  if(!bestPdf.empty()){
    writeBytes(dst,bestPdf.data(),bestPdf.size());
    j.log(L"Note: target not reachable; smallest result "+fmtSize(best)+L" was saved.");
    return true;
  }
  return false;
}
static bool toolMerge(const Job& j){
  std::wstring dir=makeTempDir();
  if(dir.empty()) return false;
  std::wstring args=L"merge -o "+quoteArg(join(dir,L"out.pdf"));
  int k=0;
  for(const auto& f:j.files){
    std::wstring in=join(dir,L"in"+std::to_wstring(k++)+L".pdf");
    if(!CopyFileW(f.c_str(),in.c_str(),FALSE)){ j.log(L"Cannot read: "+f); continue; }
    args+=L" "+quoteArg(in);
  }
  std::string log;
  bool ok=runMutool(args,log,j.cancel);
  if(ok){
    std::wstring dst=uniquePath(j.outDir,L"Merged.pdf");
    ok=MoveFileW(join(dir,L"out.pdf").c_str(),dst.c_str())!=0;
    if(ok) j.log(L"Created: "+fileName(dst));
  }else j.log(L"Engine said: "+utf8toW(log.substr(0,400)));
  removeDirTree(dir);
  return ok;
}
static bool toolSplit(const Job& j,const std::wstring& file){
  Stage st(file);
  if(!st.ok) return false;
  int n=pageCount(st.in,j.cancel);
  if(n<=0) return false;
  int okc=0;
  for(int i=1;i<=n;i++){
    if(j.cancel&&*j.cancel) break;
    wchar_t num[16]; swprintf(num,16,L"%03d",i);
    std::wstring o=join(st.dir,L"s.pdf");
    std::string log;
    if(runMutool(L"merge -o "+quoteArg(o)+L" "+quoteArg(st.in)+L" "+std::to_wstring(i),log,j.cancel)){
      std::wstring dst=uniquePath(j.outDir,stem(file)+L" - page "+num+L".pdf");
      if(MoveFileW(o.c_str(),dst.c_str())) okc++;
    }
    if(j.progress) j.progress((int)(1000.0*i/n));
  }
  j.log(L"Split "+fileName(file)+L" into "+std::to_wstring(okc)+L" file(s).");
  return okc>0;
}
static bool toolExtract(const Job& j,const std::wstring& file){
  std::wstring r=j.ranges;
  if(r.empty()) return false;
  for(wchar_t c:r)
    if(!((c>=L'0'&&c<=L'9')||c==L','||c==L'-'||c==L' '||c==L'N'||c==L'n')){
      j.log(L"Invalid page range: "+r);
      return false;
    }
  Stage st(file);
  if(!st.ok) return false;
  std::wstring o=join(st.dir,L"x.pdf");
  std::string log;
  if(!runMutool(L"merge -o "+quoteArg(o)+L" "+quoteArg(st.in)+L" "+r,log,j.cancel)){
    j.log(L"Engine said: "+utf8toW(log.substr(0,400)));
    return false;
  }
  std::wstring dst=uniquePath(j.outDir,stem(file)+L" - pages.pdf");
  return MoveFileW(o.c_str(),dst.c_str())!=0;
}
static bool toolRotate(const Job& j,const std::wstring& file){
  Stage st(file);
  if(!st.ok) return false;
  std::wstring o=join(st.dir,L"rot.pdf");
  std::wstring js=join(st.dir,L"rot.js");
  std::string s=
    "var doc=new PDFDocument(\""+jsPath(st.in)+"\");"
    "var n=doc.countPages();"
    "for(var i=0;i<n;i++){var p=doc.loadPage(i);var ob=p.getObject();"
    "var r=ob.get(\"Rotate\");if(typeof r!=\"number\")r=0;"
    "var nr=(r+"+std::to_string(j.angle)+")%360;if(nr<0)nr+=360;"
    "ob.put(\"Rotate\",nr);}"
    "doc.save(\""+jsPath(o)+"\",\"\");";
  writeBytes(js,s.data(),s.size());
  std::string log;
  if(!runMutool(L"run "+quoteArg(js),log,j.cancel)||!fileExists(o)){
    j.log(L"Engine said: "+utf8toW(log.substr(0,400)));
    return false;
  }
  std::wstring dst=uniquePath(j.outDir,stem(file)+L" - rotated.pdf");
  return MoveFileW(o.c_str(),dst.c_str())!=0;
}
static bool toolCompressImage(const Job& j,const std::wstring& file){
  long long target=(long long)j.target;
  long long orig=fileSize(file);
  std::wstring ext=lower(file).substr(file.rfind(L'.')+1);
  if(target>0&&orig>0&&orig<=target){
    std::wstring dst=uniquePath(j.outDir,fileName(file));
    CopyFileW(file.c_str(),dst.c_str(),FALSE);
    j.log(fileName(file)+L": already under target - copied untouched (zero quality loss).");
    return true;
  }
  Img im=loadImg(file);
  if(im.px.empty()) return false;
  if(j.mode==1||target<=0){
    std::string png=encPng(im.px.data(),im.w,im.h,4);
    std::wstring dst;
    if(orig>0&&orig<(long long)png.size()){
      dst=uniquePath(j.outDir,fileName(file));
      CopyFileW(file.c_str(),dst.c_str(),FALSE);
    }else{
      dst=uniquePath(j.outDir,stem(file)+L".png");
      writeBytes(dst,png.data(),png.size());
    }
    if(target>0&&fileSize(dst)>target)
      j.log(L"Note: "+fileName(file)+L" lossless result "+fmtSize(fileSize(dst))+L" exceeds target (kept lossless).");
    else
      j.log(fileName(file)+L": "+fmtSize(orig)+L" -> "+fmtSize(fileSize(dst))+L" (lossless)");
    return true;
  }
  Img cur=im;
  double sc=1.0;
  std::string best;
  for(int att=0;att<14;att++){
    if(j.cancel&&*j.cancel) return false;
    auto rgb=flatten(cur);
    int lo=20,hi=95;
    std::string p=encJpg(rgb.data(),cur.w,cur.h,hi);
    if((long long)p.size()<=target){ best=p; break; }
    while(hi-lo>5){
      int mid=(lo+hi)/2;
      p=encJpg(rgb.data(),cur.w,cur.h,mid);
      if((long long)p.size()<=target){ lo=mid; best=p; }
      else hi=mid;
    }
    if(!best.empty()) break;
    p=encJpg(rgb.data(),cur.w,cur.h,lo);
    if((long long)p.size()<=target){ best=p; break; }
    sc*=0.85;
    cur=resizeImg(im,std::max(1,(int)(im.w*sc)),std::max(1,(int)(im.h*sc)));
  }
  if(best.empty()){
    auto rgb=flatten(cur);
    best=encJpg(rgb.data(),cur.w,cur.h,20);
    j.log(L"Note: "+fileName(file)+L" smallest achievable "+fmtSize((long long)best.size())+L".");
  }
  std::wstring dst=uniquePath(j.outDir,stem(file)+L".jpg");
  bool ok=writeBytes(dst,best.data(),best.size());
  if(ok) j.log(fileName(file)+L": "+fmtSize(orig)+L" -> "+fmtSize((long long)best.size()));
  return ok;
}
static bool toolResizeImage(const Job& j,const std::wstring& file){
  int maxSide=(int)j.target;
  if(maxSide<=0) maxSide=1920;
  Img im=loadImg(file);
  if(im.px.empty()) return false;
  int mx=std::max(im.w,im.h);
  if(mx<=maxSide){
    std::wstring dst=uniquePath(j.outDir,fileName(file));
    CopyFileW(file.c_str(),dst.c_str(),FALSE);
    j.log(fileName(file)+L": already small enough - copied untouched.");
    return true;
  }
  double s=(double)maxSide/mx;
  Img o=resizeImg(im,std::max(1,(int)(im.w*s)),std::max(1,(int)(im.h*s)));
  std::wstring lf=lower(file);
  std::wstring dst;
  std::string data;
  if(endsWith(lf,L".png")){
    dst=uniquePath(j.outDir,stem(file)+L".png");
    data=encPng(o.px.data(),o.w,o.h,4);
  }else{
    dst=uniquePath(j.outDir,stem(file)+L".jpg");
    auto rgb=flatten(o);
    data=encJpg(rgb.data(),o.w,o.h,92);
  }
  bool ok=writeBytes(dst,data.data(),data.size());
  if(ok) j.log(fileName(file)+L": resized to "+std::to_wstring(o.w)+L"x"+std::to_wstring(o.h));
  return ok;
}
static bool toolConvertImage(const Job& j,const std::wstring& file){
  Img im=loadImg(file);
  if(im.px.empty()) return false;
  std::wstring dst;
  std::string data;
  if(j.fmt==1){ dst=uniquePath(j.outDir,stem(file)+L".png"); data=encPng(im.px.data(),im.w,im.h,4); }
  else if(j.fmt==2){
    dst=uniquePath(j.outDir,stem(file)+L".bmp");
    auto rgb=flatten(im);
    stbi_write_bmp_to_func(wcb,&data,im.w,im.h,3,rgb.data());
  }else{
    dst=uniquePath(j.outDir,stem(file)+L".jpg");
    auto rgb=flatten(im);
    data=encJpg(rgb.data(),im.w,im.h,92);
  }
  return writeBytes(dst,data.data(),data.size());
}
static bool toolOffice(const Job& j,const std::wstring& file,int what){
  std::string bytes;
  if(!readBytes(file,bytes)) return false;
  if(what==0||what==1){
    auto paras=docxParagraphs(bytes);
    if(paras.empty()){ j.log(L"No text found in "+fileName(file)); return false; }
    if(what==0){
      TextPdf tp;
      if(!tp.begin()) return false;
      for(const auto& p:paras){ if(j.cancel&&*j.cancel){ tp.end(); return false; } tp.para(p); }
      std::string pdf=tp.finish();
      std::wstring dst=uniquePath(j.outDir,stem(file)+L".pdf");
      return writeBytes(dst,pdf.data(),pdf.size());
    }
    std::wstring text;
    for(const auto& p:paras){ text+=p; text+=L"\r\n"; }
    std::wstring dst=uniquePath(j.outDir,stem(file)+L".txt");
    std::string u8="\xEF\xBB\xBF"+wtoUtf8(text);
    return writeBytes(dst,u8.data(),u8.size());
  }
  auto g=xlsxGrid(bytes);
  if(g.empty()){ j.log(L"No sheet data found in "+fileName(file)); return false; }
  if(what==2){
    TextPdf tp;
    if(!tp.begin()) return false;
    tp.table(g);
    std::string pdf=tp.finish();
    std::wstring dst=uniquePath(j.outDir,stem(file)+L".pdf");
    return writeBytes(dst,pdf.data(),pdf.size());
  }
  std::string csv="\xEF\xBB\xBF";
  for(const auto& row:g){
    for(size_t c=0;c<row.size();c++){
      if(c) csv+=",";
      std::string cell=wtoUtf8(row[c]);
      std::string q="\"";
      for(char ch:cell){ if(ch=='"') q+="\""; q+=ch; }
      q+="\"";
      csv+=q;
    }
    csv+="\r\n";
  }
  std::wstring dst=uniquePath(j.outDir,stem(file)+L".csv");
  return writeBytes(dst,csv.data(),csv.size());
}
static bool toolTxtToPdf(const Job& j,const std::wstring& file){
  std::string b;
  if(!readBytes(file,b)) return false;
  std::wstring text=readTextSmart(b);
  TextPdf tp;
  if(!tp.begin()) return false;
  for(const auto& ln:splitLines(text)){
    if(j.cancel&&*j.cancel){ tp.end(); return false; }
    if(trim(ln).empty()) tp.line(L"",tp.M);
    else tp.para(ln);
  }
  std::string pdf=tp.finish();
  std::wstring dst=uniquePath(j.outDir,stem(file)+L".pdf");
  return writeBytes(dst,pdf.data(),pdf.size());
}
bool runJob(const Job& j,std::wstring& summary){
  if(!ensureDir(j.outDir)){ summary=L"Cannot create output folder."; return false; }
  if(j.log) j.log(L"Output folder: "+j.outDir);
  int ok=0,fail=0;
  auto prog=[&](double f){ if(j.progress) j.progress((int)(f*1000)); };
  if(j.tool==8){
    prog(0.05);
    if(toolMerge(j)) ok=1; else fail=1;
    prog(1.0);
  }else{
    int n=(int)j.files.size();
    for(int i=0;i<n;i++){
      if(j.cancel&&*j.cancel) break;
      const auto& f=j.files[i];
      if(j.log) j.log(L"["+std::to_wstring(i+1)+L"/"+std::to_wstring(n)+L"] "+fileName(f));
      bool r=false;
      switch(j.tool){
        case 0: r=toolImagesToPdf(j,{f},uniquePath(j.outDir,stem(f)+L".pdf")); break;
        case 1: r=toolImagesToPdf(j,{f},uniquePath(j.outDir,stem(f)+L".pdf")); break;
        case 2: r=toolPdfToImages(j,f,false); break;
        case 3: r=toolPdfToImages(j,f,true); break;
        case 4: r=toolPdfTextBased(j,f,0); break;
        case 5: r=toolPdfTextBased(j,f,1); break;
        case 6: r=toolPdfTextBased(j,f,2); break;
        case 7: r=toolCompressPdf(j,f); break;
        case 9: r=toolSplit(j,f); break;
        case 10: r=toolExtract(j,f); break;
        case 11: r=toolRotate(j,f); break;
        case 12: r=toolCompressImage(j,f); break;
        case 13: r=toolResizeImage(j,f); break;
        case 14: r=toolConvertImage(j,f); break;
        case 15: r=toolOffice(j,f,0); break;
        case 16: r=toolOffice(j,f,1); break;
        case 17: r=toolOffice(j,f,2); break;
        case 18: r=toolOffice(j,f,3); break;
        case 19: r=toolTxtToPdf(j,f); break;
      }
      if(r) ok++; else{ fail++; if(j.log) j.log(L"FAILED: "+fileName(f)); }
      prog((double)(i+1)/n);
    }
  }
  bool cancelled=(j.cancel&&*j.cancel);
  summary=L"Finished: "+std::to_wstring(ok)+L" ok, "+std::to_wstring(fail)+L" failed."+
          (cancelled?L" (cancelled)":L"")+L"  Output: "+j.outDir;
  return fail==0&&ok>0&&!cancelled;
}
}
