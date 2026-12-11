#pragma once

#include "core/math/math.h"

namespace ne {

class TransformComponent;

class CameraController {
public:
  // Look sensitivity is in radians per pixel of mouse movement
  CameraController(float iMoveSpeed = 2.0f, float iLookSensitivity = math::radians(0.1f));

  void update(float iDeltaTime, TransformComponent& ioTransform);

  bool isLooking() const { return mIsLooking; }

  float getMoveSpeed() const { return mMoveSpeed; }
  void setMoveSpeed(float iSpeed) { mMoveSpeed = iSpeed; }

  float getLookSensitivity() const { return mLookSensitivity; }
  void setLookSensitivity(float iSensitivity) { mLookSensitivity = iSensitivity; }

private:
  float mMoveSpeed;
  float mLookSensitivity;

  float mPitch{0.0f};
  float mYaw{0.0f};
  bool mIsLooking{false};
};

} // namespace ne
