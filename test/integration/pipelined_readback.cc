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

#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

#include "CommonRenderingTest.hh"

#include "gz/rendering/Camera.hh"
#include "gz/rendering/DepthCamera.hh"
#include "gz/rendering/Image.hh"
#include "gz/rendering/Scene.hh"

#include <gz/utils/ExtraTestMacros.hh>

using namespace gz;
using namespace rendering;

/// \brief With GZ_PIPELINED_READBACK the readback of a frame starts in
/// Render() and is mapped later (PostRender() for a depth camera, Copy()
/// for a color camera). The data must be the frame Render() drew, even if
/// the scene changes before it's read, and a second Render() before the read
/// must replace the first.
class PipelinedReadbackTest : public CommonRenderingTest
{
  // The variable is read once, at the first render of the process
  public: static void SetUpTestSuite()
  {
    setenv("GZ_PIPELINED_READBACK", "1", 1);
  }
};

namespace
{
std::vector<float> g_depth;
unsigned int g_depthFrames = 0;

void OnDepth(const float *_data, unsigned int _width, unsigned int _height,
    unsigned int, const std::string &)
{
  g_depth.assign(_data, _data + _width * _height);
  ++g_depthFrames;
}
}

/////////////////////////////////////////////////
TEST_F(PipelinedReadbackTest,
    GZ_UTILS_TEST_DISABLED_ON_WIN32(DepthFrameIsTheRenderedOne))
{
  CHECK_SUPPORTED_ENGINE("ogre2");

  ScenePtr scene = engine->CreateScene("pipelined_depth");
  ASSERT_NE(nullptr, scene);
  VisualPtr root = scene->RootVisual();

  VisualPtr box = scene->CreateVisual();
  box->AddGeometry(scene->CreateBox());
  root->AddChild(box);

  const unsigned int size = 64;
  DepthCameraPtr camera = scene->CreateDepthCamera("depth");
  ASSERT_NE(nullptr, camera);
  camera->SetImageWidth(size);
  camera->SetImageHeight(size);
  camera->SetAspectRatio(1.0);
  camera->SetHFOV(1.05);
  camera->SetNearClipPlane(0.1);
  camera->SetFarClipPlane(10.0);
  camera->CreateDepthTexture();
  root->AddChild(camera);
  auto conn = camera->ConnectNewDepthFrame(&OnDepth);
  // As gz-sensors does: the scene updated once per frame
  auto endFrame = [&]()
  {
    if (!scene->LegacyAutoGpuFlush())
      scene->PostRender();
  };

  const unsigned int mid = size / 2 * size + size / 2;
  // Distance from the camera to the box's front face
  auto place = [&](double _d) { box->SetLocalPosition(_d + 0.5, 0, 0); };

  // Render at 2 m, move the box, then read: 2 m
  place(2.0);
  scene->PreRender();
  camera->Render();
  endFrame();
  place(4.0);
  g_depthFrames = 0;
  camera->PostRender();
  ASSERT_EQ(1u, g_depthFrames);
  EXPECT_NEAR(2.0, g_depth[mid], 1e-3);

  // Render at 4 m and again at 3 m before reading: 3 m
  scene->PreRender();
  camera->Render();
  endFrame();
  place(3.0);
  scene->PreRender();
  camera->Render();
  endFrame();
  place(5.0);
  g_depthFrames = 0;
  camera->PostRender();
  ASSERT_EQ(1u, g_depthFrames);
  EXPECT_NEAR(3.0, g_depth[mid], 1e-3);

  // A plain update still works: 5 m
  g_depthFrames = 0;
  camera->Update();
  ASSERT_EQ(1u, g_depthFrames);
  EXPECT_NEAR(5.0, g_depth[mid], 1e-3);

  conn.reset();
  engine->DestroyScene(scene);
}

/////////////////////////////////////////////////
TEST_F(PipelinedReadbackTest,
    GZ_UTILS_TEST_DISABLED_ON_WIN32(ColorFrameIsTheRenderedOne))
{
  CHECK_SUPPORTED_ENGINE("ogre2");

  ScenePtr scene = engine->CreateScene("pipelined_color");
  ASSERT_NE(nullptr, scene);
  scene->SetAmbientLight(1.0, 1.0, 1.0);
  scene->SetBackgroundColor(1.0, 0.0, 0.0);
  VisualPtr root = scene->RootVisual();

  MaterialPtr green = scene->CreateMaterial();
  green->SetAmbient(0.0, 1.0, 0.0);
  green->SetDiffuse(0.0, 1.0, 0.0);
  green->SetEmissive(0.0, 1.0, 0.0);
  VisualPtr box = scene->CreateVisual();
  box->AddGeometry(scene->CreateBox());
  box->SetMaterial(green);
  root->AddChild(box);

  const unsigned int size = 64;
  CameraPtr camera = scene->CreateCamera("color");
  ASSERT_NE(nullptr, camera);
  camera->SetImageWidth(size);
  camera->SetImageHeight(size);
  camera->SetAspectRatio(1.0);
  camera->SetHFOV(1.05);
  camera->SetImageFormat(PF_R8G8B8);
  root->AddChild(camera);

  Image image = camera->CreateImage();
  auto endFrame = [&]()
  {
    if (!scene->LegacyAutoGpuFlush())
      scene->PostRender();
  };
  const size_t mid = (size / 2 * size + size / 2) * 3;
  auto green_at_mid = [&]()
  {
    const unsigned char *d = image.Data<unsigned char>();
    return d[mid + 1] > 128 && d[mid] < 64;
  };
  auto inView = [&](bool _in) { box->SetLocalPosition(3, _in ? 0 : 50, 0); };

  // Render with the box in view, move it out, then copy: in view
  inView(true);
  scene->PreRender();
  camera->Render();
  endFrame();
  inView(false);
  camera->Copy(image);
  EXPECT_TRUE(green_at_mid());

  // Render out of view and again in view before copying: in view
  scene->PreRender();
  camera->Render();
  endFrame();
  inView(true);
  scene->PreRender();
  camera->Render();
  endFrame();
  inView(false);
  camera->Copy(image);
  EXPECT_TRUE(green_at_mid());

  // And the other way round: out of view
  scene->PreRender();
  camera->Render();
  endFrame();
  inView(true);
  camera->Copy(image);
  EXPECT_FALSE(green_at_mid());

  engine->DestroyScene(scene);
}
