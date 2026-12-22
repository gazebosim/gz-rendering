/*
 * Copyright (C) 2021 Open Source Robotics Foundation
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

#include <cstring>

#include "CommonRenderingTest.hh"

#include <gz/common/Filesystem.hh>
#include <gz/common/Event.hh>

#include <gz/math/Color.hh>

#include "gz/rendering/Scene.hh"
#include "gz/rendering/WideAngleCamera.hh"

#include <gz/utils/ExtraTestMacros.hh>

using namespace gz;
using namespace rendering;

//////////////////////////////////////////////////
class WideAngleCameraTest: public CommonRenderingTest
{
};

/// \brief mutex for thread safety
std::mutex g_mutex;

/// \brief WideAngle buffer
unsigned char *g_buffer = nullptr;
unsigned char *g_bufferL8 = nullptr;
unsigned char *g_bufferL16 = nullptr;

/// \brief counter of received wideAngle msgs
int g_counter = 0;

//////////////////////////////////////////////////
/// \brief callback to get the wide angle camera image data
void OnNewWideAngleFrame(const unsigned char *_data,
                    unsigned int _width, unsigned int _height,
                    unsigned int _channels,
                    const std::string &_format)
{
  EXPECT_EQ(320u, _width);
  EXPECT_EQ(240u, _height);
  EXPECT_EQ(3u, _channels);

  std::lock_guard<std::mutex> lock(g_mutex);
  auto bufferSize = _width * _height * _channels;

  if (!g_buffer)
    g_buffer = new unsigned char[bufferSize];

  memcpy(g_buffer, _data, bufferSize);


  EXPECT_EQ("R8G8B8", _format);

  g_counter++;
}

//////////////////////////////////////////////////
/// \brief callback to get the wide angle camera image data
void OnNewWideAngleFrameMono(const unsigned char *_data,
                    unsigned int _width, unsigned int _height,
                    unsigned int _channels,
                    const std::string &_format)
{
  EXPECT_EQ(20u, _width);
  EXPECT_EQ(20u, _height);
  EXPECT_EQ(1u, _channels);

  std::lock_guard<std::mutex> lock(g_mutex);

  unsigned int bytesPerChannel = 0u;
  unsigned int bufferSize = 0u;
  if (_format == "L8")
  {
    bytesPerChannel = 1u;
    bufferSize = _width * _height * _channels * bytesPerChannel;
    if (!g_bufferL8)
      g_bufferL8 = new unsigned char[bufferSize];
    memcpy(g_bufferL8, _data, bufferSize);
  }
  else if (_format == "L16")
  {
    bytesPerChannel = 2u;
    bufferSize = _width * _height * _channels * bytesPerChannel;
    if (!g_bufferL16)
      g_bufferL16 = new unsigned char[bufferSize];
    memcpy(g_bufferL16, _data, bufferSize);
  }

  ASSERT_NE(0u, bytesPerChannel);
  ASSERT_NE(0u, bufferSize);

  g_counter++;
}

//////////////////////////////////////////////////
TEST_F(WideAngleCameraTest, GZ_UTILS_TEST_DISABLED_ON_WIN32(WideAngleCamera))
{
  gz::rendering::ScenePtr scene = engine->CreateScene("scene");
  ASSERT_NE(nullptr, scene);
  scene->SetAmbientLight(1.0, 1.0, 1.0);
  scene->SetBackgroundColor(0.2, 0.2, 0.2);

  rendering::VisualPtr root = scene->RootVisual();

  unsigned int width = 320u;
  unsigned int height = 240u;

  // Create Wide Angle camera
  auto camera = scene->CreateWideAngleCamera("WideAngleCamera");
  ASSERT_NE(camera, nullptr);

  CameraLens lens;
  lens.SetCustomMappingFunction(1.05, 4.0, AFT_TAN, 1.0, 0.0);
  lens.SetType(MFT_CUSTOM);
  lens.SetCutOffAngle(GZ_PI);

  camera->SetLens(lens);
  camera->SetHFOV(2.6);
  camera->SetImageWidth(width);
  camera->SetImageHeight(height);
  camera->SetAspectRatio(1.333);
  camera->SetLocalPosition(0.0, 0.0, 0.0);
  camera->SetLocalRotation(0.0, 0.0, 0.0);
  scene->RootVisual()->AddChild(camera);

  // create regular camera for comparison
  CameraPtr cameraRegular = scene->CreateCamera();
  ASSERT_NE(nullptr, camera);
  cameraRegular->SetImageWidth(width);
  cameraRegular->SetImageHeight(height);
  cameraRegular->SetAspectRatio(1.333);
  cameraRegular->SetHFOV(2.6);
  cameraRegular->SetLocalPosition(0.0, 0.0, 0.0);
  cameraRegular->SetLocalRotation(0.0, 0.0, 0.0);
  root->AddChild(cameraRegular);

  // create blue material
  MaterialPtr blue = scene->CreateMaterial();
  blue->SetAmbient(0.0, 0.0, 0.3);
  blue->SetDiffuse(0.0, 0.0, 0.8);
  blue->SetSpecular(0.5, 0.5, 0.5);

  // create box visual in front of cameras
  VisualPtr box = scene->CreateVisual();
  box->AddGeometry(scene->CreateBox());
  box->SetOrigin(0.0, 0.0, 0.0);
  box->SetLocalPosition(2, 0, 0);
  box->SetLocalScale(1, 1, 1);
  box->SetMaterial(blue);
  root->AddChild(box);

  // capture original image
  Image imageRegular = cameraRegular->CreateImage();
  cameraRegular->Capture(imageRegular);
  unsigned char *dataRegular = imageRegular.Data<unsigned char>();

  // Set a callback on the  camera sensor to get a wide angle camera frame
  gz::common::ConnectionPtr connection =
      camera->ConnectNewWideAngleFrame(
          std::bind(OnNewWideAngleFrame,
          std::placeholders::_1, std::placeholders::_2, std::placeholders::_3,
          std::placeholders::_4, std::placeholders::_5));
  ASSERT_NE(nullptr, connection);

  // Update once to create image
  camera->Update();
  EXPECT_EQ(1, g_counter);

  // Compare image pixels
  EXPECT_EQ(PF_R8G8B8, camera->ImageFormat());
  const unsigned int channelCount =
    PixelUtil::ChannelCount(camera->ImageFormat());
  const unsigned int step = width * channelCount;

  // verify both cameras can see the blue box in the middle
  unsigned int mid = static_cast<unsigned int>(
     height / 2.0 * step + step / 2.0);
  unsigned int r = g_buffer[mid];
  unsigned int g = g_buffer[mid + 1];
  unsigned int b = g_buffer[mid + 2];
  EXPECT_GT(b, g);
  EXPECT_GT(b, r);

  r = dataRegular[mid];
  g = dataRegular[mid + 1];
  b = dataRegular[mid + 2];
  EXPECT_GT(b, g);
  EXPECT_GT(b, r);

  // get sum of pixel colors in both wide angle camera and regular camera images
  unsigned int rSum = 0u;
  unsigned int gSum = 0u;
  unsigned int bSum = 0u;
  unsigned int rRegularSum = 0u;
  unsigned int gRegularSum = 0u;
  unsigned int bRegularSum = 0u;

  for (unsigned int i = 0; i < height; ++i)
  {
    for (unsigned int j = 0; j < step; j += channelCount)
    {
      unsigned int idx = i * step + j;
      rSum += g_buffer[idx];
      gSum += g_buffer[idx + 1];
      bSum += g_buffer[idx + 2];

      rRegularSum += dataRegular[idx];
      gRegularSum += dataRegular[idx + 1];
      bRegularSum += dataRegular[idx + 2];
    }
  }

  // wide angle camera image should not be black
  EXPECT_GT(rSum, 0u);
  EXPECT_GT(gSum, 0u);
  EXPECT_GT(bSum, 0u);

  // sum of regular camera image should be brighter than wide angle camera image
  // as there are more background visible
  EXPECT_GT(rRegularSum, rSum);
  EXPECT_GT(gRegularSum, rSum);
  EXPECT_GT(bRegularSum, rSum);

  // The wide angle camera should have more blue pixels than regular camera
  // because the box is larger in the image due to distortion
  EXPECT_GT(bSum, rRegularSum);

  if (engineToTest == "ogre")
  {
    // ogre engine for some reason does not properly apply materia colors
    // which is needed for the following test passes.
    return;
  }

  // Copy() reads the same frame back through CopyToBuffer(), and must match
  // the frame delivered to the callback
  Image image = camera->CreateImage();
  camera->Copy(image);
  EXPECT_EQ(0, memcmp(g_buffer, image.Data<unsigned char>(),
      width * height * channelCount));

  // Now coordinate convention test:
  //  Make sure it's not upside down, mirrored, etc.

  scene->SetBackgroundColor(0.0, 0.0, 0.0);

  // create red material
  MaterialPtr red = scene->CreateMaterial();
  red->SetAmbient(0.3, 0.0, 0.0);
  red->SetDiffuse(0.8, 0.0, 0.0);
  red->SetSpecular(0.5, 0.5, 0.5);

  // create box visual in a corner
  VisualPtr boxUpperLeft = scene->CreateVisual();
  boxUpperLeft->AddGeometry(scene->CreateBox());
  boxUpperLeft->SetOrigin(0.0, 0.0, 0.0);
  boxUpperLeft->SetLocalPosition(2, 4, 4);
  boxUpperLeft->SetLocalScale(1, 1, 1);
  boxUpperLeft->SetMaterial(red);
  root->AddChild(boxUpperLeft);

  // create green material
  MaterialPtr green = scene->CreateMaterial();
  green->SetAmbient(0.0, 0.3, 0.0);
  green->SetDiffuse(0.0, 0.8, 0.0);
  green->SetSpecular(0.5, 0.5, 0.5);

  // create box visual in a corner
  VisualPtr boxBottomRight = scene->CreateVisual();
  boxBottomRight->AddGeometry(scene->CreateBox());
  boxBottomRight->SetOrigin(0.0, 0.0, 0.0);
  boxBottomRight->SetLocalPosition(2, -4, -4);
  boxBottomRight->SetLocalScale(1, 1, 1);
  boxBottomRight->SetMaterial(green);
  root->AddChild(boxBottomRight);

  cameraRegular->Capture(imageRegular);
  camera->Update();
  EXPECT_EQ(2, g_counter);

  unsigned int rSumQ[2][2] = { { 0u, 0u }, { 0u, 0u } };
  unsigned int gSumQ[2][2] = { { 0u, 0u }, { 0u, 0u } };
  unsigned int bSumQ[2][2] = { { 0u, 0u }, { 0u, 0u } };
  unsigned int rRegularSumQ[2][2] = { { 0u, 0u }, { 0u, 0u } };
  unsigned int gRegularSumQ[2][2] = { { 0u, 0u }, { 0u, 0u } };
  unsigned int bRegularSumQ[2][2] = { { 0u, 0u }, { 0u, 0u } };

  for (unsigned int i = 0; i < height; ++i)
  {
    for (unsigned int j = 0; j < step; j += channelCount)
    {
      unsigned int idx = i * step + j;
      rSumQ[(j * 2u) / step][(i * 2u) / height] += g_buffer[idx];
      gSumQ[(j * 2u) / step][(i * 2u) / height] += g_buffer[idx + 1];
      bSumQ[(j * 2u) / step][(i * 2u) / height] += g_buffer[idx + 2];

      rRegularSumQ[(j * 2u) / step][(i * 2u) / height] += dataRegular[idx];
      gRegularSumQ[(j * 2u) / step][(i * 2u) / height] += dataRegular[idx + 1];
      bRegularSumQ[(j * 2u) / step][(i * 2u) / height] += dataRegular[idx + 2];
    }
  }

  // Normal Camera:
  //  Top left should have:
  //    - a lot of red
  //    - a bit of blue
  EXPECT_GT(rRegularSumQ[0][0], 0u);
  EXPECT_EQ(gRegularSumQ[0][0], 0u);
  EXPECT_GT(bRegularSumQ[0][0], 0u);
  EXPECT_GT(rRegularSumQ[0][0], bRegularSumQ[0][0]);

  // Wide Angle Camera:
  //  Top left should have:
  //    - a bit of red
  //    - a lot of blue
  EXPECT_GT(rSumQ[0][0], 0u);
  EXPECT_EQ(gSumQ[0][0], 0u);
  EXPECT_GT(bSumQ[0][0], 0u);
  EXPECT_LT(rSumQ[0][0], bSumQ[0][0]);

  EXPECT_GT(rRegularSumQ[0][0], rSumQ[0][0]);
  EXPECT_EQ(gRegularSumQ[0][0], gSumQ[0][0]);
  EXPECT_LT(bRegularSumQ[0][0], bSumQ[0][0]);

  // Normal Camera:
  //  Bottom right should have:
  //    - a lot of green
  //    - a bit of blue
  EXPECT_EQ(rRegularSumQ[1][1], 0u);
  EXPECT_GT(gRegularSumQ[1][1], 0u);
  EXPECT_GT(bRegularSumQ[1][1], 0u);
  EXPECT_GT(gRegularSumQ[1][1], bRegularSumQ[1][1]);

  // Wide Angle Camera:
  //  Bottom right should have:
  //    - a bit of green
  //    - a lot of blue
  EXPECT_EQ(rSumQ[1][1], 0u);
  EXPECT_GT(gSumQ[1][1], 0u);
  EXPECT_GT(bSumQ[1][1], 0u);
  EXPECT_LT(gSumQ[1][1], bSumQ[1][1]);

  EXPECT_EQ(rRegularSumQ[1][1], rSumQ[1][1]);
  EXPECT_GT(gRegularSumQ[1][1], gSumQ[1][1]);
  EXPECT_LT(bRegularSumQ[1][1], bSumQ[1][1]);

  // Normal Camera & Wide Angle Camera:
  //  Top right & Bottom left should have:
  //    - Only blue
  EXPECT_EQ(rRegularSumQ[1][0], 0u);
  EXPECT_EQ(gRegularSumQ[1][0], 0u);
  EXPECT_GT(bRegularSumQ[1][0], 0u);

  EXPECT_EQ(rSumQ[1][0], 0u);
  EXPECT_EQ(gSumQ[1][0], 0u);
  EXPECT_GT(bSumQ[1][0], 0u);

  // Wide Angle Camera must have more blue than Normal Camera
  EXPECT_LT(bRegularSumQ[1][0], bSumQ[1][0]);

  // Top right & Bottom left should be equal
  EXPECT_EQ(rRegularSumQ[1][0], rRegularSumQ[0][1]);
  EXPECT_EQ(gRegularSumQ[1][0], gRegularSumQ[0][1]);
  EXPECT_EQ(bRegularSumQ[1][0], bRegularSumQ[0][1]);

  EXPECT_EQ(rSumQ[1][0], rSumQ[0][1]);
  EXPECT_EQ(gSumQ[1][0], gSumQ[0][1]);
  EXPECT_EQ(bSumQ[1][0], bSumQ[0][1]);

  // Clean up
  delete [] g_buffer;
  g_buffer = nullptr;
  engine->DestroyScene(scene);
}

//////////////////////////////////////////////////
TEST_F(WideAngleCameraTest, GZ_UTILS_TEST_DISABLED_ON_WIN32(Projection))
{
  gz::rendering::ScenePtr scene = engine->CreateScene("scene");
  ASSERT_NE(nullptr, scene);
  scene->SetAmbientLight(1.0, 1.0, 1.0);
  scene->SetBackgroundColor(0.2, 0.2, 0.2);

  rendering::VisualPtr root = scene->RootVisual();

  unsigned int width = 320u;
  unsigned int height = 240u;
  // Create Wide Angle camera
  auto camera = scene->CreateWideAngleCamera("WideAngleCamera");
  ASSERT_NE(camera, nullptr);

  CameraLens lens;
  lens.SetCustomMappingFunction(1.05, 4.0, AFT_TAN, 1.0, 0.0);
  lens.SetType(MFT_CUSTOM);
  lens.SetCutOffAngle(GZ_PI);

  camera->SetLens(lens);
  camera->SetHFOV(2.6);
  camera->SetImageWidth(width);
  camera->SetImageHeight(height);
  camera->SetAspectRatio(1.333);
  camera->SetLocalPosition(0.0, 0.0, 0.0);
  camera->SetLocalRotation(0.0, 0.0, 0.0);
  scene->RootVisual()->AddChild(camera);

  camera->Update();

  // point directly in front of camera
  auto worldPoint = gz::math::Vector3d::UnitX;
  auto screenPt = camera->Project3d(worldPoint);
  EXPECT_FLOAT_EQ(camera->ImageWidth() * 0.5, screenPt.X());
  EXPECT_FLOAT_EQ(camera->ImageHeight() * 0.5, screenPt.Y());
  EXPECT_GT(screenPt.Z(), 0.0);
  EXPECT_LT(screenPt.Z(), 1.0);

  // point behind camera
  worldPoint = -gz::math::Vector3d::UnitX;
  screenPt = camera->Project3d(worldPoint);
  // z is distance of point from image center
  // in this case it'll be outside of image so greater than 1.0
  EXPECT_GT(screenPt.Z(), 1.0);

  // point at right side of camera image
  worldPoint = gz::math::Vector3d(1, -0.5, 0.0);
  screenPt = camera->Project3d(worldPoint);
  EXPECT_GT(screenPt.X(), camera->ImageWidth() * 0.5);
  EXPECT_FLOAT_EQ(camera->ImageHeight() * 0.5, screenPt.Y());
  EXPECT_GT(screenPt.Z(), 0.0);
  EXPECT_LT(screenPt.Z(), 1.0);

  // point at left side of camera image
  worldPoint = gz::math::Vector3d(1, 0.5, 0.0);
  screenPt = camera->Project3d(worldPoint);
  EXPECT_LT(screenPt.X(), camera->ImageWidth() * 0.5);
  EXPECT_FLOAT_EQ(camera->ImageHeight() * 0.5, screenPt.Y());
  EXPECT_GT(screenPt.Z(), 0.0);
  EXPECT_LT(screenPt.Z(), 1.0);

  // point at top half of camera image
  worldPoint = gz::math::Vector3d(1, 0.0, 0.5);
  screenPt = camera->Project3d(worldPoint);
  EXPECT_FLOAT_EQ(camera->ImageWidth() * 0.5, screenPt.X());
  EXPECT_LT(screenPt.Y(), camera->ImageHeight() * 0.5);
  EXPECT_GT(screenPt.Z(), 0.0);
  EXPECT_LT(screenPt.Z(), 1.0);

  // point at bottom half of camera image
  worldPoint = gz::math::Vector3d(1, 0.0, -0.5);
  screenPt = camera->Project3d(worldPoint);
  EXPECT_FLOAT_EQ(camera->ImageWidth() * 0.5, screenPt.X());
  EXPECT_GT(screenPt.Y(), camera->ImageHeight() * 0.5);
  EXPECT_GT(screenPt.Z(), 0.0);
  EXPECT_LT(screenPt.Z(), 1.0);

  // point at top left quadrant of camera image
  worldPoint = gz::math::Vector3d(1, 0.5, 0.5);
  screenPt = camera->Project3d(worldPoint);
  EXPECT_LT(screenPt.X(), camera->ImageWidth() * 0.5);
  EXPECT_LT(screenPt.Y(), camera->ImageHeight() * 0.5);
  EXPECT_GT(screenPt.Z(), 0.0);
  EXPECT_LT(screenPt.Z(), 1.0);

  // point at top right quadrant of camera image
  worldPoint = gz::math::Vector3d(1, -0.5, 0.5);
  screenPt = camera->Project3d(worldPoint);
  EXPECT_GT(screenPt.X(), camera->ImageWidth() * 0.5);
  EXPECT_LT(screenPt.Y(), camera->ImageHeight() * 0.5);
  EXPECT_GT(screenPt.Z(), 0.0);
  EXPECT_LT(screenPt.Z(), 1.0);

  // point at bottom left quadrant of camera image
  worldPoint = gz::math::Vector3d(1, 0.5, -0.5);
  screenPt = camera->Project3d(worldPoint);
  EXPECT_LT(screenPt.X(), camera->ImageWidth() * 0.5);
  EXPECT_GT(screenPt.Y(), camera->ImageHeight() * 0.5);
  EXPECT_GT(screenPt.Z(), 0.0);
  EXPECT_LT(screenPt.Z(), 1.0);

  // point at bottom right quadrant of camera image
  worldPoint = gz::math::Vector3d(1, -0.5, -0.5);
  screenPt = camera->Project3d(worldPoint);
  EXPECT_GT(screenPt.X(), camera->ImageWidth() * 0.5);
  EXPECT_GT(screenPt.Y(), camera->ImageHeight() * 0.5);
  EXPECT_GT(screenPt.Z(), 0.0);
  EXPECT_LT(screenPt.Z(), 1.0);

  // Clean up
  engine->DestroyScene(scene);

  ASSERT_EQ(1u, camera.use_count());
}

//////////////////////////////////////////////////
// Copy() returns the frame rendered just before it, checked against the
// background colour of an empty scene rather than against another copy
TEST_F(WideAngleCameraTest, GZ_UTILS_TEST_DISABLED_ON_WIN32(CopyBackground))
{
  if (engineToTest != "ogre2")
    GTEST_SKIP() << "Checked on ogre2 only";

  gz::rendering::ScenePtr scene = engine->CreateScene("scene");
  ASSERT_NE(nullptr, scene);

  const unsigned int width = 65u;
  const unsigned int height = 33u;
  auto camera = scene->CreateWideAngleCamera("WideAngleCamera");
  ASSERT_NE(camera, nullptr);
  CameraLens lens;
  lens.SetCustomMappingFunction(1.05, 4.0, AFT_TAN, 1.0, 0.0);
  lens.SetType(MFT_CUSTOM);
  lens.SetCutOffAngle(GZ_PI);
  camera->SetLens(lens);
  camera->SetHFOV(2.6);
  camera->SetImageWidth(width);
  camera->SetImageHeight(height);
  scene->RootVisual()->AddChild(camera);

  // 0 and 1 map to 0 and 255 whether or not the target is sRGB. Each frame
  // differs from the one before, so that a stale frame shows.
  const math::Color colors[] = {{1, 0, 0}, {0, 1, 0}, {0, 0, 1}, {1, 1, 0}};
  for (size_t i = 0; i < 4; ++i)
  {
    scene->SetBackgroundColor(colors[i]);
    camera->Update();

    Image image = camera->CreateImage();
    ASSERT_EQ(PF_R8G8B8, image.Format());
    camera->Copy(image);
    const unsigned char *data = image.Data<unsigned char>();
    const unsigned char expected[3] = {
        static_cast<unsigned char>(colors[i].R() * 255),
        static_cast<unsigned char>(colors[i].G() * 255),
        static_cast<unsigned char>(colors[i].B() * 255)};
    size_t wrong = 0;
    for (size_t p = 0; p < width * height; ++p)
      wrong += memcmp(data + p * 3, expected, 3) != 0;
    EXPECT_EQ(0u, wrong) << "frame " << i << ": first pixel "
        << int(data[0]) << " " << int(data[1]) << " " << int(data[2]);
  }

  // Clean up
  engine->DestroyScene(scene);
}

//////////////////////////////////////////////////
TEST_F(WideAngleCameraTest,
       GZ_UTILS_TEST_DISABLED_ON_WIN32(WideAngleCameraMono))
{
  gz::rendering::ScenePtr scene = engine->CreateScene("scene");
  ASSERT_NE(nullptr, scene);
  scene->SetAmbientLight(1.0, 1.0, 1.0);
  scene->SetBackgroundColor(0.2, 0.2, 0.2);

  rendering::VisualPtr root = scene->RootVisual();

  unsigned int width = 20u;
  unsigned int height = 20u;

  // Create Wide Angle camera
  auto cameraL8 = scene->CreateWideAngleCamera("WideAngleCameraL8");
  ASSERT_NE(cameraL8, nullptr);
  cameraL8->SetImageFormat(PF_L8);

  auto cameraL16 = scene->CreateWideAngleCamera("WideAngleCameraL16");
  ASSERT_NE(cameraL16, nullptr);
  cameraL16->SetImageFormat(PF_L16);

  CameraLens lens;
  lens.SetCustomMappingFunction(1.05, 4.0, AFT_TAN, 1.0, 0.0);
  lens.SetType(MFT_CUSTOM);
  lens.SetCutOffAngle(GZ_PI);

  cameraL8->SetLens(lens);
  cameraL8->SetHFOV(2.6);
  cameraL8->SetImageWidth(width);
  cameraL8->SetImageHeight(height);
  scene->RootVisual()->AddChild(cameraL8);

  cameraL16->SetLens(lens);
  cameraL16->SetHFOV(2.6);
  cameraL16->SetImageWidth(width);
  cameraL16->SetImageHeight(height);
  scene->RootVisual()->AddChild(cameraL16);

  // create blue material
  MaterialPtr blue = scene->CreateMaterial();
  blue->SetAmbient(0.0, 0.0, 0.3);
  blue->SetDiffuse(0.0, 0.0, 0.8);
  blue->SetSpecular(0.5, 0.5, 0.5);

  // create box visual in front of cameras
  VisualPtr box = scene->CreateVisual();
  box->AddGeometry(scene->CreateBox());
  box->SetOrigin(0.0, 0.0, 0.0);
  box->SetLocalPosition(2, 0, 0);
  box->SetLocalScale(1, 1, 1);
  box->SetMaterial(blue);
  root->AddChild(box);

  // Set a callback on the  camera sensor to get a wide angle camera frame
  gz::common::ConnectionPtr connection =
      cameraL8->ConnectNewWideAngleFrame(
          std::bind(OnNewWideAngleFrameMono,
          std::placeholders::_1, std::placeholders::_2, std::placeholders::_3,
          std::placeholders::_4, std::placeholders::_5));
  ASSERT_NE(nullptr, connection);
  gz::common::ConnectionPtr connection2 =
      cameraL16->ConnectNewWideAngleFrame(
          std::bind(OnNewWideAngleFrameMono,
          std::placeholders::_1, std::placeholders::_2, std::placeholders::_3,
          std::placeholders::_4, std::placeholders::_5));
  ASSERT_NE(nullptr, connection2);

  g_counter = 0;

  // Update and verify
  cameraL8->Update();
  EXPECT_EQ(1, g_counter);

  cameraL16->Update();
  EXPECT_EQ(2, g_counter);

  // Verify image format
  EXPECT_EQ(PF_L8, cameraL8->ImageFormat());
  EXPECT_EQ(PF_L16, cameraL16->ImageFormat());

  // verify cameras can see the box in the middle and the pixel color value
  // should be darker than the background (pixel at top center of image)
  const unsigned int step = width;
  unsigned int topMid = static_cast<unsigned int>(
     step / 2.0);
  unsigned int mid = static_cast<unsigned int>(
     height / 2.0 * step + step / 2.0);
  unsigned int topMidValue8 = g_bufferL8[topMid];
  uint16_t topMidValue16 = reinterpret_cast<uint16_t *>(g_bufferL16)[topMid];
  unsigned int midValue8 = g_bufferL8[mid];
  uint16_t midValue16 = reinterpret_cast<uint16_t *>(g_bufferL16)[mid];

  EXPECT_GT(topMidValue8, midValue8);
  EXPECT_GT(topMidValue16, midValue16);

  // Clean up
  delete [] g_bufferL8;
  g_bufferL8 = nullptr;
  delete [] g_bufferL16;
  g_bufferL16 = nullptr;
  engine->DestroyScene(scene);
}

//////////////////////////////////////////////////
// A simulation removes a sensor and adds it again with the same name when
// a model is removed and spawned again. The destroyed camera must leave
// the scene and the new camera must work, both in the same scene and in a
// new scene.
TEST_F(WideAngleCameraTest,
       GZ_UTILS_TEST_DISABLED_ON_WIN32(RecreateWithSameName))
{
  const unsigned int width = 320u;
  const unsigned int height = 240u;

  auto buildScene = [](rendering::ScenePtr _scene, const math::Color &_color)
  {
    _scene->SetAmbientLight(1.0, 1.0, 1.0);
    _scene->SetBackgroundColor(0.0, 0.0, 0.0);
    MaterialPtr material = _scene->CreateMaterial();
    material->SetAmbient(_color);
    material->SetDiffuse(_color);
    VisualPtr box = _scene->CreateVisual();
    box->AddGeometry(_scene->CreateBox());
    box->SetLocalPosition(2.0, 0.0, 0.0);
    box->SetMaterial(material);
    _scene->RootVisual()->AddChild(box);
  };

  // Check the center pixel of the first frame from each new camera.
  auto createAndCheck = [&](rendering::ScenePtr _scene,
                            const math::Color &_expected)
  {
    auto camera = _scene->CreateWideAngleCamera("WideAngleCamera");
    EXPECT_NE(nullptr, camera);
    if (!camera)
      return camera;
    camera->SetImageWidth(width);
    camera->SetImageHeight(height);
    // At 180 degrees, Ogre's perspective camera used to invert its bounds.
    camera->SetHFOV(GZ_PI);
    _scene->RootVisual()->AddChild(camera);

    gz::common::ConnectionPtr connection =
        camera->ConnectNewWideAngleFrame(
            std::bind(OnNewWideAngleFrame,
            std::placeholders::_1, std::placeholders::_2,
            std::placeholders::_3, std::placeholders::_4,
            std::placeholders::_5));
    {
      // Drop any earlier frame, so the checks below see this camera's
      std::lock_guard<std::mutex> lock(g_mutex);
      delete [] g_buffer;
      g_buffer = nullptr;
      g_counter = 0;
    }
    camera->Update();
    std::lock_guard<std::mutex> lock(g_mutex);
    EXPECT_EQ(1, g_counter);
    EXPECT_NE(nullptr, g_buffer);
    if (g_buffer)
    {
      const unsigned int center = (height / 2 * width + width / 2) * 3;
      if (_expected == math::Color::Red)
      {
        EXPECT_GT(g_buffer[center], 100);
        EXPECT_LT(g_buffer[center + 1], 50);
      }
      else
      {
        EXPECT_LT(g_buffer[center], 50);
        EXPECT_GT(g_buffer[center + 1], 100);
      }
    }
    return camera;
  };

  gz::rendering::ScenePtr scene = engine->CreateScene("scene");
  ASSERT_NE(nullptr, scene);
  buildScene(scene, math::Color::Red);
  auto camera = createAndCheck(scene, math::Color::Red);
  ASSERT_NE(nullptr, camera);

  // same scene
  scene->DestroySensor(camera);
  EXPECT_FALSE(scene->RootVisual()->HasChild(camera));
  camera = createAndCheck(scene, math::Color::Red);
  ASSERT_NE(nullptr, camera);

  // A stale frame from the first scene would still show a red box.
  engine->DestroyScene(scene);
  scene = engine->CreateScene("scene2");
  ASSERT_NE(nullptr, scene);
  buildScene(scene, math::Color::Green);
  camera = createAndCheck(scene, math::Color::Green);
  ASSERT_NE(nullptr, camera);

  // Clean up
  delete [] g_buffer;
  g_buffer = nullptr;
  engine->DestroyScene(scene);
}

//////////////////////////////////////////////////
TEST_F(WideAngleCameraTest, GZ_UTILS_TEST_DISABLED_ON_WIN32(ClipPlanes))
{
  gz::rendering::ScenePtr scene = engine->CreateScene("scene");
  ASSERT_NE(nullptr, scene);
  scene->SetAmbientLight(1.0, 1.0, 1.0);
  scene->SetBackgroundColor(0.0, 0.0, 0.0);

  // Red box at 0.3 m (front face at 0.25 m)
  rendering::MaterialPtr red = scene->CreateMaterial();
  red->SetAmbient(1.0, 0.0, 0.0);
  red->SetDiffuse(1.0, 0.0, 0.0);
  rendering::VisualPtr redBox = scene->CreateVisual();
  redBox->AddGeometry(scene->CreateBox());
  redBox->SetLocalPosition(0.3, 0.0, 0.0);
  redBox->SetLocalScale(0.1, 0.1, 0.1);
  redBox->SetMaterial(red);
  scene->RootVisual()->AddChild(redBox);

  // Green box at 2.0 m (front face at 1.5 m)
  rendering::MaterialPtr green = scene->CreateMaterial();
  green->SetAmbient(0.0, 1.0, 0.0);
  green->SetDiffuse(0.0, 1.0, 0.0);
  rendering::VisualPtr greenBox = scene->CreateVisual();
  greenBox->AddGeometry(scene->CreateBox());
  greenBox->SetLocalPosition(2.0, 0.0, 0.0);
  greenBox->SetMaterial(green);
  scene->RootVisual()->AddChild(greenBox);

  const unsigned int width = 320u;
  const unsigned int height = 240u;
  const unsigned int center = (height / 2 * width + width / 2) * 3;

  auto camera = scene->CreateWideAngleCamera("WideAngleCamera");
  ASSERT_NE(nullptr, camera);
  camera->SetImageWidth(width);
  camera->SetImageHeight(height);
  camera->SetHFOV(GZ_PI);
  camera->SetNearClipPlane(0.5);
  camera->SetFarClipPlane(10.0);
  scene->RootVisual()->AddChild(camera);

  gz::common::ConnectionPtr connection =
      camera->ConnectNewWideAngleFrame(
          std::bind(OnNewWideAngleFrame,
          std::placeholders::_1, std::placeholders::_2,
          std::placeholders::_3, std::placeholders::_4,
          std::placeholders::_5));

  auto captureAndCheck = [&](int _rMin, int _rMax, int _gMin, int _gMax)
  {
    {
      std::lock_guard<std::mutex> lock(g_mutex);
      delete [] g_buffer;
      g_buffer = nullptr;
      g_counter = 0;
    }
    camera->Update();
    std::lock_guard<std::mutex> lock(g_mutex);
    ASSERT_EQ(1, g_counter);
    ASSERT_NE(nullptr, g_buffer);
    EXPECT_GE(g_buffer[center], _rMin);
    EXPECT_LE(g_buffer[center], _rMax);
    EXPECT_GE(g_buffer[center + 1], _gMin);
    EXPECT_LE(g_buffer[center + 1], _gMax);
  };

  // Near clip 0.5 m clips the red box (at 0.3 m); green box (at 2.0 m) is seen
  captureAndCheck(0, 50, 100, 255);

  // Far clip 1.0 m clips the green box too; only black background is seen
  camera->SetFarClipPlane(1.0);
  captureAndCheck(0, 20, 0, 20);

  // Near clip 0.1 m brings the red box back into view
  camera->SetNearClipPlane(0.1);
  captureAndCheck(100, 255, 0, 50);

  // Clean up
  delete [] g_buffer;
  g_buffer = nullptr;
  engine->DestroyScene(scene);
}
