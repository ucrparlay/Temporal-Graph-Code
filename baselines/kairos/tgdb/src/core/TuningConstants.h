#ifndef CORE_TUNING_CONSTANTS_H_
#define CORE_TUNING_CONSTANTS_H_

namespace core {

// Default granularity of work for cilk_spawn calls.
const size_t kTuningGrainSize = 1000;

}  // namespace core

#endif  // CORE_TUNING_CONSTANTS_H_
