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

#include <memory>

#include <gz/utils/ExtraTestMacros.hh>

#include "gz/rendering/Camera.hh"
#include "gz/rendering/Image.hh"
#include "gz/rendering/Light.hh"
#include "gz/rendering/Material.hh"
#include "gz/rendering/RenderEngine.hh"
#include "gz/rendering/RenderingIface.hh"
#include "gz/rendering/Scene.hh"
#include "gz/rendering/Visual.hh"
#include "gz/rendering/ogre2/Ogre2Scene.hh"

#ifdef _MSC_VER
  #pragma warning(push, 0)
#endif
#include <OgreSceneManager.h>
#ifdef _MSC_VER
  #pragma warning(pop)
#endif

using namespace gz;
using namespace rendering;

namespace
{
/// \brief Mean red value of the image's centre (where the box is).
double CentreRed(CameraPtr _camera)
{
  Image image = _camera->CreateImage();
  _camera->Capture(image);
  const auto *data = image.Data<unsigned char>();
  const unsigned int w = _camera->ImageWidth();
  const unsigned int h = _camera->ImageHeight();
  double sum = 0;
  unsigned int n = 0;
  for (unsigned int y = h / 2 - 4; y < h / 2 + 4; ++y)
  {
    for (unsigned int x = w / 2 - 4; x < w / 2 + 4; ++x)
    {
      sum += data[(y * w + x) * 3];
      ++n;
    }
  }
  return sum / n;
}
}  // namespace

/////////////////////////////////////////////////
/// \brief Clustered forward lighting (Forward+) is on only while the scene
/// has a light that needs it, a point or a spot light, and such a light
/// still lights the scene.
/// Linux only: on macOS the loaded engine plugin is a separate copy of the
/// ogre2 library this test links to.
TEST(Ogre2Scene, GZ_UTILS_TEST_ENABLED_ONLY_ON_LINUX(ForwardClusteredOnDemand))
{
  RenderEngine *engine = rendering::engine("ogre2");
  if (!engine)
    GTEST_SKIP() << "ogre2 engine is not available";

  ScenePtr scene = engine->CreateScene("scene");
  ASSERT_NE(nullptr, scene);
  auto ogreScene = std::dynamic_pointer_cast<Ogre2Scene>(scene);
  ASSERT_NE(nullptr, ogreScene);
  Ogre::SceneManager *sceneManager = ogreScene->OgreSceneManager();
  scene->SetAmbientLight(0, 0, 0);
  scene->SetBackgroundColor(0, 0, 0);
  VisualPtr root = scene->RootVisual();

  MaterialPtr red = scene->CreateMaterial();
  red->SetDiffuse(1.0, 0.0, 0.0);
  red->SetAmbient(0.0, 0.0, 0.0);
  VisualPtr box = scene->CreateVisual("box");
  box->AddGeometry(scene->CreateBox());
  box->SetMaterial(red);
  root->AddChild(box);

  CameraPtr camera = scene->CreateCamera("camera");
  camera->SetImageWidth(64);
  camera->SetImageHeight(64);
  camera->SetLocalPosition(-3, 0, 0);
  root->AddChild(camera);

  // A directional light facing away from the box: no Forward+, a dark box
  DirectionalLightPtr sun = scene->CreateDirectionalLight();
  sun->SetDirection(-1, 0, 0);
  sun->SetCastShadows(false);
  root->AddChild(sun);
  const double dark = CentreRed(camera);
  EXPECT_EQ(nullptr, sceneManager->getForwardPlus());

  // A point light in front of the face the camera sees: Forward+, a lit box
  PointLightPtr point = scene->CreatePointLight();
  point->SetLocalPosition(-1.5, 0, 0);
  point->SetDiffuseColor(1, 1, 1);
  point->SetAttenuationRange(10);
  point->SetCastShadows(false);
  root->AddChild(point);
  const double lit = CentreRed(camera);
  EXPECT_NE(nullptr, sceneManager->getForwardPlus());
  EXPECT_GT(lit, dark + 50) << "dark " << dark << " lit " << lit;

  // Gone again
  scene->DestroyLight(point);
  EXPECT_NEAR(dark, CentreRed(camera), 5);
  EXPECT_EQ(nullptr, sceneManager->getForwardPlus());

  // A spot light needs it too
  SpotLightPtr spot = scene->CreateSpotLight();
  spot->SetLocalPosition(-1.5, 0, 0);
  spot->SetDirection(1, 0, 0);
  spot->SetDiffuseColor(1, 1, 1);
  spot->SetAttenuationRange(10);
  spot->SetCastShadows(false);
  root->AddChild(spot);
  EXPECT_GT(CentreRed(camera), dark + 50);
  EXPECT_NE(nullptr, sceneManager->getForwardPlus());

  engine->DestroyScene(scene);
}
