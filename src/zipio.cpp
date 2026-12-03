#include "zipio.hpp"
#include <windows.h>
#include <cstring>
extern "C"{ #include "puff.h" }
namespace zip {
static uint32_t rd32(const std::string& s,size_t o){
  return (uint32_t)(unsigned char)s[o]|((uint32_t)(unsigned char)s[o+1]<<8)|
         ((uint32_t)(unsigned char)s[o+2]<<16)|((uint32_t)(unsigned char)s[o+3]<<24);
}
static uint16_t rd16(const std::string& s,size_t o){
  return (uint16_t)((unsigned char)s[o]|((unsigned char)s[o+1]<<8));
}
static void p16(std::string& s,uint16_t v){ s+=(char)(v&255); s+=(char)(v>>8); }
static void p32(std::string& s,uint32_t v){ for(int i=0;i<4;i++) s+=(char)((v>>(8*i))&255); }
static uint32_t crc32(const void* data,size_t n){
  static uint32_t t[256]; static bool init=false;
  if(!init){
    for(uint32_t i=0;i<256;i++){
      uint32_t c=i;
      for(int k=0;k<8;k++) c=(c&1)?(0xEDB88320u^(c>>1)):(c>>1);
      t[i]=c;
    }
    init=true;
  }
  uint32_t c=0xFFFFFFFFu;
  const unsigned char* p=(const unsigned char*)data;
  for(size_t i=0;i<n;i++) c=t[(c^p[i])&255]^(c>>8);
  return c^0xFFFFFFFFu;
}
bool Reader::open(const std::string& data){
  d=data; es.clear();
  if(d.size()<22) return false;
  size_t end=std::string::npos;
  size_t lo=d.size()>22+65536?d.size()-22-65536:0;
  for(size_t i=d.size()-22;;i--){
    if(rd32(d,i)==0x06054b50){ end=i; break; }
    if(i==lo) break;
  }
  if(end==std::string::npos) return false;
  uint16_t n=rd16(d,end+10);
  uint32_t off=rd32(d,end+16);
  size_t p=off;
  for(uint16_t i=0;i<n;i++){
    if(p+46>d.size()||rd32(d,p)!=0x02014b50) return false;
    E e;
    e.method=rd16(d,p+10); e.csize=rd32(d,p+20); e.usize=rd32(d,p+24);
    uint16_t nl=rd16(d,p+28),el=rd16(d,p+30),cl=rd16(d,p+32);
    e.lho=rd32(d,p+42);
    if(p+46+nl>d.size()) return false;
    e.name=d.substr(p+46,nl);
    es.push_back(e);
    p+=46+nl+el+cl;
  }
  return true;
}
bool Reader::get(const std::string& name,std::string& out) const{
  for(const auto& e:es){
    if(e.name!=name) continue;
    size_t lh=e.lho;
    if(lh+30>d.size()||rd32(d,lh)!=0x04034b50) return false;
    uint16_t nl=rd16(d,lh+26),el=rd16(d,lh+28);
    size_t st=lh+30+nl+el;
    if(st+e.csize>d.size()) return false;
    if(e.method==0){ out=d.substr(st,e.csize); return true; }
    if(e.method==8){
      out.resize(e.usize);
      unsigned long dl=e.usize,sl=e.csize;
      int r=puff((unsigned char*)&out[0],&dl,(const unsigned char*)d.data()+st,&sl);
      return r==0&&dl==e.usize;
    }
    return false;
  }
  return false;
}
std::vector<std::string> Reader::names() const{
  std::vector<std::string> v;
  for(const auto& e:es) v.push_back(e.name);
  return v;
}
void Writer::add(const std::string& name,const std::string& data){
  E e; e.n=name; e.crc=crc32(data.data(),data.size());
  e.size=(uint32_t)data.size(); e.off=(uint32_t)buf.size();
  SYSTEMTIME st; GetLocalTime(&st);
  uint16_t dt=(uint16_t)(((st.wYear-1980)<<9)|(st.wMonth<<5)|st.wDay);
  uint16_t tm=(uint16_t)((st.wHour<<11)|(st.wMinute<<5)|(st.wSecond/2));
  p32(buf,0x04034b50); p16(buf,20); p16(buf,0x0800); p16(buf,0);
  p16(buf,tm); p16(buf,dt); p32(buf,e.crc); p32(buf,e.size); p32(buf,e.size);
  p16(buf,(uint16_t)name.size()); p16(buf,0);
  buf+=name; buf+=data;
  es.push_back(e);
}
std::string Writer::finish(){
  SYSTEMTIME st; GetLocalTime(&st);
  uint16_t dt=(uint16_t)(((st.wYear-1980)<<9)|(st.wMonth<<5)|st.wDay);
  uint16_t tm=(uint16_t)((st.wHour<<11)|(st.wMinute<<5)|(st.wSecond/2));
  uint32_t cdOff=(uint32_t)buf.size();
  for(const auto& e:es){
    p32(buf,0x02014b50); p16(buf,20); p16(buf,20); p16(buf,0x0800); p16(buf,0);
    p16(buf,tm); p16(buf,dt); p32(buf,e.crc); p32(buf,e.size); p32(buf,e.size);
    p16(buf,(uint16_t)e.n.size()); p16(buf,0); p16(buf,0); p16(buf,0); p16(buf,0);
    p32(buf,0); p32(buf,e.off);
    buf+=e.n;
  }
  uint32_t cdSize=(uint32_t)buf.size()-cdOff;
  p32(buf,0x06054b50); p16(buf,0); p16(buf,0);
  p16(buf,(uint16_t)es.size()); p16(buf,(uint16_t)es.size());
  p32(buf,cdSize); p32(buf,cdOff); p16(buf,0);
  return buf;
}
}
