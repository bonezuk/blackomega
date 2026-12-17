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
#include "engine/inc/SDMTrellisBlock_V2.h"
#include "engine/inc/SDMTrellisBlock_V4.h"
#include "engine/inc/SDMTrellisBlock_V5.h"
#include "engine/inc/SDMTrellisBlock_V8.h"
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
// Gate a: V2 with noThreads = 1 against SDMTrellis<float> (sequential).

void gateVsSDMTrellis(int rate, int N)
{
	std::vector<float> x = generateTones(N, { { 1000.0, 0.5 } }, rate);

	SDMTrellis<float> ref;
	ASSERT_TRUE(ref.init(rate, c_order, c_latency));
	SDMTrellisBlock_V2 v2;
	ASSERT_TRUE(v2.init(rate, c_order, c_latency, 1));

	const std::vector<uint8_t> refBits = modulatePacked(ref, x, c_benchmarkNoCalls);
	const std::vector<uint8_t> v2Bits = modulatePacked(v2, x, c_benchmarkNoCalls);

	char name[64];
	snprintf(name, sizeof(name), "V2 vs SDMTrellis DSD%d", rate);
	compareGate(name, refBits, v2Bits, N, rate);
}

//-------------------------------------------------------------------------------------------
// Gate b: V2 with noThreads = 4 against SDMTrellisBlock<float> with noThreads = 4. Both
// split every call into the same four blocks; every call is long enough to fill them.

void gateVsSDMTrellisBlock(int rate, int N)
{
	std::vector<float> x = generateTones(N, { { 1000.0, 0.5 } }, rate);

	SDMTrellisBlock<float> ref;
	ASSERT_TRUE(ref.init(rate, c_order, c_latency, 4));
	SDMTrellisBlock_V2 v2;
	ASSERT_TRUE(v2.init(rate, c_order, c_latency, 4));
	EXPECT_GE(N / c_benchmarkNoCalls, 4 * v2.minBlockLength());

	const std::vector<uint8_t> refBits = modulatePacked(ref, x, c_benchmarkNoCalls, 4);
	const std::vector<uint8_t> v2Bits = modulatePacked(v2, x, c_benchmarkNoCalls, 4);

	char name[64];
	snprintf(name, sizeof(name), "V2 vs SDMTrellisBlock DSD%d", rate);
	compareGate(name, refBits, v2Bits, N, rate);
}

 //-------------------------------------------------------------------------------------------

 //-------------------------------------------------------------------------------------------
// Gate a / gate b for V4 (iteration 3), mirrors of the V3 gates above.

void gateVsSDMTrellisV4(int rate, int N)
{
	std::vector<float> x = generateTones(N, { { 1000.0, 0.5 } }, rate);

	SDMTrellis<float> ref;
	ASSERT_TRUE(ref.init(rate, c_order, c_latency));
	SDMTrellisBlock_V4 v4;
	ASSERT_TRUE(v4.init(rate, c_order, c_latency, 1));

	const std::vector<uint8_t> refBits = modulatePacked(ref, x, c_benchmarkNoCalls);
	const std::vector<uint8_t> v4Bits = modulatePacked(v4, x, c_benchmarkNoCalls);

	char name[64];
	snprintf(name, sizeof(name), "V4 vs SDMTrellis DSD%d", rate);
	compareGate(name, refBits, v4Bits, N, rate);
}

void gateVsSDMTrellisBlockV4(int rate, int N)
{
	std::vector<float> x = generateTones(N, { { 1000.0, 0.5 } }, rate);

	SDMTrellisBlock<float> ref;
	ASSERT_TRUE(ref.init(rate, c_order, c_latency, 4));
	SDMTrellisBlock_V4 v4;
	ASSERT_TRUE(v4.init(rate, c_order, c_latency, 4));
	EXPECT_GE(N / c_benchmarkNoCalls, 4 * v4.minBlockLength());

	const std::vector<uint8_t> refBits = modulatePacked(ref, x, c_benchmarkNoCalls, 4);
	const std::vector<uint8_t> v4Bits = modulatePacked(v4, x, c_benchmarkNoCalls, 4);

	char name[64];
	snprintf(name, sizeof(name), "V4 vs SDMTrellisBlock DSD%d", rate);
	compareGate(name, refBits, v4Bits, N, rate);
}

  //-------------------------------------------------------------------------------------------
// Gate a / gate b for V5 (iteration 4), mirrors of the V4 gates above.

void gateVsSDMTrellisV5(int rate, int N)
{
	std::vector<float> x = generateTones(N, { { 1000.0, 0.5 } }, rate);

	SDMTrellis<float> ref;
	ASSERT_TRUE(ref.init(rate, c_order, c_latency));
	SDMTrellisBlock_V5 v5;
	ASSERT_TRUE(v5.init(rate, c_order, c_latency, 1));

	const std::vector<uint8_t> refBits = modulatePacked(ref, x, c_benchmarkNoCalls);
	const std::vector<uint8_t> v5Bits = modulatePacked(v5, x, c_benchmarkNoCalls);

	char name[64];
	snprintf(name, sizeof(name), "V5 vs SDMTrellis DSD%d", rate);
	compareGate(name, refBits, v5Bits, N, rate);
}

void gateVsSDMTrellisBlockV5(int rate, int N)
{
	std::vector<float> x = generateTones(N, { { 1000.0, 0.5 } }, rate);

	SDMTrellisBlock<float> ref;
	ASSERT_TRUE(ref.init(rate, c_order, c_latency, 4));
	SDMTrellisBlock_V5 v5;
	ASSERT_TRUE(v5.init(rate, c_order, c_latency, 4));
	EXPECT_GE(N / c_benchmarkNoCalls, 4 * v5.minBlockLength());

	const std::vector<uint8_t> refBits = modulatePacked(ref, x, c_benchmarkNoCalls, 4);
	const std::vector<uint8_t> v5Bits = modulatePacked(v5, x, c_benchmarkNoCalls, 4);

	char name[64];
	snprintf(name, sizeof(name), "V5 vs SDMTrellisBlock DSD%d", rate);
	compareGate(name, refBits, v5Bits, N, rate);
}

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

} // namespace

//-------------------------------------------------------------------------------------------
// Correctness gate (the filter SDMTrellisBlock_V2_Test.*Match* selects these). Same signal,
// order 8 and latency 31 as SDMTrellisBlockTest.cxx; the same audio length at every rate.

TEST(SDMTrellisBlock_V2_Test, V2MatchesSDMTrellisDSD64)
{
	gateVsSDMTrellis(c_dsdRate, 1 << 20);
}

TEST(SDMTrellisBlock_V2_Test, V2MatchesSDMTrellisDSD128)
{
	gateVsSDMTrellis(128, 1 << 21);
}

TEST(SDMTrellisBlock_V2_Test, V2MatchesSDMTrellisDSD256)
{
	gateVsSDMTrellis(256, 1 << 22);
}

TEST(SDMTrellisBlock_V2_Test, V2BlockMatchesSDMTrellisBlockDSD64)
{
	gateVsSDMTrellisBlock(c_dsdRate, 1 << 20);
}

TEST(SDMTrellisBlock_V2_Test, V2BlockMatchesSDMTrellisBlockDSD128)
{
	gateVsSDMTrellisBlock(128, 1 << 21);
}

TEST(SDMTrellisBlock_V2_Test, V2BlockMatchesSDMTrellisBlockDSD256)
{
	gateVsSDMTrellisBlock(256, 1 << 22);
}

//-------------------------------------------------------------------------------------------
// The V4 gates (iteration 3), same mirrors of the V3 gates.

TEST(SDMTrellisBlock_V2_Test, V4MatchesSDMTrellisDSD64)
{
	gateVsSDMTrellisV4(c_dsdRate, 1 << 20);
}

TEST(SDMTrellisBlock_V2_Test, V4MatchesSDMTrellisDSD128)
{
	gateVsSDMTrellisV4(128, 1 << 21);
}

TEST(SDMTrellisBlock_V2_Test, V4MatchesSDMTrellisDSD256)
{
	gateVsSDMTrellisV4(256, 1 << 22);
}

TEST(SDMTrellisBlock_V2_Test, V4BlockMatchesSDMTrellisBlockDSD64)
{
	gateVsSDMTrellisBlockV4(c_dsdRate, 1 << 20);
}

TEST(SDMTrellisBlock_V2_Test, V4BlockMatchesSDMTrellisBlockDSD128)
{
	gateVsSDMTrellisBlockV4(128, 1 << 21);
}

TEST(SDMTrellisBlock_V2_Test, V4BlockMatchesSDMTrellisBlockDSD256)
{
	gateVsSDMTrellisBlockV4(256, 1 << 22);
}

 //-------------------------------------------------------------------------------------------
// The V5 gates (iteration 4), same mirrors of the V4 gates.

TEST(SDMTrellisBlock_V2_Test, V5MatchesSDMTrellisDSD64)
{
	gateVsSDMTrellisV5(c_dsdRate, 1 << 20);
}

TEST(SDMTrellisBlock_V2_Test, V5MatchesSDMTrellisDSD128)
{
	gateVsSDMTrellisV5(128, 1 << 21);
}

TEST(SDMTrellisBlock_V2_Test, V5MatchesSDMTrellisDSD256)
{
	gateVsSDMTrellisV5(256, 1 << 22);
}

TEST(SDMTrellisBlock_V2_Test, V5BlockMatchesSDMTrellisBlockDSD64)
{
	gateVsSDMTrellisBlockV5(c_dsdRate, 1 << 20);
}

TEST(SDMTrellisBlock_V2_Test, V5BlockMatchesSDMTrellisBlockDSD128)
{
	gateVsSDMTrellisBlockV5(128, 1 << 21);
}

TEST(SDMTrellisBlock_V2_Test, V5BlockMatchesSDMTrellisBlockDSD256)
{
	gateVsSDMTrellisBlockV5(256, 1 << 22);
}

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

//-------------------------------------------------------------------------------------------
// The step / splice-search split (iteration 1 measurement, before optimising either part).
// The splice search and the pack cost the same for every version: findSplice scans the
// fixed overlap ranges of the block structure whatever the bits are, and pack copies the
// same byte ranges. So time both once on a timing subclass of the base block and take
// V2's step part as V2's total minus those two. Measured at noThreads = 4: at noThreads = 1
// a call is a single block and there is no splice search at all.

namespace
{

class TimedBase : public SDMTrellisBlock<float>
{
	public:
		double spliceSeconds = 0.0;
		double packSeconds = 0.0;

	protected:
		void runFindSplice() override
		{
			const auto t0 = std::chrono::steady_clock::now();
			SDMTrellisBlock<float>::runFindSplice();
			spliceSeconds += std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
		}

		void pack(int N, uint8_t *dsd, int noDSDBytes, bool isLSB) override
		{
			const auto t0 = std::chrono::steady_clock::now();
			SDMTrellisBlock<float>::pack(N, dsd, noDSDBytes, isLSB);
			packSeconds += std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
		}
};

} // namespace

TEST(SDMTrellisBlock_V2_Test, stepSpliceSplit)
{
	const std::vector<float> x = benchmarkSignal();
	std::vector<uint8_t> dsd(x.size() / 8, 0);

	TimedBase base;
	ASSERT_TRUE(base.init(c_dsdRate, c_order, c_latency, 4));
	EXPECT_EQ(base.process(x.data(), static_cast<int>(x.size()), dsd.data(), static_cast<int>(dsd.size()), false),
		static_cast<int>(dsd.size()));
	EXPECT_EQ(base.lastNoBlocks(), 4);
	const double overhead = base.spliceSeconds + base.packSeconds;

	SDMTrellisBlock_V2 v2;
	ASSERT_TRUE(v2.init(c_dsdRate, c_order, c_latency, 4));
	const auto t0 = std::chrono::steady_clock::now();
	EXPECT_EQ(v2.process(x.data(), static_cast<int>(x.size()), dsd.data(), static_cast<int>(dsd.size()), false),
		static_cast<int>(dsd.size()));
	const double total = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
	EXPECT_EQ(v2.lastNoBlocks(), 4);

	const double step = total - overhead;
	fprintf(stdout, "SPLIT version=V2 threads=4 total=%.3fs step=%.3fs (%.1f%%) splice=%.3fs (%.1f%%) pack=%.3fs (%.1f%%)\n",
		total, step, 100.0 * step / total, base.spliceSeconds, 100.0 * base.spliceSeconds / total,
		base.packSeconds, 100.0 * base.packSeconds / total);
	EXPECT_GT(step, 0.0);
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

TEST(SDMTrellisBlock_V2_Test, speed_V2)
{
	runSpeedBench<SDMTrellisBlock_V2>("V2");
}

TEST(SDMTrellisBlock_V2_Test, speed_V4)
{
	runSpeedBench<SDMTrellisBlock_V4>("V4");
}

TEST(SDMTrellisBlock_V2_Test, speed_V5)
{
	runSpeedBench<SDMTrellisBlock_V5>("V5");
}

TEST(SDMTrellisBlock_V2_Test, speed_V8)
{
	runSpeedBench<SDMTrellisBlock_V8>("V8");
}