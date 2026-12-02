/*
 * Copyright (C) 2020 Open Source Robotics Foundation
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

#include "CommonRenderingTest.hh"

#include <gz/common/Image.hh>

#include "gz/rendering/Camera.hh"
#include "gz/rendering/Image.hh"
#include "gz/rendering/PixelFormat.hh"
#include "gz/rendering/Scene.hh"
#include "gz/rendering/WideAngleCamera.hh"

#include <gz/utils/ExtraTestMacros.hh>

#include <cmath>
#include <cstring>
#include <string>
#include <vector>

#include <gz/common/Filesystem.hh>

using namespace gz;
using namespace rendering;

class SkyTest: public CommonRenderingTest
{
};

namespace
{
/// \brief Test cubemaps: one uniform colour per face (+X -X +Y -Y +Z -Z).
/// sky_test_cube.dds has a full mip chain, sky_test_cube_nomip.dds is a
/// single-level DXT1 file.
const std::string kTestCube = common::joinPaths(
    std::string(PROJECT_SOURCE_PATH), "test", "media", "materials",
    "textures", "sky_test_cube.dds");
const std::string kTestCubeNoMip = common::joinPaths(
    std::string(PROJECT_SOURCE_PATH), "test", "media", "materials",
    "textures", "sky_test_cube_nomip.dds");
const std::vector<math::Color> kFaceColors = {
    math::Color(220/255.0f, 40/255.0f, 40/255.0f),
    math::Color(110/255.0f, 20/255.0f, 20/255.0f),
    math::Color(40/255.0f, 220/255.0f, 40/255.0f),
    math::Color(20/255.0f, 110/255.0f, 20/255.0f),
    math::Color(40/255.0f, 40/255.0f, 220/255.0f),
    math::Color(20/255.0f, 20/255.0f, 110/255.0f)};

/// \brief Capture one image from a camera.
Image Capture(CameraPtr _camera)
{
  Image image = _camera->CreateImage();
  _camera->Capture(image);
  return image;
}

/// \brief Mean colour of the pixels in [x0, x1) x [y0, y1) of an RGB image.
math::Color MeanColor(const Image &_image, unsigned int _x0 = 0,
    unsigned int _y0 = 0, unsigned int _x1 = 0, unsigned int _y1 = 0)
{
  if (_x1 == 0)
    _x1 = _image.Width();
  if (_y1 == 0)
    _y1 = _image.Height();
  const unsigned char *data = _image.Data<unsigned char>();
  unsigned int channels = PixelUtil::ChannelCount(_image.Format());
  double sum[3] = {0, 0, 0};
  for (unsigned int y = _y0; y < _y1; ++y)
  {
    for (unsigned int x = _x0; x < _x1; ++x)
    {
      unsigned int idx = (y * _image.Width() + x) * channels;
      for (int c = 0; c < 3; ++c)
        sum[c] += data[idx + c];
    }
  }
  double n = 255.0 * (_x1 - _x0) * (_y1 - _y0);
  return math::Color(sum[0] / n, sum[1] / n, sum[2] / n);
}

/// \brief Largest per-channel difference between any pixel and a colour.
double MaxDiff(const Image &_image, const math::Color &_color)
{
  const unsigned char *data = _image.Data<unsigned char>();
  unsigned int channels = PixelUtil::ChannelCount(_image.Format());
  double maxDiff = 0;
  for (unsigned int i = 0; i < _image.Width() * _image.Height(); ++i)
  {
    for (int c = 0; c < 3; ++c)
    {
      maxDiff = std::max(maxDiff,
          std::abs(data[i * channels + c] / 255.0 - _color[c]));
    }
  }
  return maxDiff;
}

/// \brief sRGB encoding of one linear channel value.
double SrgbEncode(double _c)
{
  return _c <= 0.0031308 ? 12.92 * _c : 1.055 * std::pow(_c, 1 / 2.4) - 0.055;
}

/// \brief Index of the face whose colour, as the camera shows it, is within
/// _tol of _color, or -1. The camera writes to an sRGB target and reads the
/// test cubemap as linear data, so it shows each face colour sRGB-encoded.
int NearFace(const math::Color &_color, double _tol)
{
  for (size_t f = 0; f < kFaceColors.size(); ++f)
  {
    if (std::abs(SrgbEncode(kFaceColors[f].R()) - _color.R()) <= _tol &&
        std::abs(SrgbEncode(kFaceColors[f].G()) - _color.G()) <= _tol &&
        std::abs(SrgbEncode(kFaceColors[f].B()) - _color.B()) <= _tol)
      return static_cast<int>(f);
  }
  return -1;
}

/// \brief Index of the strongest of the R, G and B channels.
int DominantChannel(const math::Color &_color)
{
  if (_color.R() >= _color.G() && _color.R() >= _color.B())
    return 0;
  return _color.G() >= _color.B() ? 1 : 2;
}

/// \brief Byte-for-byte equality of two images of the same size.
bool SameImage(const Image &_a, const Image &_b)
{
  return _a.MemorySize() == _b.MemorySize() &&
      std::memcmp(_a.Data(), _b.Data(), _a.MemorySize()) == 0;
}

/// \brief Camera looking straight up into the sky.
CameraPtr UpCamera(ScenePtr _scene)
{
  CameraPtr camera = _scene->CreateCamera();
  camera->SetImageWidth(100);
  camera->SetImageHeight(100);
  camera->SetLocalRotation(math::Quaterniond(0, -GZ_PI/2.0, 0));
  _scene->RootVisual()->AddChild(camera);
  return camera;
}
}  // namespace

/////////////////////////////////////////////////
TEST_F(SkyTest, Sky)
{
  CHECK_SUPPORTED_ENGINE("ogre2");

  // add resources in build dir
  engine->AddResourcePath(
      common::joinPaths(std::string(PROJECT_BUILD_PATH), "src"));

  ScenePtr scene = engine->CreateScene("scene");
  ASSERT_NE(nullptr, scene);
  scene->SetAmbientLight(0.3, 0.3, 0.3);

  scene->SetBackgroundColor(1.0, 0.0, 0.0);

  VisualPtr root = scene->RootVisual();
  ASSERT_NE(nullptr, root);

  // create  camera
  CameraPtr camera = scene->CreateCamera();
  ASSERT_NE(nullptr, camera);
  camera->SetImageWidth(100);
  camera->SetImageHeight(100);
  // look up into the sky
  camera->SetLocalRotation(math::Quaterniond(0, -GZ_PI/2.0, 0));
  root->AddChild(camera);

  // capture original image with red background
  Image image = camera->CreateImage();
  camera->Capture(image);

  // Enable sky
  scene->SetSkyEnabled(true);

  // capture image with sky enabled
  Image imageSky = camera->CreateImage();
  camera->Capture(imageSky);

  // Compare image pixels
  unsigned char *data = image.Data<unsigned char>();
  unsigned char *dataSky = imageSky.Data<unsigned char>();
  unsigned int height = camera->ImageHeight();
  unsigned int width = camera->ImageWidth();
  unsigned int channelCount = PixelUtil::ChannelCount(camera->ImageFormat());
  unsigned int step = width * channelCount;

  unsigned int rSum = 0u;
  unsigned int gSum = 0u;
  unsigned int bSum = 0u;
  unsigned int rSkySum = 0u;
  unsigned int gSkySum = 0u;
  unsigned int bSkySum = 0u;

  for (unsigned int i = 0; i < height; ++i)
  {
    for (unsigned int j = 0; j < step; j += channelCount)
    {
      unsigned int idx = i * step + j;
      rSum += data[idx];
      gSum += data[idx + 1];
      bSum += data[idx + 2];

      rSkySum += dataSky[idx];
      gSkySum += dataSky[idx + 1];
      bSkySum += dataSky[idx + 2];
    }
  }

  // sky disabled - red background
  EXPECT_GT(rSum, 0u);
  EXPECT_EQ(0u, gSum);
  EXPECT_EQ(0u, bSum);

  // sky enabled - blue should be the dominant color
  EXPECT_GT(rSkySum, 0u);
  EXPECT_GT(gSkySum, 0u);
  EXPECT_GT(bSkySum, 0u);
  EXPECT_GT(bSkySum, gSkySum);
  EXPECT_GT(bSkySum, rSkySum);

  // Clean up
  engine->DestroyScene(scene);
}

/////////////////////////////////////////////////
TEST_F(SkyTest, GZ_UTILS_TEST_DISABLED_ON_WIN32(WideAngleCamera))
{
  CHECK_SUPPORTED_ENGINE("ogre2");

  // add resources in build dir
  engine->AddResourcePath(
      common::joinPaths(std::string(PROJECT_BUILD_PATH), "src"));

  ScenePtr scene = engine->CreateScene("scene");
  ASSERT_NE(nullptr, scene);
  scene->SetAmbientLight(0.3, 0.3, 0.3);

  scene->SetBackgroundColor(1.0, 0.0, 0.0);

  VisualPtr root = scene->RootVisual();
  ASSERT_NE(nullptr, root);

  // create  camera
  auto camera = scene->CreateWideAngleCamera("WideAngleCamera");
  ASSERT_NE(nullptr, camera);

  CameraLens lens;
  lens.SetCustomMappingFunction(1.05, 4.0, AFT_TAN, 1.0, 0.0);
  lens.SetType(MFT_CUSTOM);
  lens.SetCutOffAngle(GZ_PI);

  camera->SetLens(lens);
  camera->SetHFOV(2.6);
  camera->SetImageWidth(100);
  camera->SetImageHeight(100);
  camera->SetAspectRatio(1.333);
  camera->SetLocalPosition(0.0, 0.0, 0.0);

  // look up into the sky
  camera->SetLocalRotation(math::Quaterniond(0, -GZ_PI/2.0, 0));
  root->AddChild(camera);

  // capture original image with red background
  Image image = camera->CreateImage();
  camera->Capture(image);

  // Enable sky
  scene->SetSkyEnabled(true);

  // capture image with sky enabled
  Image imageSky = camera->CreateImage();
  camera->Capture(imageSky);

  // Compare image pixels
  unsigned char *data = image.Data<unsigned char>();
  unsigned char *dataSky = imageSky.Data<unsigned char>();
  unsigned int height = camera->ImageHeight();
  unsigned int width = camera->ImageWidth();
  unsigned int channelCount = PixelUtil::ChannelCount(camera->ImageFormat());
  unsigned int step = width * channelCount;

  unsigned int rSum = 0u;
  unsigned int gSum = 0u;
  unsigned int bSum = 0u;
  unsigned int rSkySum = 0u;
  unsigned int gSkySum = 0u;
  unsigned int bSkySum = 0u;

  for (unsigned int i = 0; i < height; ++i)
  {
    for (unsigned int j = 0; j < step; j += channelCount)
    {
      unsigned int idx = i * step + j;
      rSum += data[idx];
      gSum += data[idx + 1];
      bSum += data[idx + 2];

      rSkySum += dataSky[idx];
      gSkySum += dataSky[idx + 1];
      bSkySum += dataSky[idx + 2];
    }
  }

  // sky disabled - red background
  EXPECT_GT(rSum, 0u);
  EXPECT_EQ(0u, gSum);
  EXPECT_EQ(0u, bSum);

  // sky enabled - blue should be the dominant color
  EXPECT_GT(rSkySum, 0u);
  EXPECT_GT(gSkySum, 0u);
  EXPECT_GT(bSkySum, 0u);
  EXPECT_GT(bSkySum, gSkySum);
  EXPECT_GT(bSkySum, rSkySum);

  // Clean up
  engine->DestroyScene(scene);
}

/////////////////////////////////////////////////
TEST_F(SkyTest, CubemapBackground)
{
  CHECK_SUPPORTED_ENGINE("ogre2");

  ScenePtr scene = engine->CreateScene("scene");
  ASSERT_NE(nullptr, scene);
  scene->SetAmbientLight(0.3, 0.3, 0.3);
  scene->SetBackgroundColor(1.0, 0.0, 0.0);
  CameraPtr camera = UpCamera(scene);

  // default sky
  scene->SetSkyEnabled(true);
  math::Color bareMean = MeanColor(Capture(camera));
  scene->SetSkyEnabled(false);

  scene->SetSkyCubemap(kTestCube);
  EXPECT_EQ(kTestCube, scene->SkyCubemap());
  scene->SetSkyEnabled(true);
  Image image = Capture(camera);

  // the camera sees one face of the test cubemap, in one colour
  math::Color mean = MeanColor(image);
  EXPECT_GE(NearFace(mean, 3/255.0), 0) << mean;
  EXPECT_LE(MaxDiff(image, mean), 3/255.0);
  EXPECT_GT(std::abs(mean.R() - bareMean.R()) +
            std::abs(mean.G() - bareMean.G()) +
            std::abs(mean.B() - bareMean.B()), 10/255.0);

  engine->DestroyScene(scene);
}

/////////////////////////////////////////////////
TEST_F(SkyTest, CubemapCleared)
{
  CHECK_SUPPORTED_ENGINE("ogre2");

  ScenePtr scene = engine->CreateScene("scene");
  ASSERT_NE(nullptr, scene);
  scene->SetAmbientLight(0.3, 0.3, 0.3);
  CameraPtr camera = UpCamera(scene);

  scene->SetSkyEnabled(true);
  Image bare = Capture(camera);

  scene->SetSkyCubemap(kTestCube);
  Image cube = Capture(camera);
  EXPECT_FALSE(SameImage(bare, cube));

  // an empty cubemap goes back to the default sky
  scene->SetSkyCubemap("");
  EXPECT_TRUE(scene->SkyCubemap().empty());
  EXPECT_TRUE(SameImage(bare, Capture(camera)));

  engine->DestroyScene(scene);
}

