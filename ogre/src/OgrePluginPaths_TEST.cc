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

#include <filesystem>
#include <string>
#include <vector>

#include <gtest/gtest.h>
#include <gz/common/TempDirectory.hh>

#include "OgrePluginPaths.hh"

using namespace gz;
using namespace rendering;

//////////////////////////////////////////////////
TEST(OgrePluginPathsTest, KeepsCleanCompiledPath)
{
  const std::vector<std::string> expected{"ogre"};
  EXPECT_EQ(expected, detail::OgrePluginPaths("ogre", nullptr));
}

//////////////////////////////////////////////////
TEST(OgrePluginPathsTest, TrimsPaddedCompiledPath)
{
  const std::string compiledPath("ogre\0\0\0", 7);
  const std::vector<std::string> expected{"ogre"};
  EXPECT_EQ(expected, detail::OgrePluginPaths(compiledPath, nullptr));
}

//////////////////////////////////////////////////
TEST(OgrePluginPathsTest, SkipsEquivalentEnvironmentPath)
{
  const common::TempDirectory directory;
  ASSERT_TRUE(directory.Valid());
  const std::string path = directory.Path();
  const std::string compiledPath = path + std::string(3, '\0');
  const std::string envPath = (std::filesystem::path(path) / ".").string();
  const std::vector<std::string> expected{path};
  EXPECT_EQ(expected, detail::OgrePluginPaths(compiledPath, envPath.c_str()));
}

//////////////////////////////////////////////////
TEST(OgrePluginPathsTest, KeepsDifferentEnvironmentPath)
{
  const common::TempDirectory directory;
  ASSERT_TRUE(directory.Valid());
  const std::string path = directory.Path();
  const std::filesystem::path other = std::filesystem::path(path) / "other";
  ASSERT_TRUE(std::filesystem::create_directory(other));
  const std::string envPath = other.string();
  const std::vector<std::string> expected{path, envPath};
  EXPECT_EQ(expected, detail::OgrePluginPaths(path, envPath.c_str()));
}
