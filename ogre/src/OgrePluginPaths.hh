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
#ifndef GZ_RENDERING_OGRE_OGREPLUGINPATHS_HH_
#define GZ_RENDERING_OGRE_OGREPLUGINPATHS_HH_

#include <filesystem>
#include <string>
#include <vector>

#include "gz/rendering/config.hh"

namespace gz
{
  namespace rendering
  {
    inline namespace GZ_RENDERING_VERSION_NAMESPACE {
    namespace detail
    {
      /// \brief Build the list of directories searched for Ogre plugins.
      /// \param[in] _compiledPath Directory configured at build time.
      /// \param[in] _envPath Optional OGRE_RESOURCE_PATH directory to search.
      /// \return The compiled directory and any distinct environment path.
      inline std::vector<std::string> OgrePluginPaths(
          std::string _compiledPath, const char *_envPath)
      {
        // Binary package relocation can leave NUL padding after the directory.
        // Trim it before comparing directories or appending plugin filenames.
        const auto padding = _compiledPath.find('\0');
        if (padding != std::string::npos)
          _compiledPath.resize(padding);

        std::vector<std::string> paths{_compiledPath};
        if (_envPath)
        {
          const std::string envPath(_envPath);
          // Loading the same GL plugin twice can crash when Ogre shuts down.
          // See https://github.com/gazebosim/gz-rendering/issues/1107.
          bool duplicate = false;
          try
          {
            duplicate = std::filesystem::equivalent(
                std::filesystem::path(envPath),
                std::filesystem::path(_compiledPath));
          }
          catch (const std::filesystem::filesystem_error &)
          {
            // Compare the strings when a directory cannot be resolved.
            duplicate = (envPath == _compiledPath);
          }

          if (!duplicate)
            paths.push_back(envPath);
        }
        return paths;
      }
    }
    }
  }
}
#endif
