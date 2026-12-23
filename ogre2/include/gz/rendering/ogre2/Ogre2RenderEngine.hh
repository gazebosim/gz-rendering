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
#ifndef GZ_RENDERING_OGRE2_OGRE2RENDERENGINE_HH_
#define GZ_RENDERING_OGRE2_OGRE2RENDERENGINE_HH_

#include <map>
#include <memory>
#include <string>
#include <vector>

#include <gz/common/SingletonT.hh>

#include "gz/rendering/GraphicsAPI.hh"
#include "gz/rendering/RenderEnginePlugin.hh"
#include "gz/rendering/base/BaseRenderEngine.hh"
#include "gz/rendering/base/BaseRenderTypes.hh"
#include "gz/rendering/ogre2/Ogre2RenderTypes.hh"
#include "gz/rendering/ogre2/Ogre2GzOgreRenderingMode.hh"
#include "gz/rendering/ogre2/Export.hh"

namespace Ogre
{
  class LogManager;
  class Root;
  class Window;
  class HlmsPbsTerraShadows;
  class HlmsListener;
  class CompositorWorkspaceListener;
}

namespace gz
{
  namespace rendering
  {
    inline namespace GZ_RENDERING_VERSION_NAMESPACE {
    //
    // forward declaration
    class Ogre2RenderEnginePrivate;
    class Ogre2GzHlmsSphericalClipMinDistance;

    /// \brief An Hlms of the ogre2 render engine: the shader generator of a
    /// kind of material. See Ogre2RenderEngine::AddHlmsCustomization.
    enum class Ogre2HlmsType
    {
      /// \brief Physically based materials, which most visuals use
      PBS = 0,

      /// \brief Unlit materials, e.g. particles
      UNLIT = 1,

      /// \brief Terrain, i.e. heightmaps
      TERRA = 2
    };

    /// \brief Plugin for loading ogre render engine
    class GZ_RENDERING_OGRE2_VISIBLE Ogre2RenderEnginePlugin :
      public RenderEnginePlugin
    {
      /// \brief Constructor
      public: Ogre2RenderEnginePlugin();

      /// \brief Destructor
      public: ~Ogre2RenderEnginePlugin() = default;

      /// \brief Get the name of the render engine loaded by this plugin.
      /// \return Name of render engine
      public: std::string Name() const override;

      /// \brief Get a pointer to the render engine loaded by this plugin.
      /// \return Render engine instance
      public: RenderEngine *Engine() const override;
    };

    /// \brief Ogre2 render engine class. A singleton class that manages the
    /// underlying ogre2 render engine, loads its plugins, and creates
    /// resources needed for the engine to run
    class GZ_RENDERING_OGRE2_VISIBLE Ogre2RenderEngine :
      public virtual BaseRenderEngine
    {
      /// \brief Constructor
      private: Ogre2RenderEngine();

      /// \brief Destructor
      public: virtual ~Ogre2RenderEngine();

      // Documentation Inherited.
      public: virtual void Destroy() override;

      // Documentation Inherited.
      public: virtual bool IsEnabled() const override;

      // Documentation Inherited.
      public: virtual std::string Name() const override;

      /// \brief Add path to resource in ogre2's resource manager
      /// \param[in] _uri Resource path in the form of an uri
      public: void AddResourcePath(const std::string &_uri) override;

      /// \brief return the ogre window
      public: Ogre::Window * OgreWindow() const;

      /// \brief Get the ogre2 root object
      /// \return ogre2 root object
      public: virtual Ogre::Root *OgreRoot() const;

      /// \brief Create a render window
      /// \param[in] _handle Handle of native window which the render window
      ///  will attach
      /// \param[in] _width Width of render window
      /// \param[in] _height Height of render window
      /// \param[in] _ratio Device pixel ratio (typically needed for retina
      /// displays)
      /// \param[in] _antiAliasing Anti-aliasing level
      public: std::string CreateRenderWindow(const std::string &_handle,
                  const unsigned int _width, const unsigned int _height,
                  const double _ratio, const unsigned int _antiAliasing);

      // Documentation Inherited
      public: virtual rendering::GraphicsAPI GraphicsAPI() const override;

      // Documentation Inherited
      public: virtual NativeWindowPtr CreateNativeWindow(
          const std::string &_winHandle, const uint32_t _width,
          const uint32_t _height, const double _ratio) override;

      /// \brief Create a scene
      /// \param[in] _id Unique scene Id
      /// \param[in] _name Name of scene
      protected: virtual ScenePtr CreateSceneImpl(unsigned int _id,
                  const std::string &_name) override;

      /// \brief Get a pointer to the list of scenes managed by the render
      /// engine
      /// \return list of scenes
      protected: virtual SceneStorePtr Scenes() const override;

      // Documentation Inherited.
      protected: virtual bool LoadImpl(
          const std::map<std::string, std::string> &_params) override;

      /// \brief Initialize the render engine
      /// \return True if the operation is successful
      protected: virtual bool InitImpl() override;

      /// \brief Helper function to initialize the render engine
      private: void LoadAttempt();

      /// \brief Create the ogre logger for logging ogre messages to file
      private: void CreateLogger();

      /// \brief Create GL context
      private: void CreateContext();

      /// \brief Register Hlms
      private: void RegisterHlms();

      /// \brief Create ogre root
      private: void CreateRoot();

      /// \brief Create ogre plugins.
      private: void LoadPlugins();

      /// \brief Creat the ogre render system
      private: void CreateRenderSystem();

      /// \brief Create dummy 1x1 render window for the main rendering context
      private: void CreateRenderWindow();

      /// \brief Create the resources needed by ogre
      private: void CreateResources();

      /// \brief Attempt to initialize engine and catch exception if they occur
      private: void InitAttempt();

      /// \brief Get a list of all supported FSAA levels for this render system
      /// \return a list of FSAA levels
      public: std::vector<unsigned int> FSAALevels() const;

      /// \brief Retrieves Hlms customizations for tweaking them
      /// \return Ogre HLMS customizations
      public: Ogre2GzHlmsSphericalClipMinDistance &SphericalClipMinDistance();

      /// \brief Extend the shaders an Hlms generates with pieces and an
      /// Ogre::HlmsListener of your own, alongside gz-rendering's.
      ///
      /// Ogre lets a piece be defined only once, and gz-rendering defines
      /// these customization hooks of Ogre's itself:
      ///
      ///   custom_passBuffer, custom_VStoPS,
      ///   custom_vs_attributes, custom_vs_uniformStructDeclaration,
      ///   custom_vs_uniformDeclaration, custom_vs_preExecution,
      ///   custom_vs_preTransform, custom_vs_posMaterialLoad,
      ///   custom_vs_posExecution, custom_ps_uniformStructDeclaration,
      ///   custom_ps_uniformDeclaration, custom_ps_functions,
      ///   custom_ps_preExecution, custom_ps_posMaterialLoad,
      ///   custom_ps_posSampleNormal, custom_ps_posExecution
      ///
      /// So a customization named `_name` does not define a hook: it defines
      /// `<hook>_<_name>`, e.g. `custom_ps_posExecution_underwater`, and
      /// gz-rendering inserts that piece in the hook, after its own code and
      /// after the customizations added before. Not every Hlms uses every
      /// hook.
      ///
      /// The listener gets every call the Hlms forwards to gz-rendering's own
      /// customizations, after them: e.g. preparePassHash to set properties,
      /// and getPassBufferSize and preparePassBuffer to send data each pass.
      /// Data for custom_passBuffer is written in the same order as the
      /// pieces are inserted, so the listener writes exactly what its
      /// `custom_passBuffer_<_name>` declares.
      ///
      /// Call it on the rendering thread once the engine is initialized.
      /// The Hlms reloads its pieces, so its shaders are compiled again as
      /// they are needed.
      /// \param[in] _type The Hlms to extend.
      /// \param[in] _name Name of the customization: letters, digits and
      /// underscores, unique for the Hlms. "customizations" and the names of
      /// gz-rendering's own customizations ("solid_color",
      /// "spherical_clip_min_distance" and "terra") are reserved.
      /// \param[in] _listener The listener, or nullptr for pieces only. Not
      /// owned: it must stay alive until the customization is removed or
      /// the engine is destroyed.
      /// \param[in] _piecesFolder Folder with the piece files, named as
      /// Ogre's (e.g. `500.Underwater_piece_ps.any`), or empty for a
      /// listener only.
      /// \return True if the customization was added. False if it was not,
      /// e.g. the Hlms failed to reload with it: then the Hlms is reloaded
      /// as it was.
      public: bool AddHlmsCustomization(Ogre2HlmsType _type,
                  const std::string &_name, Ogre::HlmsListener *_listener,
                  const std::string &_piecesFolder);

      /// \brief Remove a customization added with AddHlmsCustomization.
      /// The Hlms reloads its pieces. Call it on the rendering thread.
      /// \param[in] _type The Hlms it extends.
      /// \param[in] _name Name of the customization.
      /// \return True if it was there and the Hlms reloaded without it.
      /// False if it was not there, or the Hlms failed to reload: the
      /// customization is removed anyway.
      public: bool RemoveHlmsCustomization(Ogre2HlmsType _type,
                  const std::string &_name);

      /// \internal
      /// \brief Sets the current rendering mode. See GzOgreRenderingMode
      /// and see Ogre::GzHlmsPbs
      /// \param[in] renderingMode
      public: void SetGzOgreRenderingMode(GzOgreRenderingMode renderingMode);

      /// \internal
      /// \brief Get a pointer to the Pbs listener that adds terra shadows.
      /// Do NOT assume HlmsPbs::getListener() == HlmsPbsTerraShadows()
      /// as there may be more than one listener in the future with
      /// a master listener coordinating them
      /// \return Pointer to the Pbs listener that adds terra shadows.
      public: Ogre::HlmsPbsTerraShadows *HlmsPbsTerraShadows() const;

      /// \internal
      /// \brief Get a pointer to the workspace listener that adds terra
      /// casting shadows from spot and point lights.
      ///
      /// This listener needs to be added to each workspace that wants
      /// terrain shadows from spot/point lights. If no terrains are in scene
      /// then the workspace's overhead is negligible / almost 0.
      /// \return Pointer to the CompositorWorkspaceListener
      public: Ogre::CompositorWorkspaceListener
          *TerraWorkspaceListener() const;

      /// \brief Get a pointer to the render engine
      /// \return a pointer to the render engine
      public: static Ogre2RenderEngine *Instance();

      /// \brief List of scenes managed by the render engine
      private: Ogre2SceneStorePtr scenes;

      /// \brief Ogre root
      private: Ogre::Root *ogreRoot = nullptr;

      /// \brief Ogre log manager
      private: Ogre::LogManager *ogreLogManager = nullptr;

      /// \brief Paths to ogre plugins
      private: std::vector<std::string> ogrePaths;

      /// \brief Dummy display needed for linux platform
      private: void *dummyDisplay = nullptr;

      /// \brief Dummy context needed for linux platform
      private: void *dummyContext = nullptr;

      /// \brief Dummy window Id needed for linux platform
      private: uint64_t dummyWindowId = 0u;

      /// \brief Ogre Window
      private: Ogre::Window *window = nullptr;

      /// \brief True to use the current opengl context
      private: bool useCurrentGLContext = false;

      /// \brief Pointer to private data
      private: std::unique_ptr<Ogre2RenderEnginePrivate> dataPtr;

      /// \brief Singleton setup
      private: friend class common::SingletonT<Ogre2RenderEngine>;
    };
    }
  }
}
#endif
