#pragma once
#include <string>
#include <vector>
#include <cstdint>
namespace zip {
class Reader{
public:
  bool open(const std::string& data);
  bool get(const std::string& name,std::string& out) const;
  std::vector<std::string> names() const;
private:
  struct E{ std::string name; uint32_t method,csize,usize,lho; };
  std::string d; std::vector<E> es;
};
class Writer{
public:
  void add(const std::string& name,const std::string& data);
  std::string finish();
private:
  struct E{ std::string n; uint32_t crc,size,off; };
  std::string buf; std::vector<E> es;
};
}
