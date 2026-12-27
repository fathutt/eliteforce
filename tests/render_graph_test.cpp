/*
===========================================================================
Copyright (C) 2026 DF3 contributors

This file is part of DF3.

DF3 is free software; you can redistribute it and/or modify it under the terms
of the GNU General Public License version 2 as published by the Free Software
Foundation.
===========================================================================
*/

// Tests for the render graph core: ordering, culling, lifetimes, aliasing and
// barrier derivation. No device, no GPU, so this runs in every CI build.
//
// These are the tests that matter most in the whole renderer. A wrong barrier
// does not crash: it produces corruption on one vendor, at one resolution,
// three passes away from the mistake. Checking the derivation here is enormously
// cheaper than finding it in a frame capture.

#include "../src/render/vulkan/rg_graph.h"
#include "../src/render/vulkan/rg_execute.h"
#include "../src/render/vulkan/vk_frame_plan.h"

#include <cstdio>
#include <cstdint>
#include <string>
#include <vector>

namespace
{

int g_failures = 0;
int g_checks = 0;

void check(bool condition, const char* what)
{
    ++g_checks;
    if (!condition) {
        ++g_failures;
        std::printf("  FAIL  %s\n", what);
    }
}

rg::TextureDesc colorTarget(uint32_t w = 1920, uint32_t h = 1080)
{
    rg::TextureDesc d;
    d.width = w;
    d.height = h;
    d.format = VK_FORMAT_R16G16B16A16_SFLOAT;
    d.usage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT;
    return d;
}

constexpr VkPipelineStageFlags2 kColorOut = VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT;
constexpr VkPipelineStageFlags2 kFragment = VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT;
constexpr VkAccessFlags2 kColorWrite = VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT;
constexpr VkAccessFlags2 kShaderRead = VK_ACCESS_2_SHADER_SAMPLED_READ_BIT;

void testWriteThenReadInsertsOneBarrier()
{
    std::printf("write then read\n");
    rg::Graph g;

    const auto scene = g.createTexture("scene", colorTarget());
    const auto out = g.importTexture("swapchain", colorTarget(), VK_IMAGE_LAYOUT_UNDEFINED);

    const auto opaque = g.addPass("opaque");
    g.write(opaque, scene, kColorOut, kColorWrite, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);

    const auto tonemap = g.addPass("tonemap");
    g.read(tonemap, scene, kFragment, kShaderRead, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
    g.write(tonemap, out, kColorOut, kColorWrite, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);

    g.markOutput(out);
    check(g.compile(), "compiles");
    check(g.order().size() == 2, "keeps both passes");

    // The write discards: nothing has read the resource, so the old contents
    // need not be preserved.
    const rg::Pass& first = g.pass(g.order()[0]);
    check(first.barriers.size() == 1, "one barrier before the first write");
    if (first.barriers.size() == 1) {
        check(first.barriers[0].oldLayout == VK_IMAGE_LAYOUT_UNDEFINED, "discards undefined contents");
        check(first.barriers[0].newLayout == VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, "moves to attachment layout");
    }

    const rg::Pass& second = g.pass(g.order()[1]);
    check(second.barriers.size() == 2, "barriers for the read and the new write");
    if (second.barriers.size() == 2) {
        const rg::Barrier& b = second.barriers[0];
        check(b.resource == scene, "first barrier is for the sampled texture");
        check(b.oldLayout == VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, "from the layout the writer left");
        check(b.newLayout == VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, "to the layout the reader wants");
        check(b.srcStage == kColorOut, "waits on the producing stage");
        check(b.dstStage == kFragment, "blocks the consuming stage");
        check(b.srcAccess == kColorWrite, "makes the write available");
        check(b.dstAccess == kShaderRead, "makes it visible to the read");
    }
}

void testReadAfterReadNeedsNoBarrier()
{
    std::printf("read after read\n");
    rg::Graph g;

    const auto tex = g.createTexture("gbuffer", colorTarget());
    const auto out = g.importTexture("swapchain", colorTarget(), VK_IMAGE_LAYOUT_UNDEFINED);

    const auto produce = g.addPass("produce");
    g.write(produce, tex, kColorOut, kColorWrite, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);

    const auto a = g.addPass("consumer a");
    g.read(a, tex, kFragment, kShaderRead, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
    g.write(a, out, kColorOut, kColorWrite, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);

    const auto b = g.addPass("consumer b");
    g.read(b, tex, kFragment, kShaderRead, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
    g.write(b, out, kColorOut, kColorWrite, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);

    g.markOutput(out);
    check(g.compile(), "compiles");

    // Same layout, no write in between: the second reader synchronises against
    // nothing. Emitting a barrier here would be a real cost on a hot path.
    uint32_t barriersForTex = 0;
    for (rg::PassHandle h : g.order()) {
        for (const rg::Barrier& bar : g.pass(h).barriers) {
            if (bar.resource == tex) {
                ++barriersForTex;
            }
        }
    }
    check(barriersForTex == 2, "one to write, one to first read, none for the second");
}

void testCullsPassesNothingConsumes()
{
    std::printf("culling\n");
    rg::Graph g;

    const auto used = g.createTexture("used", colorTarget());
    const auto orphan = g.createTexture("orphan", colorTarget());
    const auto out = g.importTexture("swapchain", colorTarget(), VK_IMAGE_LAYOUT_UNDEFINED);

    const auto produce = g.addPass("produce");
    g.write(produce, used, kColorOut, kColorWrite, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);

    const auto dead = g.addPass("dead end");
    g.write(dead, orphan, kColorOut, kColorWrite, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);

    const auto present = g.addPass("present");
    g.read(present, used, kFragment, kShaderRead, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
    g.write(present, out, kColorOut, kColorWrite, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);

    g.markOutput(out);
    check(g.compile(), "compiles");
    check(g.order().size() == 2, "drops the pass whose output nobody reads");
    check(g.pass(dead).culled, "the dead end is the one dropped");
    check(g.resource(orphan).firstUse == rg::kInvalidHandle, "its resource is never allocated");
}

void testAliasesNonOverlappingTransients()
{
    std::printf("transient aliasing\n");
    rg::Graph g;

    const rg::TextureDesc half = colorTarget(960, 540);
    const auto bloomA = g.createTexture("bloom a", half);
    const auto bloomB = g.createTexture("bloom b", half);
    const auto glow = g.createTexture("glow", half);
    const auto out = g.importTexture("swapchain", colorTarget(), VK_IMAGE_LAYOUT_UNDEFINED);

    const auto extract = g.addPass("bloom extract");
    g.write(extract, bloomA, kColorOut, kColorWrite, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);

    const auto blur = g.addPass("bloom blur");
    g.read(blur, bloomA, kFragment, kShaderRead, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
    g.write(blur, bloomB, kColorOut, kColorWrite, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);

    // bloomA is dead from here on, so glow can take its memory.
    const auto glowPass = g.addPass("glow");
    g.read(glowPass, bloomB, kFragment, kShaderRead, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
    g.write(glowPass, glow, kColorOut, kColorWrite, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);

    const auto composite = g.addPass("composite");
    g.read(composite, glow, kFragment, kShaderRead, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
    g.write(composite, out, kColorOut, kColorWrite, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);

    g.markOutput(out);
    check(g.compile(), "compiles");

    check(g.resource(glow).aliasOf == bloomA, "glow reuses the first bloom target");
    check(g.resource(bloomB).aliasOf == rg::kInvalidHandle, "the overlapping one is not aliased");
    check(g.distinctAllocations() == 2, "three transients need two allocations");
}

void testDoesNotAliasAcrossOverlappingLifetimes()
{
    std::printf("no aliasing while both are live\n");
    rg::Graph g;

    const rg::TextureDesc d = colorTarget(512, 512);
    const auto a = g.createTexture("a", d);
    const auto b = g.createTexture("b", d);
    const auto out = g.importTexture("swapchain", colorTarget(), VK_IMAGE_LAYOUT_UNDEFINED);

    const auto produce = g.addPass("produce both");
    g.write(produce, a, kColorOut, kColorWrite, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
    g.write(produce, b, kColorOut, kColorWrite, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);

    const auto consume = g.addPass("consume both");
    g.read(consume, a, kFragment, kShaderRead, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
    g.read(consume, b, kFragment, kShaderRead, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
    g.write(consume, out, kColorOut, kColorWrite, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);

    g.markOutput(out);
    check(g.compile(), "compiles");
    check(g.resource(b).aliasOf == rg::kInvalidHandle, "both stay live, so neither is aliased");
    check(g.distinctAllocations() == 2, "two allocations");
}

void testDoesNotAliasDifferentDescriptions()
{
    std::printf("no aliasing across descriptions\n");
    rg::Graph g;

    const auto a = g.createTexture("a", colorTarget(512, 512));
    rg::TextureDesc other = colorTarget(512, 512);
    other.format = VK_FORMAT_R8G8B8A8_UNORM;
    const auto b = g.createTexture("b", other);
    const auto out = g.importTexture("swapchain", colorTarget(), VK_IMAGE_LAYOUT_UNDEFINED);

    const auto first = g.addPass("first");
    g.write(first, a, kColorOut, kColorWrite, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);

    const auto second = g.addPass("second");
    g.read(second, a, kFragment, kShaderRead, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
    g.write(second, b, kColorOut, kColorWrite, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);

    const auto third = g.addPass("third");
    g.read(third, b, kFragment, kShaderRead, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
    g.write(third, out, kColorOut, kColorWrite, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);

    g.markOutput(out);
    check(g.compile(), "compiles");
    check(g.resource(b).aliasOf == rg::kInvalidHandle, "different formats are not aliased");
}

void testImportedResourcesKeepTheirLayout()
{
    std::printf("imported resources\n");
    rg::Graph g;

    // A texture the graph did not create, already in a known layout.
    const auto existing = g.importTexture("lightmap", colorTarget(256, 256),
                                          VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
    const auto out = g.importTexture("swapchain", colorTarget(), VK_IMAGE_LAYOUT_UNDEFINED);

    const auto use = g.addPass("use");
    g.read(use, existing, kFragment, kShaderRead, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
    g.write(use, out, kColorOut, kColorWrite, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);

    g.markOutput(out);
    check(g.compile(), "compiles");

    uint32_t barriersForExisting = 0;
    for (const rg::Barrier& b : g.pass(use).barriers) {
        if (b.resource == existing) {
            ++barriersForExisting;
        }
    }
    check(barriersForExisting == 0, "no barrier when the layout already matches");
    check(g.distinctAllocations() == 0, "imported resources are not allocated by the graph");
}

void testRejectsReadBeforeWrite()
{
    std::printf("rejects reading undefined contents\n");
    rg::Graph g;

    const auto tex = g.createTexture("never written", colorTarget());
    const auto use = g.addPass("use");
    g.read(use, tex, kFragment, kShaderRead, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);

    check(!g.compile(), "compilation fails");
    check(g.lastError().find("never written") != std::string::npos, "names the offending resource");
    check(g.lastError().find("use") != std::string::npos, "names the offending pass");
}

void testRejectsUnknownResource()
{
    std::printf("rejects unknown resources\n");
    rg::Graph g;

    const auto pass = g.addPass("bad");
    g.write(pass, 42, kColorOut, kColorWrite, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);

    check(!g.compile(), "compilation fails");
    check(g.lastError().find("unknown resource") != std::string::npos, "says what is wrong");
}

void testFrameShapedGraph()
{
    std::printf("frame-shaped graph\n");
    rg::Graph g;

    const rg::TextureDesc full = colorTarget();
    rg::TextureDesc depthDesc = colorTarget();
    depthDesc.format = VK_FORMAT_D32_SFLOAT;
    depthDesc.usage = VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT;

    const auto depth = g.createTexture("depth", depthDesc);
    const auto scene = g.createTexture("scene", full);
    const auto glow = g.createTexture("glow", full);
    const auto swapchain = g.importTexture("swapchain", full, VK_IMAGE_LAYOUT_UNDEFINED);

    const auto prepass = g.addPass("depth prepass");
    g.write(prepass, depth, VK_PIPELINE_STAGE_2_EARLY_FRAGMENT_TESTS_BIT,
            VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT, VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL);

    const auto opaque = g.addPass("opaque");
    g.read(opaque, depth, VK_PIPELINE_STAGE_2_EARLY_FRAGMENT_TESTS_BIT,
           VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_READ_BIT, VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL);
    g.write(opaque, scene, kColorOut, kColorWrite, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
    g.write(opaque, glow, kColorOut, kColorWrite, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);

    const auto post = g.addPass("post");
    g.read(post, scene, kFragment, kShaderRead, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
    g.read(post, glow, kFragment, kShaderRead, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
    g.write(post, swapchain, kColorOut, kColorWrite, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);

    g.markOutput(swapchain);
    check(g.compile(), "compiles");
    check(g.order().size() == 3, "keeps all three passes");

    // The depth prepass result is read by the opaque pass, which is the whole
    // point of having one; the transition must be derived, not assumed.
    bool depthTransition = false;
    for (const rg::Barrier& b : g.pass(opaque).barriers) {
        if (b.resource == depth && b.oldLayout == VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL
            && b.newLayout == VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL) {
            depthTransition = true;
        }
    }
    check(depthTransition, "depth moves from attachment to read-only between the passes");
    check(g.resource(swapchain).finalLayout == VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
          "tracks the final layout for the present transition");
}

// ---------------------------------------------------------------- execution
//
// The executor is the first thing in the graph that would reach the device, so
// its one device call comes in as a function pointer and these tests record it.
// What they check is what a frame capture would show: which image, which
// layouts, in which order relative to the passes.

struct Recorded
{
    std::vector<std::string> events;
    std::vector<VkImageMemoryBarrier2> images;
    std::vector<VkMemoryBarrier2> memory;
};

void recordBarrier(VkCommandBuffer, const VkDependencyInfo* dep, void* user)
{
    Recorded* r = static_cast<Recorded*>(user);
    r->events.push_back("barrier:" + std::to_string(dep->imageMemoryBarrierCount) + "+"
                        + std::to_string(dep->memoryBarrierCount));
    for (uint32_t i = 0; i < dep->imageMemoryBarrierCount; ++i) {
        r->images.push_back(dep->pImageMemoryBarriers[i]);
    }
    for (uint32_t i = 0; i < dep->memoryBarrierCount; ++i) {
        r->memory.push_back(dep->pMemoryBarriers[i]);
    }
}

struct PassTag
{
    Recorded* rec;
    const char* name;
};

void recordPass(VkCommandBuffer, void* user)
{
    const PassTag* t = static_cast<const PassTag*>(user);
    t->rec->events.push_back(std::string("pass:") + t->name);
}

VkImage fakeImage(uintptr_t n)
{
    return reinterpret_cast<VkImage>(n);
}

void testExecutorRecordsBarriersBeforeEachPass()
{
    std::printf("executor: barriers, then the pass\n");
    rg::Graph g;
    const auto scene = g.createTexture("scene", colorTarget());
    const auto out = g.importTexture("swapchain", colorTarget(), VK_IMAGE_LAYOUT_UNDEFINED);
    const auto opaque = g.addPass("opaque");
    g.write(opaque, scene, kColorOut, kColorWrite, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
    const auto tonemap = g.addPass("tonemap");
    g.read(tonemap, scene, kFragment, kShaderRead, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
    g.write(tonemap, out, kColorOut, kColorWrite, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
    g.markOutput(out);
    check(g.compile(), "compiles");

    Recorded rec;
    PassTag a{&rec, "opaque"}, b{&rec, "tonemap"};
    rg::Executor ex;
    ex.reset(g);
    ex.bindImage(scene, fakeImage(0x100), VK_IMAGE_ASPECT_COLOR_BIT);
    ex.bindImage(out, fakeImage(0x200), VK_IMAGE_ASPECT_COLOR_BIT);
    ex.setPass(opaque, recordPass, &a);
    ex.setPass(tonemap, recordPass, &b);
    check(ex.execute(g, VK_NULL_HANDLE, recordBarrier, &rec), "executes");
    check(ex.passesRecorded() == 2, "records both passes");

    // Every pass that has barriers gets exactly ONE dependency, and it comes
    // before the pass, never after.
    check(rec.events.size() == 4, "one dependency per pass, four events");
    if (rec.events.size() == 4) {
        check(rec.events[0].rfind("barrier:", 0) == 0, "a dependency first");
        check(rec.events[1] == "pass:opaque", "then the opaque pass");
        check(rec.events[2].rfind("barrier:", 0) == 0, "a dependency before tonemap");
        check(rec.events[3] == "pass:tonemap", "then tonemap");
    }

    bool sceneToRead = false;
    for (const VkImageMemoryBarrier2& ib : rec.images) {
        if (ib.image == fakeImage(0x100) && ib.oldLayout == VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL
            && ib.newLayout == VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL) {
            sceneToRead = true;
            check(ib.subresourceRange.aspectMask == VK_IMAGE_ASPECT_COLOR_BIT, "the bound aspect");
            check(ib.srcQueueFamilyIndex == VK_QUEUE_FAMILY_IGNORED, "no ownership transfer");
        }
    }
    check(sceneToRead, "the scene image goes from attachment to sampled on the bound VkImage");
}

void testExecutorRefusesAnUnboundImage()
{
    std::printf("executor: an image nobody bound\n");
    rg::Graph g;
    const auto scene = g.createTexture("scene", colorTarget());
    const auto opaque = g.addPass("opaque");
    g.write(opaque, scene, kColorOut, kColorWrite, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
    g.markOutput(scene);
    check(g.compile(), "compiles");

    Recorded rec;
    PassTag a{&rec, "opaque"};
    rg::Executor ex;
    ex.reset(g);
    ex.setPass(opaque, recordPass, &a);
    check(!ex.execute(g, VK_NULL_HANDLE, recordBarrier, &rec), "refuses");
    check(ex.lastError().find("scene") != std::string::npos, "and names the resource");
    check(rec.events.empty(), "having recorded nothing");
}

void testExecutorRefusesAPassNobodyRecords()
{
    std::printf("executor: a pass with no callback\n");
    rg::Graph g;
    const auto scene = g.createTexture("scene", colorTarget());
    const auto opaque = g.addPass("opaque");
    g.write(opaque, scene, kColorOut, kColorWrite, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
    g.markOutput(scene);
    check(g.compile(), "compiles");

    Recorded rec;
    rg::Executor ex;
    ex.reset(g);
    ex.bindImage(scene, fakeImage(0x100), VK_IMAGE_ASPECT_COLOR_BIT);
    check(!ex.execute(g, VK_NULL_HANDLE, recordBarrier, &rec), "refuses");
    check(ex.lastError().find("opaque") != std::string::npos, "and names the pass");
}

void testExecutorSkipsCulledPasses()
{
    std::printf("executor: a culled pass is not called\n");
    rg::Graph g;
    const auto scene = g.createTexture("scene", colorTarget());
    const auto unused = g.createTexture("unused", colorTarget());
    const auto opaque = g.addPass("opaque");
    g.write(opaque, scene, kColorOut, kColorWrite, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
    const auto orphan = g.addPass("orphan");
    g.write(orphan, unused, kColorOut, kColorWrite, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
    g.markOutput(scene);
    check(g.compile(), "compiles");

    Recorded rec;
    PassTag a{&rec, "opaque"}, b{&rec, "orphan"};
    rg::Executor ex;
    ex.reset(g);
    ex.bindImage(scene, fakeImage(0x100), VK_IMAGE_ASPECT_COLOR_BIT);
    ex.setPass(opaque, recordPass, &a);
    ex.setPass(orphan, recordPass, &b);
    check(ex.execute(g, VK_NULL_HANDLE, recordBarrier, &rec), "executes without the orphan's image");
    bool orphanRan = false;
    for (const std::string& e : rec.events) {
        orphanRan |= (e == "pass:orphan");
    }
    check(!orphanRan, "the culled pass is never called");
}

void testExecutorUsesTheBackingImageOfAnAlias()
{
    std::printf("executor: an alias is barriered on the memory it shares\n");
    rg::Graph g;
    const auto a = g.createTexture("a", colorTarget());
    const auto b = g.createTexture("b", colorTarget(960, 540));
    const auto c = g.createTexture("c", colorTarget());
    const auto out = g.importTexture("swapchain", colorTarget(), VK_IMAGE_LAYOUT_UNDEFINED);
    const auto p1 = g.addPass("p1");
    g.write(p1, a, kColorOut, kColorWrite, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
    const auto p2 = g.addPass("p2");
    g.read(p2, a, kFragment, kShaderRead, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
    g.write(p2, b, kColorOut, kColorWrite, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
    const auto p3 = g.addPass("p3");
    g.read(p3, b, kFragment, kShaderRead, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
    g.write(p3, c, kColorOut, kColorWrite, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
    const auto p4 = g.addPass("p4");
    g.read(p4, c, kFragment, kShaderRead, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
    g.write(p4, out, kColorOut, kColorWrite, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
    g.markOutput(out);
    check(g.compile(), "compiles");

    const bool cOnA = g.resource(c).aliasOf == a;
    const bool aOnC = g.resource(a).aliasOf == c;
    check(cOnA || aOnC, "a and c share memory: same description, lifetimes apart");
    const rg::ResourceHandle root = aOnC ? c : a;

    Recorded rec;
    PassTag t1{&rec, "p1"}, t2{&rec, "p2"}, t3{&rec, "p3"}, t4{&rec, "p4"};
    rg::Executor ex;
    ex.reset(g);
    ex.bindImage(root, fakeImage(0xA00), VK_IMAGE_ASPECT_COLOR_BIT);
    ex.bindImage(b, fakeImage(0xB00), VK_IMAGE_ASPECT_COLOR_BIT);
    ex.bindImage(out, fakeImage(0x200), VK_IMAGE_ASPECT_COLOR_BIT);
    ex.setPass(p1, recordPass, &t1);
    ex.setPass(p2, recordPass, &t2);
    ex.setPass(p3, recordPass, &t3);
    ex.setPass(p4, recordPass, &t4);
    check(ex.execute(g, VK_NULL_HANDLE, recordBarrier, &rec), "executes with only the root image bound");

    size_t onShared = 0;
    for (const VkImageMemoryBarrier2& ib : rec.images) {
        onShared += (ib.image == fakeImage(0xA00)) ? 1 : 0;
    }
    check(onShared >= 2, "both names are barriered on the one shared image");
}

// ---------------------------------------------------------------- imports and exports

void testImportWaitsForItsLastWrite()
{
    std::printf("an import waits for the write that made it\n");
    rg::Graph g;
    // The scene colour, drawn by a render pass the graph does not own yet.
    const auto scene = g.importTexture("scene", colorTarget(), VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, kColorOut,
                                       kColorWrite);
    const auto bloom = g.createTexture("bloom", colorTarget(960, 540));
    const auto extract = g.addPass("extract");
    g.read(extract, scene, kFragment, kShaderRead, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
    g.write(extract, bloom, kColorOut, kColorWrite, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
    g.markOutput(bloom);
    check(g.compile(), "compiles");

    bool waited = false;
    for (const rg::Barrier& b : g.pass(extract).barriers) {
        if (b.resource == scene) {
            waited = b.srcStage == kColorOut && b.srcAccess == kColorWrite
                     && b.oldLayout == VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL
                     && b.newLayout == VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
        }
    }
    check(waited, "the first barrier starts from the colour write, not from nothing");
}

void testExportHandsOnInTheStatedLayout()
{
    std::printf("an export is barriered after the last pass\n");
    rg::Graph g;
    const auto bloom = g.importTexture("bloom", colorTarget(960, 540), VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
    const auto blur = g.addPass("blur");
    g.write(blur, bloom, kColorOut, kColorWrite, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
    g.exportTexture(bloom, kFragment, kShaderRead, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
    check(g.compile(), "compiles");

    check(g.exitBarriers().size() == 1, "one exit barrier");
    if (g.exitBarriers().size() == 1) {
        const rg::Barrier& b = g.exitBarriers()[0];
        check(b.oldLayout == VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL
                  && b.newLayout == VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
              "from the attachment the pass left it in to what was promised");
        check(b.srcAccess == kColorWrite && b.dstAccess == kShaderRead, "the write made visible to the read");
    }
    check(g.resource(bloom).finalLayout == VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
          "and the final layout is the exported one");

    Recorded rec;
    PassTag t{&rec, "blur"};
    rg::Executor ex;
    ex.reset(g);
    ex.bindImage(bloom, fakeImage(0xB00), VK_IMAGE_ASPECT_COLOR_BIT);
    ex.setPass(blur, recordPass, &t);
    check(ex.execute(g, VK_NULL_HANDLE, recordBarrier, &rec), "executes");
    check(!rec.events.empty() && rec.events.back().rfind("barrier:", 0) == 0,
          "the exit dependency is recorded after the last pass");
}

void testExportKeepsItsProducerAlive()
{
    std::printf("an export keeps its producer\n");
    rg::Graph g;
    const auto bloom = g.createTexture("bloom", colorTarget(960, 540));
    const auto extract = g.addPass("extract");
    g.write(extract, bloom, kColorOut, kColorWrite, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
    const auto other = g.createTexture("other", colorTarget());
    const auto orphan = g.addPass("orphan");
    g.write(orphan, other, kColorOut, kColorWrite, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
    g.exportTexture(bloom, kFragment, kShaderRead, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
    check(g.compile(), "compiles");
    check(g.order().size() == 1 && g.order()[0] == extract, "the producer stays, the orphan goes");
}

void testExportAlreadySatisfiedNeedsNothing()
{
    std::printf("an export already in its state needs nothing\n");
    rg::Graph g;
    const auto scene = g.importTexture("scene", colorTarget(), VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
    const auto out = g.createTexture("out", colorTarget());
    const auto post = g.addPass("post");
    g.read(post, scene, kFragment, kShaderRead, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
    g.write(post, out, kColorOut, kColorWrite, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
    g.markOutput(out);
    g.exportTexture(scene, kFragment, kShaderRead, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
    check(g.compile(), "compiles");
    check(g.exitBarriers().empty(), "read after read in one layout: no exit barrier");
}

void testExecutorOpenPass()
{
    std::printf("executor: a pass left open between two calls\n");
    rg::Graph g;
    rg::TextureDesc d = colorTarget(1024, 1024);
    d.format = VK_FORMAT_D32_SFLOAT;
    d.usage = VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT;
    const VkPipelineStageFlags2 tests =
        VK_PIPELINE_STAGE_2_EARLY_FRAGMENT_TESTS_BIT | VK_PIPELINE_STAGE_2_LATE_FRAGMENT_TESTS_BIT;
    const VkAccessFlags2 depthRW =
        VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_READ_BIT | VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT;

    // The shadow map's shape: sampled last frame, filled by a pass whose draws
    // the caller records, sampled again after it.
    const auto map = g.importTexture("shadow map", d, VK_IMAGE_LAYOUT_UNDEFINED, kFragment, kShaderRead);
    const auto fill = g.addPass("fill");
    g.write(fill, map, tests, depthRW, VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL);
    g.exportTexture(map, kFragment, kShaderRead, VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL);
    check(g.compile(), "compiles");

    Recorded rec;
    rg::Executor ex;
    ex.reset(g);
    ex.bindImage(map, fakeImage(0x5A), VK_IMAGE_ASPECT_DEPTH_BIT);

    check(ex.recordBefore(g, fill, VK_NULL_HANDLE, recordBarrier, &rec), "the way in records");
    check(rec.events.size() == 1 && rec.images.size() == 1, "one dependency before the draws");
    if (rec.images.size() == 1) {
        const VkImageMemoryBarrier2& in = rec.images[0];
        check(in.oldLayout == VK_IMAGE_LAYOUT_UNDEFINED
                  && in.newLayout == VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL,
              "into the attachment layout, discarding what a clear would throw away");
        check(in.srcStageMask == kFragment && in.dstStageMask == tests,
              "after last frame's sampling, before the depth tests");
        check(in.subresourceRange.aspectMask == VK_IMAGE_ASPECT_DEPTH_BIT, "the bound depth aspect");
    }

    check(ex.recordExports(g, VK_NULL_HANDLE, recordBarrier, &rec), "the way out records");
    check(rec.events.size() == 2 && rec.images.size() == 2, "one dependency after them");
    if (rec.images.size() == 2) {
        const VkImageMemoryBarrier2& out = rec.images[1];
        check(out.oldLayout == VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL
                  && out.newLayout == VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL,
              "handed on read-only");
        check((out.srcAccessMask & VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT) != 0 && out.dstAccessMask == kShaderRead,
              "the depth writes made visible to the sampling");
    }

    check(!ex.recordBefore(g, 7, VK_NULL_HANDLE, recordBarrier, &rec), "a pass the graph does not have is refused");
    check(rec.events.size() == 2, "having recorded nothing");
}

void testExecutorNamesOneLayer()
{
    std::printf("executor: one layer of an array image\n");
    rg::Graph g;
    const auto cube = g.importTexture("cube face", colorTarget(256, 256), VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
                                      kFragment, kShaderRead);
    const auto face = g.addPass("face");
    g.write(face, cube, kColorOut, kColorWrite, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
    g.exportTexture(cube, kFragment, kShaderRead, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
    check(g.compile(), "compiles");

    Recorded rec;
    rg::Executor ex;
    ex.reset(g);
    ex.bindImage(cube, fakeImage(0xC0), VK_IMAGE_ASPECT_COLOR_BIT, 1, 1, 3);
    check(ex.recordBefore(g, face, VK_NULL_HANDLE, recordBarrier, &rec), "records");
    check(rec.images.size() == 1, "one barrier");
    if (rec.images.size() == 1) {
        const VkImageSubresourceRange& r = rec.images[0].subresourceRange;
        check(r.baseArrayLayer == 3 && r.layerCount == 1, "only the bound layer - the other faces keep their layout");
        check(r.baseMipLevel == 0 && r.levelCount == 1, "and only the bound level");
    }
}

rg::AliasRequest aliasRequest(uint64_t size, uint32_t first, uint32_t last, uint32_t types = ~0u)
{
    rg::AliasRequest r;
    r.size = size;
    r.alignment = 256;
    r.memoryTypeBits = types;
    r.first = first;
    r.last = last;
    return r;
}

void testMemoryAliasesByLifetime()
{
    std::printf("memory aliasing by lifetime\n");

    // Three stretches of the frame, one image each: one block, as large as the
    // largest of them.
    const auto apart = rg::planMemoryAliases({aliasRequest(8, 0, 0), aliasRequest(32, 1, 1), aliasRequest(16, 2, 2)});
    check(apart.size() == 1, "disjoint lifetimes share one block");
    if (apart.size() == 1) {
        check(apart[0].size == 32 && apart[0].members.size() == 3, "sized by the largest member");
        check(apart[0].members[0] == 1, "largest first");
    }

    // The same stretch: nothing is shared.
    const auto together = rg::planMemoryAliases({aliasRequest(8, 0, 0), aliasRequest(8, 0, 0)});
    check(together.size() == 2, "one stretch, two blocks");

    // Overlapping ranges, touching at one end, do not share; disjoint ones do.
    const auto ranges = rg::planMemoryAliases({aliasRequest(64, 0, 1), aliasRequest(32, 1, 2), aliasRequest(16, 2, 2)});
    check(ranges.size() == 2, "[0,1] and [1,2] overlap, [0,1] and [2,2] do not");
    if (ranges.size() == 2) {
        check(ranges[0].members.size() == 2 && ranges[0].members[1] == 2, "the smallest goes in beside the largest");
    }

    // No memory type in common: apart whatever the lifetimes.
    const auto types = rg::planMemoryAliases({aliasRequest(8, 0, 0, 0x1u), aliasRequest(8, 1, 1, 0x2u)});
    check(types.size() == 2, "no common memory type, no sharing");
    const auto someTypes = rg::planMemoryAliases({aliasRequest(8, 0, 0, 0x3u), aliasRequest(8, 1, 1, 0x6u)});
    check(someTypes.size() == 1 && someTypes[0].memoryTypeBits == 0x2u, "a common type is enough, and the block keeps only it");
}

void testExecutorAliasedUndefinedEmitsMemoryBarrier()
{
    std::printf("executor: aliased UNDEFINED import emits global memory barrier\n");
    rg::Graph g;
    const VkPipelineStageFlags2 islandStages =
        kFragment | kColorOut | VK_PIPELINE_STAGE_2_TRANSFER_BIT;
    const VkAccessFlags2 islandWrites =
        kColorWrite | VK_ACCESS_2_TRANSFER_WRITE_BIT;

    const auto target = g.importTexture("island target", colorTarget(), VK_IMAGE_LAYOUT_UNDEFINED,
                                        islandStages, islandWrites);
    const auto pass = g.addPass("draw");
    g.write(pass, target, kColorOut, kColorWrite, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
    g.exportTexture(target, kFragment, kShaderRead, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
    check(g.compile(), "compiles");

    Recorded rec;
    PassTag t{&rec, "draw"};
    rg::Executor ex;
    ex.reset(g);
    ex.bindImage(target, fakeImage(0xA11A), VK_IMAGE_ASPECT_COLOR_BIT);
    ex.setPass(pass, recordPass, &t);
    check(ex.execute(g, VK_NULL_HANDLE, recordBarrier, &rec), "executes");

    check(rec.memory.size() == 1, "one global memory barrier for aliased UNDEFINED write handoff");
    if (rec.memory.size() == 1) {
        check((rec.memory[0].srcStageMask & islandStages) == islandStages,
              "memory barrier waits on all prior island stages");
        check((rec.memory[0].srcAccessMask & islandWrites) == islandWrites,
              "memory barrier makes prior island writes available");
        check((rec.memory[0].dstStageMask & kColorOut) != 0,
              "memory barrier blocks new island colour output");
        check((rec.memory[0].dstAccessMask & kColorWrite) != 0,
              "memory barrier makes memory visible to new colour write");
    }
}

void testCanonicalFrameGraphAndLifetimeAliasing()
{
    std::printf("canonical whole-frame graph and lifetime aliasing (RG-28)\n");
    rg::Graph g;
    std::array<rg::ResourceHandle, rg::kFrameResourceRoleCount> handles;
    check(rg::BuildCanonicalFrameGraph(g, handles), "canonical frame graph compiles");
    check(g.order().size() == g.passCount(), "no canonical pass is culled");

    const auto roleRange = [&](rg::FrameResourceRole r) {
        const rg::Resource& res = g.resource(handles[static_cast<size_t>(r)]);
        return std::pair<uint32_t, uint32_t>{res.firstUse, res.lastUse};
    };

    const auto [scFirst, scLast] = roleRange(rg::FrameResourceRole::SceneCopy);
    const auto [rfFirst, rfLast] = roleRange(rg::FrameResourceRole::Refraction);
    const auto [dcFirst, dcLast] = roleRange(rg::FrameResourceRole::DofCoc);
    const auto [dbFirst, dbLast] = roleRange(rg::FrameResourceRole::DofBokeh);
    const auto [b0First, b0Last] = roleRange(rg::FrameResourceRole::BloomMip0);
    const auto [b4First, b4Last] = roleRange(rg::FrameResourceRole::BloomMip4);
    const auto [tmFirst, tmLast] = roleRange(rg::FrameResourceRole::Tonemap);

    check(scLast < rfFirst, "scene copy lifetime finishes before refraction extract");
    check(rfLast < dcFirst, "refraction lifetime finishes before DoF");
    check(dcLast >= dbFirst && dcFirst < dbLast, "DoF CoC and bokeh overlap at bokeh pass");
    check(dbLast < b0First, "DoF lifetime finishes before bloom pyramid");
    check(b0First <= b4First && b4Last <= b0Last, "bloom mip 4 lifetime is nested inside mip 0");
    // ENG-33 / BUG-6: tonemap_curve samples bloom mip 0 for Kodak 5247 halation,
    // so BloomMip0 must overlap Tonemap at tonemap_curve and never alias with it.
    check(b0Last >= tmFirst, "bloom mip 0 stays alive through tonemap_curve (BUG-6)");

    const std::vector<rg::FrameAttachmentMemoryReq> reqs = {
        { rg::FrameResourceRole::SceneCopy,  16u << 20, 65536, 0x1u, 0 },
        { rg::FrameResourceRole::Refraction, 16u << 20, 65536, 0x1u, 1 },
        { rg::FrameResourceRole::DofCoc,      4u << 20, 65536, 0x1u, 2 },
        { rg::FrameResourceRole::DofBokeh,    4u << 20, 65536, 0x1u, 3 },
        { rg::FrameResourceRole::BloomMip0,   4u << 20, 65536, 0x1u, 4 },
        { rg::FrameResourceRole::BloomMip1,   1u << 20, 65536, 0x1u, 5 },
        { rg::FrameResourceRole::BloomMip2, 256u << 10, 65536, 0x1u, 6 },
        { rg::FrameResourceRole::BloomMip3,  64u << 10, 65536, 0x1u, 7 },
        { rg::FrameResourceRole::BloomMip4,  64u << 10, 65536, 0x1u, 8 },
        { rg::FrameResourceRole::Tonemap,    16u << 20, 65536, 0x1u, 9 },
    };

    rg::FrameAliasPlan plan;
    check(rg::PlanFrameAttachmentAliases(reqs, plan), "frame alias plan succeeds");
    check(plan.requestAttachmentIndices.size() == reqs.size(), "all transient requests planned");
    // 5 bloom mips overlap each other, so minimum blocks >= 5; disjoint stages
    // (SceneCopy, Refraction, DofCoc/Bokeh, Tonemap) pack into those same 5 blocks
    // (Tonemap aliases with BloomMip1..4/SceneCopy, never with BloomMip0).
    check(plan.blocks.size() == 5, "10 transient attachments pack into 5 aliased memory blocks");
    check(plan.aliasedBytes < plan.separateBytes / 2, "aliasing cuts transient VRAM by >50%");

    // Verify overlapping DoF buffers (2 and 3) and BloomMip0/Tonemap (4 and 9) never share a block.
    int blockOfCoc = -1, blockOfBokeh = -1, blockOfBloom0 = -1, blockOfTonemap = -1;
    for (size_t b = 0; b < plan.blocks.size(); ++b) {
        for (uint32_t m : plan.blocks[b].members) {
            if (m == 2) blockOfCoc = (int)b;
            if (m == 3) blockOfBokeh = (int)b;
            if (m == 4) blockOfBloom0 = (int)b;
            if (m == 9) blockOfTonemap = (int)b;
        }
    }
    check(blockOfCoc >= 0 && blockOfBokeh >= 0 && blockOfCoc != blockOfBokeh,
          "overlapping DoF CoC and bokeh are never aliased into one block");
    check(blockOfBloom0 >= 0 && blockOfTonemap >= 0 && blockOfBloom0 != blockOfTonemap,
          "BloomMip0 and Tonemap are never aliased into one block (BUG-6)");
}

}  // namespace

int main()
{
    testWriteThenReadInsertsOneBarrier();
    testReadAfterReadNeedsNoBarrier();
    testCullsPassesNothingConsumes();
    testAliasesNonOverlappingTransients();
    testDoesNotAliasAcrossOverlappingLifetimes();
    testDoesNotAliasDifferentDescriptions();
    testImportedResourcesKeepTheirLayout();
    testRejectsReadBeforeWrite();
    testRejectsUnknownResource();
    testFrameShapedGraph();
    testExecutorRecordsBarriersBeforeEachPass();
    testExecutorRefusesAnUnboundImage();
    testExecutorRefusesAPassNobodyRecords();
    testExecutorSkipsCulledPasses();
    testExecutorUsesTheBackingImageOfAnAlias();
    testImportWaitsForItsLastWrite();
    testExportHandsOnInTheStatedLayout();
    testExportKeepsItsProducerAlive();
    testExportAlreadySatisfiedNeedsNothing();
    testExecutorOpenPass();
    testExecutorNamesOneLayer();
    testMemoryAliasesByLifetime();
    testExecutorAliasedUndefinedEmitsMemoryBarrier();
    testCanonicalFrameGraphAndLifetimeAliasing();

    std::printf("\n%d check(s), %d failure(s)\n", g_checks, g_failures);
    return g_failures == 0 ? 0 : 1;
}
