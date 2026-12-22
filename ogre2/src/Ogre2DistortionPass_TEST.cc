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

#include <string>

#include <gz/utils/ExtraTestMacros.hh>

#include "gz/rendering/Camera.hh"
#include "gz/rendering/DistortionPass.hh"
#include "gz/rendering/RenderEngine.hh"
#include "gz/rendering/RenderingIface.hh"
#include "gz/rendering/RenderPassSystem.hh"
#include "gz/rendering/Scene.hh"
#include "gz/rendering/Visual.hh"

#ifdef _MSC_VER
  #pragma warning(push, 0)
#endif
#include <OgreMaterialManager.h>
#include <OgreRenderSystem.h>
#include <OgreRoot.h>
#include <OgreTextureGpuManager.h>
#ifdef _MSC_VER
  #pragma warning(pop)
#endif

using namespace gz;
using namespace rendering;

namespace
{
/// \brief Number of Ogre materials whose name starts with a prefix
std::size_t CountMaterials(const std::string &_prefix)
{
  std::size_t count = 0u;
  auto it = Ogre::MaterialManager::getSingleton().getResourceIterator();
  while (it.hasMoreElements())
  {
    if (it.getNext()->getName().rfind(_prefix, 0) == 0)
      ++count;
  }
  return count;
}

/// \brief Number of Ogre textures whose name ends with a suffix
std::size_t CountTextures(const std::string &_suffix)
{
  std::size_t count = 0u;
  const auto &entries = Ogre::Root::getSingleton().getRenderSystem()->
      getTextureGpuManager()->getEntries();
  for (const auto &entry : entries)
  {
    const std::string &name = entry.second.name;
    if (name.size() >= _suffix.size() &&
        name.compare(name.size() - _suffix.size(), _suffix.size(),
                     _suffix) == 0)
    {
      ++count;
    }
  }
  return count;
}
}  // namespace

/////////////////////////////////////////////////
/// \brief The distortion pass clones a material and creates a texture for
/// the distortion map, which must be removed when the pass goes away.
/// Otherwise every camera with distortion that is created and destroyed
/// leaks them.
/// Linux only: on macOS the loaded engine plugin is a separate copy of the
/// ogre2 library this test links to, and adding items to the scene fails.
TEST(Ogre2DistortionPass, GZ_UTILS_TEST_ENABLED_ONLY_ON_LINUX(NoLeak))
{
  RenderEngine *engine = rendering::engine("ogre2");
  if (!engine)
    GTEST_SKIP() << "ogre2 engine is not available";

  const std::size_t materialsBefore = CountMaterials("Distortion_");
  const std::size_t texturesBefore = CountTextures("_distortionTex");

  for (int i = 0; i < 3; ++i)
  {
    ScenePtr scene = engine->CreateScene("scene");
    ASSERT_NE(nullptr, scene);

    VisualPtr box = scene->CreateVisual();
    box->AddGeometry(scene->CreateBox());
    box->SetLocalPosition(2, 0, 0);
    scene->RootVisual()->AddChild(box);

    RenderPassPtr pass =
        engine->RenderPassSystem()->Create<DistortionPass>();
    DistortionPassPtr distortionPass =
        std::dynamic_pointer_cast<DistortionPass>(pass);
    ASSERT_NE(nullptr, distortionPass);
    distortionPass->SetK1(0.1);

    CameraPtr camera = scene->CreateCamera("camera");
    camera->SetImageWidth(32);
    camera->SetImageHeight(32);
    camera->AddRenderPass(pass);
    scene->RootVisual()->AddChild(camera);
    camera->Update();

    EXPECT_EQ(materialsBefore + 1u, CountMaterials("Distortion_"));
    EXPECT_EQ(texturesBefore + 1u, CountTextures("_distortionTex"));

    engine->DestroyScene(scene);
    camera.reset();
    distortionPass.reset();
    pass.reset();

    EXPECT_EQ(materialsBefore, CountMaterials("Distortion_"));
    EXPECT_EQ(texturesBefore, CountTextures("_distortionTex"));
  }

  unloadEngine(engine->Name());
}
