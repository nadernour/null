#pragma once

#include "core/assert.h"
#include <algorithm>
#include <cstdint>
#include <vector>

namespace ne {

// Hands out the indices of a fixed-size table: released ones first, then 0, 1, 2, ...
class SlotAllocator {
public:
  explicit SlotAllocator(uint32_t iCapacity) : mCapacity(iCapacity) {}

  uint32_t allocate() {
    NE_ASSERT(!isFull(), "All %u slots are taken", mCapacity);
    if (mReleased.empty()) {
      return mNext++;
    }
    const uint32_t slot = mReleased.back();
    mReleased.pop_back();
    return slot;
  }

  void release(uint32_t iSlot) {
    NE_ASSERT(isAllocated(iSlot), "Slot %u isn't allocated", iSlot);
    mReleased.push_back(iSlot);
  }

  bool isAllocated(uint32_t iSlot) const {
    return iSlot < mNext && std::find(mReleased.begin(), mReleased.end(), iSlot) == mReleased.end();
  }
  uint32_t getAllocatedCount() const { return mNext - static_cast<uint32_t>(mReleased.size()); }
  uint32_t getCapacity() const { return mCapacity; }
  bool isFull() const { return getAllocatedCount() == mCapacity; }

private:
  uint32_t mCapacity = 0;
  uint32_t mNext = 0; // The lowest index never handed out
  std::vector<uint32_t> mReleased;
};

} // namespace ne
