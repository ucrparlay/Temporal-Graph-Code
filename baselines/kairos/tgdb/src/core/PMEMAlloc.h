#ifndef CORE_PMEM_ALLOC_H_
#define CORE_PMEM_ALLOC_H_

// libmemkind
#include <memkind.h>

#include <iostream>

namespace core {

const size_t kPMEMMaxFileSizeBytes =
    (size_t)256 * 1024 * 1024 * 1024;  // 256 GiB

// NOTE: make sure to symlink to the appropriate directory. E.g.,
//
//  $ sudo ln -s /mnt/pmem0/tgdb /pmem/tgdb   # Intel SDP and STG boxes
//  $ sudo ln -s /tmp /pmem/tgdb              # boxes with no PMEM
const char kPMEMPath[64] = "/pmem/tgdb";

class PMEMAlloc {
 private:
  // The PMEM memkind struct used for allocations.
  struct memkind* pmem_kind_;

  // From libmemkind.
  void PrintErrorMessage(int err) {
    char error_message[MEMKIND_ERROR_MESSAGE_SIZE];
    memkind_error_message(err, error_message, MEMKIND_ERROR_MESSAGE_SIZE);
    fprintf(stderr, "%s\n", error_message);
  }

 public:
  PMEMAlloc() : pmem_kind_(NULL) {}

  // Caller is responsible for freeing allocated resources.
  ~PMEMAlloc() {
    if (pmem_kind_ != NULL) {
      int err = memkind_destroy_kind(pmem_kind_);
      if (err) {
        PrintErrorMessage(err);
      }
    }
  }

  // Returns true if successful. Caller is responsible for handling errors.
  bool Init() {
    // Expands symbolic link. Max path length of 1024 comes from memkind via its
    // dependence on jemalloc_internal_decls.h limit
    char path[1024] = "/tmp";
    if (realpath(kPMEMPath, path) == NULL) {
      std::cerr << kPMEMPath << " is not a valid path.\n";
      return false;
    }

    std::cerr << "Initializing PMEM file under directory " << path << "..."
              << std::endl;

    int status = memkind_check_dax_path(path);
    if (!status) {
      std::cerr << path << " is on DAX-enabled file system.\n";
    } else {
      std::cerr << "WARNING: " << path
                << " is NOT on DAX-enabled file system. CANNOT use PMEM!\n";
      return false;
    }

    int err = memkind_create_pmem(path, kPMEMMaxFileSizeBytes, &pmem_kind_);
    if (err) {
      std::cerr << "Could NOT create DAX PMEM file on path " << path
                << std::endl;
      return false;
    }

    return true;
  }

  // Caller is responsible for handling errors, as well as ensuring that
  // PMEMAlloc has been properly initialized.
  template <typename E>
  E* Allocate(size_t num_items) {
    return (E*)memkind_malloc(pmem_kind_, num_items * sizeof(E));
  }

  void Free(void* ptr) { memkind_free(pmem_kind_, ptr); }
};

// Used for raw pointer dynamic memory allocation onto PMEM.
// See DRAM equivalent "newA" in:
//
// "pbbs/common/utils.h"
// "ligra/utils.h"
//
// Usage:
//
// char* vec = PMEM_newA(char, 10);
// PMEM_free(vec);
//
// For memkind allocation types (e.g., MEMKIND_DEFAULT, used here), see:
// http://memkind.github.io/memkind/man_pages/memkindallocator.html
//
#define PMEM_newA(__E, __n) \
  (__E*)memkind_malloc(MEMKIND_DEFAULT, (__n) * sizeof(__E))

#define PMEM_free(__E) memkind_free(MEMKIND_DEFAULT, __E)

}  // namespace core

#endif  // CORE_PMEM_ALLOC_H_
