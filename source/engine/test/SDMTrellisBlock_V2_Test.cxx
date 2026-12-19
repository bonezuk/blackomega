//-------------------------------------------------------------------------------------------
// All tests for the SDMTrellisBlock version campaign (SDMTrellisBlock_V2_SPEC.md): the
// correctness gates, the step / splice split measurement and the speed benchmarks of every
// version, in the one suite SDMTrellisBlock_V2_Test.

#include "gtest/gtest.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <limits>
#include <random>
#include <vector>

#include "engine/inc/SDMTrellis.h"
#include "engine/inc/SDMTrellisBlock.h"
#include "engine/inc/SDMTrellisBlock_V12.h"
#include "engine/test/SDMTestUtils.h"

using namespace omega;
using namespace omega::engine;

//-------------------------------------------------------------------------------------------

namespace
{

constexpr int c_dsdRate = 64;
constexpr int c_order = 8;
constexpr int c_latency = 31;

//-------------------------------------------------------------------------------------------
// Benchmark input. Pinned on the first iteration (SDMTrellisBlock_V2_LOG.md): chosen so
// that speed_Baseline with noThreads = 1 takes 3 to 5 s per run on the optimised build of
// this machine (1.5M samples measured 3.11 s; 1.9M lands mid-range at ~3.9 s). Never
// change it afterwards.

constexpr int c_benchmarkSampleCount = 1900000;

// The same number of process() calls for both thread counts. At noThreads = 4 every call
// must be at least 4 * minBlockLength() samples long (4 * 49152 = 196608 at DSD64).
constexpr int c_benchmarkNoCalls = 4;

//-------------------------------------------------------------------------------------------
// The correctness-test signal: 1kHz at -6dB, as SDMTrellisBlockTest.cxx uses.

std::vector<float> generateTones(int N, const std::vector<std::pair<double, double> >& tones, int rate = c_dsdRate)
{
	const double fs = 44100.0 * static_cast<double>(rate);
	std::vector<float> x(N, 0.0f);
	for(int i = 0; i < N; i++)
	{
		double v = 0.0;
		for(const auto& t : tones)
		{
			v += t.second * sin(2.0 * 3.14159265358979323846 * t.first * static_cast<double>(i) / fs);
		}
		x[i] = static_cast<float>(v);
	}
	return x;
}

std::vector<float> benchmarkSignal()
{
	return generateTones(c_benchmarkSampleCount, { { 1000.0, 0.5 } });
}

//-------------------------------------------------------------------------------------------
// Process x in noCalls equal calls, returning the packed DSD stream. expectedNoBlocks >= 0
// checks lastNoBlocks() after every call (block modulators only).

template <typename Mod> std::vector<uint8_t> modulatePacked(Mod& mod, const std::vector<float>& x, int noCalls, int expectedNoBlocks = -1)
{
	const int N = static_cast<int>(x.size());
	const int callLen = N / noCalls;
	std::vector<uint8_t> dsd(N / 8, 0);

	for(int c = 0; c < noCalls; c++)
	{
		const int offset = c * callLen;
		EXPECT_EQ(mod.process(&x[offset], callLen, &dsd[offset / 8], callLen / 8, false), callLen / 8);
		if constexpr (std::is_base_of<SDMTrellisBlock<float>, Mod>::value)
		{
			if(expectedNoBlocks >= 0)
			{
				EXPECT_EQ(mod.lastNoBlocks(), expectedNoBlocks);
			}
		}
	}
	return dsd;
}

//-------------------------------------------------------------------------------------------
// Correctness gate: the streams must be equivalent at the DEFAULT thresholds of
// sdmTestDSDStreamsEquivalent, which compares one bit per byte (as SDMTrellis::processBits
// and the CUDA block output produce). The block modulators pack 8 bits per byte, so unpack
// both streams first. The output is not expected to be bit identical to the original
// (different tie-breaking is allowed); a bit difference is not a failure.

std::vector<uint8_t> unpackToBits(const std::vector<uint8_t>& dsd, int N)
{
	std::vector<uint8_t> bits(N);
	for(int i = 0; i < N; i++)
	{
		bits[i] = (dsd[i >> 3] & (0x80 >> (i & 0x7))) ? 1 : 0;
	}
	return bits;
}

void compareGate(const char *name, const std::vector<uint8_t>& expectPacked, const std::vector<uint8_t>& actualPacked, int noSamples, int dsdRate)
{
	const std::vector<uint8_t> expect = unpackToBits(expectPacked, noSamples);
	const std::vector<uint8_t> actual = unpackToBits(actualPacked, noSamples);

	SDMStreamComparison cmp;
	const ::testing::AssertionResult ok = sdmTestDSDStreamsEquivalent(expect.data(), actual.data(), noSamples, dsdRate,
		c_SDMTestMaxDifferenceDB, &cmp);
	fprintf(stdout, "MATCH %s dsd=%d noSamples=%d identical=%d noDifferences=%d firstDifference=%d differenceDB=%.1f worstDifferenceDB=%.1f snrDB=%.1f\n",
		name, dsdRate, cmp.noSamples, static_cast<int>(cmp.isIdentical()), cmp.noDifferences, cmp.firstDifference,
		cmp.differenceDB, cmp.worstDifferenceDB, cmp.snrDB);
	EXPECT_TRUE(ok) << name;
}

 //-------------------------------------------------------------------------------------------

// SDMTrellisBlock_V12 has a 4 lane and an 8 lane step kernel, and every V12 test exists
// once per kernel. The 4 lane tests always run; the 8 lane tests are skipped on a CPU
// without 8 lane float SIMD.

#define SKIP_WITHOUT_8_LANES() \
	if(!is8LanesFloatSupported()) \
	{ \
		GTEST_SKIP() << "No 8 lane float SIMD on this CPU"; \
	}

// Gate a / gate b for V12 (iteration 11), per kernel width. The output is not bit
// identical to the reference (V12 keeps equal-bucket candidates in slot order), so the
// gates check the threshold, not bit-identity.

void gateVsSDMTrellisV12(SDMTrellisBlock_V12::Lanes lanes, int rate, int N)
{
	std::vector<float> x = generateTones(N, { { 1000.0, 0.5 } }, rate);

	SDMTrellis<float> ref;
	ASSERT_TRUE(ref.init(rate, c_order, c_latency));
	SDMTrellisBlock_V12 v12;
	v12.setLanes(lanes);
	ASSERT_TRUE(v12.init(rate, c_order, c_latency, 1));
	ASSERT_EQ(v12.lanes(), static_cast<int>(lanes));

	const std::vector<uint8_t> refBits = modulatePacked(ref, x, c_benchmarkNoCalls);
	const std::vector<uint8_t> v12Bits = modulatePacked(v12, x, c_benchmarkNoCalls);

	char name[64];
	snprintf(name, sizeof(name), "V12 %d lane vs SDMTrellis DSD%d", v12.lanes(), rate);
	compareGate(name, refBits, v12Bits, N, rate);
}

void gateVsSDMTrellisBlockV12(SDMTrellisBlock_V12::Lanes lanes, int rate, int N)
{
	std::vector<float> x = generateTones(N, { { 1000.0, 0.5 } }, rate);

	SDMTrellisBlock<float> ref;
	ASSERT_TRUE(ref.init(rate, c_order, c_latency, 4));
	SDMTrellisBlock_V12 v12;
	v12.setLanes(lanes);
	ASSERT_TRUE(v12.init(rate, c_order, c_latency, 4));
	ASSERT_EQ(v12.lanes(), static_cast<int>(lanes));
	EXPECT_GE(N / c_benchmarkNoCalls, 4 * v12.minBlockLength());

	const std::vector<uint8_t> refBits = modulatePacked(ref, x, c_benchmarkNoCalls, 4);
	const std::vector<uint8_t> v12Bits = modulatePacked(v12, x, c_benchmarkNoCalls, 4);

	char name[64];
	snprintf(name, sizeof(name), "V12 %d lane vs SDMTrellisBlock DSD%d", v12.lanes(), rate);
	compareGate(name, refBits, v12Bits, N, rate);
}

// The 8 lane kernel against the 4 lane kernel, noThreads blocks. The gate is the same
// threshold as the gates above: the two kernels are not required to be bit identical.
// The MATCH line's identical field reports whether they happen to be.

void gateV12Lanes8VsLanes4(int rate, int N, int noThreads)
{
	std::vector<float> x = generateTones(N, { { 1000.0, 0.5 } }, rate);

	SDMTrellisBlock_V12 v4;
	v4.setLanes(SDMTrellisBlock_V12::e_lanes4);
	ASSERT_TRUE(v4.init(rate, c_order, c_latency, noThreads));
	SDMTrellisBlock_V12 v8;
	v8.setLanes(SDMTrellisBlock_V12::e_lanes8);
	ASSERT_TRUE(v8.init(rate, c_order, c_latency, noThreads));

	const std::vector<uint8_t> v4Bits = modulatePacked(v4, x, c_benchmarkNoCalls, noThreads);
	const std::vector<uint8_t> v8Bits = modulatePacked(v8, x, c_benchmarkNoCalls, noThreads);

	char name[64];
	snprintf(name, sizeof(name), "V12 8 lane vs V12 4 lane DSD%d threads=%d", rate, noThreads);
	compareGate(name, v4Bits, v8Bits, N, rate);
}

//-------------------------------------------------------------------------------------------
// The Low reference block (step 1 of SDMTrellisBlock_SIMD_Paths.md): the base block does
// not pass a path limit to its workers, so this derived class applies setMaxNoOfPaths(16)
// to itself and to every worker after the base init. The V12 Paths16 block gates compare
// against it.

class SDMTrellisBlockPaths16Ref final : public SDMTrellisBlock<float>
{
	public:
		bool init(int dsdRate, int trellisOrder, int latency, int noThreads = 0,
			int warmUp = 0, int overlap = 0, int minBlockLength = 0) override
		{
			if(!SDMTrellisBlock<float>::init(dsdRate, trellisOrder, latency, noThreads, warmUp, overlap, minBlockLength))
			{
				return false;
			}
			setMaxNoOfPaths(16);
			for(size_t i = 0; i < m_workers.size(); i++)
			{
				m_workers[i]->setMaxNoOfPaths(16);
			}
			return true;
		}
};

// The Paths16 gates (step 1): V12 with e_pathsLow against the Low references. Same signal,
// order 8, latency 31, lengths and thread counts as the High gates above. In step 1 V12
// Low runs the base scalar step, the reference's own step, so these gates must pass
// identical=1.

void gateVsSDMTrellisV12Paths16(SDMTrellisBlock_V12::Lanes lanes, int rate, int N)
{
	std::vector<float> x = generateTones(N, { { 1000.0, 0.5 } }, rate);

	SDMTrellis<float> ref;
	ASSERT_TRUE(ref.init(rate, c_order, c_latency));
	ref.setMaxNoOfPaths(16);
	SDMTrellisBlock_V12 v12;
	v12.setLanes(lanes);
	v12.setPaths(SDMTrellisBlock_V12::e_pathsLow);
	ASSERT_TRUE(v12.init(rate, c_order, c_latency, 1));
	ASSERT_EQ(v12.lanes(), static_cast<int>(lanes));
	ASSERT_EQ(v12.paths(), 16);

	const std::vector<uint8_t> refBits = modulatePacked(ref, x, c_benchmarkNoCalls);
	const std::vector<uint8_t> v12Bits = modulatePacked(v12, x, c_benchmarkNoCalls);

	char name[64];
	snprintf(name, sizeof(name), "V12 %d lane Paths16 vs SDMTrellis DSD%d", v12.lanes(), rate);
	compareGate(name, refBits, v12Bits, N, rate);
}

void gateVsSDMTrellisBlockV12Paths16(SDMTrellisBlock_V12::Lanes lanes, int rate, int N)
{
	std::vector<float> x = generateTones(N, { { 1000.0, 0.5 } }, rate);

	SDMTrellisBlockPaths16Ref ref;
	ASSERT_TRUE(ref.init(rate, c_order, c_latency, 4));
	SDMTrellisBlock_V12 v12;
	v12.setLanes(lanes);
	v12.setPaths(SDMTrellisBlock_V12::e_pathsLow);
	ASSERT_TRUE(v12.init(rate, c_order, c_latency, 4));
	ASSERT_EQ(v12.lanes(), static_cast<int>(lanes));
	ASSERT_EQ(v12.paths(), 16);
	EXPECT_GE(N / c_benchmarkNoCalls, 4 * v12.minBlockLength());

	const std::vector<uint8_t> refBits = modulatePacked(ref, x, c_benchmarkNoCalls, 4);
	const std::vector<uint8_t> v12Bits = modulatePacked(v12, x, c_benchmarkNoCalls, 4);

	char name[64];
	snprintf(name, sizeof(name), "V12 %d lane Paths16 vs SDMTrellisBlock DSD%d", v12.lanes(), rate);
	compareGate(name, refBits, v12Bits, N, rate);
}

// Informational (step 1): V12 4 lane Low against V12 4 lane High, one thread, on the gate
// signal. Prints the compareGate MATCH line WITHOUT the EXPECT_TRUE: it shows how far
// Low's output is from High's, which is not a pass / fail question.

void reportV12LowVsHigh4Lane(int rate, int N)
{
	std::vector<float> x = generateTones(N, { { 1000.0, 0.5 } }, rate);

	SDMTrellisBlock_V12 high;
	high.setLanes(SDMTrellisBlock_V12::e_lanes4);
	high.setPaths(SDMTrellisBlock_V12::e_pathsHigh);
	ASSERT_TRUE(high.init(rate, c_order, c_latency, 1));
	SDMTrellisBlock_V12 low;
	low.setLanes(SDMTrellisBlock_V12::e_lanes4);
	low.setPaths(SDMTrellisBlock_V12::e_pathsLow);
	ASSERT_TRUE(low.init(rate, c_order, c_latency, 1));

	const std::vector<uint8_t> highBits = modulatePacked(high, x, c_benchmarkNoCalls);
	const std::vector<uint8_t> lowBits = modulatePacked(low, x, c_benchmarkNoCalls);

	const std::vector<uint8_t> expect = unpackToBits(highBits, N);
	const std::vector<uint8_t> actual = unpackToBits(lowBits, N);
	SDMStreamComparison cmp;
	const ::testing::AssertionResult ok = sdmTestDSDStreamsEquivalent(expect.data(), actual.data(), N, rate,
		c_SDMTestMaxDifferenceDB, &cmp);
	char name[64];
	snprintf(name, sizeof(name), "V12 4 lane Low vs V12 4 lane High DSD%d", rate);
	fprintf(stdout, "MATCH %s dsd=%d noSamples=%d identical=%d noDifferences=%d firstDifference=%d differenceDB=%.1f worstDifferenceDB=%.1f snrDB=%.1f\n",
		name, rate, cmp.noSamples, static_cast<int>(cmp.isIdentical()), cmp.noDifferences, cmp.firstDifference,
		cmp.differenceDB, cmp.worstDifferenceDB, cmp.snrDB);
	(void)ok; // Informational: the comparison is printed, not expected.
}

} // namespace

//-------------------------------------------------------------------------------------------
// The kernel width init() picks, and setLanes(), on every Highway target this CPU can
// run: forcing a target without 256 bit vectors (SSE4 on an AVX2 machine) covers the
// case of a CPU without 8 lane float SIMD. The first pass (target 0) is the automatic
// target selection.

TEST(SDMTrellisBlock_V2_Test, V12LanesSelection)
{
	std::vector<int64_t> targets = sdmTrellisSupportedTargets();
	targets.insert(targets.begin(), 0);

	for(int64_t target : targets)
	{
		sdmTrellisSetTarget(target);
		const bool has8 = is8LanesFloatSupported();
		const char *name = (target != 0) ? sdmTrellisTargetName(target) : "auto";
		fprintf(stdout, "TARGET %s 8 lanes %s\n", name, has8 ? "supported" : "not supported");
		{
			SDMTrellisBlock_V12 v12;
			EXPECT_EQ(v12.lanes(), 0) << name;
			EXPECT_TRUE(v12.init(c_dsdRate, c_order, c_latency, 1)) << name;
			EXPECT_EQ(v12.lanes(), has8 ? 8 : 4) << name;
		}
		{
			SDMTrellisBlock_V12 v12;
			v12.setLanes(SDMTrellisBlock_V12::e_lanes4);
			EXPECT_TRUE(v12.init(c_dsdRate, c_order, c_latency, 1)) << name;
			EXPECT_EQ(v12.lanes(), 4) << name;
		}
		{
			SDMTrellisBlock_V12 v12;
			v12.setLanes(SDMTrellisBlock_V12::e_lanes8);
			EXPECT_EQ(v12.init(c_dsdRate, c_order, c_latency, 1), has8) << name;
			EXPECT_EQ(v12.lanes(), has8 ? 8 : 0) << name;
		}
	}
	sdmTrellisSetTarget(0);
}

//-------------------------------------------------------------------------------------------
// The number of paths init() sets, and setPaths(), next to the kernel width selection:
// paths() is 0 before the first init() and the setting init() applied after it. The
// e_lanes8 cases run only on a CPU with 8 lane float SIMD (init() fails without it).

TEST(SDMTrellisBlock_V2_Test, V12PathsSelection)
{
	SDMTrellisBlock_V12 v12;
	EXPECT_EQ(v12.paths(), 0);
	ASSERT_TRUE(v12.init(c_dsdRate, c_order, c_latency, 1));
	EXPECT_EQ(v12.paths(), 32); // The default is e_pathsHigh.

	{
		SDMTrellisBlock_V12 low;
		low.setLanes(SDMTrellisBlock_V12::e_lanes4);
		low.setPaths(SDMTrellisBlock_V12::e_pathsLow);
		ASSERT_TRUE(low.init(c_dsdRate, c_order, c_latency, 1));
		EXPECT_EQ(low.paths(), 16);
	}
	{
		SDMTrellisBlock_V12 high;
		high.setLanes(SDMTrellisBlock_V12::e_lanes4);
		high.setPaths(SDMTrellisBlock_V12::e_pathsHigh);
		ASSERT_TRUE(high.init(c_dsdRate, c_order, c_latency, 1));
		EXPECT_EQ(high.paths(), 32);
	}
	if(is8LanesFloatSupported())
	{
		{
			SDMTrellisBlock_V12 low;
			low.setLanes(SDMTrellisBlock_V12::e_lanes8);
			low.setPaths(SDMTrellisBlock_V12::e_pathsLow);
			ASSERT_TRUE(low.init(c_dsdRate, c_order, c_latency, 1));
			EXPECT_EQ(low.paths(), 16);
		}
		{
			SDMTrellisBlock_V12 high;
			high.setLanes(SDMTrellisBlock_V12::e_lanes8);
			high.setPaths(SDMTrellisBlock_V12::e_pathsHigh);
			ASSERT_TRUE(high.init(c_dsdRate, c_order, c_latency, 1));
			EXPECT_EQ(high.paths(), 32);
		}
	}
}

//-------------------------------------------------------------------------------------------
// The 8 lane kernel's sorting network against std::sort: keys packed as the kernel packs
// them (distinct, the index in the six low bits, +inf padding past the survivors), then
// arbitrary values with duplicates, then the already sorted and the reversed orders.

TEST(SDMTrellisBlock_V2_Test, V12_8LaneSortNetwork)
{
	SKIP_WITHOUT_8_LANES();

	std::mt19937 rng(12345u);
	uint32_t keys[64];
	uint32_t expect[64];
	int noFailed = 0;

	for(int trial = 0; trial < 200000 && noFailed == 0; trial++)
	{
		const int mode = trial & 3;
		if(mode == 0)
		{
			const int written = static_cast<int>(rng() % 65u);
			for(int s = 0; s < 64; s++)
			{
				const uint32_t cost = (s < written) ? (rng() & 0x7f7fffffu) : 0x7f800000u;
				keys[s] = (cost & 0xFFFFFFC0u) | static_cast<uint32_t>(s);
			}
		}
		else if(mode == 1)
		{
			for(int s = 0; s < 64; s++)
			{
				keys[s] = rng();
			}
		}
		else if(mode == 2)
		{
			for(int s = 0; s < 64; s++)
			{
				keys[s] = rng() & 3u;
			}
		}
		else
		{
			for(int s = 0; s < 64; s++)
			{
				keys[s] = static_cast<uint32_t>((trial & 4) ? s : 63 - s) * 0x01000193u;
			}
		}
		std::copy(keys, keys + 64, expect);
		std::sort(expect, expect + 64);

		ASSERT_TRUE(sdmTrellisSortKeys64_8Lanes(keys));
		if(!std::equal(keys, keys + 64, expect))
		{
			noFailed++;
			ADD_FAILURE() << "sort network mismatch at trial " << trial << " mode " << mode;
		}
	}
}

//-------------------------------------------------------------------------------------------
// The 4 lane kernel's 32 key sorting network against std::sort: as V12_8LaneSortNetwork
// above, but for the Low kernel's 32 keys (packed mode: written = rng() % 33, the padding
// 0x7f800000, the slot the index). The 4 lane network runs on every CPU with 128 bit
// vectors, so the test never skips.

TEST(SDMTrellisBlock_V2_Test, V12_4LaneSortNetwork32)
{
	std::mt19937 rng(12345u);
	uint32_t keys[32];
	uint32_t expect[32];
	int noFailed = 0;

	for(int trial = 0; trial < 200000 && noFailed == 0; trial++)
	{
		const int mode = trial & 3;
		if(mode == 0)
		{
			const int written = static_cast<int>(rng() % 33u);
			for(int s = 0; s < 32; s++)
			{
				const uint32_t cost = (s < written) ? (rng() & 0x7f7fffffu) : 0x7f800000u;
				keys[s] = (cost & 0xFFFFFFC0u) | static_cast<uint32_t>(s);
			}
		}
		else if(mode == 1)
		{
			for(int s = 0; s < 32; s++)
			{
				// The network compares through the signed view, as the kernel's inline
				// E2 code does, so it sorts the keys with the top bit clear that the
				// packed keys always have.
				keys[s] = rng() & 0x7fffffffu;
			}
		}
		else if(mode == 2)
		{
			for(int s = 0; s < 32; s++)
			{
				keys[s] = rng() & 3u;
			}
		}
		else
		{
			for(int s = 0; s < 32; s++)
			{
				keys[s] = static_cast<uint32_t>((trial & 4) ? s : 31 - s) * 0x01000193u;
			}
		}
		std::copy(keys, keys + 32, expect);
		std::sort(expect, expect + 32);

		ASSERT_TRUE(sdmTrellisSortKeys32_4Lanes(keys));
		if(!std::equal(keys, keys + 32, expect))
		{
			noFailed++;
			ADD_FAILURE() << "sort network mismatch at trial " << trial << " mode " << mode;
		}
	}
}

//-------------------------------------------------------------------------------------------
// The 8 lane kernel's 32 key sorting network against std::sort: as V12_4LaneSortNetwork32
// above, but for the 8 lane Low kernel's 32 keys. The 8 lane network compares unsigned
// (the High kernel's E2 does), so mode 1 uses the full rng() value, and the test skips on
// a CPU without 8 lane float SIMD.

TEST(SDMTrellisBlock_V2_Test, V12_8LaneSortNetwork32)
{
	SKIP_WITHOUT_8_LANES();

	std::mt19937 rng(12345u);
	uint32_t keys[32];
	uint32_t expect[32];
	int noFailed = 0;

	for(int trial = 0; trial < 200000 && noFailed == 0; trial++)
	{
		const int mode = trial & 3;
		if(mode == 0)
		{
			const int written = static_cast<int>(rng() % 33u);
			for(int s = 0; s < 32; s++)
			{
				const uint32_t cost = (s < written) ? (rng() & 0x7f7fffffu) : 0x7f800000u;
				keys[s] = (cost & 0xFFFFFFC0u) | static_cast<uint32_t>(s);
			}
		}
		else if(mode == 1)
		{
			for(int s = 0; s < 32; s++)
			{
				// The 8 lane network compares through unsigned Min/Max, so it sorts the
				// full uint32 range, packed keys or not.
				keys[s] = rng();
			}
		}
		else if(mode == 2)
		{
			for(int s = 0; s < 32; s++)
			{
				keys[s] = rng() & 3u;
			}
		}
		else
		{
			for(int s = 0; s < 32; s++)
			{
				keys[s] = static_cast<uint32_t>((trial & 4) ? s : 31 - s) * 0x01000193u;
			}
		}
		std::copy(keys, keys + 32, expect);
		std::sort(expect, expect + 32);

		ASSERT_TRUE(sdmTrellisSortKeys32_8Lanes(keys));
		if(!std::equal(keys, keys + 32, expect))
		{
			noFailed++;
			ADD_FAILURE() << "sort network mismatch at trial " << trial << " mode " << mode;
		}
	}
}

//-------------------------------------------------------------------------------------------
// Correctness gate (the filter SDMTrellisBlock_V2_Test.*Match* selects these). Same signal,
// order 8 and latency 31 as SDMTrellisBlockTest.cxx; the same audio length at every rate.

// The V12 gates (iteration 11), 4 lane kernel.

TEST(SDMTrellisBlock_V2_Test, V12_4LaneMatchesSDMTrellisDSD64)
{
	gateVsSDMTrellisV12(SDMTrellisBlock_V12::e_lanes4, c_dsdRate, 1 << 20);
}

TEST(SDMTrellisBlock_V2_Test, V12_4LaneMatchesSDMTrellisDSD128)
{
	gateVsSDMTrellisV12(SDMTrellisBlock_V12::e_lanes4, 128, 1 << 21);
}

TEST(SDMTrellisBlock_V2_Test, V12_4LaneMatchesSDMTrellisDSD256)
{
	gateVsSDMTrellisV12(SDMTrellisBlock_V12::e_lanes4, 256, 1 << 22);
}

TEST(SDMTrellisBlock_V2_Test, V12_4LaneBlockMatchesSDMTrellisBlockDSD64)
{
	gateVsSDMTrellisBlockV12(SDMTrellisBlock_V12::e_lanes4, c_dsdRate, 1 << 20);
}

TEST(SDMTrellisBlock_V2_Test, V12_4LaneBlockMatchesSDMTrellisBlockDSD128)
{
	gateVsSDMTrellisBlockV12(SDMTrellisBlock_V12::e_lanes4, 128, 1 << 21);
}

TEST(SDMTrellisBlock_V2_Test, V12_4LaneBlockMatchesSDMTrellisBlockDSD256)
{
	gateVsSDMTrellisBlockV12(SDMTrellisBlock_V12::e_lanes4, 256, 1 << 22);
}

// The V12 gates, 8 lane kernel. Skipped on a CPU without 8 lane float SIMD.

TEST(SDMTrellisBlock_V2_Test, V12_8LaneMatchesSDMTrellisDSD64)
{
	SKIP_WITHOUT_8_LANES();
	gateVsSDMTrellisV12(SDMTrellisBlock_V12::e_lanes8, c_dsdRate, 1 << 20);
}

TEST(SDMTrellisBlock_V2_Test, V12_8LaneMatchesSDMTrellisDSD128)
{
	SKIP_WITHOUT_8_LANES();
	gateVsSDMTrellisV12(SDMTrellisBlock_V12::e_lanes8, 128, 1 << 21);
}

TEST(SDMTrellisBlock_V2_Test, V12_8LaneMatchesSDMTrellisDSD256)
{
	SKIP_WITHOUT_8_LANES();
	gateVsSDMTrellisV12(SDMTrellisBlock_V12::e_lanes8, 256, 1 << 22);
}

TEST(SDMTrellisBlock_V2_Test, V12_8LaneBlockMatchesSDMTrellisBlockDSD64)
{
	SKIP_WITHOUT_8_LANES();
	gateVsSDMTrellisBlockV12(SDMTrellisBlock_V12::e_lanes8, c_dsdRate, 1 << 20);
}

TEST(SDMTrellisBlock_V2_Test, V12_8LaneBlockMatchesSDMTrellisBlockDSD128)
{
	SKIP_WITHOUT_8_LANES();
	gateVsSDMTrellisBlockV12(SDMTrellisBlock_V12::e_lanes8, 128, 1 << 21);
}

TEST(SDMTrellisBlock_V2_Test, V12_8LaneBlockMatchesSDMTrellisBlockDSD256)
{
	SKIP_WITHOUT_8_LANES();
	gateVsSDMTrellisBlockV12(SDMTrellisBlock_V12::e_lanes8, 256, 1 << 22);
}

//-------------------------------------------------------------------------------------------
// The Paths16 gates (step 1 of SDMTrellisBlock_SIMD_Paths.md): V12 with e_pathsLow
// against the Low references. In step 1 V12 Low runs the base scalar step with 16
// paths, the reference's own step, so the 4 lane gates must pass identical=1. The 8
// lane tests are skipped on a CPU without 8 lane float SIMD.

TEST(SDMTrellisBlock_V2_Test, V12_4LanePaths16MatchesSDMTrellisDSD64)
{
	gateVsSDMTrellisV12Paths16(SDMTrellisBlock_V12::e_lanes4, c_dsdRate, 1 << 20);
}

TEST(SDMTrellisBlock_V2_Test, V12_4LanePaths16MatchesSDMTrellisDSD128)
{
	gateVsSDMTrellisV12Paths16(SDMTrellisBlock_V12::e_lanes4, 128, 1 << 21);
}

TEST(SDMTrellisBlock_V2_Test, V12_4LanePaths16MatchesSDMTrellisDSD256)
{
	gateVsSDMTrellisV12Paths16(SDMTrellisBlock_V12::e_lanes4, 256, 1 << 22);
}

TEST(SDMTrellisBlock_V2_Test, V12_4LanePaths16BlockMatchesSDMTrellisBlockDSD64)
{
	gateVsSDMTrellisBlockV12Paths16(SDMTrellisBlock_V12::e_lanes4, c_dsdRate, 1 << 20);
}

TEST(SDMTrellisBlock_V2_Test, V12_4LanePaths16BlockMatchesSDMTrellisBlockDSD128)
{
	gateVsSDMTrellisBlockV12Paths16(SDMTrellisBlock_V12::e_lanes4, 128, 1 << 21);
}

TEST(SDMTrellisBlock_V2_Test, V12_4LanePaths16BlockMatchesSDMTrellisBlockDSD256)
{
	gateVsSDMTrellisBlockV12Paths16(SDMTrellisBlock_V12::e_lanes4, 256, 1 << 22);
}

TEST(SDMTrellisBlock_V2_Test, V12_8LanePaths16MatchesSDMTrellisDSD64)
{
	SKIP_WITHOUT_8_LANES();
	gateVsSDMTrellisV12Paths16(SDMTrellisBlock_V12::e_lanes8, c_dsdRate, 1 << 20);
}

TEST(SDMTrellisBlock_V2_Test, V12_8LanePaths16MatchesSDMTrellisDSD128)
{
	SKIP_WITHOUT_8_LANES();
	gateVsSDMTrellisV12Paths16(SDMTrellisBlock_V12::e_lanes8, 128, 1 << 21);
}

TEST(SDMTrellisBlock_V2_Test, V12_8LanePaths16MatchesSDMTrellisDSD256)
{
	SKIP_WITHOUT_8_LANES();
	gateVsSDMTrellisV12Paths16(SDMTrellisBlock_V12::e_lanes8, 256, 1 << 22);
}

TEST(SDMTrellisBlock_V2_Test, V12_8LanePaths16BlockMatchesSDMTrellisBlockDSD64)
{
	SKIP_WITHOUT_8_LANES();
	gateVsSDMTrellisBlockV12Paths16(SDMTrellisBlock_V12::e_lanes8, c_dsdRate, 1 << 20);
}

TEST(SDMTrellisBlock_V2_Test, V12_8LanePaths16BlockMatchesSDMTrellisBlockDSD128)
{
	SKIP_WITHOUT_8_LANES();
	gateVsSDMTrellisBlockV12Paths16(SDMTrellisBlock_V12::e_lanes8, 128, 1 << 21);
}

TEST(SDMTrellisBlock_V2_Test, V12_8LanePaths16BlockMatchesSDMTrellisBlockDSD256)
{
	SKIP_WITHOUT_8_LANES();
	gateVsSDMTrellisBlockV12Paths16(SDMTrellisBlock_V12::e_lanes8, 256, 1 << 22);
}

//-------------------------------------------------------------------------------------------
// Informational (step 1): V12 4 lane Low against V12 4 lane High, one thread, at every
// gate length. Prints MATCH lines without expectations: how far Low's output is from
// High's.

TEST(SDMTrellisBlock_V2_Test, V12_PathsLowVsHighReport)
{
	reportV12LowVsHigh4Lane(c_dsdRate, 1 << 20);
	reportV12LowVsHigh4Lane(128, 1 << 21);
	reportV12LowVsHigh4Lane(256, 1 << 22);
}

// The 8 lane kernel against the 4 lane kernel, one block and four blocks.

TEST(SDMTrellisBlock_V2_Test, V12_8LaneMatchesV12_4LaneDSD64)
{
	SKIP_WITHOUT_8_LANES();
	gateV12Lanes8VsLanes4(c_dsdRate, 1 << 20, 1);
}

TEST(SDMTrellisBlock_V2_Test, V12_8LaneBlockMatchesV12_4LaneBlockDSD64)
{
	SKIP_WITHOUT_8_LANES();
	gateV12Lanes8VsLanes4(c_dsdRate, 1 << 20, 4);
}

//-------------------------------------------------------------------------------------------
// Speed benchmarks. DSD64, the correctness-test signal, c_benchmarkSampleCount samples in
// c_benchmarkNoCalls process() calls. Primary noThreads = 1, secondary noThreads = 4. One
// warm-up run that is not counted, then 5 runs; the best (shortest) time is reported.

namespace
{

// lanes sets the kernel width of a SDMTrellisBlock_V12 (4 or 8) and paths the number of
// paths kept (Low or High); both are ignored for the other modulators.

template <typename Mod> void runSpeedBench(const char *version, int lanes = 0,
	SDMTrellisBlock_V12::Paths paths = SDMTrellisBlock_V12::e_pathsHigh)
{
	// The Highway target name, once per speed test.
	const std::vector<int64_t> targets = sdmTrellisSupportedTargets();
	if(!targets.empty())
	{
		fprintf(stdout, "TARGET %s\n", sdmTrellisTargetName(targets.front()));
	}

	const std::vector<float> x = benchmarkSignal();
	std::vector<uint8_t> dsd(x.size() / 8, 0);

	for(int threads : { 1, 4 })
	{
		Mod mod;
		if constexpr (std::is_same<Mod, SDMTrellisBlock_V12>::value)
		{
			mod.setLanes((lanes == 8) ? SDMTrellisBlock_V12::e_lanes8 : SDMTrellisBlock_V12::e_lanes4);
			mod.setPaths(paths);
		}
		ASSERT_TRUE(mod.init(c_dsdRate, c_order, c_latency, threads));
		const int expectedBlocks = (threads == 4) ? 4 : 1;
		if(threads == 4)
		{
			// Every call must be long enough to fill all four blocks.
			EXPECT_GE(c_benchmarkSampleCount / c_benchmarkNoCalls, 4 * mod.minBlockLength());
		}

		// One warm-up run that is not counted.
		modulatePacked(mod, x, c_benchmarkNoCalls, expectedBlocks);

		double best = (std::numeric_limits<double>::max)();
		for(int r = 0; r < 5; r++)
		{
			const auto t0 = std::chrono::steady_clock::now();
			modulatePacked(mod, x, c_benchmarkNoCalls, expectedBlocks);
			const double s = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
			best = (std::min)(best, s);
		}
		fprintf(stdout, "BENCH version=%s threads=%d dsd_per_sec=%.0f\n", version, threads,
			static_cast<double>(c_benchmarkSampleCount) / best);
	}
}

} // namespace

TEST(SDMTrellisBlock_V2_Test, speed_Baseline)
{
	runSpeedBench<SDMTrellisBlock<float>>("Baseline");
}

TEST(SDMTrellisBlock_V2_Test, speed_V12_4Lane)
{
	runSpeedBench<SDMTrellisBlock_V12>("V12_4Lane", 4);
}

TEST(SDMTrellisBlock_V2_Test, speed_V12_8Lane)
{
	SKIP_WITHOUT_8_LANES();
	runSpeedBench<SDMTrellisBlock_V12>("V12_8Lane", 8);
}

TEST(SDMTrellisBlock_V2_Test, speed_V12_4Lane_Low)
{
	runSpeedBench<SDMTrellisBlock_V12>("V12_4Lane_Low", 4, SDMTrellisBlock_V12::e_pathsLow);
}

TEST(SDMTrellisBlock_V2_Test, speed_V12_8Lane_Low)
{
	SKIP_WITHOUT_8_LANES();
	runSpeedBench<SDMTrellisBlock_V12>("V12_8Lane_Low", 8, SDMTrellisBlock_V12::e_pathsLow);
}