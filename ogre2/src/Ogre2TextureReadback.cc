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
#include "Ogre2TextureReadback.hh"

#include <algorithm>
#include <chrono>
#include "Ogre2PixelConversion.hh"

#include <gz/common/Console.hh>

#ifdef _MSC_VER
  #pragma warning(push, 0)
#endif
#include <OgreImage2.h>
#include <OgrePixelFormatGpuUtils.h>
#include <OgreTextureBox.h>
#include <OgreTextureGpu.h>
#ifdef _MSC_VER
  #pragma warning(pop)
#endif

using namespace gz;
using namespace rendering;

//////////////////////////////////////////////////
namespace
{
/// \brief Describe a tightly packed box covering the whole texture, laid out
/// in the given pixel format. Its data pointer is left null.
/// \param[in] _texture Texture the box covers
/// \param[in] _format Pixel format of the memory the box describes
/// \return The box, containing metadata only
Ogre::TextureBox textureBoxFor(Ogre::TextureGpu *_texture,
    Ogre::PixelFormatGpu _format)
{
  return Ogre::TextureBox(
    _texture->getInternalWidth(), _texture->getInternalHeight(),
    _texture->getDepth(), _texture->getNumSlices(),
    static_cast<uint32_t>(
      Ogre::PixelFormatGpuUtils::getBytesPerPixel(_format)),
    static_cast<uint32_t>(Ogre::PixelFormatGpuUtils::getSizeBytes(
      _texture->getInternalWidth(), 1u, 1u, 1u, _format, 1u)),
    static_cast<uint32_t>(Ogre::PixelFormatGpuUtils::getSizeBytes(
      _texture->getInternalWidth(), _texture->getInternalHeight(), 1u, 1u,
      _format, 1u)));
}
}

//////////////////////////////////////////////////
bool Ogre2TextureReadback::ReadBack(Ogre::TextureGpu *_texture,
    Ogre::PixelFormatGpu _dstFormat, const PixelBuffer &_dst)
{
  Ogre::TextureBox dstBox = textureBoxFor(_texture, _dstFormat);
  if (_dst.Size() < dstBox.getSizeBytes())
  {
    gzerr << "Buffer too small for texture readback: "
          << dstBox.getSizeBytes() << " bytes needed, "
          << _dst.Size() << " available" << std::endl;
    return false;
  }
  dstBox.data = _dst.Data();

  const Ogre::PixelFormatGpu texFormat = _texture->getPixelFormat();

  // Map the persistent ticket. If that fails, or its size doesn't match the
  // boxes, read back through Image2, which makes a ticket of its own.
  Ogre::TextureBox mapped;
  if (!Ogre2UseLegacyReadback())
  {
    mapped = this->ticket.DownloadAndMap(_texture);
    if (mapped.data && (mapped.width != dstBox.width ||
        mapped.height != dstBox.height))
    {
      this->ticket.Unmap();
      mapped = Ogre::TextureBox();
    }
  }

  // Copy the whole texture, in its own format, into _box
  auto fetch = [&](Ogre::TextureBox &_box)
  {
    if (mapped.data)
    {
      // Row by row, as the mapped rows may be padded
      _box.copyFrom(mapped);
      this->ticket.Unmap();
    }
    else
    {
      Ogre::Image2::copyContentsToMemory(
          _texture, _texture->getEmptyBox(0u), _box, texFormat);
    }
  };

  if (texFormat == _dstFormat)
  {
    // Same format: the rows are copied with a plain memcpy.
    fetch(dstBox);
  }
  else
  {
    // Formats differ. A colour camera's RGBA8 to RGB8 drops the alpha bytes
    // in one pass (DropAlphaRgba8), either straight out of the mapped
    // buffer or from a copy of it in regular memory. Straight out of it is
    // fastest where the driver maps it cached (one pass over the frame
    // instead of two), and very slow where it maps it uncached (Mesa
    // freedreno on Adreno: ~40 ms per 848x480 frame read a byte at a time).
    // Which one applies is found by timing both on the first frames; the
    // bytes written are the same either way.
    constexpr unsigned int kTimedPerPath = 4u;
    using Clock = std::chrono::steady_clock;
    const bool dropAlpha = mapped.data &&
        CanDropAlphaRgba8(texFormat, _dstFormat);
    const bool fromMapped = dropAlpha &&
        (this->convertFrom == ConvertFrom::kMapped ||
         (this->convertFrom == ConvertFrom::kUndecided &&
          this->timedConversions % 2u == 0u));
    const auto start = Clock::now();
    if (fromMapped && DropAlphaRgba8(mapped, texFormat, dstBox, _dstFormat))
    {
      this->ticket.Unmap();
    }
    else
    {
      // The buffer is kept across calls so it is not allocated on every
      // frame.
      Ogre::TextureBox rawBox = textureBoxFor(_texture, texFormat);
      this->conversionBuffer.resize(rawBox.getSizeBytes());
      rawBox.data = this->conversionBuffer.data();
      fetch(rawBox);
      if (!DropAlphaRgba8(rawBox, texFormat, dstBox, _dstFormat))
      {
        Ogre::PixelFormatGpuUtils::bulkPixelConversion(
            rawBox, texFormat, dstBox, _dstFormat);
      }
    }
    if (dropAlpha && this->convertFrom == ConvertFrom::kUndecided)
    {
      auto &fastest = fromMapped ? this->fastestMapped : this->fastestCopy;
      fastest = std::min(fastest, Clock::now() - start);
      if (++this->timedConversions == 2u * kTimedPerPath)
      {
        this->convertFrom = this->fastestMapped <= this->fastestCopy ?
            ConvertFrom::kMapped : ConvertFrom::kCopy;
      }
    }
  }
  return true;
}

//////////////////////////////////////////////////
void Ogre2TextureReadback::Destroy()
{
  this->ticket.Destroy();
}
