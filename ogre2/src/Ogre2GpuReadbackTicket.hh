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
#ifndef GZ_RENDERING_OGRE2_OGRE2GPUREADBACKTICKET_HH_
#define GZ_RENDERING_OGRE2_OGRE2GPUREADBACKTICKET_HH_

#include "gz/rendering/config.hh"

#ifdef _MSC_VER
  #pragma warning(push, 0)
#endif
#include <OgrePixelFormatGpu.h>
#include <OgreTextureBox.h>
#ifdef _MSC_VER
  #pragma warning(pop)
#endif

namespace Ogre
{
  class AsyncTextureTicket;
  class TextureGpu;
}

namespace gz
{
  namespace rendering
  {
    inline namespace GZ_RENDERING_VERSION_NAMESPACE {
    //
    /// \brief Reusable GPU->CPU texture readback backed by a single, persistent
    /// Ogre::AsyncTextureTicket. Unlike Ogre::Image2::convertFromTexture (which
    /// allocates a fresh staging buffer + ticket and an extra copy every call),
    /// this keeps one ticket and maps its staging memory directly, so callers
    /// copy once straight into their own persistent buffer.
    /// Render-thread use only; NOT thread-safe.
    class Ogre2GpuReadbackTicket
    {
      /// \brief Constructor
      public: Ogre2GpuReadbackTicket() = default;

      /// \brief Destructor; destroys the persistent ticket if still alive.
      public: ~Ogre2GpuReadbackTicket();

      /// \brief Not copyable: it owns the ticket.
      public: Ogre2GpuReadbackTicket(const Ogre2GpuReadbackTicket &) = delete;

      /// \brief Not copyable: it owns the ticket.
      public: Ogre2GpuReadbackTicket &operator=(
          const Ogre2GpuReadbackTicket &) = delete;

      /// \brief Issue a blocking GPU->CPU download of \p _texture (mip 0,
      /// slice 0) into the persistent ticket and map it for reading. The
      /// ticket is lazily created and recreated whenever the texture's
      /// internal width/height or pixel format changes. The caller MUST read
      /// the data out honoring TextureBox::bytesPerRow and then call Unmap()
      /// before the next frame's DownloadAndMap().
      /// With OpenGL, the wait for the download either spins inside map() or
      /// polls its fence with short sleeps; Ogre2ReadbackWaitPolicy chooses,
      /// per calling thread, from that thread's idle time. The data is the
      /// same either way. The env var GZ_RENDERING_OGRE2_BLOCKING_READBACK_WAIT
      /// forces the wait inside map(); it is read on every call.
      /// \param[in] _texture Source GPU texture.
      /// \return Mapped TextureBox; box.data is nullptr on failure.
      public: Ogre::TextureBox DownloadAndMap(Ogre::TextureGpu *_texture);

      /// \brief Issue the GPU->CPU download of \p _texture (mip 0, slice 0)
      /// and return without waiting for it, so the GPU copies while the
      /// caller does other work. MapPending() then waits for it and maps it.
      /// A later Download() or DownloadAndMap() replaces it.
      /// \param[in] _texture Source GPU texture.
      /// \return False if the download couldn't be issued.
      public: bool Download(Ogre::TextureGpu *_texture);

      /// \brief Wait for the download Download() issued for \p _texture and
      /// map it, as DownloadAndMap() does. The caller must call Unmap().
      /// \param[in] _texture The texture passed to Download().
      /// \return Mapped TextureBox; box.data is nullptr if no download of
      /// \p _texture, at its current size and format, is pending.
      public: Ogre::TextureBox MapPending(Ogre::TextureGpu *_texture);

      /// \brief Unmap the ticket previously mapped by DownloadAndMap().
      /// Safe to call when nothing is mapped.
      public: void Unmap();

      /// \brief Destroy the persistent ticket now. Call from the owner's
      /// Destroy() while the render engine (and its texture manager) is still
      /// alive, ahead of engine teardown.
      public: void Destroy();

      /// \brief The persistent ticket, or nullptr before first use / after
      /// Destroy().
      private: Ogre::AsyncTextureTicket *ticket{nullptr};

      /// \brief Cached ticket geometry; a change forces recreation.
      private: unsigned int width{0u};

      /// \brief Cached ticket height; see width.
      private: unsigned int height{0u};

      /// \brief Cached ticket pixel format; see width.
      private: Ogre::PixelFormatGpu format{Ogre::PFG_UNKNOWN};

      /// \brief True while the ticket is currently mapped.
      private: bool mapped{false};

      /// \brief Texture of the download issued by Download() and not mapped
      /// yet, or nullptr.
      private: Ogre::TextureGpu *pending{nullptr};
    };

    /// \brief Whether to use the legacy Ogre::Image2::convertFromTexture
    /// readback path instead of the persistent-ticket path. True if the env
    /// var GZ_RENDERING_OGRE2_LEGACY_READBACK is set. Evaluated once.
    /// \todo Deprecate this temporary fallback env var in Gazebo N /
    /// gz-rendering12, then remove it in Gazebo O / gz-rendering13. If the new
    /// readback path works well, remove it in Gazebo N / gz-rendering12.
    /// \return true to use the legacy path.
    bool Ogre2UseLegacyReadback();
    }
  }
}
#endif
