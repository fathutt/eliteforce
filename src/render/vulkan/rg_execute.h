/*
===========================================================================
Copyright (C) 2026 DF3 contributors

This file is part of DF3.

DF3 is free software; you can redistribute it and/or modify it under the terms
of the GNU General Public License version 2 as published by the Free Software
Foundation.
===========================================================================
*/

// Render graph execution: the layer rg_graph.h promised - "Recording is a
// separate layer that consumes what compile() produces" (RG-01).
//
// compile() says, for every pass that survived culling and in the order they
// run, which barriers go before it. This walks that order, turns each pass's
// barriers into ONE synchronization2 dependency - image barriers for textures
// bound to a VkImage, a global memory barrier for buffers - and then calls the
// pass. What the pass records is its own business; what happens BETWEEN passes
// is no longer anybody's, which is the point: no call site remembers an old
// layout again.
//
// STILL FREE OF DEVICE CALLS. The one call it would make, vkCmdPipelineBarrier2,
// comes in as a function pointer beside the pass callbacks, so the tests drive
// it with a recorder and check exactly what would have reached the device. The
// renderer hands it the real entry point. Function pointers and a void* rather
// than std::function: a frame builds this every frame, and the callbacks are
// the renderer's own functions, which need no capture.

#ifndef RG_EXECUTE_H
#define RG_EXECUTE_H

#include "rg_graph.h"

namespace rg
{

// A pass's recording. cmd is whatever the caller handed execute(); user is what
// was bound with the callback.
using PassFn = void (*)(VkCommandBuffer cmd, void* user);

// The one device operation. The renderer passes a thunk around
// vkCmdPipelineBarrier2; the tests pass a recorder.
using BarrierFn = void (*)(VkCommandBuffer cmd, const VkDependencyInfo* dependency, void* user);

class Executor
{
public:
    // Sized for the graph it is about to run; clears every binding.
    void reset(const Graph& graph);

    // The image behind a texture resource. Required for every texture that has
    // a barrier; an import that never changes layout needs none.
    // baseLayer and layers pick the array layers its barriers name - one face
    // of a cube map, say - and mipLevels the levels from the first.
    void bindImage(ResourceHandle resource, VkImage image, VkImageAspectFlags aspect,
                   uint32_t mipLevels = VK_REMAINING_MIP_LEVELS, uint32_t layers = VK_REMAINING_ARRAY_LAYERS,
                   uint32_t baseLayer = 0);

    // What records the pass. A surviving pass without one is an error: the
    // graph was told a pass exists and nobody said how to draw it.
    void setPass(PassHandle pass, PassFn fn, void* user);

    // Records every surviving pass in order: its barriers as one dependency,
    // then its callback. Returns false and fills lastError() on the first
    // problem, having recorded nothing past it.
    bool execute(const Graph& graph, VkCommandBuffer cmd, BarrierFn barrier, void* barrierUser);

    // A PASS LEFT OPEN between two calls, for one whose drawing the caller
    // records itself - a surface pass, whose draws come from the backend's
    // loop and not from a callback. recordBefore() records the barriers that
    // go before that pass; recordExports() the exit barriers, once the caller
    // has ended it. Nothing is called in between: setPass is not needed.
    bool recordBefore(const Graph& graph, PassHandle pass, VkCommandBuffer cmd, BarrierFn barrier, void* barrierUser);
    bool recordExports(const Graph& graph, VkCommandBuffer cmd, BarrierFn barrier, void* barrierUser);

    [[nodiscard]] const std::string& lastError() const { return m_error; }

    // What the last execute() did, for tests and /vkinfo.
    [[nodiscard]] uint32_t passesRecorded() const { return m_passesRecorded; }
    [[nodiscard]] uint32_t dependenciesRecorded() const { return m_dependencies; }
    [[nodiscard]] uint32_t imageBarriersRecorded() const { return m_imageBarriers; }

private:
    // One dependency from a list of barriers; false with lastError() set when
    // a texture has no image. passName names the pass, null for the exports; the
    // message is only put together on an error, so a steady frame builds no
    // strings.
    bool recordDependency(const Graph& graph, const std::vector<Barrier>& barriers, const std::string* passName,
                          VkCommandBuffer cmd, BarrierFn barrier, void* barrierUser);

    struct ImageBinding
    {
        VkImage image = VK_NULL_HANDLE;
        VkImageAspectFlags aspect = 0;
        uint32_t mips = VK_REMAINING_MIP_LEVELS;
        uint32_t layers = VK_REMAINING_ARRAY_LAYERS;
        uint32_t baseLayer = 0;
    };
    struct PassBinding
    {
        PassFn fn = nullptr;
        void* user = nullptr;
    };

    std::vector<ImageBinding> m_images;
    std::vector<PassBinding> m_passes;

    // Scratch, kept between frames so a steady frame allocates nothing.
    std::vector<VkImageMemoryBarrier2> m_imageScratch;

    std::string m_error;
    uint32_t m_passesRecorded = 0;
    uint32_t m_dependencies = 0;
    uint32_t m_imageBarriers = 0;
};

}  // namespace rg

#endif  // RG_EXECUTE_H
