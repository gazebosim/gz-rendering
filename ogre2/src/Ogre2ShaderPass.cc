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

#include <cstdint>
#include <cstring>
#include <exception>
#include <fstream>
#include <map>
#include <memory>
#include <set>
#include <sstream>
#include <stdexcept>
#include <string>

#include <gz/common/Console.hh>
#include <gz/common/Profiler.hh>

#include "gz/rendering/RenderPassSystem.hh"
#include "gz/rendering/ShaderParams.hh"
#include "gz/rendering/ogre2/Ogre2RenderEngine.hh"
#include "gz/rendering/ogre2/Ogre2ShaderPass.hh"

#include "Ogre2SharedFullscreenRect.hh"

#ifdef _MSC_VER
  #pragma warning(push, 0)
#endif
#include <Compositor/OgreCompositorManager2.h>
#include <Compositor/OgreCompositorNodeDef.h>
#include <Compositor/Pass/PassQuad/OgreCompositorPassQuadDef.h>
#include <OgreGpuProgramParams.h>
#include <OgreHighLevelGpuProgram.h>
#include <OgreHighLevelGpuProgramManager.h>
#include <OgreHlmsDatablock.h>
#include <OgreHlmsSamplerblock.h>
#include <OgreMaterial.h>
#include <OgreMaterialManager.h>
#include <OgrePass.h>
#include <OgrePixelFormatGpu.h>
#include <OgreRenderSystem.h>
#include <OgreRenderSystemCapabilities.h>
#include <OgreResourceGroupManager.h>
#include <OgreRoot.h>
#include <OgreStagingTexture.h>
#include <OgreTechnique.h>
#include <OgreTextureBox.h>
#include <OgreTextureGpu.h>
#include <OgreTextureGpuManager.h>
#include <OgreTextureUnitState.h>
#ifdef _MSC_VER
  #pragma warning(pop)
#endif

/// \brief Private data for the Ogre2ShaderPass class
class gz::rendering::Ogre2ShaderPassPrivate
{
  /// \brief The pass's material, made from the user's shaders
  public: Ogre::MaterialPtr material;

  /// \brief The shader programs
  public: Ogre::HighLevelGpuProgramPtr vertexProgram;
  public: Ogre::HighLevelGpuProgramPtr fragmentProgram;

  /// \brief A texture on the GPU
  public: struct GpuTexture
  {
    /// \brief The texture, created on the first frame
    Ogre::TextureGpu *texture = nullptr;

    /// \brief The unit that samples it
    Ogre::TextureUnitState *unit = nullptr;

    /// \brief The texture's size and format as created
    unsigned int width = 0u;
    unsigned int height = 0u;
    PixelFormat format = PF_UNKNOWN;
  };

  /// \brief The textures, by the name of their sampler in the shader
  public: std::map<std::string, GpuTexture> textures;

  /// \brief Set when the pass gave up: its error is logged once
  public: bool failed = false;

  /// \brief Parameters of each shader already warned about
  public: std::set<std::string> vertexWarned;
  public: std::set<std::string> fragmentWarned;

  /// \brief Textures already warned about
  public: std::set<std::string> textureWarned;

  /// \brief Whether Ogre found a shader of this pass not to compile, when
  /// it first drew it.
  /// \return True if one did not compile.
  public: bool CompileError() const
  {
    return (this->vertexProgram && this->vertexProgram->hasCompileError()) ||
        (this->fragmentProgram && this->fragmentProgram->hasCompileError());
  }
};

using namespace gz;
using namespace rendering;

namespace
{
/// \brief The whole of a text file.
/// \param[in] _path Its path.
/// \return Its text.
/// \throw std::runtime_error if it cannot be read.
std::string ReadFile(const std::string &_path)
{
  std::ifstream in(_path);
  if (!in)
    throw std::runtime_error("cannot read shader [" + _path + "]");
  std::stringstream text;
  text << in.rdbuf();
  return text.str();
}

/// \brief Ogre's texel format for one of the formats SetTexture takes.
/// \param[in] _format The format.
/// \return Ogre's format.
Ogre::PixelFormatGpu OgreFormat(PixelFormat _format)
{
  switch (_format)
  {
    case PF_L8:
      return Ogre::PFG_R8_UNORM;
    case PF_R8G8B8A8:
      return Ogre::PFG_RGBA8_UNORM;
    case PF_FLOAT32_R:
      return Ogre::PFG_R32_FLOAT;
    case PF_FLOAT32_RGBA:
    default:
      return Ogre::PFG_RGBA32_FLOAT;
  }
}

/// \brief Make and compile a GLSL program.
/// \param[in] _name Its name.
/// \param[in] _type Vertex or fragment.
/// \param[in] _path The source's path, or empty for _resource.
/// \param[in] _resource A file of the engine's media, if _path is empty.
/// \return The program.
/// \throw std::runtime_error if it does not compile.
Ogre::HighLevelGpuProgramPtr MakeProgram(const std::string &_name,
    Ogre::GpuProgramType _type, const std::string &_path,
    const std::string &_resource)
{
  auto &programs = Ogre::HighLevelGpuProgramManager::getSingleton();
  Ogre::HighLevelGpuProgramPtr program = programs.createProgram(_name,
      Ogre::ResourceGroupManager::DEFAULT_RESOURCE_GROUP_NAME, "glsl",
      _type);
  if (_path.empty())
    program->setSourceFile(_resource);
  else
    program->setSource(ReadFile(_path));
  program->setReplaceVersionMacro(true);
  program->load();
  if (program->hasCompileError() || !program->isSupported())
  {
    programs.remove(program);
    throw std::runtime_error("shader [" +
        (_path.empty() ? _resource : _path) + "] does not compile");
  }
  return program;
}

/// \brief Set a shader's uniforms.
/// \param[in] _params The values to set.
/// \param[in] _ogreParams The shader's uniforms.
/// \param[in] _shader What the shader is called in a warning.
/// \param[in,out] _warned Uniforms already warned about.
void ApplyParams(const ShaderParams &_params,
    const Ogre::GpuProgramParametersSharedPtr &_ogreParams,
    const std::string &_shader, std::set<std::string> &_warned)
{
  for (const auto &[uniform, param] : _params)
  {
    if (!_ogreParams->_findNamedConstantDefinition(uniform))
    {
      if (_warned.insert(uniform).second)
      {
        gzwarn << "ShaderPass: the " << _shader << " shader has no uniform ["
               << uniform << "]\n";
      }
      continue;
    }
    if (ShaderParam::PARAM_FLOAT == param.Type())
    {
      float value;
      param.Value(&value);
      _ogreParams->setNamedConstant(uniform, value);
    }
    else if (ShaderParam::PARAM_INT == param.Type())
    {
      int value;
      param.Value(&value);
      _ogreParams->setNamedConstant(uniform, value);
    }
    else if (ShaderParam::PARAM_FLOAT_BUFFER == param.Type())
    {
      std::shared_ptr<void> buffer;
      param.Buffer(buffer);
      if (!buffer)
        continue;
      _ogreParams->setNamedConstant(uniform,
          reinterpret_cast<float *>(buffer.get()), param.Count(), 1u);
    }
    else if (ShaderParam::PARAM_INT_BUFFER == param.Type())
    {
      std::shared_ptr<void> buffer;
      param.Buffer(buffer);
      if (!buffer)
        continue;
      _ogreParams->setNamedConstant(uniform,
          reinterpret_cast<int *>(buffer.get()), param.Count(), 1u);
    }
    else if (_warned.insert(uniform).second)
    {
      gzwarn << "ShaderPass: [" << uniform << "] is of a type a shader "
             << "pass does not set; use SetTexture for a texture\n";
    }
  }
}

/// \brief Upload a texture's texels.
/// \param[in] _data Rows of texels, top first, tightly packed.
/// \param[in] _width Texels across.
/// \param[in] _height Texels down.
/// \param[in] _format Their format.
/// \param[in] _texture The texture, resident.
void Upload(const std::uint8_t *_data, unsigned int _width,
    unsigned int _height, PixelFormat _format, Ogre::TextureGpu *_texture)
{
  auto *manager = Ogre::Root::getSingleton().getRenderSystem()
      ->getTextureGpuManager();
  const Ogre::PixelFormatGpu format = OgreFormat(_format);
  Ogre::StagingTexture *staging = manager->getStagingTexture(
      _width, _height, 1u, 1u, format);
  staging->startMapRegion();
  Ogre::TextureBox box = staging->mapRegion(_width, _height, 1u, 1u, format);
  const std::size_t rowBytes = static_cast<std::size_t>(_width) *
      PixelUtil::BytesPerPixel(_format);
  for (unsigned int row = 0; row < _height; ++row)
    std::memcpy(box.at(0, row, 0), _data + row * rowBytes, rowBytes);
  staging->stopMapRegion();
  staging->upload(box, _texture, 0u);
  manager->removeStagingTexture(staging);
  if (!_texture->isDataReady())
    _texture->notifyDataIsReady();
}
}  // namespace

//////////////////////////////////////////////////
Ogre2ShaderPass::Ogre2ShaderPass()
  : dataPtr(std::make_unique<Ogre2ShaderPassPrivate>())
{
}

//////////////////////////////////////////////////
Ogre2ShaderPass::~Ogre2ShaderPass()
{
  this->Destroy();
}

//////////////////////////////////////////////////
void Ogre2ShaderPass::Destroy()
{
  // Ogre may be gone first, at exit
  if (!Ogre::Root::getSingletonPtr())
    return;
  try
  {
    // The material, which samples the texture, first
    for (auto &entry : this->dataPtr->textures)
      entry.second.unit = nullptr;
    if (this->dataPtr->material)
    {
      ReleaseFromSharedFullscreenRects(this->dataPtr->material);
      Ogre::MaterialManager::getSingleton().remove(this->dataPtr->material);
    }
    this->dataPtr->material.reset();
    for (auto &entry : this->dataPtr->textures)
    {
      if (entry.second.texture)
      {
        Ogre::Root::getSingleton().getRenderSystem()->getTextureGpuManager()
            ->destroyTexture(entry.second.texture);
      }
    }
    this->dataPtr->textures.clear();
    auto &programs = Ogre::HighLevelGpuProgramManager::getSingleton();
    for (auto *program : {&this->dataPtr->vertexProgram,
                          &this->dataPtr->fragmentProgram})
    {
      if (*program)
        programs.remove(*program);
      program->reset();
    }
  }
  catch (...)
  {
    // Nothing to do at teardown
  }
}

//////////////////////////////////////////////////
bool Ogre2ShaderPass::IsEnabled() const
{
  // The render target asks this before it chains the passes for a frame,
  // and before PreRender: a shader that did not compile in the frame before
  // takes the pass out of the next one
  return !this->dataPtr->failed && !this->dataPtr->CompileError() &&
      BaseShaderPass<Ogre2RenderPass>::IsEnabled();
}

//////////////////////////////////////////////////
void Ogre2ShaderPass::PreRender(const CameraPtr &_camera)
{
  GZ_PROFILE("Ogre2ShaderPass::PreRender");
  if (this->dataPtr->failed)
    return;
  try
  {
    // Ogre compiles a GLSL program when it is first drawn: a shader that
    // does not compile throws from that frame's render, and is marked
    if (this->dataPtr->CompileError())
      throw std::runtime_error("its shaders do not compile");
    if (this->preRenderCallback)
      this->preRenderCallback(_camera);
    if (!this->dataPtr->material)
      return;

    // The textures: created again when their size or format changed
    for (auto &[sampler, texture] : this->textures)
    {
      if (!texture.dirty)
        continue;
      auto it = this->dataPtr->textures.find(sampler);
      if (it == this->dataPtr->textures.end())
      {
        if (this->dataPtr->textureWarned.insert(sampler).second)
        {
          gzwarn << "ShaderPass: the fragment shader has no sampler2D ["
                 << sampler << "]\n";
        }
        texture.dirty = false;
        continue;
      }
      auto &gpu = it->second;
      if (!gpu.texture || gpu.width != texture.width ||
          gpu.height != texture.height || gpu.format != texture.format)
      {
        auto *manager = Ogre::Root::getSingleton().getRenderSystem()
            ->getTextureGpuManager();
        Ogre::TextureGpu *old = gpu.texture;
        static int textureCounter = 0;
        gpu.texture = manager->createTexture(
            "ShaderPassData_" + std::to_string(textureCounter++),
            Ogre::GpuPageOutStrategy::SaveToSystemRam,
            Ogre::TextureFlags::ManualTexture, Ogre::TextureTypes::Type2D);
        gpu.texture->setResolution(texture.width, texture.height);
        gpu.texture->setNumMipmaps(1u);
        gpu.texture->setPixelFormat(OgreFormat(texture.format));
        gpu.texture->scheduleTransitionTo(Ogre::GpuResidency::Resident);
        gpu.unit->setTexture(gpu.texture);
        if (old)
          manager->destroyTexture(old);
        gpu.width = texture.width;
        gpu.height = texture.height;
        gpu.format = texture.format;
      }
      Upload(texture.data.data(), texture.width, texture.height,
          texture.format, gpu.texture);
      texture.dirty = false;
    }

    // The shaders' uniforms, every frame: a parameter changed through a
    // reference kept to it does not mark the set as changed
    Ogre::Pass *pass =
        this->dataPtr->material->getTechnique(0u)->getPass(0u);
    ApplyParams(*this->vertexParams, pass->getVertexProgramParameters(),
        "vertex", this->dataPtr->vertexWarned);
    this->vertexParams->ClearDirty();
    ApplyParams(*this->fragmentParams, pass->getFragmentProgramParameters(),
        "fragment", this->dataPtr->fragmentWarned);
    this->fragmentParams->ClearDirty();
  }
  catch (const std::exception &_e)
  {
    gzerr << "ShaderPass: " << _e.what() << "; the pass is disabled\n";
    this->dataPtr->failed = true;
    this->SetEnabled(false);
  }
}

//////////////////////////////////////////////////
void Ogre2ShaderPass::CreateRenderPass()
{
  if (!this->ogreCompositorNodeDefName.empty() || this->dataPtr->failed)
    return;

  static int counter = 0;
  const std::string suffix = std::to_string(counter++);
  try
  {
    if (Ogre2RenderEngine::Instance()->GraphicsAPI() != GraphicsAPI::OPENGL)
      throw std::runtime_error("its shaders are GLSL, for OpenGL only");
    if (this->fragmentPath.empty())
      throw std::runtime_error("no fragment shader");

    this->dataPtr->vertexProgram = MakeProgram("ShaderPassVS_" + suffix,
        Ogre::GPT_VERTEX_PROGRAM, this->vertexPath, "shader_pass_vs.glsl");
    this->dataPtr->fragmentProgram = MakeProgram("ShaderPassFS_" + suffix,
        Ogre::GPT_FRAGMENT_PROGRAM, this->fragmentPath, "");

    const std::string materialName = "ShaderPass_" + suffix;
    this->dataPtr->material = Ogre::MaterialManager::getSingleton().create(
        materialName, Ogre::ResourceGroupManager::DEFAULT_RESOURCE_GROUP_NAME);
    Ogre::Pass *pass =
        this->dataPtr->material->getTechnique(0u)->getPass(0u);
    Ogre::HlmsMacroblock macroblock;
    macroblock.mDepthCheck = false;
    macroblock.mDepthWrite = false;
    macroblock.mCullMode = Ogre::CULL_NONE;
    pass->setMacroblock(macroblock);
    pass->setVertexProgram(this->dataPtr->vertexProgram->getName());
    pass->setFragmentProgram(this->dataPtr->fragmentProgram->getName());
    auto vsParams = pass->getVertexProgramParameters();
    if (vsParams->_findNamedConstantDefinition("worldViewProj"))
    {
      vsParams->setNamedAutoConstant("worldViewProj",
          Ogre::GpuProgramParameters::ACT_WORLDVIEWPROJ_MATRIX);
    }

    Ogre::HlmsSamplerblock samplerblock;
    samplerblock.setAddressingMode(Ogre::TAM_CLAMP);
    samplerblock.setFiltering(Ogre::TFO_BILINEAR);
    // Unit 0: the image so far, set by the compositor
    pass->createTextureUnitState()->setSamplerblock(samplerblock);
    auto fsParams = pass->getFragmentProgramParameters();
    if (fsParams->_findNamedConstantDefinition("inputTexture"))
      fsParams->setNamedConstant("inputTexture", 0);
    // Units 1 and up: the other samplers of the shader. Their textures are
    // created on the first frame
    const auto *capabilities = Ogre2RenderEngine::Instance()->OgreRoot()
        ->getRenderSystem()->getCapabilities();
    int unit = 1;
    for (const auto &[sampler, definition] :
         fsParams->getConstantDefinitions().map)
    {
      if (definition.constType != Ogre::GCT_SAMPLER2D ||
          definition.arraySize != 1u || sampler == "inputTexture" ||
          sampler.find('[') != std::string::npos)
      {
        continue;
      }
      if (unit >= capabilities->getNumTextureUnits())
        throw std::runtime_error("the fragment shader has too many textures");
      auto *unitState = pass->createTextureUnitState();
      unitState->setSamplerblock(samplerblock);
      this->dataPtr->textures[sampler].unit = unitState;
      fsParams->setNamedConstant(sampler, unit++);
      if (this->textures.find(sampler) == this->textures.end())
      {
        const std::uint8_t zero[4] = {0u, 0u, 0u, 0u};
        this->SetTexture(sampler, zero, 1u, 1u, PF_R8G8B8A8);
      }
    }
    this->dataPtr->material->load();

    // The node the render target chains, as the Gaussian noise pass's:
    //
    // compositor_node ShaderPassNode_<suffix>
    // {
    //   in 0 rt_input
    //   in 1 rt_output
    //   target rt_output
    //   {
    //     pass render_quad
    //     {
    //       material ShaderPass_<suffix>
    //       input 0 rt_input
    //     }
    //   }
    //   out 0 rt_output
    //   out 1 rt_input
    // }
    Ogre::CompositorManager2 *compositorManager =
        Ogre2RenderEngine::Instance()->OgreRoot()->getCompositorManager2();
    const std::string nodeName = "ShaderPassNode_" + suffix;
    Ogre::CompositorNodeDef *nodeDef =
        compositorManager->addNodeDefinition(nodeName);
    nodeDef->addTextureSourceName("rt_input", 0,
        Ogre::TextureDefinitionBase::TEXTURE_INPUT);
    nodeDef->addTextureSourceName("rt_output", 1,
        Ogre::TextureDefinitionBase::TEXTURE_INPUT);
    nodeDef->setNumTargetPass(1);
    Ogre::CompositorTargetDef *targetDef =
        nodeDef->addTargetPass("rt_output");
    targetDef->setNumPasses(1);
    auto *quad = static_cast<Ogre::CompositorPassQuadDef *>(
        targetDef->addPass(Ogre::PASS_QUAD));
    quad->mMaterialName = materialName;
    quad->addQuadTextureSource(0, "rt_input");
    nodeDef->mapOutputChannel(0, "rt_output");
    nodeDef->mapOutputChannel(1, "rt_input");

    // Last: a throw above leaves the pass out of the chain
    this->ogreCompositorNodeDefName = nodeName;
  }
  catch (const std::exception &_e)
  {
    gzerr << "ShaderPass: " << _e.what() << "; the pass is disabled\n";
    this->Destroy();
    this->dataPtr->failed = true;
    this->SetEnabled(false);
  }
}

GZ_RENDERING_REGISTER_RENDER_PASS(Ogre2ShaderPass, ShaderPass)
