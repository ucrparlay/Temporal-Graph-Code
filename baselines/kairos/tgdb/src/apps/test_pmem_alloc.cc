#include <cassert>
#include <iostream>
#include <map>
#include <scoped_allocator>
#include <string>

#include "pmem_allocator.h"

int main() {
  // NOTE: Size here is actually important. E.g., we'll get a runtime_error
  // -13 if instead we allocate only 1024 * 1024.
  size_t pmem_max_size = 1024 * 1024 * 256;

  // Intel SDP box has more Optane:
  // size_t pmem_max_size = 1024 * 1024 * 1024;

  typedef std::basic_string<char, std::char_traits<char>,
                            libmemkind::pmem::allocator<char>>
      pmem_string;
  typedef int key_t;
  typedef pmem_string value_t;
  typedef libmemkind::pmem::allocator<std::pair<const key_t, value_t>>
      allocator_t;
  typedef std::map<key_t, value_t, std::less<key_t>,
                   std::scoped_allocator_adaptor<allocator_t>>
      map_t;

  // Intel STG box:
  allocator_t allocator("/mnt/pmem0/tgdb", pmem_max_size);

  // Intel SDP box:
  // allocator_t allocator("/mnt/pmem0", pmem_max_size);

  value_t source_str1("Lorem ipsum dolor ", allocator);
  value_t source_str2("sit amet consectetuer adipiscing elit", allocator);

  map_t target_map{std::scoped_allocator_adaptor<allocator_t>(allocator)};

  target_map[key_t(165)] = source_str1;
  assert(target_map[key_t(165)] == source_str1);
  target_map[key_t(165)] = source_str2;
  assert(target_map[key_t(165)] == source_str2);

  std::cout << "successful!" << std::endl;

  return 0;
}
