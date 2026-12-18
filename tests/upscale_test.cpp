// PRF-04: Unit tests for spatial upscaler config clamping, render-size math,
// Lanczos2 kernel properties, and AMD FSR 1.0 EASU/RCAS reference math.

#include "render/vulkan/vk_upscale.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <limits>

using namespace df3::upscale;

#define CHECK(cond)                                                             \
	do {                                                                        \
		if (!(cond)) {                                                          \
			std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
			std::exit(1);                                                       \
		}                                                                       \
	} while (0)

static void TestClamping() {
	CHECK(ClampMode(-5) == Mode::Off);
	CHECK(ClampMode(0) == Mode::Off);
	CHECK(ClampMode(1) == Mode::Lanczos2);
	CHECK(ClampMode(2) == Mode::Fsr1);
	CHECK(ClampMode(99) == Mode::Fsr1);

	CHECK(std::fabs(ClampScale(0.10f) - 0.50f) < 1e-6f);
	CHECK(std::fabs(ClampScale(0.67f) - 0.67f) < 1e-6f);
	CHECK(std::fabs(ClampScale(2.50f) - 1.00f) < 1e-6f);
	CHECK(std::fabs(ClampScale(std::numeric_limits<float>::quiet_NaN()) - 1.00f) < 1e-6f);
	CHECK(std::fabs(ClampScale(std::numeric_limits<float>::infinity()) - 1.00f) < 1e-6f);

	CHECK(std::fabs(ClampSharpnessStops(-1.0f) - 0.0f) < 1e-6f);
	CHECK(std::fabs(ClampSharpnessStops(0.2f) - 0.2f) < 1e-6f);
	CHECK(std::fabs(ClampSharpnessStops(5.0f) - 2.0f) < 1e-6f);
	CHECK(std::fabs(ClampSharpnessStops(std::numeric_limits<float>::quiet_NaN()) - kDefaultSharpnessStops) < 1e-6f);

	// RCAS sharpness monotonically decreases as stops increase 0.0 -> 2.0.
	const float s0 = BuildRcasSharpness(0.0f);
	const float sDef = BuildRcasSharpness(0.2f);
	const float s1 = BuildRcasSharpness(1.0f);
	const float s2 = BuildRcasSharpness(2.0f);
	CHECK(std::fabs(s0 - 1.0f) < 1e-6f);
	CHECK(s0 > sDef && sDef > s1 && s1 > s2);
	CHECK(std::fabs(s2 - 0.25f) < 1e-6f);
}

static void TestRenderSize() {
	// Mode::Off bypasses scaling.
	const RenderSize off = ComputeRenderSize(5120, 1440, Mode::Off, 0.67f, false, false);
	CHECK(off.width == 5120 && off.height == 1440 && !off.scaled);

	// Custom r_renderScale or supersample takes precedence.
	const RenderSize custom = ComputeRenderSize(5120, 1440, Mode::Fsr1, 0.67f, true, false);
	CHECK(custom.width == 5120 && custom.height == 1440 && !custom.scaled);
	const RenderSize ss = ComputeRenderSize(5120, 1440, Mode::Fsr1, 0.67f, false, true);
	CHECK(ss.width == 5120 && ss.height == 1440 && !ss.scaled);

	// Ultrawide 5120x1440 at 0.67 (FSR Ultra Quality / Quality range): even-rounded.
	const RenderSize uw67 = ComputeRenderSize(5120, 1440, Mode::Fsr1, 0.67f, false, false);
	CHECK(uw67.scaled);
	CHECK((uw67.width % 2u) == 0u && (uw67.height % 2u) == 0u);
	CHECK(uw67.width == 3430 && uw67.height == 964);

	// 5120x1440 at 0.77 and 0.85.
	const RenderSize uw77 = ComputeRenderSize(5120, 1440, Mode::Lanczos2, 0.77f, false, false);
	CHECK(uw77.scaled && uw77.width == 3942 && uw77.height == 1108);
	const RenderSize uw85 = ComputeRenderSize(5120, 1440, Mode::Fsr1, 0.85f, false, false);
	CHECK(uw85.scaled && uw85.width == 4352 && uw85.height == 1224);

	// Minimum dimension clamp at 64.
	const RenderSize tiny = ComputeRenderSize(96, 80, Mode::Fsr1, 0.50f, false, false);
	CHECK(tiny.width == 64 && tiny.height == 64 && tiny.scaled);
}

static void TestEasuConstantsAndKernels() {
	const EasuConstants c = BuildEasuConstants(3430, 964, 5120, 1440);
	CHECK(std::isfinite(c.con0[0]) && std::isfinite(c.con0[1]));
	CHECK(std::fabs(c.con0[0] - (3430.0f / 5120.0f)) < 1e-6f);
	CHECK(std::fabs(c.con0[1] - (964.0f / 1440.0f)) < 1e-6f);
	CHECK(std::fabs(c.con0[2] - (0.5f * c.con0[0] - 0.5f)) < 1e-6f);

	// Lanczos2 symmetry, zero at integer taps != 0, and Kronecker delta at frac = 0.
	CHECK(std::fabs(Lanczos2Weight(0.0f) - 1.0f) < 1e-6f);
	CHECK(std::fabs(Lanczos2Weight(1.0f)) < 1e-5f);
	CHECK(std::fabs(Lanczos2Weight(2.0f)) < 1e-6f);
	CHECK(std::fabs(Lanczos2Weight(-0.6f) - Lanczos2Weight(0.6f)) < 1e-6f);

	// Partition of unity: constant signal reproduces identically for any frac.
	const float flat[4] = { 0.42f, 0.42f, 0.42f, 0.42f };
	for (int i = 0; i < 10; ++i) {
		const float frac = static_cast<float>(i) * 0.1f;
		CHECK(std::fabs(EvalLanczos2Row(flat, frac) - 0.42f) < 1e-5f);
	}
	const float ramp[4] = { 0.1f, 0.3f, 0.7f, 0.9f };
	CHECK(std::fabs(EvalLanczos2Row(ramp, 0.0f) - 0.3f) < 1e-5f);

	// RCAS flat-field invariance.
	const float rcasFlat = EvalRcasSample(0.5f, 0.5f, 0.5f, 0.5f, 0.5f, BuildRcasSharpness(0.0f));
	CHECK(std::fabs(rcasFlat - 0.5f) < 1e-5f);

	// RCAS sharpens a bright peak without exceeding [0, 1] and weakens as stops increase.
	const float sharpMax = EvalRcasSample(0.3f, 0.3f, 0.6f, 0.3f, 0.3f, BuildRcasSharpness(0.0f));
	const float sharpMed = EvalRcasSample(0.3f, 0.3f, 0.6f, 0.3f, 0.3f, BuildRcasSharpness(1.0f));
	const float sharpMin = EvalRcasSample(0.3f, 0.3f, 0.6f, 0.3f, 0.3f, BuildRcasSharpness(2.0f));
	CHECK(sharpMax > sharpMed && sharpMed > sharpMin && sharpMin > 0.6f);
	CHECK(sharpMax <= 1.0f && sharpMin >= 0.0f);
}

int main() {
	TestClamping();
	TestRenderSize();
	TestEasuConstantsAndKernels();
	std::printf("upscale_test: PASS\n");
	return 0;
}
