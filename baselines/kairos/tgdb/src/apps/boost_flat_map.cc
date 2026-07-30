#include <boost/container/flat_map.hpp>
#include <iostream>
#include <string>

int main() {
  boost::container::flat_map<std::string, int> map;

  map.insert(std::make_pair(std::string("Ram"), 0));  // using insert()
  map.emplace("Raghav", 0);                           // using emplace()
  map["Singh"] = 2;  // using direct insertion operator
  map["John"] = 4;
  map.insert(
      std::make_pair(std::string("Ram"), 0));  // Duplicate value neglected

  std::cout << "Max no of elements that can be inserted: " << map.max_size()
            << std::endl;
  std::cout << "No of elements present: " << map.size() << std::endl;
  std::cout << "\nThe elements present: " << std::endl;

  for (boost::container::flat_map<std::string, int>::iterator it = map.begin();
       it != map.end(); it++)
    std::cout << "Key:" << it->first << " ,value: " << it->second << '\n';
  std::cout << std::endl;
  std::string i = "Ram";
  map.find(i) != map.end() ? std::cout << i << " is present\n"
                           : std::cout << i << " is not present\n";

  map.erase("John");
  auto it = map.find("John");
  std::cout << "The index of John is " << map.index_of(it) << std::endl;
  std::cout << "\nAfter erasing John, the elements are " << std::endl;
  for (boost::container::flat_map<std::string, int>::iterator it = map.begin();
       it != map.end(); it++)
    std::cout << "Key:" << it->first << " ,value: " << it->second << "\n";
  std::cout << std::endl;

  std::cout << "The element at the third position is\n";
  it = map.nth(2);
  std::cout << "Key:" << it->first << " ,value: " << it->second << '\n';
}
