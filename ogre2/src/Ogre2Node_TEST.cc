/*
 * Copyright (C) 2026 Open Source Robotics Foundation
 *
 * Licensed under the Apache License, Version 2.0 (the "License");
 * you may not use this file except in compliance with the License.
 * You may obtain a copy of the License at
 *
 *     http://www.apache.org/licenses/LICENSE-2.0
 *
 * Unless required by applicable law or agreed to in writing, software
 * distributed under the License is distributed on an "AS IS" BASIS,
 * WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
 * See the License for the specific language governing permissions and
 * limitations under the License.
 *
 */

#include <gtest/gtest.h>

#include <cmath>
#include <limits>

#include <gz/utils/ExtraTestMacros.hh>

#include "gz/rendering/Camera.hh"
#include "gz/rendering/RenderEngine.hh"
#include "gz/rendering/RenderingIface.hh"
#include "gz/rendering/Scene.hh"
#include "gz/rendering/Visual.hh"

#ifdef _MSC_VER
  #pragma warning(push, 0)
#endif
#include <OgrePrerequisites.h>
#ifdef _MSC_VER
  #pragma warning(pop)
#endif

using namespace gz;
using namespace rendering;

/////////////////////////////////////////////////
/// \brief Setting non-finite or Ogre::Real-overflowing transforms on an
/// Ogre2 node must be rejected rather than narrowing to +/-infinity or NaN
/// and crashing Ogre::Node::updateAllTransforms during rendering.
/// Linux only: on macOS the loaded engine plugin is a separate copy of the
/// ogre2 library this test links to, and adding items to the scene fails.
TEST(Ogre2Node,
     GZ_UTILS_TEST_ENABLED_ONLY_ON_LINUX(RejectNonFiniteAndOverflowTransforms))
{
  RenderEngine *engine = rendering::engine("ogre2");
  if (!engine)
    GTEST_SKIP() << "ogre2 engine is not available";

  ScenePtr scene = engine->CreateScene("scene");
  ASSERT_NE(nullptr, scene);

  VisualPtr box = scene->CreateVisual("box");
  ASSERT_NE(nullptr, box);
  box->AddGeometry(scene->CreateBox());

  const math::Vector3d validScale(2, 3, 4);
  const math::Pose3d validPose(1, 2, 3, 0.1, 0.2, 0.3);
  box->SetLocalScale(validScale);
  box->SetLocalPose(validPose);
  scene->RootVisual()->AddChild(box);

  CameraPtr camera = scene->CreateCamera("camera");
  ASSERT_NE(nullptr, camera);
  camera->SetImageWidth(32);
  camera->SetImageHeight(32);
  camera->SetLocalPosition(0, 0, 5);
  scene->RootVisual()->AddChild(camera);

  // Non-finite scales
  box->SetLocalScale(math::Vector3d(NAN, 1, 1));
  EXPECT_EQ(validScale, box->LocalScale());
  box->SetLocalScale(math::Vector3d(math::INF_D, 1, 1));
  EXPECT_EQ(validScale, box->LocalScale());
  box->SetLocalScale(math::Vector3d(-math::INF_D, 1, 1));
  EXPECT_EQ(validScale, box->LocalScale());

  // Values finite in double that overflow Ogre::Real (float) to +/-infinity
  constexpr double kMaxReal =
      static_cast<double>(std::numeric_limits<Ogre::Real>::max());
  if (kMaxReal < std::numeric_limits<double>::max())
  {
    const double overflow = 1e308;

    box->SetLocalScale(math::Vector3d(overflow, overflow, overflow));
    EXPECT_EQ(validScale, box->LocalScale());
    EXPECT_EQ(validPose, box->LocalPose());

    box->SetLocalScale(math::Vector3d(-overflow, 1, 1));
    EXPECT_EQ(validScale, box->LocalScale());

    box->SetWorldScale(math::Vector3d(overflow, overflow, overflow));
    EXPECT_EQ(validScale, box->LocalScale());

    box->Scale(overflow);
    EXPECT_EQ(validScale, box->LocalScale());

    box->SetLocalPosition(math::Vector3d(overflow, overflow, overflow));
    EXPECT_EQ(validPose, box->LocalPose());

    // 1e100 stays finite in double during quaternion arithmetic but overflows
    // float in Ogre::Node::setOrientation -> normalise() -> NaN.
    box->SetLocalRotation(math::Quaterniond(1e100, 0, 0, 0));
    EXPECT_EQ(validPose, box->LocalPose());

    // SetLocalPose must reject atomically when either component overflows.
    box->SetLocalPose(math::Pose3d(
        math::Vector3d(overflow, 0, 0),
        math::Quaterniond(0, 0, 1.57)));
    EXPECT_EQ(validPose, box->LocalPose());

    box->SetLocalPose(math::Pose3d(
        math::Vector3d(9, 8, 7),
        math::Quaterniond(1e100, 0, 0, 0)));
    EXPECT_EQ(validPose, box->LocalPose());
  }

  // Rendering after rejected updates must succeed without crashing Ogre2.
  camera->Update();
  EXPECT_EQ(validScale, box->LocalScale());
  EXPECT_EQ(validPose, box->LocalPose());

  engine->DestroyScene(scene);
  box.reset();
  camera.reset();
  scene.reset();
  unloadEngine(engine->Name());
}
