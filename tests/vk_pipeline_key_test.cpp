/*
===========================================================================
Copyright (C) 2026 DF3 Engine contributors

DF3 Engine is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License version 2 as published by the
Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

#include "render/vulkan/vk_pipeline_key.h"

#include <cstdio>
#include <cstdlib>

namespace
{

int g_failures = 0;

void Check( bool cond, const char *expr, int line )
{
	if ( !cond )
	{
		std::fprintf( stderr, "FAIL line %d: %s\n", line, expr );
		++g_failures;
	}
}

#define EXPECT(expr) Check( (expr), #expr, __LINE__ )

void TestLogicalKeyDistinguishesAllFields()
{
	df3::vk_pipe::KeyFields a{};
	a.stateBits = df3::vk_pipe::kGlsDepthMaskTrue;
	a.shaderType = 7;
	a.faceCulling = 0;

	df3::vk_pipe::KeyFields b = a;
	EXPECT( df3::vk_pipe::PackLogicalKey( a ) == df3::vk_pipe::PackLogicalKey( b ) );
	EXPECT( df3::vk_pipe::PackLogicalKey( a ).Hash() == df3::vk_pipe::PackLogicalKey( b ).Hash() );

	// Dynamic fields MUST remain distinct in the logical key so vk_bind_pipeline
	// emits the right Vulkan 1.3 dynamic state for each logical pipeline.
	b = a; b.faceCulling = 2;
	EXPECT( df3::vk_pipe::PackLogicalKey( a ) != df3::vk_pipe::PackLogicalKey( b ) );

	b = a; b.mirror = 1;
	EXPECT( df3::vk_pipe::PackLogicalKey( a ) != df3::vk_pipe::PackLogicalKey( b ) );

	b = a; b.stateBits ^= df3::vk_pipe::kGlsDepthTestDisable;
	EXPECT( df3::vk_pipe::PackLogicalKey( a ) != df3::vk_pipe::PackLogicalKey( b ) );

	b = a; b.stateBits ^= df3::vk_pipe::kGlsDepthFuncEqual;
	EXPECT( df3::vk_pipe::PackLogicalKey( a ) != df3::vk_pipe::PackLogicalKey( b ) );

	b = a; b.stateBits ^= df3::vk_pipe::kGlsDepthMaskTrue;
	EXPECT( df3::vk_pipe::PackLogicalKey( a ) != df3::vk_pipe::PackLogicalKey( b ) );
}

void TestPsoKeyMergesDynamicStates()
{
	df3::vk_pipe::KeyFields base{};
	base.stateBits = df3::vk_pipe::kGlsDepthMaskTrue;
	base.shaderType = 7;
	base.lightFlags = 1;
	base.pbrFlags = 3;

	const auto k0 = df3::vk_pipe::PackPsoKey( base, 0, false );

	// Different face culling -> SAME static PSO key
	df3::vk_pipe::KeyFields cullTwoSided = base;
	cullTwoSided.faceCulling = 2;
	EXPECT( df3::vk_pipe::PackPsoKey( cullTwoSided, 0, false ) == k0 );

	// Mirror front-face flip -> SAME static PSO key
	df3::vk_pipe::KeyFields mirrored = base;
	mirrored.mirror = 1;
	EXPECT( df3::vk_pipe::PackPsoKey( mirrored, 0, false ) == k0 );

	// Different depth test / write / compare -> SAME static PSO key (non-MSAA)
	df3::vk_pipe::KeyFields depthVar = base;
	depthVar.stateBits = df3::vk_pipe::kGlsDepthTestDisable | df3::vk_pipe::kGlsDepthFuncEqual;
	EXPECT( df3::vk_pipe::PackPsoKey( depthVar, 0, false ) == k0 );

	// Different render pass -> DIFFERENT static PSO key
	EXPECT( df3::vk_pipe::PackPsoKey( base, 1, false ) != k0 );

	// Different blend bits -> DIFFERENT static PSO key
	df3::vk_pipe::KeyFields blended = base;
	blended.stateBits |= df3::vk_pipe::kGlsSrcBlendSrcAlpha | df3::vk_pipe::kGlsDstBlendOneMinusSrcAlpha;
	EXPECT( df3::vk_pipe::PackPsoKey( blended, 0, false ) != k0 );

	// Different polygon offset -> DIFFERENT static PSO key
	df3::vk_pipe::KeyFields polyOff = base;
	polyOff.polygonOffset = 1;
	EXPECT( df3::vk_pipe::PackPsoKey( polyOff, 0, false ) != k0 );

	// Instanced VBO -> DIFFERENT logical and static PSO keys (bit 62, distinct from discardMode bits 56..57)
	df3::vk_pipe::KeyFields instanced = base;
	instanced.vboStatic = 1;
	instanced.vboInstanced = 1;
	df3::vk_pipe::KeyFields nonInst = base;
	nonInst.vboStatic = 1;
	EXPECT( df3::vk_pipe::PackLogicalKey( instanced ) != df3::vk_pipe::PackLogicalKey( nonInst ) );
	EXPECT( df3::vk_pipe::PackPsoKey( instanced, 0, true ) != df3::vk_pipe::PackPsoKey( nonInst, 0, true ) );

	// Force Sight stencilRef (MIG-07) -> DIFFERENT logical and static PSO keys
	df3::vk_pipe::KeyFields fs1 = base;
	fs1.stencilRef = 1;
	df3::vk_pipe::KeyFields fs2 = base;
	fs2.stencilRef = 2;
	EXPECT( df3::vk_pipe::PackLogicalKey( fs1 ) != df3::vk_pipe::PackLogicalKey( base ) );
	EXPECT( df3::vk_pipe::PackLogicalKey( fs1 ) != df3::vk_pipe::PackLogicalKey( fs2 ) );
	EXPECT( df3::vk_pipe::PackPsoKey( fs1, 0, false ) != df3::vk_pipe::PackPsoKey( base, 0, false ) );
	EXPECT( df3::vk_pipe::PackPsoKey( fs1, 0, false ) != df3::vk_pipe::PackPsoKey( fs2, 0, false ) );

	// FIX-06: SoA DFW GPU-eval VBO (tcGen env / tcMod / rgbGen wave) stays distinct from interleaved vboStatic.
	df3::vk_pipe::KeyFields dfwEval = base;
	dfwEval.vboDfwEval = 1;
	EXPECT( df3::vk_pipe::PackLogicalKey( dfwEval ) != df3::vk_pipe::PackLogicalKey( base ) );
	EXPECT( df3::vk_pipe::PackLogicalKey( dfwEval ) != df3::vk_pipe::PackLogicalKey( nonInst ) );
	EXPECT( df3::vk_pipe::PackPsoKey( dfwEval, 0, false ) != df3::vk_pipe::PackPsoKey( base, 0, false ) );
	EXPECT( df3::vk_pipe::PackPsoKey( dfwEval, 0, false ) != df3::vk_pipe::PackPsoKey( nonInst, 0, false ) );
}

void TestMsaaDiscardModePreservedInPsoKey()
{
	df3::vk_pipe::KeyFields transNoDepth{};
	transNoDepth.stateBits = df3::vk_pipe::kGlsSrcBlendSrcAlpha | df3::vk_pipe::kGlsDstBlendOneMinusSrcAlpha;
	transNoDepth.allowDiscard = 1;

	df3::vk_pipe::KeyFields transWithDepth = transNoDepth;
	transWithDepth.stateBits |= df3::vk_pipe::kGlsDepthMaskTrue;

	// Under MSAA, allowDiscard + !depthWrite sets frag discard_mode=1, while
	// depthWrite sets discard_mode=0 -> MUST produce distinct PSO keys.
	EXPECT( df3::vk_pipe::ComputeDiscardMode( transNoDepth, true ) == 1 );
	EXPECT( df3::vk_pipe::ComputeDiscardMode( transWithDepth, true ) == 0 );
	EXPECT( df3::vk_pipe::PackPsoKey( transNoDepth, 0, true ) != df3::vk_pipe::PackPsoKey( transWithDepth, 0, true ) );

	// Without MSAA, discard_mode is 0 for both -> SAME PSO key.
	EXPECT( df3::vk_pipe::PackPsoKey( transNoDepth, 0, false ) == df3::vk_pipe::PackPsoKey( transWithDepth, 0, false ) );
}

void TestWorldPipelineFlushWatermark()
{
	// MAX_VK_PIPELINES = 2304 -> 75% watermark = 1728 (FND-76).
	EXPECT( df3::vk_pipe::ShouldFlushWorldPipelines( 0, 2304, false ) );
	EXPECT( !df3::vk_pipe::ShouldFlushWorldPipelines( 0, 2304, true ) );
	EXPECT( !df3::vk_pipe::ShouldFlushWorldPipelines( 1727, 2304, true ) );
	EXPECT( df3::vk_pipe::ShouldFlushWorldPipelines( 1728, 2304, true ) );
	EXPECT( df3::vk_pipe::ShouldFlushWorldPipelines( 2304, 2304, true ) );
}

void TestPrewarmBatchDeduplication()
{
	df3::vk_pipe::KeyFields a{};
	a.shaderType = 2;
	a.faceCulling = 1;
	df3::vk_pipe::KeyFields b = a;
	b.faceCulling = 2; // dynamic state only -> same PSO key
	df3::vk_pipe::KeyFields c = a;
	c.shaderType = 5;  // different shader -> distinct PSO key

	const df3::vk_pipe::Key keyA = df3::vk_pipe::PackPsoKey( a, 0, false );
	const df3::vk_pipe::Key keyB = df3::vk_pipe::PackPsoKey( b, 0, false );
	const df3::vk_pipe::Key keyC = df3::vk_pipe::PackPsoKey( c, 0, false );

	const std::vector<df3::vk_pipe::PrewarmCandidate> cands = {
		{ 10, keyA },
		{ 4,  keyB },
		{ 7,  keyC },
		{ 20, keyA },
	};
	const df3::vk_pipe::PrewarmBatch batch = df3::vk_pipe::PlanPrewarmBatch( cands );
	EXPECT( batch.jobs.size() == 2 );
	EXPECT( batch.aliases.size() == 4 );
	EXPECT( batch.jobs[0].psoKey == keyA && batch.jobs[0].defIndex == 4 );
	EXPECT( batch.jobs[1].psoKey == keyC && batch.jobs[1].defIndex == 7 );
	EXPECT( batch.aliases[0].jobIndex == 0 && batch.aliases[1].jobIndex == 0 &&
	        batch.aliases[2].jobIndex == 1 && batch.aliases[3].jobIndex == 0 );
}

} // namespace

int main()
{
	TestLogicalKeyDistinguishesAllFields();
	TestPsoKeyMergesDynamicStates();
	TestMsaaDiscardModePreservedInPsoKey();
	TestWorldPipelineFlushWatermark();
	TestPrewarmBatchDeduplication();

	if ( g_failures != 0 )
	{
		std::fprintf( stderr, "vk_pipeline_key_test: %d failure(s)\n", g_failures );
		return EXIT_FAILURE;
	}
	std::printf( "vk_pipeline_key_test: all checks passed\n" );
	return EXIT_SUCCESS;
}
