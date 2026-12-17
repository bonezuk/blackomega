//-------------------------------------------------------------------------------------------
// All tests for the SDMTrellisBlock version campaign (SDMTrellisBlock_V2_SPEC.md): the
// correctness gates, the step / splice split measurement and the speed benchmarks of every
// version, in the one suite SDMTrellisBlock_V2_Test.

#include "gtest/gtest.h"

#include <chrono>
#include <cmath>
#include <cstdio>
#include <limits>
#include <vector>

#include "engine/inc/SDMTrellis.h"
#include "engine/inc/SDMTrellisBlock.h"
#include "engine/inc/SDMTrellisBlock_V8.h"
#include "engine/inc/SDMTrellisBlock_V10.h"
#include "engine/inc/SDMTrellisBlock_V11.h"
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

// Gate a / gate b for V8 (iteration 7), mirrors of the V5 gates above.

void gateVsSDMTrellisV8(int rate, int N)
{
	std::vector<float> x = generateTones(N, { { 1000.0, 0.5 } }, rate);

	SDMTrellis<float> ref;
	ASSERT_TRUE(ref.init(rate, c_order, c_latency));
	SDMTrellisBlock_V8 v8;
	ASSERT_TRUE(v8.init(rate, c_order, c_latency, 1));

	const std::vector<uint8_t> refBits = modulatePacked(ref, x, c_benchmarkNoCalls);
	const std::vector<uint8_t> v8Bits = modulatePacked(v8, x, c_benchmarkNoCalls);

	char name[64];
	snprintf(name, sizeof(name), "V8 vs SDMTrellis DSD%d", rate);
	compareGate(name, refBits, v8Bits, N, rate);
}

void gateVsSDMTrellisBlockV8(int rate, int N)
{
	std::vector<float> x = generateTones(N, { { 1000.0, 0.5 } }, rate);

	SDMTrellisBlock<float> ref;
	ASSERT_TRUE(ref.init(rate, c_order, c_latency, 4));
	SDMTrellisBlock_V8 v8;
	ASSERT_TRUE(v8.init(rate, c_order, c_latency, 4));
	EXPECT_GE(N / c_benchmarkNoCalls, 4 * v8.minBlockLength());

	const std::vector<uint8_t> refBits = modulatePacked(ref, x, c_benchmarkNoCalls, 4);
	const std::vector<uint8_t> v8Bits = modulatePacked(v8, x, c_benchmarkNoCalls, 4);

	char name[64];
	snprintf(name, sizeof(name), "V8 vs SDMTrellisBlock DSD%d", rate);
	compareGate(name, refBits, v8Bits, N, rate);
}

// Gate a / gate b for V10 (iteration 9), mirrors of the V8 gates above. V10 tags the hash
// marks with a generation instead of resetting the table, so the kept set is the same and
// the gates should report the same figures as the V8 gates (bit-identical to each other).

void gateVsSDMTrellisV10(int rate, int N)
{
	std::vector<float> x = generateTones(N, { { 1000.0, 0.5 } }, rate);

	SDMTrellis<float> ref;
	ASSERT_TRUE(ref.init(rate, c_order, c_latency));
	SDMTrellisBlock_V10 v10;
	ASSERT_TRUE(v10.init(rate, c_order, c_latency, 1));

	const std::vector<uint8_t> refBits = modulatePacked(ref, x, c_benchmarkNoCalls);
	const std::vector<uint8_t> v10Bits = modulatePacked(v10, x, c_benchmarkNoCalls);

	char name[64];
	snprintf(name, sizeof(name), "V10 vs SDMTrellis DSD%d", rate);
	compareGate(name, refBits, v10Bits, N, rate);
}

void gateVsSDMTrellisBlockV10(int rate, int N)
{
	std::vector<float> x = generateTones(N, { { 1000.0, 0.5 } }, rate);

	SDMTrellisBlock<float> ref;
	ASSERT_TRUE(ref.init(rate, c_order, c_latency, 4));
	SDMTrellisBlock_V10 v10;
	ASSERT_TRUE(v10.init(rate, c_order, c_latency, 4));
	EXPECT_GE(N / c_benchmarkNoCalls, 4 * v10.minBlockLength());

	const std::vector<uint8_t> refBits = modulatePacked(ref, x, c_benchmarkNoCalls, 4);
	const std::vector<uint8_t> v10Bits = modulatePacked(v10, x, c_benchmarkNoCalls, 4);

	char name[64];
	snprintf(name, sizeof(name), "V10 vs SDMTrellisBlock DSD%d", rate);
	compareGate(name, refBits, v10Bits, N, rate);
}

// Gate a / gate b for V11 (iteration 10), mirrors of the V10 gates above. V11 fuses the
// base's copyStates into the kernel's walk; the kept set, the values and their positions
// are unchanged, so the gates should report the same figures as the V10 gates.

void gateVsSDMTrellisV11(int rate, int N)
{
	std::vector<float> x = generateTones(N, { { 1000.0, 0.5 } }, rate);

	SDMTrellis<float> ref;
	ASSERT_TRUE(ref.init(rate, c_order, c_latency));
	SDMTrellisBlock_V11 v11;
	ASSERT_TRUE(v11.init(rate, c_order, c_latency, 1));

	const std::vector<uint8_t> refBits = modulatePacked(ref, x, c_benchmarkNoCalls);
	const std::vector<uint8_t> v11Bits = modulatePacked(v11, x, c_benchmarkNoCalls);

	char name[64];
	snprintf(name, sizeof(name), "V11 vs SDMTrellis DSD%d", rate);
	compareGate(name, refBits, v11Bits, N, rate);
}

void gateVsSDMTrellisBlockV11(int rate, int N)
{
	std::vector<float> x = generateTones(N, { { 1000.0, 0.5 } }, rate);

	SDMTrellisBlock<float> ref;
	ASSERT_TRUE(ref.init(rate, c_order, c_latency, 4));
	SDMTrellisBlock_V11 v11;
	ASSERT_TRUE(v11.init(rate, c_order, c_latency, 4));
	EXPECT_GE(N / c_benchmarkNoCalls, 4 * v11.minBlockLength());

	const std::vector<uint8_t> refBits = modulatePacked(ref, x, c_benchmarkNoCalls, 4);
	const std::vector<uint8_t> v11Bits = modulatePacked(v11, x, c_benchmarkNoCalls, 4);

	char name[64];
	snprintf(name, sizeof(name), "V11 vs SDMTrellisBlock DSD%d", rate);
	compareGate(name, refBits, v11Bits, N, rate);
}

// Gate a / gate b for V12 (iteration 11), mirrors of the V11 gates above. V12 compares
// the network's intra keys through a signed BitCast view; the ordering is unchanged
// (every key is below 0x80000000), so the gates should report the same figures as the
// V11 gates.

void gateVsSDMTrellisV12(int rate, int N)
{
	std::vector<float> x = generateTones(N, { { 1000.0, 0.5 } }, rate);

	SDMTrellis<float> ref;
	ASSERT_TRUE(ref.init(rate, c_order, c_latency));
	SDMTrellisBlock_V12 v12;
	ASSERT_TRUE(v12.init(rate, c_order, c_latency, 1));

	const std::vector<uint8_t> refBits = modulatePacked(ref, x, c_benchmarkNoCalls);
	const std::vector<uint8_t> v12Bits = modulatePacked(v12, x, c_benchmarkNoCalls);

	char name[64];
	snprintf(name, sizeof(name), "V12 vs SDMTrellis DSD%d", rate);
	compareGate(name, refBits, v12Bits, N, rate);
}

void gateVsSDMTrellisBlockV12(int rate, int N)
{
	std::vector<float> x = generateTones(N, { { 1000.0, 0.5 } }, rate);

	SDMTrellisBlock<float> ref;
	ASSERT_TRUE(ref.init(rate, c_order, c_latency, 4));
	SDMTrellisBlock_V12 v12;
	ASSERT_TRUE(v12.init(rate, c_order, c_latency, 4));
	EXPECT_GE(N / c_benchmarkNoCalls, 4 * v12.minBlockLength());

	const std::vector<uint8_t> refBits = modulatePacked(ref, x, c_benchmarkNoCalls, 4);
	const std::vector<uint8_t> v12Bits = modulatePacked(v12, x, c_benchmarkNoCalls, 4);

	char name[64];
	snprintf(name, sizeof(name), "V12 vs SDMTrellisBlock DSD%d", rate);
	compareGate(name, refBits, v12Bits, N, rate);
}

} // namespace

//-------------------------------------------------------------------------------------------
// Correctness gate (the filter SDMTrellisBlock_V2_Test.*Match* selects these). Same signal,
// order 8 and latency 31 as SDMTrellisBlockTest.cxx; the same audio length at every rate.

// The V8 gates (iteration 7), same mirrors of the V5 gates. V8 drops V5's same-bucket
// fixup, so the gates check the threshold, not bit-identity.

TEST(SDMTrellisBlock_V2_Test, V8MatchesSDMTrellisDSD64)
{
	gateVsSDMTrellisV8(c_dsdRate, 1 << 20);
}

TEST(SDMTrellisBlock_V2_Test, V8MatchesSDMTrellisDSD128)
{
	gateVsSDMTrellisV8(128, 1 << 21);
}

TEST(SDMTrellisBlock_V2_Test, V8MatchesSDMTrellisDSD256)
{
	gateVsSDMTrellisV8(256, 1 << 22);
}

TEST(SDMTrellisBlock_V2_Test, V8BlockMatchesSDMTrellisBlockDSD64)
{
	gateVsSDMTrellisBlockV8(c_dsdRate, 1 << 20);
}

TEST(SDMTrellisBlock_V2_Test, V8BlockMatchesSDMTrellisBlockDSD128)
{
	gateVsSDMTrellisBlockV8(128, 1 << 21);
}

TEST(SDMTrellisBlock_V2_Test, V8BlockMatchesSDMTrellisBlockDSD256)
{
	gateVsSDMTrellisBlockV8(256, 1 << 22);
}

// The V10 gates (iteration 9), same mirrors of the V8 gates. V10 tags the hash marks
// with a generation instead of resetting the table, so the kept set is the same and the
// figures should equal the V8 gates'.

TEST(SDMTrellisBlock_V2_Test, V10MatchesSDMTrellisDSD64)
{
	gateVsSDMTrellisV10(c_dsdRate, 1 << 20);
}

TEST(SDMTrellisBlock_V2_Test, V10MatchesSDMTrellisDSD128)
{
	gateVsSDMTrellisV10(128, 1 << 21);
}

TEST(SDMTrellisBlock_V2_Test, V10MatchesSDMTrellisDSD256)
{
	gateVsSDMTrellisV10(256, 1 << 22);
}

TEST(SDMTrellisBlock_V2_Test, V10BlockMatchesSDMTrellisBlockDSD64)
{
	gateVsSDMTrellisBlockV10(c_dsdRate, 1 << 20);
}

TEST(SDMTrellisBlock_V2_Test, V10BlockMatchesSDMTrellisBlockDSD128)
{
	gateVsSDMTrellisBlockV10(128, 1 << 21);
}

TEST(SDMTrellisBlock_V2_Test, V10BlockMatchesSDMTrellisBlockDSD256)
{
	gateVsSDMTrellisBlockV10(256, 1 << 22);
}

// The V11 gates (iteration 10), same mirrors of the V10 gates. V11 fuses the base's
// copyStates into the walk: the output is bit-identical, figures should equal the
// V10 gates'.

TEST(SDMTrellisBlock_V2_Test, V11MatchesSDMTrellisDSD64)
{
	gateVsSDMTrellisV11(c_dsdRate, 1 << 20);
}

TEST(SDMTrellisBlock_V2_Test, V11MatchesSDMTrellisDSD128)
{
	gateVsSDMTrellisV11(128, 1 << 21);
}

TEST(SDMTrellisBlock_V2_Test, V11MatchesSDMTrellisDSD256)
{
	gateVsSDMTrellisV11(256, 1 << 22);
}

TEST(SDMTrellisBlock_V2_Test, V11BlockMatchesSDMTrellisBlockDSD64)
{
	gateVsSDMTrellisBlockV11(c_dsdRate, 1 << 20);
}

TEST(SDMTrellisBlock_V2_Test, V11BlockMatchesSDMTrellisBlockDSD128)
{
	gateVsSDMTrellisBlockV11(128, 1 << 21);
}

TEST(SDMTrellisBlock_V2_Test, V11BlockMatchesSDMTrellisBlockDSD256)
{
	gateVsSDMTrellisBlockV11(256, 1 << 22);
}

// The V12 gates (iteration 11), same mirrors of the V11 gates. V12 compares the
// network's intra keys through a signed BitCast view; the output is bit-identical,
// figures should equal the V11 gates'.

TEST(SDMTrellisBlock_V2_Test, V12MatchesSDMTrellisDSD64)
{
	gateVsSDMTrellisV12(c_dsdRate, 1 << 20);
}

TEST(SDMTrellisBlock_V2_Test, V12MatchesSDMTrellisDSD128)
{
	gateVsSDMTrellisV12(128, 1 << 21);
}

TEST(SDMTrellisBlock_V2_Test, V12MatchesSDMTrellisDSD256)
{
	gateVsSDMTrellisV12(256, 1 << 22);
}

TEST(SDMTrellisBlock_V2_Test, V12BlockMatchesSDMTrellisBlockDSD64)
{
	gateVsSDMTrellisBlockV12(c_dsdRate, 1 << 20);
}

TEST(SDMTrellisBlock_V2_Test, V12BlockMatchesSDMTrellisBlockDSD128)
{
	gateVsSDMTrellisBlockV12(128, 1 << 21);
}

TEST(SDMTrellisBlock_V2_Test, V12BlockMatchesSDMTrellisBlockDSD256)
{
	gateVsSDMTrellisBlockV12(256, 1 << 22);
}

//-------------------------------------------------------------------------------------------
// Speed benchmarks. DSD64, the correctness-test signal, c_benchmarkSampleCount samples in
// c_benchmarkNoCalls process() calls. Primary noThreads = 1, secondary noThreads = 4. One
// warm-up run that is not counted, then 5 runs; the best (shortest) time is reported.

namespace
{

template <typename Mod> void runSpeedBench(const char *version)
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

TEST(SDMTrellisBlock_V2_Test, speed_V8)
{
	runSpeedBench<SDMTrellisBlock_V8>("V8");
}

TEST(SDMTrellisBlock_V2_Test, speed_V10)
{
	runSpeedBench<SDMTrellisBlock_V10>("V10");
}

TEST(SDMTrellisBlock_V2_Test, speed_V11)
{
	runSpeedBench<SDMTrellisBlock_V11>("V11");
}

TEST(SDMTrellisBlock_V2_Test, speed_V12)
{
	runSpeedBench<SDMTrellisBlock_V12>("V12");
}