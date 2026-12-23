/*
 * Copyright (C) 2019 Open Source Robotics Foundation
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
#include <array>
#include <string>

#include "CommonRenderingTest.hh"

#include "gz/rendering/GizmoVisual.hh"
#include "gz/rendering/Scene.hh"

using namespace gz;
using namespace rendering;

class GizmoVisualTest : public CommonRenderingTest
{
};

/////////////////////////////////////////////////
TEST_F(GizmoVisualTest, GizmoVisual)
{
  ScenePtr scene = engine->CreateScene("scene");

  // create visual
  GizmoVisualPtr gizmo = scene->CreateGizmoVisual();
  ASSERT_NE(nullptr, gizmo);

  // check initial values
  EXPECT_EQ(TransformMode::TM_NONE, gizmo->Mode());
  EXPECT_EQ(math::Vector3d::Zero, gizmo->ActiveAxis());

  // test setting mode
  gizmo->SetTransformMode(TransformMode::TM_ROTATION);
  EXPECT_EQ(TransformMode::TM_ROTATION, gizmo->Mode());

  // test setting active axis
  gizmo->SetActiveAxis(math::Vector3d::UnitZ);
  EXPECT_EQ(math::Vector3d::UnitZ, gizmo->ActiveAxis());

  // verify all axis visuals exist
  VisualPtr xtrans = gizmo->ChildByAxis(TransformAxis::TA_TRANSLATION_X);
  EXPECT_NE(nullptr, xtrans);
  EXPECT_EQ(TransformAxis::TA_TRANSLATION_X, gizmo->AxisById(xtrans->Id()));

  VisualPtr ytrans = gizmo->ChildByAxis(TransformAxis::TA_TRANSLATION_Y);
  EXPECT_NE(nullptr, ytrans);
  EXPECT_EQ(TransformAxis::TA_TRANSLATION_Y, gizmo->AxisById(ytrans->Id()));

  VisualPtr ztrans = gizmo->ChildByAxis(TransformAxis::TA_TRANSLATION_Z);
  EXPECT_NE(nullptr, ztrans);
  EXPECT_EQ(TransformAxis::TA_TRANSLATION_Z, gizmo->AxisById(ztrans->Id()));

  VisualPtr xrot = gizmo->ChildByAxis(TransformAxis::TA_ROTATION_X);
  EXPECT_NE(nullptr, xrot);
  EXPECT_EQ(TransformAxis::TA_ROTATION_X, gizmo->AxisById(xrot->Id()));

  VisualPtr yrot = gizmo->ChildByAxis(TransformAxis::TA_ROTATION_Y);
  EXPECT_NE(nullptr, yrot);
  EXPECT_EQ(TransformAxis::TA_ROTATION_Y, gizmo->AxisById(yrot->Id()));

  VisualPtr zrot = gizmo->ChildByAxis(TransformAxis::TA_ROTATION_Z);
  EXPECT_NE(nullptr, zrot);
  EXPECT_EQ(TransformAxis::TA_ROTATION_Z, gizmo->AxisById(zrot->Id()));

  VisualPtr xscale = gizmo->ChildByAxis(TransformAxis::TA_SCALE_X);
  EXPECT_NE(nullptr, xscale);
  EXPECT_EQ(TransformAxis::TA_SCALE_X, gizmo->AxisById(xscale->Id()));

  VisualPtr yscale = gizmo->ChildByAxis(TransformAxis::TA_SCALE_Y);
  EXPECT_NE(nullptr, yscale);
  EXPECT_EQ(TransformAxis::TA_SCALE_Y, gizmo->AxisById(yscale->Id()));

  VisualPtr zscale = gizmo->ChildByAxis(TransformAxis::TA_SCALE_Z);
  EXPECT_NE(nullptr, zscale);
  EXPECT_EQ(TransformAxis::TA_SCALE_Z, gizmo->AxisById(zscale->Id()));

  // Clean up
  engine->DestroyScene(scene);
}

/////////////////////////////////////////////////
TEST_F(GizmoVisualTest, Material)
{
  ScenePtr scene = engine->CreateScene("scene");

  // create visual
  GizmoVisualPtr gizmo = scene->CreateGizmoVisual();
  ASSERT_NE(nullptr, gizmo);

  struct ModeAxes
  {
    const char *name;
    TransformMode mode;
    std::array<TransformAxis, 3> axes;
  };

  const std::array<ModeAxes, 3> modes =
  {{
    {
      "translation",
      TransformMode::TM_TRANSLATION,
      {
        TransformAxis::TA_TRANSLATION_X,
        TransformAxis::TA_TRANSLATION_Y,
        TransformAxis::TA_TRANSLATION_Z
      }
    },
    {
      "rotation",
      TransformMode::TM_ROTATION,
      {
        TransformAxis::TA_ROTATION_X,
        TransformAxis::TA_ROTATION_Y,
        TransformAxis::TA_ROTATION_Z
      }
    },
    {
      "scale",
      TransformMode::TM_SCALE,
      {
        TransformAxis::TA_SCALE_X,
        TransformAxis::TA_SCALE_Y,
        TransformAxis::TA_SCALE_Z
      }
    }
  }};

  const std::array<math::Vector3d, 3> axisVectors =
  {
    math::Vector3d::UnitX,
    math::Vector3d::UnitY,
    math::Vector3d::UnitZ
  };

  MaterialPtr sharedActiveMat;

  for (const auto &modeAxes : modes)
  {
    SCOPED_TRACE(modeAxes.name);

    // get all original axis materials
    std::array<VisualPtr, 3> axisVisuals;
    std::array<MaterialPtr, 3> origMats;
    for (size_t i = 0; i < modeAxes.axes.size(); ++i)
    {
      axisVisuals[i] = gizmo->ChildByAxis(modeAxes.axes[i]);
      ASSERT_NE(nullptr, axisVisuals[i]);
      EXPECT_EQ(modeAxes.axes[i], gizmo->AxisById(axisVisuals[i]->Id()));
      origMats[i] = axisVisuals[i]->Material();
      ASSERT_NE(nullptr, origMats[i]);
    }

    // set mode
    gizmo->SetTransformMode(modeAxes.mode);
    EXPECT_EQ(modeAxes.mode, gizmo->Mode());

    // verify that activating each axis highlights only that axis and reuses
    // the same shared active material (AM_ACTIVE) everywhere
    MaterialPtr activeMat;
    for (size_t i = 0; i < axisVectors.size(); ++i)
    {
      gizmo->SetActiveAxis(axisVectors[i]);
      EXPECT_EQ(axisVectors[i], gizmo->ActiveAxis());
      gizmo->PreRender();

      for (size_t j = 0; j < axisVisuals.size(); ++j)
      {
        if (j == i)
        {
          EXPECT_NE(origMats[j], axisVisuals[j]->Material());
          if (!activeMat)
          {
            activeMat = axisVisuals[j]->Material();
            if (sharedActiveMat)
              EXPECT_EQ(sharedActiveMat, activeMat);
            else
              sharedActiveMat = activeMat;
          }
          else
          {
            EXPECT_EQ(activeMat, axisVisuals[j]->Material());
          }
        }
        else
        {
          EXPECT_EQ(origMats[j], axisVisuals[j]->Material());
        }
      }
    }

    // test hovered axis material (opaque axis color, distinct from default
    // semi-transparent and active yellow materials) and active precedence
    for (size_t i = 0; i < axisVectors.size(); ++i)
    {
      gizmo->SetActiveAxis(math::Vector3d::Zero);
      gizmo->SetHoveredAxis(axisVectors[i]);
      EXPECT_EQ(axisVectors[i], gizmo->HoveredAxis());
      gizmo->PreRender();

      for (size_t j = 0; j < axisVisuals.size(); ++j)
      {
        if (j == i)
        {
          MaterialPtr hoverMat = axisVisuals[j]->Material();
          EXPECT_NE(origMats[j], hoverMat);
          EXPECT_NE(activeMat, hoverMat);
          EXPECT_LT(hoverMat->Transparency(), origMats[j]->Transparency());
        }
        else
        {
          EXPECT_EQ(origMats[j], axisVisuals[j]->Material());
        }
      }

      // active axis takes precedence over hovered axis
      gizmo->SetActiveAxis(axisVectors[i]);
      gizmo->PreRender();
      for (size_t j = 0; j < axisVisuals.size(); ++j)
      {
        if (j == i)
          EXPECT_EQ(activeMat, axisVisuals[j]->Material());
        else
          EXPECT_EQ(origMats[j], axisVisuals[j]->Material());
      }
    }

    // reset mode and verify all axes now have the original materials
    gizmo->SetTransformMode(TransformMode::TM_NONE);
    EXPECT_EQ(TransformMode::TM_NONE, gizmo->Mode());
    EXPECT_EQ(math::Vector3d::Zero, gizmo->ActiveAxis());
    EXPECT_EQ(math::Vector3d::Zero, gizmo->HoveredAxis());
    gizmo->PreRender();
    for (size_t j = 0; j < axisVisuals.size(); ++j)
      EXPECT_EQ(origMats[j], axisVisuals[j]->Material());
  }

  // Clean up
  engine->DestroyScene(scene);
}

/////////////////////////////////////////////////
TEST_F(GizmoVisualTest, LookAt)
{
  ScenePtr scene = engine->CreateScene("scene");
  // create visual
  GizmoVisualPtr gizmo = scene->CreateGizmoVisual();
  ASSERT_NE(nullptr, gizmo);

  // set to rotation mode
  gizmo->SetTransformMode(TransformMode::TM_ROTATION);
  EXPECT_EQ(TransformMode::TM_ROTATION, gizmo->Mode());

  VisualPtr xrot = gizmo->ChildByAxis(TransformAxis::TA_ROTATION_X);
  ASSERT_NE(nullptr, xrot);
  VisualPtr yrot = gizmo->ChildByAxis(TransformAxis::TA_ROTATION_Y);
  ASSERT_NE(nullptr, yrot);
  VisualPtr zrot = gizmo->ChildByAxis(TransformAxis::TA_ROTATION_Z);
  ASSERT_NE(nullptr, zrot);

  math::Vector3d pos = math::Vector3d::UnitX;
  math::Quaterniond rot;
  gizmo->LookAt(pos, rot);
  auto newX = math::Quaterniond(math::Vector3d::UnitY, GZ_PI / 2);
  auto newY = math::Quaterniond(math::Vector3d::UnitX, GZ_PI / 2);
  auto newZ = math::Quaterniond::Identity;
  EXPECT_EQ(newX.Euler().Abs(), xrot->WorldRotation().Euler().Abs());
  EXPECT_EQ(newY.Euler().Abs(), yrot->WorldRotation().Euler().Abs());
  EXPECT_EQ(newZ.Euler().Abs(), zrot->WorldRotation().Euler().Abs());

  pos = math::Vector3d::UnitY;
  gizmo->LookAt(pos, rot);
  newX = math::Quaterniond(math::Vector3d::UnitZ, GZ_PI / 2) *
         math::Quaterniond(math::Vector3d::UnitX, GZ_PI / 2);
  newY = math::Quaterniond(math::Vector3d::UnitY, GZ_PI / 2) *
         math::Quaterniond(math::Vector3d::UnitX, GZ_PI / 2);
  newZ = math::Quaterniond(math::Vector3d::UnitZ, GZ_PI / 2);
  EXPECT_EQ(newX.Euler().Abs(), xrot->WorldRotation().Euler().Abs());
  EXPECT_EQ(newY.Euler().Abs(), yrot->WorldRotation().Euler().Abs());
  EXPECT_EQ(newZ.Euler().Abs(), zrot->WorldRotation().Euler().Abs());

  pos = math::Vector3d::UnitZ;
  gizmo->LookAt(pos, rot);
  newX = math::Quaterniond(math::Vector3d::UnitY, GZ_PI / 2);
  newY = math::Quaterniond(math::Vector3d::UnitZ, GZ_PI / 2) *
         math::Quaterniond(math::Vector3d::UnitY, GZ_PI / 2);
  newZ = math::Quaterniond::Identity;
  EXPECT_EQ(newX.Euler().Abs(), xrot->WorldRotation().Euler().Abs());
  EXPECT_EQ(newY.Euler().Abs(), yrot->WorldRotation().Euler().Abs());
  EXPECT_EQ(newZ.Euler().Abs(), zrot->WorldRotation().Euler().Abs());

  // Clean up
  engine->DestroyScene(scene);
}
