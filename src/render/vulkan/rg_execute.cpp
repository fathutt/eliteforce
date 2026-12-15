/*
===========================================================================
Copyright (C) 2026 DF3 contributors

This file is part of DF3.

DF3 is free software; you can redistribute it and/or modify it under the terms
of the GNU General Public License version 2 as published by the Free Software
Foundation.
===========================================================================
*/

#include "rg_execute.h"

namespace rg
{

void Executor::reset(const Graph& graph)
{
    m_images.assign(graph.resourceCount(), ImageBinding{});
    m_passes.assign(graph.passCount(), PassBinding{});
    m_error.clear();
    m_passesRecorded = 0;
    m_dependencies = 0;
    m_imageBarriers = 0;
}

void Executor::bindImage(ResourceHandle resource, VkImage image, VkImageAspectFlags aspect, uint32_t mipLevels,
                         uint32_t layers, uint32_t baseLayer)
{
    if (resource >= m_images.size()) {
        return;  // execute() names the resource that was left unbound
    }
    m_images[resource] = ImageBinding{image, aspect, mipLevels, layers, baseLayer};
}

void Executor::setPass(PassHandle pass, PassFn fn, void* user)
{
    if (pass >= m_passes.size()) {
        return;
    }
    m_passes[pass] = PassBinding{fn, user};
}

bool Executor::execute(const Graph& graph, VkCommandBuffer cmd, BarrierFn barrier, void* barrierUser)
{
    m_error.clear();
    m_passesRecorded = 0;
    m_dependencies = 0;
    m_imageBarriers = 0;

    if (m_images.size() != graph.resourceCount() || m_passes.size() != graph.passCount()) {
        m_error = "the executor was reset for a different graph";
        return false;
    }

    for (const PassHandle handle : graph.order()) {
        const Pass& pass = graph.pass(handle);

        if (!recordDependency(graph, pass.barriers, &pass.name, cmd, barrier, barrierUser)) {
            return false;
        }

        const PassBinding& pb = m_passes[handle];
        if (pb.fn == nullptr) {
            m_error = "pass '" + pass.name + "' survived culling and nothing records it";
            return false;
        }
        pb.fn(cmd, pb.user);
        ++m_passesRecorded;
    }

    // What the frame after the graph was promised, as one more dependency.
    if (!recordDependency(graph, graph.exitBarriers(), nullptr, cmd, barrier, barrierUser)) {
        return false;
    }

    return true;
}

bool Executor::recordBefore(const Graph& graph, PassHandle handle, VkCommandBuffer cmd, BarrierFn barrier,
                            void* barrierUser)
{
    m_error.clear();
    m_passesRecorded = 0;
    m_dependencies = 0;
    m_imageBarriers = 0;

    if (m_images.size() != graph.resourceCount() || m_passes.size() != graph.passCount()) {
        m_error = "the executor was reset for a different graph";
        return false;
    }
    if (handle >= graph.passCount() || graph.pass(handle).culled) {
        m_error = "no such pass survived compile()";
        return false;
    }

    const Pass& pass = graph.pass(handle);
    if (!recordDependency(graph, pass.barriers, &pass.name, cmd, barrier, barrierUser)) {
        return false;
    }
    ++m_passesRecorded;
    return true;
}

bool Executor::recordExports(const Graph& graph, VkCommandBuffer cmd, BarrierFn barrier, void* barrierUser)
{
    m_error.clear();
    if (m_images.size() != graph.resourceCount()) {
        m_error = "the executor was reset for a different graph";
        return false;
    }
    return recordDependency(graph, graph.exitBarriers(), nullptr, cmd, barrier, barrierUser);
}

bool Executor::recordDependency(const Graph& graph, const std::vector<Barrier>& barriers, const std::string* passName,
                                VkCommandBuffer cmd, BarrierFn barrier, void* barrierUser)
{
    // BUFFERS BECOME ONE GLOBAL BARRIER: nothing binds a VkBuffer here yet, and
    // a global memory dependency is exactly as strong as the union of the
    // per-buffer ones it replaces. Aliased image handoffs (RG-04) also fold
    // into it: an image barrier on image B alone does not guarantee cache
    // availability for writes performed through a different aliased image A on
    // the same VkDeviceMemory.
    constexpr VkAccessFlags2 kWriteAccess = VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT
                                            | VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT
                                            | VK_ACCESS_2_SHADER_WRITE_BIT | VK_ACCESS_2_SHADER_STORAGE_WRITE_BIT
                                            | VK_ACCESS_2_TRANSFER_WRITE_BIT | VK_ACCESS_2_HOST_WRITE_BIT
                                            | VK_ACCESS_2_MEMORY_WRITE_BIT;
    VkMemoryBarrier2 global{};
    global.sType = VK_STRUCTURE_TYPE_MEMORY_BARRIER_2;
    bool haveGlobal = false;

    m_imageScratch.clear();
    for (const Barrier& b : barriers) {
        const Resource& res = graph.resource(b.resource);

        if (res.kind == ResourceKind::Buffer) {
            global.srcStageMask |= b.srcStage;
            global.srcAccessMask |= b.srcAccess;
            global.dstStageMask |= b.dstStage;
            global.dstAccessMask |= b.dstAccess;
            haveGlobal = true;
            continue;
        }

        // AN ALIAS IS THE SAME MEMORY UNDER ANOTHER NAME, so the image that
        // backs it is the one bound to the resource it shares memory with,
        // followed to the end in case an alias was ever made of an alias.
        ResourceHandle backing = b.resource;
        for (uint32_t hops = 0; graph.resource(backing).aliasOf != kInvalidHandle && hops < graph.resourceCount();
             ++hops) {
            backing = graph.resource(backing).aliasOf;
        }
        const ImageBinding& img = m_images[backing];
        if (img.image == VK_NULL_HANDLE) {
            m_error = (passName ? "pass '" + *passName + "'" : std::string("the exports")) + " needs a barrier on '"
                      + res.name + "', which has no image bound";
            return false;
        }

        if (b.oldLayout == VK_IMAGE_LAYOUT_UNDEFINED && (b.srcAccess & kWriteAccess) != 0) {
            global.srcStageMask |= b.srcStage;
            global.srcAccessMask |= b.srcAccess;
            global.dstStageMask |= b.dstStage;
            global.dstAccessMask |= b.dstAccess;
            haveGlobal = true;
        }

        VkImageMemoryBarrier2 ib{};
        ib.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2;
        ib.srcStageMask = b.srcStage;
        ib.srcAccessMask = b.srcAccess;
        ib.dstStageMask = b.dstStage;
        ib.dstAccessMask = b.dstAccess;
        ib.oldLayout = b.oldLayout;
        ib.newLayout = b.newLayout;
        ib.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
        ib.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
        ib.image = img.image;
        ib.subresourceRange.aspectMask = img.aspect;
        ib.subresourceRange.baseMipLevel = 0;
        ib.subresourceRange.levelCount = img.mips;
        ib.subresourceRange.baseArrayLayer = img.baseLayer;
        ib.subresourceRange.layerCount = img.layers;
        m_imageScratch.push_back(ib);
    }

    if (!haveGlobal && m_imageScratch.empty()) {
        return true;
    }

    VkDependencyInfo dep{};
    dep.sType = VK_STRUCTURE_TYPE_DEPENDENCY_INFO;
    dep.memoryBarrierCount = haveGlobal ? 1u : 0u;
    dep.pMemoryBarriers = haveGlobal ? &global : nullptr;
    dep.imageMemoryBarrierCount = static_cast<uint32_t>(m_imageScratch.size());
    dep.pImageMemoryBarriers = m_imageScratch.empty() ? nullptr : m_imageScratch.data();
    barrier(cmd, &dep, barrierUser);
    ++m_dependencies;
    m_imageBarriers += dep.imageMemoryBarrierCount;
    return true;
}

}  // namespace rg
