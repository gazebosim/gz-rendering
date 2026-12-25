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
#ifndef GZ_RENDERING_OGRE2_OGRE2PIXELCONVERSION_HH_
#define GZ_RENDERING_OGRE2_OGRE2PIXELCONVERSION_HH_

#include <cstdint>

#ifdef _MSC_VER
  #pragma warning(push, 0)
#endif
#include <OgrePixelFormatGpu.h>
#include <OgreTextureBox.h>
#ifdef _MSC_VER
  #pragma warning(pop)
#endif

namespace gz
{
  namespace rendering
  {
    /// \brief Whether DropAlphaRgba8 converts _srcFormat to _dstFormat.
    /// \param[in] _srcFormat Source pixel format
    /// \param[in] _dstFormat Destination pixel format
    /// \return True for RGBA8 to RGB8, both linear or both sRGB
    inline bool CanDropAlphaRgba8(Ogre::PixelFormatGpu _srcFormat,
        Ogre::PixelFormatGpu _dstFormat)
    {
      return (_srcFormat == Ogre::PFG_RGBA8_UNORM &&
              _dstFormat == Ogre::PFG_RGB8_UNORM) ||
             (_srcFormat == Ogre::PFG_RGBA8_UNORM_SRGB &&
              _dstFormat == Ogre::PFG_RGB8_UNORM_SRGB);
    }

    /// \brief Convert RGBA8 to RGB8 of the same colour space (both linear or
    /// both sRGB) by dropping the alpha byte, which is what
    /// Ogre::PixelFormatGpuUtils::bulkPixelConversion does for these
    /// formats, without its per-pixel unpacking to and packing from floats.
    /// Honors the row pitch of both boxes.
    /// \param[in] _src Source box, _srcFormat
    /// \param[in] _srcFormat Pixel format of _src
    /// \param[in] _dst Destination box, _dstFormat, the size of _src
    /// \param[in] _dstFormat Pixel format of _dst
    /// \return False, having written nothing, for any other pair of formats
    /// or boxes of different sizes
    inline bool DropAlphaRgba8(const Ogre::TextureBox &_src,
        Ogre::PixelFormatGpu _srcFormat, Ogre::TextureBox &_dst,
        Ogre::PixelFormatGpu _dstFormat)
    {
      if (!CanDropAlphaRgba8(_srcFormat, _dstFormat) ||
          _src.width != _dst.width ||
          _src.height != _dst.height || _src.depth != _dst.depth ||
          _src.numSlices != _dst.numSlices)
      {
        return false;
      }

      const uint32_t slices = _src.getDepthOrSlices();
      for (uint32_t z = 0; z < slices; ++z)
      {
        for (uint32_t y = 0; y < _src.height; ++y)
        {
          const auto *s = static_cast<const uint8_t *>(_src.at(0, y, z));
          auto *d = static_cast<uint8_t *>(_dst.at(0, y, z));
          for (uint32_t x = 0; x < _src.width; ++x)
          {
            d[0] = s[0];
            d[1] = s[1];
            d[2] = s[2];
            s += 4;
            d += 3;
          }
        }
      }
      return true;
    }
  }
}

#endif
