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

#include <algorithm>
#include <cctype>
#include <cmath>
#include <string>
#include <vector>

#include <gz/common/Console.hh>
#include <gz/common/Util.hh>
#include <gz/math/Helpers.hh>
#include <gz/math/Vector3.hh>

#include "gz/rendering/Camera.hh"
#include "gz/rendering/RenderPassSystem.hh"
#include "gz/rendering/ogre2/Ogre2DistortionPass.hh"
#include "gz/rendering/ogre2/Ogre2RenderEngine.hh"

#ifdef _MSC_VER
  #pragma warning(push, 0)
#endif
#include <Compositor/OgreCompositorManager2.h>
#include <Compositor/OgreCompositorNodeDef.h>
#include <Compositor/Pass/PassQuad/OgreCompositorPassQuadDef.h>
#include <OgreMaterial.h>
#include <OgreMaterialManager.h>
#include <OgrePass.h>
#include <OgreRenderSystem.h>
#include <OgreRoot.h>
#include <OgreStagingTexture.h>
#include <OgreTechnique.h>
#include <OgreTextureBox.h>
#include <OgreTextureGpu.h>
#include <OgreTextureGpuManager.h>
#include <OgreVector3.h>
#ifdef _MSC_VER
  #pragma warning(pop)
#endif

/// \brief Private data for the Ogre2DistortionPass class
class gz::rendering::Ogre2DistortionPassPrivate
{
  /// \brief Build the distortion map for a camera, upload it to a texture
  /// and set it, together with the crop scale, on the distortion material.
  /// \param[in] _pass The distortion pass that owns this data.
  /// \param[in] _camera Camera the distortion pass is applied to.
  public: void CreateDistortionMap(const Ogre2DistortionPass &_pass,
                                   const Camera &_camera);

  /// \brief Get the distortion map value.
  /// \param[in] _x X component of map.
  /// \param[in] _y Y component of map.
  /// \return The distortion map value at the specified index, or (-1, -1)
  /// if the index is outside the map.
  public: math::Vector2d DistortionMapValueClamped(int _x, int _y) const;

  /// \brief Pointer to the distortion ogre material
  public: Ogre::Material *distortionMat = nullptr;

  /// \brief Name of distortionMat
  public: std::string distortionMatName;

  /// \brief Texture that contains the distortion map
  public: Ogre::TextureGpu *distortionTexture = nullptr;

  /// \brief Scale applied to distorted image.
  public: math::Vector2d distortionScale = {1.0, 1.0};

  /// \brief True if the distorted image will be cropped to remove the
  /// black pixels at the corners of the image.
  public: bool distortionCrop = true;

  /// \brief Mapping of distorted to undistorted normalized pixels
  public: std::vector<math::Vector2d> distortionMap;

  /// \brief Width of distortion texture map
  public: unsigned int distortionTexWidth = 0u;

  /// \brief Height of distortion texture map
  public: unsigned int distortionTexHeight = 0u;
};

using namespace gz;
using namespace rendering;

namespace
{
//////////////////////////////////////////////////
/// \brief Check whether Ogre2 camera distortion is enabled via the
/// GZ_RENDERING_OGRE2_DISTORTION environment variable. Enabled by default;
/// setting it to "0", "false", or "off" (case-insensitive) disables it.
/// \return True if Ogre2 camera distortion is enabled.
bool IsDistortionEnabled()
{
  std::string value;
  if (!common::env("GZ_RENDERING_OGRE2_DISTORTION", value))
    return true;

  std::transform(value.begin(), value.end(), value.begin(),
      [](unsigned char _c) { return static_cast<char>(std::tolower(_c)); });
  return value != "0" && value != "false" && value != "off";
}
}  // namespace

//////////////////////////////////////////////////
Ogre2DistortionPass::Ogre2DistortionPass()
  : dataPtr(std::make_unique<Ogre2DistortionPassPrivate>())
{
}

//////////////////////////////////////////////////
Ogre2DistortionPass::~Ogre2DistortionPass()
{
  // Remove the cloned material and the distortion map texture. Ogre may
  // already be gone, e.g. the render engine was unloaded before the pass was
  // released.
  Ogre::MaterialManager *materialManager =
      Ogre::MaterialManager::getSingletonPtr();
  if (materialManager && !this->dataPtr->distortionMatName.empty())
    materialManager->remove(this->dataPtr->distortionMatName);

  Ogre::Root *ogreRoot = Ogre::Root::getSingletonPtr();
  if (ogreRoot && ogreRoot->getRenderSystem() &&
      this->dataPtr->distortionTexture)
  {
    ogreRoot->getRenderSystem()->getTextureGpuManager()->destroyTexture(
        this->dataPtr->distortionTexture);
  }
  this->dataPtr->distortionTexture = nullptr;
}

//////////////////////////////////////////////////
void Ogre2DistortionPass::PreRender(const CameraPtr &_camera)
{
  // Nothing to create or update while the pass is disabled.
  if (!this->enabled)
    return;

  // Some cameras call PreRender before CreateRenderPass on the first frame,
  // so make sure the material exists before building the map.
  this->CreateRenderPass();
  if (!this->dataPtr->distortionMat || !_camera)
    return;

  // The distortion map depends on the camera image size and field of view,
  // which are not known until the pass is rendered with a camera.
  if (!this->dataPtr->distortionTexture)
    this->dataPtr->CreateDistortionMap(*this, *_camera);
}

//////////////////////////////////////////////////
void Ogre2DistortionPass::CreateRenderPass()
{
  if (!this->ogreCompositorNodeDefName.empty())
    return;

  if (!IsDistortionEnabled())
  {
    gzdbg << "Ogre2 distortion pass disabled via "
          << "GZ_RENDERING_OGRE2_DISTORTION." << std::endl;
    return;
  }

  // If no distortion is required, immediately return.
  if (math::equal(this->k1, 0.0) &&
      math::equal(this->k2, 0.0) &&
      math::equal(this->k3, 0.0) &&
      math::equal(this->p1, 0.0) &&
      math::equal(this->p2, 0.0))
  {
    return;
  }

  // The Distortion material is defined in script (distortion.material).
  // clone the material
  std::string matName = "Distortion";
  Ogre::MaterialPtr ogreMat =
      Ogre::MaterialManager::getSingleton().getByName(matName);
  if (!ogreMat)
  {
    gzerr << "Distortion material not found: '" << matName << "'"
          << std::endl;
    return;
  }
  if (!ogreMat->isLoaded())
    ogreMat->load();

  static int distortionNodeCounter = 0;

  std::string materialName = matName + "_" +
      std::to_string(distortionNodeCounter);
  this->dataPtr->distortionMat = ogreMat->clone(materialName).get();
  this->dataPtr->distortionMatName = materialName;

  // create the compositor node definition

  // We need to programmatically create the compositor because we need to
  // configure it to use the cloned distortion material created earlier.
  // The compositor node definition is equivalent to the following
  // ogre compositor script:
  // compositor_node DistortionNode
  // {
  //   // render texture input from previous render pass
  //   in 0 rt_input
  //   // render texture output to be passed to next render pass
  //   in 1 rt_output
  //
  //   // Only one target pass is needed.
  //   // rt_input is used as input to this pass and result is stored
  //   // in rt_output
  //   target rt_output
  //   {
  //     pass render_quad
  //     {
  //       material Distortion // Use copy instead of original
  //       input 0 rt_input
  //     }
  //   }
  //   // pass the result to the next render pass
  //   out 0 rt_output
  //   // pass the rt_input render texture to the next render pass
  //   // where the texture is reused to store its result
  //   out 1 rt_input
  // }

  auto engine = Ogre2RenderEngine::Instance();
  auto ogreRoot = engine->OgreRoot();
  Ogre::CompositorManager2 *ogreCompMgr = ogreRoot->getCompositorManager2();

  std::string nodeDefName = "DistortionNode_"
      + std::to_string(distortionNodeCounter);

  this->ogreCompositorNodeDefName = nodeDefName;
  distortionNodeCounter++;

  Ogre::CompositorNodeDef *nodeDef =
      ogreCompMgr->addNodeDefinition(nodeDefName);

  // Input texture
  nodeDef->addTextureSourceName("rt_input", 0,
      Ogre::TextureDefinitionBase::TEXTURE_INPUT);
  nodeDef->addTextureSourceName("rt_output", 1,
      Ogre::TextureDefinitionBase::TEXTURE_INPUT);

  nodeDef->setNumTargetPass(1);
  Ogre::CompositorTargetDef *inputTargetDef =
      nodeDef->addTargetPass("rt_output");
  inputTargetDef->setNumPasses(1);
  {
    // quad pass
    Ogre::CompositorPassQuadDef *passQuad =
        static_cast<Ogre::CompositorPassQuadDef *>(
        inputTargetDef->addPass(Ogre::PASS_QUAD));
    passQuad->mMaterialName = materialName;
    passQuad->addQuadTextureSource(0, "rt_input");
  }
  nodeDef->mapOutputChannel(0, "rt_output");
  nodeDef->mapOutputChannel(1, "rt_input");
}

//////////////////////////////////////////////////
void Ogre2DistortionPassPrivate::CreateDistortionMap(
    const Ogre2DistortionPass &_pass, const Camera &_camera)
{
  const double viewportWidth = static_cast<double>(_camera.ImageWidth());
  const double viewportHeight = static_cast<double>(_camera.ImageHeight());
  if (viewportWidth <= 0.0 || viewportHeight <= 0.0)
    return;

  // seems to work best with a square distortion map texture
  unsigned int texSize = static_cast<unsigned int>(viewportHeight >
      viewportWidth ? viewportHeight : viewportWidth);
  // calculate focal length from largest fov. The vertical fov is computed
  // the same way the ogre camera computes it from the horizontal fov.
  const double aspectRatio = _camera.AspectRatio();
  const double fovY =
      2.0 * atan(tan(_camera.HFOV().Radian() / 2.0) / aspectRatio);
  const double fov = viewportHeight > viewportWidth ?
      fovY : (fovY * aspectRatio);
  const double focalLength = texSize / (2 * tan(fov / 2));
  // The distortion model needs a finite, positive focal length. Without one
  // the map is filled with no distortion, so the image is left as it is.
  const bool validFocalLength =
      std::isfinite(focalLength) && focalLength > 0.0;
  if (!validFocalLength)
  {
    gzerr << "Invalid focal length [" << focalLength << "] from camera "
          << "horizontal field of view [" << _camera.HFOV().Radian()
          << "] rad. The image will not be distorted." << std::endl;
  }
  this->distortionTexWidth = texSize;
  this->distortionTexHeight = texSize;
  unsigned int imageSize =
      this->distortionTexWidth * this->distortionTexHeight;
  double colStepSize = 1.0 / this->distortionTexWidth;
  double rowStepSize = 1.0 / this->distortionTexHeight;

  // Half step-size vector to add to the value being placed in distortion map.
  // Necessary for compositor to correctly interpolate pixel values.
  const auto halfTexelSize =
      0.5 * math::Vector2d(colStepSize, rowStepSize);

  // initialize distortion map
  const auto unsetPixelVector = math::Vector2d(-1, -1);
  this->distortionMap.assign(imageSize, unsetPixelVector);

  math::Vector2d distortionCenterCoordinates(
      _pass.lensCenter.X() * this->distortionTexWidth,
      _pass.lensCenter.Y() * this->distortionTexHeight);

  // declare variables before the loop
  math::Vector2d normalizedLocation,
      distortedLocation,
      newDistortedCoordinates,
      currDistortedCoordinates;
  unsigned int distortedIdx;
  int distortedCol,
      distortedRow;

  // fill the distortion map
  for (unsigned int mapRow = 0; mapRow < this->distortionTexHeight; ++mapRow)
  {
    const double normalizedRowLocation = mapRow*rowStepSize;
    for (unsigned int mapCol = 0; mapCol < this->distortionTexWidth; ++mapCol)
    {
      const double normalizedColLocation = mapCol*colStepSize;

      normalizedLocation[0] = normalizedColLocation;
      normalizedLocation[1] = normalizedRowLocation;

      distortedLocation = !validFocalLength ? normalizedLocation :
          Ogre2DistortionPass::Distort(
          normalizedLocation,
          _pass.lensCenter,
          _pass.k1, _pass.k2, _pass.k3,
          _pass.p1, _pass.p2,
          this->distortionTexWidth,
          focalLength);

      // compute the index in the distortion map
      distortedCol = static_cast<int>(round(distortedLocation.X() *
        this->distortionTexWidth));
      distortedRow = static_cast<int>(round(distortedLocation.Y() *
        this->distortionTexHeight));

      // Note that the following makes sure that, for significant distortions,
      // there is not a problem where the distorted image seems to fold over
      // itself. This is accomplished by favoring pixels closer to the center
      // of distortion.

      // Make sure the distorted pixel is within the texture dimensions
      if (distortedCol >= 0 && distortedRow >= 0 &&
          static_cast<unsigned int>(distortedCol) < this->distortionTexWidth &&
          static_cast<unsigned int>(distortedRow) < this->distortionTexHeight)
      {
        distortedIdx = distortedRow * this->distortionTexWidth + distortedCol;

        // check if the index has already been set
        if (this->distortionMap[distortedIdx] != unsetPixelVector)
        {
          // grab current coordinates that map to this destination
          currDistortedCoordinates =
            this->distortionMap[distortedIdx] * this->distortionTexWidth;

          // grab new coordinates to map to
          newDistortedCoordinates[0] = mapCol;
          newDistortedCoordinates[1] = mapRow;

          // use the new mapping if it is closer to the center of the distortion
          if (newDistortedCoordinates.Distance(distortionCenterCoordinates) <
              currDistortedCoordinates.Distance(distortionCenterCoordinates))
          {
            this->distortionMap[distortedIdx] = normalizedLocation +
              halfTexelSize;
          }
        }
        else
        {
          this->distortionMap[distortedIdx] = normalizedLocation +
            halfTexelSize;
        }
      }
      // else: mapping is outside of the image bounds.
      // This is expected and normal to ensure
      // no black borders; carry on
    }
  }

  // create the distortion map texture
  Ogre::TextureGpuManager *textureMgr =
      Ogre2RenderEngine::Instance()->OgreRoot()->getRenderSystem()->
      getTextureGpuManager();
  const Ogre::PixelFormatGpu pixelFormat = Ogre::PFG_RG32_FLOAT;
  this->distortionTexture = textureMgr->createTexture(
      this->distortionMatName + "_distortionTex",
      Ogre::GpuPageOutStrategy::Discard,
      Ogre::TextureFlags::ManualTexture,
      Ogre::TextureTypes::Type2D);
  this->distortionTexture->setResolution(
      this->distortionTexWidth, this->distortionTexHeight);
  this->distortionTexture->setNumMipmaps(1u);
  this->distortionTexture->setPixelFormat(pixelFormat);
  this->distortionTexture->scheduleTransitionTo(Ogre::GpuResidency::Resident);

  // We have to upload the data via a StagingTexture, which acts as an
  // intermediate stash memory that is both visible to CPU and GPU.
  Ogre::StagingTexture *stagingTexture = textureMgr->getStagingTexture(
      this->distortionTexWidth, this->distortionTexHeight, 1u, 1u,
      pixelFormat);
  stagingTexture->startMapRegion();
  Ogre::TextureBox texBox = stagingTexture->mapRegion(
      this->distortionTexWidth, this->distortionTexHeight, 1u, 1u,
      pixelFormat);

  // fill the distortion map, while interpolating to fill dead pixels
  for (unsigned int i = 0; i < this->distortionTexHeight; ++i)
  {
    float *pDest = reinterpret_cast<float *>(texBox.at(0u, i, 0u));
    for (unsigned int j = 0; j < this->distortionTexWidth; ++j)
    {
      math::Vector2d vec =
          this->distortionMap[i * this->distortionTexWidth + j];

      // perform interpolation on-the-fly:
      // check for empty mapping within the region and correct it by
      // interpolating the eight neighboring distortion map values.

      if (vec.X() < -0.5 && vec.Y() < -0.5)
      {
        const int x = static_cast<int>(j);
        const int y = static_cast<int>(i);
        math::Vector2d left = this->DistortionMapValueClamped(x - 1, y);
        math::Vector2d right = this->DistortionMapValueClamped(x + 1, y);
        math::Vector2d bottom = this->DistortionMapValueClamped(x, y + 1);
        math::Vector2d top = this->DistortionMapValueClamped(x, y - 1);

        math::Vector2d topLeft =
            this->DistortionMapValueClamped(x - 1, y - 1);
        math::Vector2d topRight =
            this->DistortionMapValueClamped(x + 1, y - 1);
        math::Vector2d bottomLeft =
            this->DistortionMapValueClamped(x - 1, y + 1);
        math::Vector2d bottomRight =
            this->DistortionMapValueClamped(x + 1, y + 1);

        math::Vector2d interpolated;
        double divisor = 0;
        if (right.X() > -0.5)
        {
          divisor++;
          interpolated += right;
        }
        if (left.X() > -0.5)
        {
          divisor++;
          interpolated += left;
        }
        if (top.X() > -0.5)
        {
          divisor++;
          interpolated += top;
        }
        if (bottom.X() > -0.5)
        {
          divisor++;
          interpolated += bottom;
        }

        if (bottomRight.X() > -0.5)
        {
          divisor += 0.707;
          interpolated += bottomRight * 0.707;
        }
        if (bottomLeft.X() > -0.5)
        {
          divisor += 0.707;
          interpolated += bottomLeft * 0.707;
        }
        if (topRight.X() > -0.5)
        {
          divisor += 0.707;
          interpolated += topRight * 0.707;
        }
        if (topLeft.X() > -0.5)
        {
          divisor += 0.707;
          interpolated += topLeft * 0.707;
        }

        if (divisor > 0.5)
        {
          interpolated /= divisor;
        }
        *pDest++ = static_cast<float>(math::clamp(interpolated.X(), 0.0, 1.0));
        *pDest++ = static_cast<float>(math::clamp(interpolated.Y(), 0.0, 1.0));
      }
      else
      {
        *pDest++ = static_cast<float>(vec.X());
        *pDest++ = static_cast<float>(vec.Y());
      }
    }
  }
  stagingTexture->stopMapRegion();
  stagingTexture->upload(texBox, this->distortionTexture, 0, 0, 0, true);
  // Tell the TextureGpuManager we're done with this StagingTexture.
  // Otherwise it will leak.
  textureMgr->removeStagingTexture(stagingTexture);

  // The CPU copy of the map is no longer needed once it is uploaded
  this->distortionMap.clear();
  this->distortionMap.shrink_to_fit();

  // Scale up image if cropping enabled and valid
  this->distortionScale = math::Vector2d(1, 1);
  if (this->distortionCrop && _pass.k1 < 0 && validFocalLength)
  {
    // I believe that if not used with a square distortion texture, this
    // calculation will result in stretching of the final output image.
    math::Vector2d boundA = Ogre2DistortionPass::Distort(
        math::Vector2d(0, 0),
        _pass.lensCenter,
        _pass.k1, _pass.k2, _pass.k3,
        _pass.p1, _pass.p2, this->distortionTexWidth,
        focalLength);
    math::Vector2d boundB = Ogre2DistortionPass::Distort(
        math::Vector2d(1, 1),
        _pass.lensCenter,
        _pass.k1, _pass.k2, _pass.k3,
        _pass.p1, _pass.p2, this->distortionTexWidth,
        focalLength);
    math::Vector2d newScale = boundB - boundA;
    // If distortionScale is extremely small, don't crop
    if (newScale.X() < 1e-7 || newScale.Y() < 1e-7)
    {
      gzerr << "Distortion model attempted to apply a scale parameter of ("
            << newScale.X() << ", " << newScale.Y()
            << "), which is invalid.\n";
    }
    else
      this->distortionScale = newScale;
  }

  // set the distortion map texture and the crop scale on the material.
  // These calls are setting parameters that are declared in
  // media/materials/scripts/distortion.material
  Ogre::Pass *pass = this->distortionMat->getTechnique(0)->getPass(0);
  pass->getTextureUnitState(1)->setTexture(this->distortionTexture);
  Ogre::GpuProgramParametersSharedPtr psParams =
      pass->getFragmentProgramParameters();
  psParams->setNamedConstant("scale",
      Ogre::Vector3(
        static_cast<Ogre::Real>(1.0 / this->distortionScale.X()),
        static_cast<Ogre::Real>(1.0 / this->distortionScale.Y()),
        1.0f));
}

//////////////////////////////////////////////////
math::Vector2d Ogre2DistortionPass::Distort(
    const math::Vector2d &_in,
    const math::Vector2d &_center, double _k1, double _k2, double _k3,
    double _p1, double _p2, unsigned int _width, double _f)
{
  // apply Brown's distortion model, see
  // http://en.wikipedia.org/wiki/Distortion_%28optics%29#Software_correction

  math::Vector2d normalized2d = (_in - _center) * (_width / _f);
  math::Vector3d normalized(normalized2d.X(), normalized2d.Y(), 0);
  double rSq = normalized.X() * normalized.X() +
               normalized.Y() * normalized.Y();

  // radial
  math::Vector3d dist = normalized * (1.0 +
      _k1 * rSq +
      _k2 * rSq * rSq +
      _k3 * rSq * rSq * rSq);

  // tangential
  dist.X() += _p2 * (rSq + 2 * (normalized.X()*normalized.X())) +
      2 * _p1 * normalized.X() * normalized.Y();
  dist.Y() += _p1 * (rSq + 2 * (normalized.Y()*normalized.Y())) +
      2 * _p2 * normalized.X() * normalized.Y();

  return ((_center * _width) +
    math::Vector2d(dist.X(), dist.Y()) *_f) / _width;
}

//////////////////////////////////////////////////
math::Vector2d Ogre2DistortionPassPrivate::DistortionMapValueClamped(
    int _x, int _y) const
{
  if (_x < 0 || _x >= static_cast<int>(this->distortionTexWidth) ||
      _y < 0 || _y >= static_cast<int>(this->distortionTexHeight))
  {
    return math::Vector2d(-1, -1);
  }
  return this->distortionMap[_y * this->distortionTexWidth + _x];
}

GZ_RENDERING_REGISTER_RENDER_PASS(Ogre2DistortionPass, DistortionPass)
