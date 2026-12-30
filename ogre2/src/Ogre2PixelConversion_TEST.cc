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

#include <cstdint>
#include <random>
#include <vector>

#include "Ogre2PixelConversion.hh"

#ifdef _MSC_VER
  #pragma warning(push, 0)
#endif
#include <OgrePixelFormatGpuUtils.h>
#ifdef _MSC_VER
  #pragma warning(pop)
#endif

using namespace gz;
using namespace rendering;

namespace
{
/// \brief A box of _width x _height pixels of _bpp bytes, rows _pitch bytes
/// apart, over _data.
Ogre::TextureBox Box(std::vector<uint8_t> &_data, uint32_t _width,
    uint32_t _height, uint32_t _bpp, uint32_t _pitch)
{
  _data.assign(static_cast<std::size_t>(_pitch) * _height, 0xAB);
  Ogre::TextureBox box(_width, _height, 1u, 1u, _bpp, _pitch,
      _pitch * _height);
  box.data = _data.data();
  return box;
}
}  // namespace

/////////////////////////////////////////////////
/// \brief The same bytes as Ogre's generic conversion, for padded rows in
/// both boxes, linear and sRGB; other formats are left to Ogre.
TEST(Ogre2PixelConversion, DropAlphaRgba8MatchesOgre)
{
  const uint32_t w = 37;
  const uint32_t h = 11;
  std::mt19937 gen(7);
  std::uniform_int_distribution<int> byte(0, 255);

  for (const auto &formats : {
      std::make_pair(Ogre::PFG_RGBA8_UNORM, Ogre::PFG_RGB8_UNORM),
      std::make_pair(Ogre::PFG_RGBA8_UNORM_SRGB, Ogre::PFG_RGB8_UNORM_SRGB)})
  {
    std::vector<uint8_t> srcData;
    std::vector<uint8_t> oursData;
    std::vector<uint8_t> ogreData;
    // Rows padded past their pixels, as mapped GPU rows may be
    Ogre::TextureBox src = Box(srcData, w, h, 4u, w * 4u + 12u);
    for (auto &b : srcData)
      b = static_cast<uint8_t>(byte(gen));
    Ogre::TextureBox ours = Box(oursData, w, h, 3u, w * 3u + 5u);
    Ogre::TextureBox ogre = Box(ogreData, w, h, 3u, w * 3u + 5u);

    ASSERT_TRUE(DropAlphaRgba8(src, formats.first, ours, formats.second));
    Ogre::PixelFormatGpuUtils::bulkPixelConversion(
        src, formats.first, ogre, formats.second);
    for (uint32_t y = 0; y < h; ++y)
    {
      for (uint32_t x = 0; x < w * 3u; ++x)
      {
        ASSERT_EQ(ogreData[y * ogre.bytesPerRow + x],
                  oursData[y * ours.bytesPerRow + x])
            << "row " << y << " byte " << x;
      }
      // The padding is left alone
      for (uint32_t x = w * 3u; x < ours.bytesPerRow; ++x)
        ASSERT_EQ(0xAB, oursData[y * ours.bytesPerRow + x]);
    }
  }

  // Colour spaces that differ, other formats or sizes: not converted here
  std::vector<uint8_t> a;
  std::vector<uint8_t> b;
  Ogre::TextureBox src = Box(a, w, h, 4u, w * 4u);
  Ogre::TextureBox dst = Box(b, w, h, 3u, w * 3u);
  EXPECT_FALSE(DropAlphaRgba8(src, Ogre::PFG_RGBA8_UNORM_SRGB, dst,
      Ogre::PFG_RGB8_UNORM));
  EXPECT_FALSE(DropAlphaRgba8(src, Ogre::PFG_BGRA8_UNORM, dst,
      Ogre::PFG_RGB8_UNORM));
  Ogre::TextureBox small = Box(b, w - 1, h, 3u, w * 3u);
  EXPECT_FALSE(DropAlphaRgba8(src, Ogre::PFG_RGBA8_UNORM, small,
      Ogre::PFG_RGB8_UNORM));
  for (auto v : b)
    EXPECT_EQ(0xAB, v);
}
