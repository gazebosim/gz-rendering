/*
 * Copyright (C) 2018 Open Source Robotics Foundation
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

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstring>
#include <string>
#include <thread>
#include <vector>

#include "CommonRenderingTest.hh"

#include <gz/common/Filesystem.hh>
#include <gz/common/Event.hh>

#include "gz/rendering/DepthCamera.hh"
#include "gz/rendering/GaussianNoisePass.hh"
#include "gz/rendering/ParticleEmitter.hh"
#include "gz/rendering/RenderPassSystem.hh"
#include "gz/rendering/Scene.hh"

#include <gz/utils/ExtraTestMacros.hh>

constexpr double DEPTH_TOL = 1e-4;
constexpr double DOUBLE_TOL = 1e-6;

unsigned int g_depthCounter = 0;
unsigned int g_pointCloudCounter = 0;

/////////////////////////////////////////////////
void OnNewDepthFrame(float *_scanDest, const float *_scan,
                  unsigned int _width, unsigned int _height,
                  unsigned int _channels,
                  const std::string &/*_format*/)
{
  EXPECT_EQ(256u, _width);
  EXPECT_EQ(256u, _height);
  EXPECT_EQ(1u, _channels);

  const auto size = _width * _height * _channels;
  memcpy(_scanDest, _scan, size * sizeof(float));
  g_depthCounter++;
}

/////////////////////////////////////////////////
void OnNewRgbPointCloud(float *_scanDest, const float *_scan,
                  unsigned int _width, unsigned int _height,
                  unsigned int _channels,
                  const std::string &/*_format*/)
{
  EXPECT_EQ(256u, _width);
  EXPECT_EQ(256u, _height);
  EXPECT_EQ(4u, _channels);

  const auto size = _width * _height * _channels;
  memcpy(_scanDest, _scan, size * sizeof(float));
  g_pointCloudCounter++;
}


/////////////////////////////////////////////////
class DepthCameraTest: public CommonRenderingTest
{
};

/////////////////////////////////////////////////
TEST_F(DepthCameraTest, GZ_UTILS_TEST_DISABLED_ON_WIN32(DepthCameraBoxes))
{
  int imgWidth_ = 256;
  int imgHeight_ = 256;
  double aspectRatio_ = imgWidth_/imgHeight_;

  double unitBoxSize = 1.0;
  gz::math::Vector3d boxPosition(1.8, 0.0, 0.0);

  gz::rendering::ScenePtr scene = engine->CreateScene("scene");
  ASSERT_NE(nullptr, scene);

  // red background
  scene->SetBackgroundColor(1.0, 0.0, 0.0);

  // Create an scene with a box in it
  scene->SetAmbientLight(1.0, 1.0, 1.0);
  gz::rendering::VisualPtr root = scene->RootVisual();

  // create blue material
  gz::rendering::MaterialPtr blue = scene->CreateMaterial();
  blue->SetAmbient(0.0, 0.0, 1.0);
  blue->SetDiffuse(0.0, 0.0, 1.0);
  blue->SetSpecular(0.0, 0.0, 1.0);

  // create box visual
  gz::rendering::VisualPtr box = scene->CreateVisual();
  box->AddGeometry(scene->CreateBox());
  box->SetOrigin(0.0, 0.0, 0.0);
  box->SetLocalPosition(boxPosition);
  box->SetLocalRotation(0, 0, 0);
  box->SetLocalScale(unitBoxSize, unitBoxSize, unitBoxSize);
  box->SetMaterial(blue);
  root->AddChild(box);
  {
    double farDist = 10.0;
    double nearDist = 0.15;
    double hfov_ = 1.05;
    // Create depth camera
    auto depthCamera = scene->CreateDepthCamera("DepthCamera");
    ASSERT_NE(depthCamera, nullptr);

    gz::math::Pose3d testPose(gz::math::Vector3d(0, 0, 0),
        gz::math::Quaterniond::Identity);
    depthCamera->SetLocalPose(testPose);

    // Configure depth camera
    depthCamera->SetImageWidth(imgWidth_);
    EXPECT_EQ(depthCamera->ImageWidth(),
      static_cast<unsigned int>(imgWidth_));
    depthCamera->SetImageHeight(imgHeight_);
    EXPECT_EQ(depthCamera->ImageHeight(),
      static_cast<unsigned int>(imgHeight_));
    depthCamera->SetFarClipPlane(farDist);
    EXPECT_NEAR(depthCamera->FarClipPlane(), farDist, DOUBLE_TOL);
    depthCamera->SetNearClipPlane(nearDist);
    EXPECT_NEAR(depthCamera->NearClipPlane(), nearDist, DOUBLE_TOL);
    depthCamera->SetAspectRatio(aspectRatio_);
    EXPECT_NEAR(depthCamera->AspectRatio(), aspectRatio_, DOUBLE_TOL);
    depthCamera->SetHFOV(hfov_);
    EXPECT_NEAR(depthCamera->HFOV().Radian(), hfov_, DOUBLE_TOL);

    depthCamera->CreateDepthTexture();
    scene->RootVisual()->AddChild(depthCamera);

    // Set a callback on the  camera sensor to get a depth camera frame
    float *scan = new float[imgHeight_ * imgWidth_];
    gz::common::ConnectionPtr connection =
      depthCamera->ConnectNewDepthFrame(
          std::bind(&::OnNewDepthFrame, scan,
            std::placeholders::_1, std::placeholders::_2, std::placeholders::_3,
            std::placeholders::_4, std::placeholders::_5));

    // rgb point cloud data callback
    unsigned int pointCloudChannelCount = 4u;
    float *pointCloudData = new float[
        imgHeight_ * imgWidth_ * pointCloudChannelCount];
    gz::common::ConnectionPtr connection2 =
      depthCamera->ConnectNewRgbPointCloud(
          std::bind(&::OnNewRgbPointCloud, pointCloudData,
            std::placeholders::_1, std::placeholders::_2, std::placeholders::_3,
            std::placeholders::_4, std::placeholders::_5));

    // update and verify we get new data
    g_depthCounter = 0u;
    g_pointCloudCounter = 0u;
    depthCamera->Update();
    scene->SetTime(scene->Time() + std::chrono::milliseconds(16));
    EXPECT_EQ(1u, g_depthCounter);
    EXPECT_EQ(1u, g_pointCloudCounter);

    // compute mid, left, and right indices to be used later for retrieving data
    // from depth and point cloud image

    // depth image indices
    int midWidth = static_cast<int>(depthCamera->ImageWidth() * 0.5);
    int midHeight = static_cast<int>(depthCamera->ImageHeight() * 0.5);
    int mid = midHeight * depthCamera->ImageWidth() + midWidth -1;
    double expectedRangeAtMidPoint = boxPosition.X() - unitBoxSize * 0.5;
    int left = midHeight * depthCamera->ImageWidth();
    int right = (midHeight+1) * depthCamera->ImageWidth() - 1;

    // point cloud image indices
    int pcMid = midHeight * depthCamera->ImageWidth() * pointCloudChannelCount
        + (midWidth-1) * pointCloudChannelCount;
    int pcLeft = midHeight * depthCamera->ImageWidth() * pointCloudChannelCount;
    int pcRight = (midHeight+1)
        * (depthCamera->ImageWidth() * pointCloudChannelCount)
        - pointCloudChannelCount;

    float maxVal = gz::math::INF_D;

    // Verify Depth
    // Depth sensor should see box in the middle of the image
    EXPECT_NEAR(expectedRangeAtMidPoint, scan[mid], DEPTH_TOL);
    // The left and right side of the depth frame should be max value
    EXPECT_FLOAT_EQ(maxVal, scan[left]);
    EXPECT_FLOAT_EQ(maxVal, scan[right]);

    // Verify Point Cloud XYZ values
    {
      // check mid point
      float mx = pointCloudData[pcMid];
      float my = pointCloudData[pcMid + 1];
      float mz = pointCloudData[pcMid + 2];
      EXPECT_FLOAT_EQ(scan[mid], mx);

      // check left and right points
      float lx = pointCloudData[pcLeft];
      float ly = pointCloudData[pcLeft + 1];
      float lz = pointCloudData[pcLeft + 2];
      EXPECT_FLOAT_EQ(maxVal, ly);
      EXPECT_FLOAT_EQ(maxVal, lz);
      EXPECT_FLOAT_EQ(scan[left], lx);

      float rx = pointCloudData[pcRight];
      float ry = pointCloudData[pcRight + 1];
      float rz = pointCloudData[pcRight + 2];
      EXPECT_FLOAT_EQ(maxVal, rx);
      EXPECT_FLOAT_EQ(maxVal, ry);
      EXPECT_FLOAT_EQ(maxVal, rz);
      EXPECT_FLOAT_EQ(scan[right], rx);

      // point to the left of mid point should have larger y value than mid
      // point, which in turn should have large y value than point to the
      // right of mid point
      float midLeftY = pointCloudData[pcMid + 1 - pointCloudChannelCount];
      float midRightY = pointCloudData[pcMid + 1 + pointCloudChannelCount];
      EXPECT_GT(midLeftY, my);
      EXPECT_GT(my, midRightY);
      EXPECT_GT(midLeftY, 0.0);
      EXPECT_LT(midRightY, 0.0);

      // all points on the box should have the same z position
      float midLeftZ = pointCloudData[pcMid + 2 - pointCloudChannelCount];
      float midRightZ = pointCloudData[pcMid + 2 + pointCloudChannelCount];
      EXPECT_NEAR(mz, midLeftZ, DEPTH_TOL);
      EXPECT_NEAR(mz, midRightZ, DEPTH_TOL);

      // Verify Point Cloud RGB values
      // The mid point should be blue
      float mc = pointCloudData[pcMid + 3];
      uint32_t *mrgba = reinterpret_cast<uint32_t *>(&mc);
      unsigned int mr = *mrgba >> 24 & 0xFF;
      unsigned int mg = *mrgba >> 16 & 0xFF;
      unsigned int mb = *mrgba >> 8 & 0xFF;
      unsigned int ma = *mrgba >> 0 & 0xFF;
      EXPECT_EQ(0u, mr);
      EXPECT_EQ(0u, mg);
      EXPECT_GT(mb, 0u);

      // Far left and right points should be red (background color)
      float lc = pointCloudData[pcLeft + 3];
      uint32_t *lrgba = reinterpret_cast<uint32_t *>(&lc);
      unsigned int lr = *lrgba >> 24 & 0xFF;
      unsigned int lg = *lrgba >> 16 & 0xFF;
      unsigned int lb = *lrgba >> 8 & 0xFF;
      unsigned int la = *lrgba >> 0 & 0xFF;

      EXPECT_EQ(255u, lr);
      EXPECT_EQ(0u, lg);
      EXPECT_EQ(0u, lb);

      float rc = pointCloudData[pcRight + 3];
      uint32_t *rrgba = reinterpret_cast<uint32_t *>(&rc);
      unsigned int rr = *rrgba >> 24 & 0xFF;
      unsigned int rg = *rrgba >> 16 & 0xFF;
      unsigned int rb = *rrgba >> 8 & 0xFF;
      unsigned int ra = *rrgba >> 0 & 0xFF;

      EXPECT_EQ(255u, rr);
      EXPECT_EQ(0u, rg);
      EXPECT_EQ(0u, rb);

      // Note: internal texture format used is RGB with no alpha channel
      // We observed the values can be either 255 or 0 but graphics card
      // drivers are free to fill it with any value they want.
      // This should be fixed in ogre 2.2 in gz-rendering6 which forbids
      // the use of RGB format.
      // see https://github.com/gazebosim/gz-rendering/issues/315
      EXPECT_TRUE(255u == ma || 0u == ma);
      EXPECT_TRUE(255u == la || 0u == la);
      EXPECT_TRUE(255u == ra || 0u == ra);
    }

    // Check that for a box closer than NearClipPlane() (0.5 * nearDist),
    // it is clipped by the camera frustum (returns maxVal)
    gz::math::Vector3d boxPositionNear(
        unitBoxSize * 0.5 + nearDist * 0.5, 0.0, 0.0);
    box->SetLocalPosition(boxPositionNear);

    // update and verify we get new data
    g_depthCounter = 0u;
    g_pointCloudCounter = 0u;
    depthCamera->Update();
    scene->SetTime(scene->Time() + std::chrono::milliseconds(16));
    EXPECT_EQ(1u, g_depthCounter);
    EXPECT_EQ(1u, g_pointCloudCounter);

    // Verify Depth
    // box clipped by near plane so all should return maxVal
    EXPECT_FLOAT_EQ(maxVal, scan[mid]);
    EXPECT_FLOAT_EQ(maxVal, scan[left]);
    EXPECT_FLOAT_EQ(maxVal, scan[right]);

    // Verify Point Cloud XYZ
    {
      // all points should be maxVal
      for (unsigned int i = 0; i < depthCamera->ImageHeight(); ++i)
      {
        unsigned int step = i*depthCamera->ImageWidth()*pointCloudChannelCount;
        for (unsigned int j = 0; j < depthCamera->ImageWidth(); ++j)
        {
          float x = pointCloudData[step + j*pointCloudChannelCount];
          float y = pointCloudData[step + j*pointCloudChannelCount + 1];
          float z = pointCloudData[step + j*pointCloudChannelCount + 2];
          EXPECT_FLOAT_EQ(maxVal, x);
          EXPECT_FLOAT_EQ(maxVal, y);
          EXPECT_FLOAT_EQ(maxVal, z);
         }
      }

      // Verify Point Cloud RGB
      // all points should be red (background color)
      for (unsigned int i = 0; i < depthCamera->ImageHeight(); ++i)
      {
        unsigned int step = i*depthCamera->ImageWidth()*pointCloudChannelCount;
        for (unsigned int j = 0; j < depthCamera->ImageWidth(); ++j)
        {
          float color = pointCloudData[step + j*pointCloudChannelCount + 3];
          uint32_t *rgba = reinterpret_cast<uint32_t *>(&color);
          unsigned int r = *rgba >> 24 & 0xFF;
          unsigned int g = *rgba >> 16 & 0xFF;
          unsigned int b = *rgba >> 8 & 0xFF;
          unsigned int a = *rgba >> 0 & 0xFF;
          EXPECT_EQ(255u, r);
          EXPECT_EQ(0u, g);
          EXPECT_EQ(0u, b);
          EXPECT_EQ(255u, a);
        }
      }
    }

    // Check that for a box really far it returns max val
    gz::math::Vector3d boxPositionFar(
        unitBoxSize * 0.5 + farDist * 1.5, 0.0, 0.0);
    box->SetLocalPosition(boxPositionFar);

    // update and verify we get new data
    g_depthCounter = 0u;
    g_pointCloudCounter = 0u;
    depthCamera->Update();
    scene->SetTime(scene->Time() + std::chrono::milliseconds(16));
    EXPECT_EQ(1u, g_depthCounter);
    EXPECT_EQ(1u, g_pointCloudCounter);

    // Verify Depth
    {
      // box not detected so all should return max val
      EXPECT_FLOAT_EQ(maxVal, scan[mid]);
      EXPECT_FLOAT_EQ(maxVal, scan[left]);
      EXPECT_FLOAT_EQ(maxVal, scan[right]);
    }

    // Verify Point Cloud XYZ
    {
      // all points should be maxVal
      for (unsigned int i = 0; i < depthCamera->ImageHeight(); ++i)
      {
        unsigned int step = i*depthCamera->ImageWidth()*pointCloudChannelCount;
        for (unsigned int j = 0; j < depthCamera->ImageWidth(); ++j)
        {
          float x = pointCloudData[step + j*pointCloudChannelCount];
          float y = pointCloudData[step + j*pointCloudChannelCount + 1];
          float z = pointCloudData[step + j*pointCloudChannelCount + 2];
          EXPECT_FLOAT_EQ(maxVal, x);
          EXPECT_FLOAT_EQ(maxVal, y);
          EXPECT_FLOAT_EQ(maxVal, z);
        }
      }

      // Verify Point Cloud RGB
      // all points should be red (background color)
      for (unsigned int i = 0; i < depthCamera->ImageHeight(); ++i)
      {
        unsigned int step = i*depthCamera->ImageWidth()*pointCloudChannelCount;
        for (unsigned int j = 0; j < depthCamera->ImageWidth(); ++j)
        {
          float color = pointCloudData[step + j*pointCloudChannelCount + 3];
          uint32_t *rgba = reinterpret_cast<uint32_t *>(&color);
          unsigned int r = *rgba >> 24 & 0xFF;
          unsigned int g = *rgba >> 16 & 0xFF;
          unsigned int b = *rgba >> 8 & 0xFF;
          unsigned int a = *rgba >> 0 & 0xFF;
          EXPECT_EQ(255u, r);
          EXPECT_EQ(0u, g);
          EXPECT_EQ(0u, b);
          EXPECT_EQ(255u, a);
        }
      }
    }

    // Check that the depth values for a box do not warp.
    gz::math::Vector3d boxPositionFillFrame(
        unitBoxSize * 0.5 + 0.2, 0.0, 0.0);
    box->SetLocalPosition(boxPositionFillFrame);

    // update and verify we get new data
    g_depthCounter = 0u;
    g_pointCloudCounter = 0u;
    depthCamera->Update();
    scene->SetTime(scene->Time() + std::chrono::milliseconds(16));
    EXPECT_EQ(1u, g_depthCounter);
    EXPECT_EQ(1u, g_pointCloudCounter);

    double expectedRange = boxPositionFillFrame.X() - unitBoxSize * 0.5;

    // Verify Depth
    {
      // all points should have the same depth value
      EXPECT_FLOAT_EQ(expectedRange, scan[mid]);
      EXPECT_FLOAT_EQ(expectedRange, scan[left]);
      // Used a slightly higher tol for ogre1.x on arm-based mac
      EXPECT_NEAR(expectedRange, scan[right], 1e-6);
    }
    // Verify Point Cloud XYZ
    {
      // all points should have the same X value
      for (unsigned int i = 0; i < depthCamera->ImageHeight(); ++i)
      {
        unsigned int step = i*depthCamera->ImageWidth()*pointCloudChannelCount;
        for (unsigned int j = 0; j < depthCamera->ImageWidth(); ++j)
        {
          float x = pointCloudData[step + j*pointCloudChannelCount];
          EXPECT_NEAR(expectedRange, x, DOUBLE_TOL);
        }
      }

      // Verify Point Cloud RGB
      // all points should be blue
      for (unsigned int i = 0; i < depthCamera->ImageHeight(); ++i)
      {
        unsigned int step = i*depthCamera->ImageWidth()*pointCloudChannelCount;
        for (unsigned int j = 0; j < depthCamera->ImageWidth(); ++j)
        {
          float color = pointCloudData[step + j*pointCloudChannelCount + 3];
          uint32_t *rgba = reinterpret_cast<uint32_t *>(&color);
          unsigned int r = *rgba >> 24 & 0xFF;
          unsigned int g = *rgba >> 16 & 0xFF;
          unsigned int b = *rgba >> 8 & 0xFF;
          unsigned int a = *rgba >> 0 & 0xFF;
          EXPECT_EQ(0u, r);
          EXPECT_EQ(0u, g);
          EXPECT_GT(b, 0u);
          EXPECT_EQ(255u, a);
        }
      }
    }

    // Clean up
    connection.reset();
    delete [] scan;
    if (pointCloudData)
      delete [] pointCloudData;
  }

  engine->DestroyScene(scene);
}


/////////////////////////////////////////////////
TEST_F(DepthCameraTest, DepthCameraParticles)
{
  // particle emitter is only supported in ogre2
  CHECK_SUPPORTED_ENGINE("ogre2");

  int imgWidth_ = 256;
  int imgHeight_ = 256;
  double aspectRatio_ = imgWidth_ / imgHeight_;

  // box should fill camera view
  // we will add particle emitter in between box and depth camera later
  gz::math::Vector3d boxSize(1.0, 10.0, 10.0);
  gz::math::Vector3d boxPosition(1.8, 0.0, 0.0);

  gz::rendering::ScenePtr scene = engine->CreateScene("scene");
  ASSERT_NE(nullptr, scene);

  // red background
  scene->SetBackgroundColor(1.0, 0.0, 0.0);

  // Create an scene with a box in it
  scene->SetAmbientLight(1.0, 1.0, 1.0);
  gz::rendering::VisualPtr root = scene->RootVisual();

  // create blue material
  gz::rendering::MaterialPtr blue = scene->CreateMaterial();
  blue->SetAmbient(0.0, 0.0, 1.0);
  blue->SetDiffuse(0.0, 0.0, 1.0);
  blue->SetSpecular(0.0, 0.0, 1.0);

  // create box visual
  gz::rendering::VisualPtr box = scene->CreateVisual();
  box->AddGeometry(scene->CreateBox());
  box->SetOrigin(0.0, 0.0, 0.0);
  box->SetLocalPosition(boxPosition);
  box->SetLocalRotation(0, 0, 0);
  box->SetLocalScale(boxSize);
  box->SetMaterial(blue);
  root->AddChild(box);
  {
    double farDist = 10.0;
    double nearDist = 0.01;
    double hfov_ = 1.05;
    // Create depth camera
    auto depthCamera = scene->CreateDepthCamera("DepthCamera");
    ASSERT_NE(depthCamera, nullptr);

    gz::math::Pose3d testPose(gz::math::Vector3d(0, 0, 0),
        gz::math::Quaterniond::Identity);
    depthCamera->SetLocalPose(testPose);

    // Configure depth camera
    depthCamera->SetImageWidth(imgWidth_);
    EXPECT_EQ(depthCamera->ImageWidth(),
      static_cast<unsigned int>(imgWidth_));
    depthCamera->SetImageHeight(imgHeight_);
    EXPECT_EQ(depthCamera->ImageHeight(),
      static_cast<unsigned int>(imgHeight_));
    depthCamera->SetFarClipPlane(farDist);
    EXPECT_DOUBLE_EQ(depthCamera->FarClipPlane(), farDist);
    depthCamera->SetNearClipPlane(nearDist);
    EXPECT_DOUBLE_EQ(depthCamera->NearClipPlane(), nearDist);
    depthCamera->SetAspectRatio(aspectRatio_);
    EXPECT_DOUBLE_EQ(depthCamera->AspectRatio(), aspectRatio_);
    depthCamera->SetHFOV(hfov_);
    EXPECT_DOUBLE_EQ(depthCamera->HFOV().Radian(), hfov_);

    depthCamera->CreateDepthTexture();
    scene->RootVisual()->AddChild(depthCamera);

    // Set a callback on the camera sensor to get a depth camera frame
    float *scan = new float[imgHeight_ * imgWidth_];
    gz::common::ConnectionPtr connection =
      depthCamera->ConnectNewDepthFrame(
          std::bind(&::OnNewDepthFrame, scan,
            std::placeholders::_1, std::placeholders::_2, std::placeholders::_3,
            std::placeholders::_4, std::placeholders::_5));

    // rgb point cloud data callback
    unsigned int pointCloudChannelCount = 4u;
    float *pointCloudData = new float[
        imgHeight_ * imgWidth_ * pointCloudChannelCount];
    gz::common::ConnectionPtr connection2 =
      depthCamera->ConnectNewRgbPointCloud(
          std::bind(&::OnNewRgbPointCloud, pointCloudData,
            std::placeholders::_1, std::placeholders::_2, std::placeholders::_3,
            std::placeholders::_4, std::placeholders::_5));

    // update and verify we get new data
    g_depthCounter = 0u;
    g_pointCloudCounter = 0u;
    depthCamera->Update();
    scene->SetTime(scene->Time() + std::chrono::milliseconds(16));
    EXPECT_EQ(1u, g_depthCounter);
    EXPECT_EQ(1u, g_pointCloudCounter);

    double expectedDepth = boxPosition.X() - boxSize.X() * 0.5;

    double pointAvg = 0.0;
    double depthAvg = 0.0;
    // Verify depth and point cloud data before particle effects
    for (unsigned int i = 0u; i < depthCamera->ImageHeight(); ++i)
    {
      unsigned int step =
          i * depthCamera->ImageWidth() * pointCloudChannelCount;
      for (unsigned int j = 0u; j < depthCamera->ImageWidth(); ++j)
      {
        float x = pointCloudData[step + j * pointCloudChannelCount];
        float y = pointCloudData[step + j * pointCloudChannelCount + 1];
        float z = pointCloudData[step + j * pointCloudChannelCount + 2];
        EXPECT_NEAR(expectedDepth, x, DEPTH_TOL);
        float d = scan[i * depthCamera->ImageWidth() + j];
        EXPECT_NEAR(expectedDepth, d, DEPTH_TOL);

        pointAvg += gz::math::Vector3d(x, y, z).Length();
        depthAvg += d;
      }
    }

    // create particle emitter between depth camera and box
    gz::math::Vector3d particlePosition(1.0, 0, 0);
    gz::math::Quaterniond particleRotation(
        gz::math::Vector3d(0, -1.57, 0));
    gz::math::Vector3d particleSize(0.2, 0.2, 0.2);
    gz::rendering::ParticleEmitterPtr emitter =
        scene->CreateParticleEmitter();
    emitter->SetLocalPosition(particlePosition);
    emitter->SetLocalRotation(particleRotation);
    emitter->SetParticleSize(particleSize);
    emitter->SetRate(100);
    emitter->SetLifetime(2);
    emitter->SetVelocityRange(0.1, 0.1);
    emitter->SetScaleRate(0.0);
    emitter->SetColorRange(gz::math::Color::Red,
        gz::math::Color::Black);
    emitter->SetEmitting(true);
    root->AddChild(emitter);

    // update and verify we get new data
    // make sure to update for a few frames for particles for flow into
    // camera view.
    g_depthCounter = 0u;
    g_pointCloudCounter = 0u;
    for (unsigned int i = 0; i < 100; ++i)
    {
      depthCamera->Update();
      scene->SetTime(scene->Time() + std::chrono::milliseconds(16));
    }
    EXPECT_EQ(100u, g_depthCounter);
    EXPECT_EQ(100u, g_pointCloudCounter);

    double pointParticleAvg = 0.0;
    double depthParticleAvg = 0.0;

    // set a larger tol for particle depth
    // depth noise is computed based on particle size
    double depthNoiseTol = particleSize.X() + particleSize.X() * 0.5;
    double expectedParticleDepth = particlePosition.X();

    // Verify depth and point cloud data after particle effects
    for (unsigned int i = 0u; i < depthCamera->ImageHeight(); ++i)
    {
      unsigned int step =
          i * depthCamera->ImageWidth() * pointCloudChannelCount;
      for (unsigned int j = 0u; j < depthCamera->ImageWidth(); ++j)
      {
        float x = pointCloudData[step + j * pointCloudChannelCount];
        float y = pointCloudData[step + j * pointCloudChannelCount + 1];
        float z = pointCloudData[step + j * pointCloudChannelCount + 2];

        double xd = static_cast<double>(x);
        // depth camera sees only certain percentage of particles
        // so the values should be either
        //   * box depth (depth camera does not see particles), or
        //   * noisy particle depth (depth camera see particles but values
        //     are affected by noise)
        EXPECT_TRUE(
            gz::math::equal(expectedParticleDepth, xd, depthNoiseTol) ||
            gz::math::equal(expectedDepth, xd, DEPTH_TOL))
            << "actual vs expected particle depth: "
            << xd << " vs " << expectedParticleDepth;
        float depth = scan[i * depthCamera->ImageWidth() + j];
        double depthd = static_cast<double>(depth);
        EXPECT_TRUE(
            gz::math::equal(expectedParticleDepth, depthd, depthNoiseTol)
            || gz::math::equal(expectedDepth, depthd, DEPTH_TOL))
            << "actual vs expected particle depth: "
            << depthd << " vs " << expectedParticleDepth;

        pointParticleAvg += gz::math::Vector3d(x, y, z).Length();
        depthParticleAvg += depthd;
      }
    }

    // compare point and depth data before and after particle effects
    // the avg point length and depth values in the image with particle effects
    // should be lower than the image without particle effects
    double pixelCount = depthCamera->ImageWidth() * depthCamera->ImageHeight();
    pointAvg /= pixelCount;
    depthAvg /= pixelCount;
    pointParticleAvg /= pixelCount;
    depthParticleAvg /= pixelCount;
    EXPECT_LT(pointParticleAvg, pointAvg);
    EXPECT_LT(depthParticleAvg, depthAvg);

    // test setting particle scatter ratio
    // reduce particle scatter ratio - this creates a "less dense" particle
    // emitter so we should have larger depth values on avg since fewers
    // depth readings are occluded by particles
    emitter->SetParticleScatterRatio(0.1f);

    g_depthCounter = 0u;
    g_pointCloudCounter = 0u;
    for (unsigned int i = 0; i < 100; ++i)
    {
      depthCamera->Update();
      scene->SetTime(scene->Time() + std::chrono::milliseconds(16));
    }
    EXPECT_EQ(100u, g_depthCounter);
    EXPECT_EQ(100u, g_pointCloudCounter);

    double pointParticleLowScatterAvg = 0.0;
    double depthParticleLowScatterAvg = 0.0;

    // Verify depth and point cloud data after setting particle scatter ratio
    for (unsigned int i = 0u; i < depthCamera->ImageHeight(); ++i)
    {
      unsigned int step =
          i * depthCamera->ImageWidth() * pointCloudChannelCount;
      for (unsigned int j = 0u; j < depthCamera->ImageWidth(); ++j)
      {
        float x = pointCloudData[step + j * pointCloudChannelCount];
        float y = pointCloudData[step + j * pointCloudChannelCount + 1];
        float z = pointCloudData[step + j * pointCloudChannelCount + 2];

        double xd = static_cast<double>(x);
        // depth camera sees only certain percentage of particles
        // so the values should be either
        //   * box depth (depth camera does not see particles), or
        //   * noisy particle depth (depth camera see particles but values
        //     are affected by noise)
        EXPECT_TRUE(
            gz::math::equal(expectedParticleDepth, xd, depthNoiseTol) ||
            gz::math::equal(expectedDepth, xd, DEPTH_TOL))
            << "actual vs expected particle depth: "
            << xd << " vs " << expectedParticleDepth;
        float depth = scan[i * depthCamera->ImageWidth() + j];
        double depthd = static_cast<double>(depth);
        EXPECT_TRUE(
            gz::math::equal(expectedParticleDepth, depthd, depthNoiseTol)
            || gz::math::equal(expectedDepth, depthd, DEPTH_TOL))
            << "actual vs expected particle depth: "
            << depthd << " vs " << expectedParticleDepth;

        pointParticleLowScatterAvg +=
            gz::math::Vector3d(x, y, z).Length();
        depthParticleLowScatterAvg += depthd;
      }
    }

    // compare point and depth data before and after setting particle scatter
    // ratio. The avg point length and depth values in the image with low
    // particle scatter ratio should be should be higher than the previous
    // images with particle effects
    pointParticleLowScatterAvg /= pixelCount;
    depthParticleLowScatterAvg /= pixelCount;
    EXPECT_LT(pointParticleAvg, pointParticleLowScatterAvg);
    EXPECT_LT(depthParticleAvg, depthParticleLowScatterAvg);

    // Clean up
    connection.reset();
    delete [] scan;
    if (pointCloudData)
      delete [] pointCloudData;
  }

  engine->DestroyScene(scene);
}

/////////////////////////////////////////////////
TEST_F(DepthCameraTest, GZ_UTILS_TEST_DISABLED_ON_WIN32(DepthCameraProjection))
{
  CHECK_SUPPORTED_ENGINE("ogre2");

  int imgWidth = 256;
  int imgHeight = 256;
  double aspectRatio = imgWidth / imgHeight;

  double unitBoxSize = 1.0;
  gz::math::Vector3d boxPosition(1.8, 0.0, 0.0);

  gz::rendering::ScenePtr scene = engine->CreateScene("scene");
  ASSERT_NE(nullptr, scene);

  // Create an scene with a box in it
  gz::rendering::VisualPtr root = scene->RootVisual();

  // create box visual
  gz::rendering::VisualPtr box = scene->CreateVisual();
  box->AddGeometry(scene->CreateBox());
  box->SetLocalPosition(boxPosition);
  box->SetLocalScale(unitBoxSize, unitBoxSize, unitBoxSize);
  root->AddChild(box);
  {
    // Create depth camera
    auto depthCamera = scene->CreateDepthCamera("DepthCamera");
    ASSERT_NE(depthCamera, nullptr);

    gz::math::Pose3d testPose(gz::math::Vector3d(0, 0, 0),
        gz::math::Quaterniond::Identity);
    depthCamera->SetLocalPose(testPose);

    // Set initial camera parameters using a wide horizontal FOV
    double farDist = 100.0;
    double nearDist = 0.01;
    double hfov = 1.5;
    depthCamera->SetImageWidth(imgWidth);
    EXPECT_EQ(depthCamera->ImageWidth(),
      static_cast<unsigned int>(imgWidth));
    depthCamera->SetImageHeight(imgHeight);
    EXPECT_EQ(depthCamera->ImageHeight(),
      static_cast<unsigned int>(imgHeight));
    depthCamera->SetFarClipPlane(farDist);
    EXPECT_DOUBLE_EQ(depthCamera->FarClipPlane(), farDist);
    depthCamera->SetNearClipPlane(nearDist);
    EXPECT_DOUBLE_EQ(depthCamera->NearClipPlane(), nearDist);
    depthCamera->SetAspectRatio(aspectRatio);
    EXPECT_DOUBLE_EQ(depthCamera->AspectRatio(), aspectRatio);
    depthCamera->SetHFOV(hfov);
    EXPECT_DOUBLE_EQ(depthCamera->HFOV().Radian(), hfov);

    depthCamera->CreateDepthTexture();
    scene->RootVisual()->AddChild(depthCamera);

    // Set a callback on the  camera sensor to get a depth camera frame
    float *scan = new float[imgHeight * imgWidth];
    gz::common::ConnectionPtr connection =
      depthCamera->ConnectNewDepthFrame(
          std::bind(&::OnNewDepthFrame, scan,
            std::placeholders::_1, std::placeholders::_2, std::placeholders::_3,
            std::placeholders::_4, std::placeholders::_5));

    g_depthCounter = 0u;
    depthCamera->Update();
    scene->SetTime(scene->Time() + std::chrono::milliseconds(16));
    EXPECT_EQ(1u, g_depthCounter);

    float expectedRange = boxPosition.X() - unitBoxSize * 0.5;
    unsigned int hasInfValues = 0u;
    unsigned int hasBoxValues = 0u;
    for (unsigned int i = 0; i < depthCamera->ImageHeight(); ++i)
    {
      for (unsigned int j = 0; j < depthCamera->ImageWidth(); ++j)
      {
        float x = scan[i * depthCamera->ImageWidth() + j];
        if (gz::math::equal(expectedRange, x))
          hasBoxValues++;
        else if (std::isinf(x))
          hasInfValues++;
        else
          FAIL() << "Unexpected range value: " << x;
      }
    }
    EXPECT_LT(0u, hasBoxValues);
    EXPECT_LT(0u, hasInfValues);

    // Now override with a custom projection matrix
    // This projection matrix corresponds to a small horizontal FOV
    // (hfov = 0.5)
    gz::math::Matrix4d projectionMatrix(
        3.91632, 0, 0, 0,
        0, 3.91632, 0, 0,
        0, 0, -1.0002, -0.20002,
        0, 0, -1, 0);
    depthCamera->SetProjectionMatrix(projectionMatrix);
    depthCamera->Update();
    scene->SetTime(scene->Time() + std::chrono::milliseconds(16));
    EXPECT_EQ(2u, g_depthCounter);

    // The camera should use the updated projection matrix and
    // the box should fill the whole image.
    // Verify all range values at the expected box range
    for (unsigned int i = 0; i < depthCamera->ImageHeight(); ++i)
    {
      for (unsigned int j = 0; j < depthCamera->ImageWidth(); ++j)
      {
        float x = scan[i * depthCamera->ImageWidth() + j];
        EXPECT_FLOAT_EQ(expectedRange, x);
       }
    }

    // Clean up
    connection.reset();
    delete [] scan;
  }

  engine->DestroyScene(scene);
}

/////////////////////////////////////////////////
// The depth camera renders with slightly widened clip distances internally.
// Verify that this does not leak into the projection matrix reported to
// users, that ProjectionMatrix() / SetProjectionMatrix() round trip, and that
// a camera with an explicitly set default projection matrix produces the same
// depth image and point cloud as a camera with the default projection.
// See https://github.com/gazebosim/gz-sensors/issues/614
TEST_F(DepthCameraTest,
    GZ_UTILS_TEST_DISABLED_ON_WIN32(DepthCameraProjectionRoundTrip))
{
  CHECK_SUPPORTED_ENGINE("ogre2");

  const int imgWidth = 256;
  const int imgHeight = 256;
  const double aspectRatio = static_cast<double>(imgWidth) / imgHeight;
  const double farDist = 100.0;
  const double nearDist = 0.1;
  const gz::math::Angle hfov(1.05);

  const double unitBoxSize = 1.0;
  const gz::math::Vector3d boxPosition(1.8, 0.0, 0.0);

  gz::rendering::ScenePtr scene = engine->CreateScene("scene");
  ASSERT_NE(nullptr, scene);
  gz::rendering::VisualPtr root = scene->RootVisual();

  gz::rendering::VisualPtr box = scene->CreateVisual();
  box->AddGeometry(scene->CreateBox());
  box->SetLocalPosition(boxPosition);
  box->SetLocalScale(unitBoxSize, unitBoxSize, unitBoxSize);
  root->AddChild(box);

  auto configure = [&](const gz::rendering::DepthCameraPtr &_camera)
  {
    _camera->SetImageWidth(imgWidth);
    _camera->SetImageHeight(imgHeight);
    _camera->SetAspectRatio(aspectRatio);
    _camera->SetHFOV(hfov);
    _camera->SetNearClipPlane(nearDist);
    _camera->SetFarClipPlane(farDist);
    _camera->CreateDepthTexture();
    root->AddChild(_camera);
  };

  // camera 1: default projection
  auto camera1 = scene->CreateDepthCamera("camera1");
  ASSERT_NE(nullptr, camera1);
  configure(camera1);

  const auto proj1 = camera1->ProjectionMatrix();
  for (unsigned int row = 0; row < 4; ++row)
  {
    for (unsigned int col = 0; col < 4; ++col)
    {
      EXPECT_TRUE(std::isfinite(proj1(row, col))) << proj1;
    }
  }

  // image plane terms match the configured fov / aspect ratio
  const double vfov = 2.0 * std::atan(std::tan(hfov.Radian() / 2.0) /
      aspectRatio);
  const double expectedP11 = 1.0 / std::tan(vfov / 2.0);
  EXPECT_NEAR(expectedP11 / aspectRatio, proj1(0, 0), 1e-4) << proj1;
  EXPECT_NEAR(expectedP11, proj1(1, 1), 1e-4) << proj1;

  // depth terms encode the configured (not the internal, widened) clip
  // planes: P(2,2) = -(f+n)/(f-n), P(2,3) = -2fn/(f-n)
  const double recoveredNear = proj1(2, 3) / (proj1(2, 2) - 1.0);
  const double recoveredFar = proj1(2, 3) / (proj1(2, 2) + 1.0);
  EXPECT_NEAR(nearDist, recoveredNear, 1e-6) << proj1;
  EXPECT_NEAR(farDist, recoveredFar, 1e-3) << proj1;
  EXPECT_DOUBLE_EQ(-1.0, proj1(3, 2)) << proj1;

  // camera 2: explicitly set the same projection matrix
  auto camera2 = scene->CreateDepthCamera("camera2");
  ASSERT_NE(nullptr, camera2);
  configure(camera2);
  camera2->SetProjectionMatrix(proj1);
  EXPECT_EQ(proj1, camera2->ProjectionMatrix());

  // The depth rows of a custom matrix are owned by the depth camera: a
  // matrix with different depth rows must still report the configured
  // near / far clip planes.
  gz::math::Matrix4d bogusDepthRows = proj1;
  bogusDepthRows(2, 2) = -1.5;
  bogusDepthRows(2, 3) = -3.0;
  camera2->SetProjectionMatrix(bogusDepthRows);
  EXPECT_EQ(proj1, camera2->ProjectionMatrix());
  camera2->SetProjectionMatrix(proj1);
  EXPECT_EQ(proj1, camera2->ProjectionMatrix());

  // render both and compare
  const unsigned int pcChannels = 4u;
  std::vector<float> depth1(imgWidth * imgHeight);
  std::vector<float> depth2(imgWidth * imgHeight);
  std::vector<float> points1(imgWidth * imgHeight * pcChannels);
  std::vector<float> points2(imgWidth * imgHeight * pcChannels);

  auto c1 = camera1->ConnectNewDepthFrame(
      std::bind(&::OnNewDepthFrame, depth1.data(),
        std::placeholders::_1, std::placeholders::_2, std::placeholders::_3,
        std::placeholders::_4, std::placeholders::_5));
  auto c2 = camera1->ConnectNewRgbPointCloud(
      std::bind(&::OnNewRgbPointCloud, points1.data(),
        std::placeholders::_1, std::placeholders::_2, std::placeholders::_3,
        std::placeholders::_4, std::placeholders::_5));
  auto c3 = camera2->ConnectNewDepthFrame(
      std::bind(&::OnNewDepthFrame, depth2.data(),
        std::placeholders::_1, std::placeholders::_2, std::placeholders::_3,
        std::placeholders::_4, std::placeholders::_5));
  auto c4 = camera2->ConnectNewRgbPointCloud(
      std::bind(&::OnNewRgbPointCloud, points2.data(),
        std::placeholders::_1, std::placeholders::_2, std::placeholders::_3,
        std::placeholders::_4, std::placeholders::_5));

  g_depthCounter = 0u;
  g_pointCloudCounter = 0u;
  camera1->Update();
  camera2->Update();
  scene->SetTime(scene->Time() + std::chrono::milliseconds(16));
  EXPECT_EQ(2u, g_depthCounter);
  EXPECT_EQ(2u, g_pointCloudCounter);

  // rendering must not have changed the projection matrices
  EXPECT_EQ(proj1, camera1->ProjectionMatrix());
  EXPECT_EQ(proj1, camera2->ProjectionMatrix());

  // depth images must be identical
  unsigned int boxPixels = 0u;
  for (std::size_t i = 0; i < depth1.size(); ++i)
  {
    if (std::isfinite(depth1[i]))
    {
      EXPECT_FLOAT_EQ(depth1[i], depth2[i]) << "depth index " << i;
      ++boxPixels;
    }
    else
    {
      EXPECT_FALSE(std::isfinite(depth2[i])) << "depth index " << i;
    }
  }
  EXPECT_LT(0u, boxPixels);

  // point clouds must be identical. Only check xyz, the 4th channel holds
  // packed rgb.
  const float expectedX = static_cast<float>(
      boxPosition.X() - unitBoxSize * 0.5);
  for (std::size_t i = 0; i < points1.size(); i += pcChannels)
  {
    for (unsigned int c = 0; c < 3; ++c)
    {
      if (std::isfinite(points1[i + c]))
      {
        EXPECT_FLOAT_EQ(points1[i + c], points2[i + c])
            << "point index " << i << " channel " << c;
      }
      else
      {
        EXPECT_FALSE(std::isfinite(points2[i + c]))
            << "point index " << i << " channel " << c;
      }
    }
    // sanity check: points on the box face have x == box face distance
    if (std::isfinite(points1[i]))
    {
      EXPECT_NEAR(expectedX, points1[i], 1e-3) << "point index " << i;
    }
  }

  // Clean up
  c1.reset();
  c2.reset();
  c3.reset();
  c4.reset();
  engine->DestroyScene(scene);
}

/////////////////////////////////////////////////
TEST_F(DepthCameraTest, GZ_UTILS_TEST_DISABLED_ON_WIN32(DepthCameraClip))
{
  const int imgWidth = 256;
  const int imgHeight = 256;
  const double unitBoxSize = 1.0;

  gz::rendering::ScenePtr scene = engine->CreateScene("scene_depth_clip");
  ASSERT_NE(nullptr, scene);
  scene->SetBackgroundColor(1.0, 0.0, 0.0);
  scene->SetAmbientLight(1.0, 1.0, 1.0);
  gz::rendering::VisualPtr root = scene->RootVisual();

  gz::rendering::MaterialPtr blue = scene->CreateMaterial();
  blue->SetAmbient(0.0, 0.0, 1.0);
  blue->SetDiffuse(0.0, 0.0, 1.0);
  blue->SetSpecular(0.0, 0.0, 1.0);

  // Create target box visual
  gz::rendering::VisualPtr box = scene->CreateVisual();
  box->AddGeometry(scene->CreateBox());
  box->SetLocalScale(unitBoxSize, unitBoxSize, unitBoxSize);
  box->SetMaterial(blue);
  root->AddChild(box);

  // Create housing box visual closer than the camera frustum near clip plane
  // (front face at x = 0.05 < nearDist = 0.1)
  gz::rendering::VisualPtr housingBox = scene->CreateVisual();
  housingBox->AddGeometry(scene->CreateBox());
  housingBox->SetLocalScale(0.02, unitBoxSize, unitBoxSize);
  housingBox->SetLocalPosition(0.04, 0.0, 0.0);
  root->AddChild(housingBox);

  const double nearDist = 0.1;
  const double farDist = 10.0;
  const double depthNearDist = 0.5;
  const double depthFarDist = 5.0;

  auto depthCamera = scene->CreateDepthCamera("DepthCameraClip");
  ASSERT_NE(nullptr, depthCamera);
  depthCamera->SetImageWidth(imgWidth);
  depthCamera->SetImageHeight(imgHeight);
  depthCamera->SetAspectRatio(1.0);
  depthCamera->SetHFOV(1.05);

  depthCamera->SetNearClipPlane(nearDist);
  depthCamera->SetFarClipPlane(farDist);
  // Before setting depth clip planes explicitly, they default to
  // Near/FarClipPlane
  EXPECT_DOUBLE_EQ(nearDist, depthCamera->DepthNearClipPlane());
  EXPECT_DOUBLE_EQ(farDist, depthCamera->DepthFarClipPlane());

  depthCamera->SetDepthNearClipPlane(depthNearDist);
  depthCamera->SetDepthFarClipPlane(depthFarDist);
  EXPECT_DOUBLE_EQ(nearDist, depthCamera->NearClipPlane());
  EXPECT_DOUBLE_EQ(farDist, depthCamera->FarClipPlane());
  EXPECT_DOUBLE_EQ(depthNearDist, depthCamera->DepthNearClipPlane());
  EXPECT_DOUBLE_EQ(depthFarDist, depthCamera->DepthFarClipPlane());

  depthCamera->CreateDepthTexture();
  root->AddChild(depthCamera);

  const unsigned int pcChannels = 4u;
  std::vector<float> scan(imgWidth * imgHeight);
  std::vector<float> points(imgWidth * imgHeight * pcChannels);

  auto c1 = depthCamera->ConnectNewDepthFrame(
      std::bind(&::OnNewDepthFrame, scan.data(),
        std::placeholders::_1, std::placeholders::_2, std::placeholders::_3,
        std::placeholders::_4, std::placeholders::_5));
  auto c2 = depthCamera->ConnectNewRgbPointCloud(
      std::bind(&::OnNewRgbPointCloud, points.data(),
        std::placeholders::_1, std::placeholders::_2, std::placeholders::_3,
        std::placeholders::_4, std::placeholders::_5));

  const int midWidth = static_cast<int>(depthCamera->ImageWidth() * 0.5);
  const int midHeight = static_cast<int>(depthCamera->ImageHeight() * 0.5);
  const int mid = midHeight * depthCamera->ImageWidth() + midWidth - 1;
  const int pcMid = mid * pcChannels;

  // 1. Box at 2.0m (within [depthNearDist, depthFarDist]): camera sees through
  // housingBox (at 0.05m < nearDist) and detects box at 2.0m.
  box->SetLocalPosition(unitBoxSize * 0.5 + 2.0, 0.0, 0.0);
  g_depthCounter = 0u;
  g_pointCloudCounter = 0u;
  depthCamera->Update();
  scene->SetTime(scene->Time() + std::chrono::milliseconds(16));
  EXPECT_EQ(1u, g_depthCounter);
  EXPECT_EQ(1u, g_pointCloudCounter);
  EXPECT_NEAR(2.0, scan[mid], DEPTH_TOL);
  EXPECT_NEAR(2.0, points[pcMid], DEPTH_TOL);

  // 2. Box at 0.3m (in deadzone [nearDist=0.1, depthNearDist=0.5)):
  // returns -inf for depth/xyz, while RGB remains blue (inside
  // [nearDist, farDist]).
  box->SetLocalPosition(unitBoxSize * 0.5 + 0.3, 0.0, 0.0);
  g_depthCounter = 0u;
  g_pointCloudCounter = 0u;
  depthCamera->Update();
  scene->SetTime(scene->Time() + std::chrono::milliseconds(16));
  EXPECT_EQ(1u, g_depthCounter);
  EXPECT_EQ(1u, g_pointCloudCounter);
  EXPECT_FLOAT_EQ(-gz::math::INF_F, scan[mid]);
  EXPECT_FLOAT_EQ(-gz::math::INF_F, points[pcMid]);
  {
    float mc = points[pcMid + 3];
    uint32_t *mrgba = reinterpret_cast<uint32_t *>(&mc);
    EXPECT_EQ(0u, *mrgba >> 24 & 0xFF);
    EXPECT_EQ(0u, *mrgba >> 16 & 0xFF);
    EXPECT_GT(*mrgba >> 8 & 0xFF, 0u);
  }

  // 3. Box at 6.0m (in (depthFarDist=5.0, farDist=10.0]): returns +inf
  // for depth/xyz, while RGB remains blue (inside [nearDist, farDist]).
  box->SetLocalPosition(unitBoxSize * 0.5 + 6.0, 0.0, 0.0);
  g_depthCounter = 0u;
  g_pointCloudCounter = 0u;
  depthCamera->Update();
  scene->SetTime(scene->Time() + std::chrono::milliseconds(16));
  EXPECT_EQ(1u, g_depthCounter);
  EXPECT_EQ(1u, g_pointCloudCounter);
  EXPECT_FLOAT_EQ(gz::math::INF_F, scan[mid]);
  EXPECT_FLOAT_EQ(gz::math::INF_F, points[pcMid]);
  {
    float mc = points[pcMid + 3];
    uint32_t *mrgba = reinterpret_cast<uint32_t *>(&mc);
    EXPECT_EQ(0u, *mrgba >> 24 & 0xFF);
    EXPECT_EQ(0u, *mrgba >> 16 & 0xFF);
    EXPECT_GT(*mrgba >> 8 & 0xFF, 0u);
  }

  // 4. Update depth clip planes after CreateDepthTexture() / first frames,
  // including depthFarClip (12.0m) > farDist (10.0m): box at 6.0m is now
  // inside [depthNear, depthFar] and should be detected at 6.0m.
  depthCamera->SetDepthNearClipPlane(0.2);
  depthCamera->SetDepthFarClipPlane(12.0);
  g_depthCounter = 0u;
  g_pointCloudCounter = 0u;
  depthCamera->Update();
  scene->SetTime(scene->Time() + std::chrono::milliseconds(16));
  EXPECT_EQ(1u, g_depthCounter);
  EXPECT_EQ(1u, g_pointCloudCounter);
  EXPECT_NEAR(6.0, scan[mid], DEPTH_TOL);
  EXPECT_NEAR(6.0, points[pcMid], DEPTH_TOL);

  c1.reset();
  c2.reset();
  engine->DestroyScene(scene);
}

/////////////////////////////////////////////////
/// \brief The final pass clamps the depth to the depth clip planes after the
/// render passes. The image read back must be that pass's output, whatever
/// the number of render passes: with one or two noise passes, a box beyond
/// the depth far clip plane is +inf and one closer than the depth near clip
/// plane is -inf, as without noise (DepthCameraClip).
TEST_F(DepthCameraTest,
    GZ_UTILS_TEST_DISABLED_ON_WIN32(DepthCameraClipWithRenderPasses))
{
  CHECK_UNSUPPORTED_ENGINE("optix");

  const int imgWidth = 256;
  const int imgHeight = 256;
  const double unitBoxSize = 1.0;

  gz::rendering::RenderPassSystemPtr rpSystem = engine->RenderPassSystem();
  if (!rpSystem)
  {
    GTEST_SKIP() << "Render pass system not supported";
  }

  for (unsigned int numPasses : {1u, 2u})
  {
    SCOPED_TRACE(numPasses);
    gz::rendering::ScenePtr scene = engine->CreateScene(
        "scene_depth_clip_passes_" + std::to_string(numPasses));
    ASSERT_NE(nullptr, scene);
    scene->SetBackgroundColor(1.0, 0.0, 0.0);
    scene->SetAmbientLight(1.0, 1.0, 1.0);
    gz::rendering::VisualPtr root = scene->RootVisual();

    gz::rendering::MaterialPtr blue = scene->CreateMaterial();
    blue->SetAmbient(0.0, 0.0, 1.0);
    blue->SetDiffuse(0.0, 0.0, 1.0);
    blue->SetSpecular(0.0, 0.0, 1.0);

    gz::rendering::VisualPtr box = scene->CreateVisual();
    box->AddGeometry(scene->CreateBox());
    box->SetLocalScale(unitBoxSize, unitBoxSize, unitBoxSize);
    box->SetMaterial(blue);
    root->AddChild(box);

    auto depthCamera = scene->CreateDepthCamera("DepthCameraClipPasses");
    ASSERT_NE(nullptr, depthCamera);
    depthCamera->SetImageWidth(imgWidth);
    depthCamera->SetImageHeight(imgHeight);
    depthCamera->SetAspectRatio(1.0);
    depthCamera->SetHFOV(1.05);
    depthCamera->SetNearClipPlane(0.1);
    depthCamera->SetFarClipPlane(10.0);
    depthCamera->SetDepthNearClipPlane(0.5);
    depthCamera->SetDepthFarClipPlane(5.0);
    depthCamera->CreateDepthTexture();
    root->AddChild(depthCamera);

    // Zero mean and a small deviation: they move the depth, never by as much
    // as the distance to the clip planes.
    for (unsigned int i = 0; i < numPasses; ++i)
    {
      auto noisePass =
          std::dynamic_pointer_cast<gz::rendering::GaussianNoisePass>(
          rpSystem->Create<gz::rendering::GaussianNoisePass>());
      ASSERT_NE(nullptr, noisePass);
      noisePass->SetMean(0.0);
      noisePass->SetStdDev(0.01);
      depthCamera->AddRenderPass(noisePass);
    }

    const unsigned int pcChannels = 4u;
    std::vector<float> scan(imgWidth * imgHeight);
    std::vector<float> points(imgWidth * imgHeight * pcChannels);
    auto c1 = depthCamera->ConnectNewDepthFrame(
        std::bind(&::OnNewDepthFrame, scan.data(),
          std::placeholders::_1, std::placeholders::_2, std::placeholders::_3,
          std::placeholders::_4, std::placeholders::_5));
    auto c2 = depthCamera->ConnectNewRgbPointCloud(
        std::bind(&::OnNewRgbPointCloud, points.data(),
          std::placeholders::_1, std::placeholders::_2, std::placeholders::_3,
          std::placeholders::_4, std::placeholders::_5));

    const int midWidth = static_cast<int>(depthCamera->ImageWidth() * 0.5);
    const int midHeight = static_cast<int>(depthCamera->ImageHeight() * 0.5);
    const int mid = midHeight * depthCamera->ImageWidth() + midWidth - 1;
    const int pcMid = mid * pcChannels;
    const double noiseTol = 4 * 0.01 * numPasses;

    auto render = [&](double _distance)
    {
      box->SetLocalPosition(unitBoxSize * 0.5 + _distance, 0.0, 0.0);
      g_depthCounter = 0u;
      g_pointCloudCounter = 0u;
      depthCamera->Update();
      scene->SetTime(scene->Time() + std::chrono::milliseconds(16));
      EXPECT_EQ(1u, g_depthCounter);
      EXPECT_EQ(1u, g_pointCloudCounter);
    };

    // Inside the depth clip planes: the box, with the noise
    render(2.0);
    EXPECT_NEAR(2.0, scan[mid], noiseTol);
    EXPECT_NEAR(2.0, points[pcMid], noiseTol);

    // Beyond the depth far clip plane, inside the far clip plane
    render(6.0);
    EXPECT_FLOAT_EQ(gz::math::INF_F, scan[mid]);
    EXPECT_FLOAT_EQ(gz::math::INF_F, points[pcMid]);

    // Closer than the depth near clip plane, beyond the near clip plane
    render(0.3);
    EXPECT_FLOAT_EQ(-gz::math::INF_F, scan[mid]);
    EXPECT_FLOAT_EQ(-gz::math::INF_F, points[pcMid]);

    c1.reset();
    c2.reset();
    engine->DestroyScene(scene);
  }
}

/////////////////////////////////////////////////
/// \brief On OpenGL the readback waits for the GPU by polling its fence
/// with short sleeps while the render thread has idle time;
/// GZ_RENDERING_OGRE2_BLOCKING_READBACK_WAIT makes map() wait instead. Both
/// must give the same depth image and point cloud bytes, frame for frame,
/// while a box moves in front of the camera.
TEST_F(DepthCameraTest,
    GZ_UTILS_TEST_DISABLED_ON_WIN32(ReadbackWaitMatchesBlocking))
{
  CHECK_SUPPORTED_ENGINE("ogre2");
  const char *kBlockingEnv = "GZ_RENDERING_OGRE2_BLOCKING_READBACK_WAIT";
  const unsigned int width = 160;
  const unsigned int height = 120;

  gz::rendering::ScenePtr scene = engine->CreateScene("scene");
  ASSERT_NE(nullptr, scene);
  scene->SetAmbientLight(1.0, 1.0, 1.0);
  gz::rendering::VisualPtr root = scene->RootVisual();

  gz::rendering::VisualPtr box = scene->CreateVisual();
  box->AddGeometry(scene->CreateBox());
  root->AddChild(box);

  auto depthCamera = scene->CreateDepthCamera("DepthCamera");
  ASSERT_NE(nullptr, depthCamera);
  depthCamera->SetImageWidth(width);
  depthCamera->SetImageHeight(height);
  depthCamera->SetNearClipPlane(0.15);
  depthCamera->SetFarClipPlane(10.0);
  depthCamera->SetAspectRatio(static_cast<double>(width) / height);
  depthCamera->SetHFOV(1.05);
  depthCamera->CreateDepthTexture();
  root->AddChild(depthCamera);

  std::vector<float> depth(width * height);
  std::vector<float> cloud(width * height * 4);
  int depthFrames = 0;
  int cloudFrames = 0;
  gz::common::ConnectionPtr depthConn = depthCamera->ConnectNewDepthFrame(
      [&depth, &depthFrames](const float *_data, unsigned int _w,
          unsigned int _h, unsigned int _c, const std::string &)
      {
        ASSERT_EQ(depth.size(), static_cast<size_t>(_w) * _h * _c);
        memcpy(depth.data(), _data, depth.size() * sizeof(float));
        ++depthFrames;
      });
  gz::common::ConnectionPtr cloudConn = depthCamera->ConnectNewRgbPointCloud(
      [&cloud, &cloudFrames](const float *_data, unsigned int _w,
          unsigned int _h, unsigned int _c, const std::string &)
      {
        ASSERT_EQ(cloud.size(), static_cast<size_t>(_w) * _h * _c);
        memcpy(cloud.data(), _data, cloud.size() * sizeof(float));
        ++cloudFrames;
      });

  // Render once with the given wait into depth and cloud.
  auto render = [&](bool _blocking)
  {
    if (_blocking)
      EXPECT_TRUE(gz::utils::setenv(kBlockingEnv, "1"));
    else
      EXPECT_TRUE(gz::utils::unsetenv(kBlockingEnv));
    std::fill(depth.begin(), depth.end(), -1.0f);
    std::fill(cloud.begin(), cloud.end(), -1.0f);
    const int depthBefore = depthFrames;
    const int cloudBefore = cloudFrames;
    depthCamera->Update();
    EXPECT_EQ(depthBefore + 1, depthFrames);
    EXPECT_EQ(cloudBefore + 1, cloudFrames);
    EXPECT_TRUE(gz::utils::unsetenv(kBlockingEnv));
  };

  // The polled wait sleeps only while the thread has idle time: idle 20 ms
  // before each polled frame, and long enough for the wait policy to see it.
  const auto idle = []()
  {
    std::this_thread::sleep_for(std::chrono::milliseconds(20));
  };
  for (int i = 0; i < 20; ++i)
  {
    idle();
    render(false);
  }

  std::vector<float> previous;
  std::vector<float> previousCloud;
  for (int i = 0; i < 6; ++i)
  {
    box->SetLocalPosition(1.5 + 0.3 * i, -0.6 + 0.2 * i, 0.1 * i);
    idle();
    render(false);
    const std::vector<float> polled = depth;
    const std::vector<float> polledCloud = cloud;
    render(true);
    EXPECT_EQ(0, memcmp(polled.data(), depth.data(),
        depth.size() * sizeof(float))) << "depth, frame " << i;
    EXPECT_EQ(0, memcmp(polledCloud.data(), cloud.data(),
        cloud.size() * sizeof(float))) << "point cloud, frame " << i;
    // The box moved: a stale frame would not match the new one.
    if (!previous.empty())
    {
      EXPECT_NE(0, memcmp(previous.data(), depth.data(),
          depth.size() * sizeof(float))) << "frame " << i;
      EXPECT_NE(0, memcmp(previousCloud.data(), cloud.data(),
          cloud.size() * sizeof(float))) << "point cloud, frame " << i;
    }
    previous = depth;
    previousCloud = cloud;
  }

  depthConn.reset();
  cloudConn.reset();
  scene->DestroySensor(depthCamera);
  engine->DestroyScene(scene);
}

/////////////////////////////////////////////////
// A sensor may ask for the RGB point cloud only when it gets its first
// subscriber, between the camera's PreRender and Render. That first frame
// must already carry the scene colors, not the cleared (black) color target.
TEST_F(DepthCameraTest,
    GZ_UTILS_TEST_DISABLED_ON_WIN32(RgbPointCloudConnectedBeforeRender))
{
  CHECK_SUPPORTED_ENGINE("ogre2");

  const unsigned int width = 256;
  const unsigned int height = 256;

  gz::rendering::ScenePtr scene = engine->CreateScene("scene");
  ASSERT_NE(nullptr, scene);
  scene->SetBackgroundColor(1.0, 0.0, 0.0);
  scene->SetAmbientLight(1.0, 1.0, 1.0);
  gz::rendering::VisualPtr root = scene->RootVisual();

  gz::rendering::MaterialPtr blue = scene->CreateMaterial();
  blue->SetAmbient(0.0, 0.0, 1.0);
  blue->SetDiffuse(0.0, 0.0, 1.0);
  blue->SetSpecular(0.0, 0.0, 1.0);

  gz::rendering::VisualPtr box = scene->CreateVisual();
  box->AddGeometry(scene->CreateBox());
  box->SetLocalPosition(1.8, 0.0, 0.0);
  box->SetMaterial(blue);
  root->AddChild(box);

  auto depthCamera = scene->CreateDepthCamera("DepthCamera");
  ASSERT_NE(depthCamera, nullptr);
  depthCamera->SetImageWidth(width);
  depthCamera->SetImageHeight(height);
  depthCamera->SetFarClipPlane(10.0);
  depthCamera->SetNearClipPlane(0.15);
  depthCamera->SetAspectRatio(1.0);
  depthCamera->SetHFOV(1.05);
  depthCamera->CreateDepthTexture();
  root->AddChild(depthCamera);

  // Frames rendered while nobody wants the RGB point cloud.
  depthCamera->Update();
  depthCamera->Update();

  // The sensor's order: the scene's PreRender (which calls the camera's),
  // then connect, then Render.
  std::vector<float> pointCloud(width * height * 4u);
  g_pointCloudCounter = 0u;
  scene->PreRender();
  gz::common::ConnectionPtr connection =
    depthCamera->ConnectNewRgbPointCloud(
        std::bind(&::OnNewRgbPointCloud, pointCloud.data(),
          std::placeholders::_1, std::placeholders::_2, std::placeholders::_3,
          std::placeholders::_4, std::placeholders::_5));
  depthCamera->Render();
  depthCamera->PostRender();
  if (!scene->LegacyAutoGpuFlush())
    scene->PostRender();
  ASSERT_EQ(1u, g_pointCloudCounter);

  // The middle of the image is the box: blue.
  const unsigned int mid = (height / 2u * width + width / 2u) * 4u;
  float color = pointCloud[mid + 3];
  uint32_t rgba;
  memcpy(&rgba, &color, sizeof(rgba));
  EXPECT_EQ(0u, rgba >> 24 & 0xFF);
  EXPECT_EQ(0u, rgba >> 16 & 0xFF);
  EXPECT_GT(rgba >> 8 & 0xFF, 0u);

  connection.reset();
  scene->DestroySensor(depthCamera);
  engine->DestroyScene(scene);
}
