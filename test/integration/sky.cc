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
#include "gz/rendering/DepthCamera.hh"
#include "gz/rendering/Image.hh"
#include "gz/rendering/Material.hh"
#include "gz/rendering/PixelFormat.hh"
#include "gz/rendering/Scene.hh"
#include "gz/rendering/SegmentationCamera.hh"
#include "gz/rendering/ThermalCamera.hh"
#include "gz/rendering/Visual.hh"
#include "gz/rendering/WideAngleCamera.hh"

#include <gz/utils/ExtraTestMacros.hh>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <string>
#include <vector>

#include <gz/common/Filesystem.hh>
#include <gz/common/Material.hh>
#include <gz/common/Pbr.hh>
#include <gz/common/TempDirectory.hh>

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
std::string TestCube()
{
  return common::joinPaths(std::string(PROJECT_SOURCE_PATH), "test",
      "media", "materials", "textures", "sky_test_cube.dds");
}

std::string TestCubeNoMip()
{
  return common::joinPaths(std::string(PROJECT_SOURCE_PATH), "test",
      "media", "materials", "textures", "sky_test_cube_nomip.dds");
}

/// \brief Test cubemap with one colour per mip level, the same on every face:
/// red, green, blue, yellow, magenta (Hue 1, 2, 4, 3, 5).
std::string TestCubeMips()
{
  return common::joinPaths(std::string(PROJECT_SOURCE_PATH), "test",
      "media", "materials", "textures", "sky_test_cube_mips.dds");
}

/// \brief The engine's default sky, whose colours differ from every face of
/// the test cubemaps.
std::string DefaultSky()
{
  return common::joinPaths(std::string(PROJECT_SOURCE_PATH), "ogre2", "src",
      "media", "materials", "textures", "skybox.dds");
}
/// One hue per face: red, yellow, green, cyan, blue, magenta.
const std::vector<math::Color> kFaceColors = {
    math::Color(220/255.0f, 40/255.0f, 40/255.0f),
    math::Color(180/255.0f, 180/255.0f, 30/255.0f),
    math::Color(40/255.0f, 220/255.0f, 40/255.0f),
    math::Color(30/255.0f, 180/255.0f, 180/255.0f),
    math::Color(40/255.0f, 40/255.0f, 220/255.0f),
    math::Color(180/255.0f, 30/255.0f, 180/255.0f)};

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

/// \brief Hue class of a colour: a bit mask of the channels above half of
/// the strongest one (R = 1, G = 2, B = 4). Each test cubemap face has its
/// own: red 1, yellow 3, green 2, cyan 6, blue 4, magenta 5.
int Hue(const math::Color &_color)
{
  double m = std::max({_color.R(), _color.G(), _color.B()});
  return (_color.R() > m / 2 ? 1 : 0) | (_color.G() > m / 2 ? 2 : 0) |
      (_color.B() > m / 2 ? 4 : 0);
}

/// \brief Sum of the R, G and B channels.
double Sum(const math::Color &_color)
{
  return _color.R() + _color.G() + _color.B();
}

/// \brief White matte PBR material: roughness 1, metalness 0.
MaterialPtr Matte(ScenePtr _scene)
{
  MaterialPtr mat = _scene->CreateMaterial();
  mat->SetDiffuse(1.0, 1.0, 1.0);
  mat->SetRoughness(1.0);
  mat->SetMetalness(0.0);
  return mat;
}

/// \brief Add a 1 m plane facing up at (0, _y, 0). It renders _mat itself,
/// not a copy, so later changes to _mat show.
VisualPtr AddPlane(ScenePtr _scene, double _y, MaterialPtr _mat)
{
  VisualPtr visual = _scene->CreateVisual();
  visual->AddGeometry(_scene->CreatePlane());
  visual->SetLocalPosition(0, _y, 0);
  visual->SetMaterial(_mat, false);
  _scene->RootVisual()->AddChild(visual);
  return visual;
}

/// \brief Camera 1 m above (0, _y, 0) looking down. The 1 m plane there
/// fills the centre of its image.
CameraPtr CameraAbove(ScenePtr _scene, double _y)
{
  CameraPtr camera = _scene->CreateCamera();
  camera->SetImageWidth(100);
  camera->SetImageHeight(100);
  camera->SetLocalPosition(0, _y, 1);
  camera->SetLocalRotation(math::Quaterniond(0, GZ_PI/2.0, 0));
  _scene->RootVisual()->AddChild(camera);
  return camera;
}

/// \brief Mean colour of the centre 20x20 pixels: the plane under the
/// camera from CameraAbove.
math::Color PlaneColor(CameraPtr _camera)
{
  return MeanColor(Capture(_camera), 40, 40, 60, 60);
}

/// \brief Scene with no lights and no ambient light, so only the sky can
/// light its materials.
ScenePtr DarkScene(RenderEngine *_engine, const std::string &_name = "scene")
{
  ScenePtr scene = _engine->CreateScene(_name);
  scene->SetAmbientLight(0.0, 0.0, 0.0);
  scene->SetBackgroundColor(0.0, 0.0, 0.0);
  return scene;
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

/// \brief Hue the sky shows looking up: the face that should light a
/// surface facing up.
int UpHue(ScenePtr _scene)
{
  CameraPtr camera = UpCamera(_scene);
  camera->SetLocalPosition(0, 10, 1);
  int hue = Hue(MeanColor(Capture(camera)));
  _scene->RootVisual()->RemoveChild(camera);
  _scene->DestroySensor(camera);
  return hue;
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

  scene->SetSkyCubemap(TestCube());
  EXPECT_EQ(TestCube(), scene->SkyCubemap());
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

  scene->SetSkyCubemap(TestCube());
  Image cube = Capture(camera);
  EXPECT_FALSE(SameImage(bare, cube));

  // an empty cubemap goes back to the default sky
  scene->SetSkyCubemap("");
  EXPECT_TRUE(scene->SkyCubemap().empty());
  EXPECT_TRUE(SameImage(bare, Capture(camera)));

  engine->DestroyScene(scene);
}


/////////////////////////////////////////////////
TEST_F(SkyTest, CubemapLightsMaterials)
{
  CHECK_SUPPORTED_ENGINE("ogre2");

  ScenePtr scene = DarkScene(engine);
  ASSERT_NE(nullptr, scene);

  // A: material created before the sky
  AddPlane(scene, -2, Matte(scene));
  CameraPtr cameraA = CameraAbove(scene, -2);
  EXPECT_EQ(0.0, Sum(PlaneColor(cameraA)));

  scene->SetSkyCubemap(TestCube());
  scene->SetSkyEnabled(true);

  // B: material created after the sky
  AddPlane(scene, 0, Matte(scene));
  CameraPtr cameraB = CameraAbove(scene, 0);

  // C: material copied from a common::Material, as meshes are loaded
  common::Material commonMat;
  commonMat.SetDiffuse(math::Color::White);
  common::Pbr pbr;
  pbr.SetType(common::PbrType::METAL);
  pbr.SetRoughness(1.0);
  pbr.SetMetalness(0.0);
  commonMat.SetPbrMaterial(pbr);
  MaterialPtr matC = scene->CreateMaterial();
  matC->CopyFrom(commonMat);
  AddPlane(scene, 2, matC);
  CameraPtr cameraC = CameraAbove(scene, 2);

  // each plane is lit by the face of the sky above it
  int upHue = UpHue(scene);
  for (auto camera : {cameraA, cameraB, cameraC})
  {
    math::Color color = PlaneColor(camera);
    EXPECT_GT(Sum(color), 30/255.0) << camera->Name();
    EXPECT_EQ(upHue, Hue(color)) << camera->Name() << " " << color;
  }

  engine->DestroyScene(scene);
}

/////////////////////////////////////////////////
TEST_F(SkyTest, CubemapSetAfterEnable)
{
  CHECK_SUPPORTED_ENGINE("ogre2");

  ScenePtr scene = DarkScene(engine);
  ASSERT_NE(nullptr, scene);
  AddPlane(scene, 0, Matte(scene));
  CameraPtr camera = CameraAbove(scene, 0);

  // the default sky lights nothing
  scene->SetSkyEnabled(true);
  EXPECT_EQ(0.0, Sum(PlaneColor(camera)));

  scene->SetSkyCubemap(TestCube());
  math::Color lit = PlaneColor(camera);
  EXPECT_GT(Sum(lit), 30/255.0);
  EXPECT_EQ(UpHue(scene), Hue(lit)) << lit;

  scene->SetSkyCubemap("");
  EXPECT_EQ(0.0, Sum(PlaneColor(camera)));

  engine->DestroyScene(scene);
}

/////////////////////////////////////////////////
TEST_F(SkyTest, OwnEnvMapWins)
{
  CHECK_SUPPORTED_ENGINE("ogre2");

  ScenePtr scene = DarkScene(engine);
  ASSERT_NE(nullptr, scene);

  // mirror with its own environment map
  MaterialPtr mirror = scene->CreateMaterial();
  mirror->SetDiffuse(1.0, 1.0, 1.0);
  mirror->SetRoughness(0.0);
  mirror->SetMetalness(1.0);
  mirror->SetEnvironmentMap(DefaultSky());
  AddPlane(scene, 0, mirror);
  CameraPtr camera = CameraAbove(scene, 0);
  math::Color own = PlaneColor(camera);
  EXPECT_GT(Sum(own), 0.0);
  EXPECT_NE(5, Hue(own)) << own;

  scene->SetSkyCubemap(TestCube());
  scene->SetSkyEnabled(true);
  EXPECT_EQ(own, PlaneColor(camera));

  // without its own map it falls back to the sky
  mirror->ClearEnvironmentMap();
  math::Color sky = PlaneColor(camera);
  EXPECT_GT(Sum(sky), 30/255.0);
  EXPECT_EQ(UpHue(scene), Hue(sky)) << sky;

  engine->DestroyScene(scene);
}

/////////////////////////////////////////////////
TEST_F(SkyTest, NoMipsBackgroundOnly)
{
  CHECK_SUPPORTED_ENGINE("ogre2");

  ScenePtr scene = DarkScene(engine);
  ASSERT_NE(nullptr, scene);
  AddPlane(scene, 0, Matte(scene));
  CameraPtr camera = CameraAbove(scene, 0);
  CameraPtr up = UpCamera(scene);
  up->SetLocalPosition(0, 10, 1);

  scene->SetSkyCubemap(TestCubeNoMip());
  scene->SetSkyEnabled(true);

  // shown as background (DXT1 is lossy, hence the wider tolerance) ...
  EXPECT_GE(NearFace(MeanColor(Capture(up)), 8/255.0), 0);
  // ... but lights nothing
  EXPECT_EQ(0.0, Sum(PlaneColor(camera)));

  engine->DestroyScene(scene);
}

/////////////////////////////////////////////////
TEST_F(SkyTest, BadCubemapUsesDefaultSky)
{
  CHECK_SUPPORTED_ENGINE("ogre2");

  ScenePtr scene = DarkScene(engine);
  ASSERT_NE(nullptr, scene);
  AddPlane(scene, 0, Matte(scene));
  CameraPtr camera = CameraAbove(scene, 0);
  CameraPtr up = UpCamera(scene);
  up->SetLocalPosition(0, 10, 1);

  scene->SetSkyEnabled(true);
  Image bare = Capture(up);

  // a missing file, a 2D texture, an image format that holds no cubemap and
  // a DDS format the engine can't load: the default sky, lighting nothing
  std::string textures = common::joinPaths(std::string(PROJECT_SOURCE_PATH),
      "test", "media", "materials", "textures");
  for (const std::string &bad : {
      common::joinPaths(textures, "no_such_sky.dds"),
      common::joinPaths(textures, "sky_test_2d.dds"),
      common::joinPaths(textures, "texture.png"),
      common::joinPaths(textures, "sky_test_cube_rgb9e5.dds")})
  {
    scene->SetSkyCubemap(bad);
    EXPECT_EQ(bad, scene->SkyCubemap());
    EXPECT_TRUE(SameImage(bare, Capture(up))) << bad;
    EXPECT_EQ(0.0, Sum(PlaneColor(camera))) << bad;
  }

  // a good cubemap still works after them (mip 0 is red)
  scene->SetSkyCubemap(TestCubeMips());
  EXPECT_EQ(1, Hue(MeanColor(Capture(up))));

  engine->DestroyScene(scene);
}

/////////////////////////////////////////////////
TEST_F(SkyTest, CubemapsKeyedByPath)
{
  CHECK_SUPPORTED_ENGINE("ogre2");

  // two cubemaps with one file name in different directories, and one named
  // like the engine's default sky
  common::TempDirectory tmp("sky", "gz_rendering_test", true);
  ASSERT_TRUE(tmp.Valid());
  for (const std::string dir : {"a", "b", "c"})
    ASSERT_TRUE(common::createDirectories(common::joinPaths(tmp.Path(), dir)));
  std::string a = common::joinPaths(tmp.Path(), "a", "sky.dds");
  std::string b = common::joinPaths(tmp.Path(), "b", "sky.dds");
  std::string c = common::joinPaths(tmp.Path(), "c", "skybox.dds");
  ASSERT_TRUE(common::copyFile(TestCubeMips(), a));
  ASSERT_TRUE(common::copyFile(TestCube(), b));
  ASSERT_TRUE(common::copyFile(TestCubeMips(), c));

  ScenePtr scene = engine->CreateScene("scene");
  ASSERT_NE(nullptr, scene);
  scene->SetAmbientLight(0.3, 0.3, 0.3);
  scene->SetSkyEnabled(true);
  int defaultHue = UpHue(scene);
  scene->SetSkyCubemap(TestCube());
  int cubeHue = UpHue(scene);
  // the mips cubemap shows red (1) as background: tell the three apart
  ASSERT_NE(1, defaultHue);
  ASSERT_NE(1, cubeHue);

  scene->SetSkyCubemap(a);
  EXPECT_EQ(1, UpHue(scene));
  scene->SetSkyCubemap(b);
  EXPECT_EQ(cubeHue, UpHue(scene));
  // the default sky is loaded: a file of that name is still another sky
  scene->SetSkyCubemap(c);
  EXPECT_EQ(1, UpHue(scene));
  scene->SetSkyCubemap("");
  EXPECT_EQ(defaultHue, UpHue(scene));

  engine->DestroyScene(scene);
}

/////////////////////////////////////////////////
TEST_F(SkyTest, ToggleKeepsCubemap)
{
  CHECK_SUPPORTED_ENGINE("ogre2");

  ScenePtr scene = DarkScene(engine);
  ASSERT_NE(nullptr, scene);
  scene->SetBackgroundColor(0.2, 0.4, 0.6);
  AddPlane(scene, 0, Matte(scene));
  CameraPtr camera = CameraAbove(scene, 0);
  CameraPtr up = UpCamera(scene);
  up->SetLocalPosition(0, 10, 1);
  Image background = Capture(up);

  scene->SetSkyCubemap(TestCube());
  scene->SetSkyEnabled(true);
  math::Color lit = PlaneColor(camera);
  EXPECT_GT(Sum(lit), 30/255.0);

  scene->SetSkyEnabled(false);
  EXPECT_EQ(0.0, Sum(PlaneColor(camera)));
  EXPECT_TRUE(SameImage(background, Capture(up)));

  scene->SetSkyEnabled(true);
  EXPECT_EQ(lit, PlaneColor(camera));
  EXPECT_EQ(TestCube(), scene->SkyCubemap());

  engine->DestroyScene(scene);
}

/////////////////////////////////////////////////
TEST_F(SkyTest, SkyLightScale)
{
  CHECK_SUPPORTED_ENGINE("ogre2");

  ScenePtr scene = DarkScene(engine);
  ASSERT_NE(nullptr, scene);
  AddPlane(scene, 0, Matte(scene));
  CameraPtr camera = CameraAbove(scene, 0);
  EXPECT_DOUBLE_EQ(1.0, scene->SkyLightScale());

  scene->SetSkyCubemap(TestCube());
  scene->SetSkyEnabled(true);
  double litSum = Sum(PlaneColor(camera));
  EXPECT_GT(litSum, 30/255.0);

  scene->SetSkyLightScale(0.0);
  EXPECT_EQ(0.0, Sum(PlaneColor(camera)));

  scene->SetSkyLightScale(2.0);
  EXPECT_DOUBLE_EQ(2.0, scene->SkyLightScale());
  EXPECT_GT(Sum(PlaneColor(camera)), litSum);

  engine->DestroyScene(scene);
}

/////////////////////////////////////////////////
TEST_F(SkyTest, ScaleIgnoredWithoutSkyLight)
{
  CHECK_SUPPORTED_ENGINE("ogre2");

  ScenePtr scene = DarkScene(engine);
  ASSERT_NE(nullptr, scene);
  MaterialPtr mirror = scene->CreateMaterial();
  mirror->SetRoughness(0.0);
  mirror->SetMetalness(1.0);
  mirror->SetEnvironmentMap(DefaultSky());
  AddPlane(scene, 0, mirror);
  CameraPtr camera = CameraAbove(scene, 0);

  // bare sky: the scale doesn't touch the mirror's own map
  scene->SetSkyEnabled(true);
  Image before = Capture(camera);
  scene->SetSkyLightScale(2.0);
  EXPECT_TRUE(SameImage(before, Capture(camera)));

  engine->DestroyScene(scene);
}

/////////////////////////////////////////////////
TEST_F(SkyTest, AmbientAfterSky)
{
  CHECK_SUPPORTED_ENGINE("ogre2");

  // sky first, ambient last
  ScenePtr scene = DarkScene(engine);
  ASSERT_NE(nullptr, scene);
  AddPlane(scene, 0, Matte(scene));
  CameraPtr camera = CameraAbove(scene, 0);
  scene->SetSkyCubemap(TestCube());
  scene->SetSkyEnabled(true);
  scene->SetSkyLightScale(0.5);
  scene->SetAmbientLight(0.2, 0.2, 0.2);
  EXPECT_EQ(math::Color(0.2f, 0.2f, 0.2f, 1.0f), scene->AmbientLight());
  EXPECT_DOUBLE_EQ(0.5, scene->SkyLightScale());

  // ambient first, sky last, in a second scene
  ScenePtr scene2 = DarkScene(engine, "scene2");
  ASSERT_NE(nullptr, scene2);
  AddPlane(scene2, 0, Matte(scene2));
  CameraPtr camera2 = CameraAbove(scene2, 0);
  scene2->SetAmbientLight(0.2, 0.2, 0.2);
  scene2->SetSkyLightScale(0.5);
  scene2->SetSkyCubemap(TestCube());
  scene2->SetSkyEnabled(true);
  EXPECT_EQ(math::Color(0.2f, 0.2f, 0.2f, 1.0f), scene2->AmbientLight());

  EXPECT_TRUE(SameImage(Capture(camera), Capture(camera2)));

  engine->DestroyScene(scene2);
  engine->DestroyScene(scene);
}

/////////////////////////////////////////////////
TEST_F(SkyTest, SecondSceneUnaffected)
{
  CHECK_SUPPORTED_ENGINE("ogre2");

  ScenePtr scene = DarkScene(engine);
  ASSERT_NE(nullptr, scene);
  AddPlane(scene, 0, Matte(scene));
  CameraAbove(scene, 0);

  // second scene: a matte plane and a mirror with its own map
  ScenePtr scene2 = DarkScene(engine, "scene2");
  ASSERT_NE(nullptr, scene2);
  scene2->SetAmbientLight(0.3, 0.3, 0.3);
  AddPlane(scene2, 0, Matte(scene2));
  MaterialPtr mirror = scene2->CreateMaterial();
  mirror->SetRoughness(0.0);
  mirror->SetMetalness(1.0);
  mirror->SetEnvironmentMap(DefaultSky());
  AddPlane(scene2, 2, mirror);
  CameraPtr matte2 = CameraAbove(scene2, 0);
  CameraPtr mirror2 = CameraAbove(scene2, 2);
  Image matteBefore = Capture(matte2);
  Image mirrorBefore = Capture(mirror2);

  scene->SetSkyCubemap(TestCube());
  scene->SetSkyEnabled(true);
  scene->SetSkyLightScale(2.0);

  EXPECT_TRUE(SameImage(matteBefore, Capture(matte2)));
  EXPECT_TRUE(SameImage(mirrorBefore, Capture(mirror2)));

  engine->DestroyScene(scene2);
  engine->DestroyScene(scene);
}

/////////////////////////////////////////////////
TEST_F(SkyTest, SensorsUnaffected)
{
  CHECK_SUPPORTED_ENGINE("ogre2");

  ScenePtr scene = DarkScene(engine);
  ASSERT_NE(nullptr, scene);

  // white matte plane with a box on it
  VisualPtr plane = AddPlane(scene, 0, Matte(scene));
  plane->SetLocalScale(4, 4, 1);
  plane->SetUserData("label", 2);
  VisualPtr box = scene->CreateVisual();
  box->AddGeometry(scene->CreateBox());
  box->SetLocalScale(0.5, 0.5, 0.5);
  box->SetLocalPosition(0, 0, 0.25);
  box->SetMaterial(Matte(scene), false);
  box->SetUserData("label", 1);
  box->SetUserData("temperature", 310.0f);
  scene->RootVisual()->AddChild(box);

  // all cameras 2 m above the box, looking down
  auto lookDown = [&](CameraPtr _camera)
  {
    _camera->SetImageWidth(64);
    _camera->SetImageHeight(64);
    // the segmentation camera renders nothing without these two
    _camera->SetAspectRatio(1.0);
    _camera->SetHFOV(GZ_PI / 2);
    _camera->SetNearClipPlane(0.1);
    _camera->SetFarClipPlane(10.0);
    _camera->SetLocalPosition(0, 0, 2);
    _camera->SetLocalRotation(math::Quaterniond(0, GZ_PI/2.0, 0));
    scene->RootVisual()->AddChild(_camera);
  };

  DepthCameraPtr depth = scene->CreateDepthCamera();
  ASSERT_NE(nullptr, depth);
  lookDown(depth);
  depth->CreateDepthTexture();
  std::vector<float> depthData;
  auto depthConn = depth->ConnectNewDepthFrame(
      [&](const float *_data, unsigned int _w, unsigned int _h,
          unsigned int, const std::string &)
      {
        depthData.assign(_data, _data + _w * _h);
      });

  SegmentationCameraPtr seg = scene->CreateSegmentationCamera();
  ASSERT_NE(nullptr, seg);
  seg->SetSegmentationType(SegmentationType::ST_SEMANTIC);
  seg->EnableColoredMap(false);
  seg->SetBackgroundLabel(23);
  lookDown(seg);
  std::vector<uint8_t> segData;
  auto segConn = seg->ConnectNewSegmentationFrame(
      [&](const uint8_t *_data, unsigned int _w, unsigned int _h,
          unsigned int _channels, const std::string &)
      {
        segData.assign(_data, _data + _w * _h * _channels);
      });

  ThermalCameraPtr thermal = scene->CreateThermalCamera();
  ASSERT_NE(nullptr, thermal);
  thermal->SetAmbientTemperature(296.0f);
  thermal->SetAmbientTemperatureRange(4.0f);
  thermal->SetLinearResolution(0.01f);
  lookDown(thermal);
  std::vector<uint16_t> thermalData;
  auto thermalConn = thermal->ConnectNewThermalFrame(
      [&](const uint16_t *_data, unsigned int _w, unsigned int _h,
          unsigned int, const std::string &)
      {
        thermalData.assign(_data, _data + _w * _h);
      });

  auto capture = [&]()
  {
    depth->Update();
    seg->Update();
    thermal->Update();
  };

  capture();
  std::vector<float> depthBefore = depthData;
  std::vector<uint8_t> segBefore = segData;
  std::vector<uint16_t> thermalBefore = thermalData;
  ASSERT_EQ(64u * 64u, depthBefore.size());
  ASSERT_FALSE(segBefore.empty());
  ASSERT_EQ(64u * 64u, thermalBefore.size());
  // the box is in view of every camera
  EXPECT_LT(depthBefore[32 * 64 + 32], 2.0f);
  EXPECT_EQ(1, segBefore[(32 * 64 + 32) * 3]);
  EXPECT_NEAR(310.0, thermalBefore[32 * 64 + 32] * 0.01, 1.0);

  scene->SetSkyCubemap(TestCube());
  scene->SetSkyEnabled(true);
  capture();

  // byte for byte: depth may hold inf, which memcmp compares exactly
  EXPECT_EQ(0, std::memcmp(depthBefore.data(), depthData.data(),
      depthData.size() * sizeof(float)));
  EXPECT_EQ(segBefore, segData);
  EXPECT_EQ(thermalBefore, thermalData);

  engine->DestroyScene(scene);
}

/////////////////////////////////////////////////
TEST_F(SkyTest, RoughnessSelectsMip)
{
  CHECK_SUPPORTED_ENGINE("ogre2");

  ScenePtr scene = DarkScene(engine);
  ASSERT_NE(nullptr, scene);

  // metal planes, which show only the sky's reflection
  std::vector<CameraPtr> cameras;
  for (double roughness : {0.0, 0.5, 1.0})
  {
    MaterialPtr metal = scene->CreateMaterial();
    metal->SetDiffuse(1.0, 1.0, 1.0);
    metal->SetRoughness(roughness);
    metal->SetMetalness(1.0);
    double y = (roughness - 0.5) * 4;
    AddPlane(scene, y, metal);
    cameras.push_back(CameraAbove(scene, y));
  }

  scene->SetSkyCubemap(TestCubeMips());
  scene->SetSkyEnabled(true);

  // a smooth reflection reads the first mip level (red), a fully rough one
  // the last (magenta), and roughness 0.5 one in between
  int smooth = Hue(PlaneColor(cameras[0]));
  int half = Hue(PlaneColor(cameras[1]));
  int rough = Hue(PlaneColor(cameras[2]));
  EXPECT_EQ(1, smooth) << PlaneColor(cameras[0]);
  EXPECT_EQ(5, rough) << PlaneColor(cameras[2]);
  EXPECT_NE(1, half) << PlaneColor(cameras[1]);
  EXPECT_NE(5, half) << PlaneColor(cameras[1]);

  engine->DestroyScene(scene);
}
