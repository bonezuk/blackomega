//-------------------------------------------------------------------------------------------
// Tests of the Metal block trellis. Each kernel, and each function a kernel is made of, has a
// test here, like those of SDMTrellisCUDATest.cxx, against the CPU trellis. All of them skip on
// a machine without a suitable GPU.
//-------------------------------------------------------------------------------------------

#include "gtest/gtest.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <limits>
#include <memory>
#include <random>
#include <vector>

#include "engine/inc/SDMTrellisBlock.h"
#include "engine/inc/SDMTrellisMetal.h"
#include "engine/test/SDMTestUtils.h"

using namespace omega;
using namespace omega::engine;

//-------------------------------------------------------------------------------------------

class SDMTrellisMetalTest : public ::testing::Test
{
	protected:
		void SetUp() override
		{
			if(!isSDMTrellisMetalAvailable())
			{
				GTEST_SKIP() << "No GPU for the Metal trellis";
			}
		}
};

//-------------------------------------------------------------------------------------------
// The handles, freed at the end of a test also when an ASSERT leaves it early.
//-------------------------------------------------------------------------------------------

struct SDMMetalFree
{
	void operator()(SDMTrellisBlockDataMetal *p) const { freeSDMTrellisMetalBlockData(p); }
	void operator()(SDMTrellisInputMetal *p) const { freeSDMTrellisMetalInput(p); }
};

typedef std::unique_ptr<SDMTrellisBlockDataMetal, SDMMetalFree> SDMMetalBlockPtr;
typedef std::unique_ptr<SDMTrellisInputMetal, SDMMetalFree> SDMMetalInputPtr;

//-------------------------------------------------------------------------------------------

static SDMMetalInputPtr sdmMetalTestInput(const std::vector<float>& pcm)
{
	SDMMetalInputPtr input(allocateSDMTrellisMetalInput(pcm.size()));
	if(input && !sdmTrellisMetalCopyToInput(input.get(), pcm.data(), 0, pcm.size()))
	{
		input.reset();
	}
	return input;
}

//-------------------------------------------------------------------------------------------

static std::vector<float> sdmMetalTestSine(int noSamples, double frequency, float gain = 1.0f)
{
	std::vector<float> pcm(noSamples);
	const double ang = (2.0 * c_SDMTrellisBlockPi * frequency) / noSamples;
	for(int i = 0; i < noSamples; i++)
	{
		pcm[i] = static_cast<float>(sin(ang * static_cast<double>(i + 1))) * gain;
	}
	return pcm;
}

//-------------------------------------------------------------------------------------------
// The CPU block trellis, with access to what the tests need.
//-------------------------------------------------------------------------------------------

class SDMTrellisMetalCPU : public SDMTrellisBlock<float>
{
	public:
		SDMTrellisStates<float> *currentState()
		{
			return this->m_states[0];
		}
		double getIntegratorInvariant() const
		{
			return this->integratorInvariant();
		}
		void callCalcFirstIntegrator(const float *pcm, std::vector<BlockJob>& jobs, int noBlocks)
		{
			this->calcFirstIntegrator<float>(pcm, jobs, noBlocks);
		}
};

//-------------------------------------------------------------------------------------------
// The same start for both trellises, as testerSineWaveThroughStatesCUDA.

static void sdmMetalTestSineStates(SDMTrellisStates<float> *states, SDMTrellisDataMetal *pTrellis)
{
	const double c_period = (2.0 * c_SDMTrellisBlockPi) / (8.0 * c_maxNoSDMTrellisPaths);
	for(int i = 0; i < c_maxNoSDMTrellisPaths; i++)
	{
		for(int j = 0; j < 8; j++)
		{
			const float x = static_cast<float>(sin(c_period * static_cast<double>((j * 8) + i + 1)));
			states->states[j][i] = x;
			pTrellis->states[i][j] = x;
		}
		states->cost[i] = 0.0f;
		pTrellis->cost[i] = 0.0f;
	}
}

//-------------------------------------------------------------------------------------------
// Set-up
//-------------------------------------------------------------------------------------------

TEST_F(SDMTrellisMetalTest, initTrellis)
{
	const int c_rates[5] = { 64, 128, 256, 512, 1024 };
	for(int rate : c_rates)
	{
		const SDMTrellisFilterBase *filter = getTrellisBaseFilter(rate, false);
		ASSERT_TRUE(filter != nullptr);
		SDMTrellisDataMetal trellis;
		ASSERT_TRUE(initSDMTrellisMetal(rate, 9, false, &trellis));
		for(int i = 0; i < 8; i++)
		{
			EXPECT_EQ(trellis.filterA[i], static_cast<float>(filter->a[i]));
		}
		for(int i = 0; i < 4; i++)
		{
			EXPECT_EQ(trellis.filterG[i], static_cast<float>(filter->g[2 * i]));
			EXPECT_EQ(filter->g[(2 * i) + 1], 0.0);
		}
		EXPECT_EQ(trellis.gain, static_cast<float>(filter->gain));
		EXPECT_EQ(trellis.order, 9);
		EXPECT_EQ(trellis.rate, rate);
		EXPECT_EQ(trellis.noCandidates, 1);
		EXPECT_EQ(trellis.path[0], 0x55555555u);
	}
}

//-------------------------------------------------------------------------------------------

TEST_F(SDMTrellisMetalTest, initBlockUsesBaseFrequency)
{
	SDMMetalBlockPtr block(allocateSDMTrellisMetalBlockData());
	ASSERT_TRUE(block != nullptr);
	SDMTrellisSpliceFilterMetal filter[2];
	const int c_baseFrequency[2] = { 44100, 48000 };
	for(int idx = 0; idx < 2; idx++)
	{
		ASSERT_TRUE(initSDMTrellisBlockMetal(64, 9, false, block.get(), c_baseFrequency[idx]));
		ASSERT_TRUE(initSDMTrellisSpliceFilterMetal(64, c_baseFrequency[idx], &filter[idx]));
		EXPECT_EQ(memcmp(&block->spliceFilter, &filter[idx], sizeof(SDMTrellisSpliceFilterMetal)), 0);
		EXPECT_EQ(block->warmup, 128 * 64);
		EXPECT_EQ(block->overlay, 64 * 64);
		EXPECT_EQ(block->preroll, 16 * 64);
	}
	EXPECT_NE(memcmp(&filter[0], &filter[1], sizeof(SDMTrellisSpliceFilterMetal)), 0);
}

//-------------------------------------------------------------------------------------------

TEST_F(SDMTrellisMetalTest, calcBlockSizeFor6000BytesPref2048)
{
	SDMMetalBlockPtr block(allocateSDMTrellisMetalBlockData());
	ASSERT_TRUE(block != nullptr);
	block->prefBlockSamples = 2048;
	block->overlay = 256;
	block->warmup = 64;
	ASSERT_EQ(sdmTrellisMetalCalcBlockSize(block.get(), 6000), 3);
	ASSERT_EQ(block->noBlocks, 3);
	EXPECT_EQ(block->block[0].start, 0);
	EXPECT_EQ(block->block[0].from, 0);
	EXPECT_EQ(block->block[0].to, 2128);
	EXPECT_EQ(sdmTrellisMetalBlockOutputSize(block.get(), 0), 2128);
	EXPECT_EQ(block->block[1].start, 1808);
	EXPECT_EQ(block->block[1].from, 1872);
	EXPECT_EQ(block->block[1].to, 4128);
	EXPECT_EQ(sdmTrellisMetalBlockOutputSize(block.get(), 1), 2256);
	EXPECT_EQ(block->block[2].start, 3808);
	EXPECT_EQ(block->block[2].from, 3872);
	EXPECT_EQ(block->block[2].to, 6000);
	EXPECT_EQ(sdmTrellisMetalBlockOutputSize(block.get(), 2), 2128);
}

//-------------------------------------------------------------------------------------------
// The first integrator
//-------------------------------------------------------------------------------------------

TEST_F(SDMTrellisMetalTest, integratorInvariant)
{
	SDMTrellisMetalCPU cpu;
	ASSERT_TRUE(cpu.init(64, 9, 31));
	SDMTrellisDataMetal trellis;
	ASSERT_TRUE(initSDMTrellisMetal(64, 9, false, &trellis));
	sdmMetalTestSineStates(cpu.currentState(), &trellis);
	EXPECT_NE(cpu.getIntegratorInvariant(), 0.0);
	EXPECT_NEAR(sdmTrellisMetalIntegratorInvariant(&trellis), cpu.getIntegratorInvariant(), 0.000001);
}

//-------------------------------------------------------------------------------------------
// The distance of two values modulo 2.

static double sdmMetalTestDistanceMod2(double a, double b)
{
	const double d = fabs(fmod(a - b, 2.0));
	return (std::min)(d, 2.0 - d);
}

//-------------------------------------------------------------------------------------------
// The sums must be exact but for the rounding below 2^-62 of each sample. The product of two
// floats is exact in double, and so is its remainder modulo 2; the sum of the remainders is
// kept near zero, so that the reference is good to about 1e-12.

static void sdmMetalTestPartialSums(const std::vector<float>& pcm, float gain, int prefBlockSamples)
{
	SDMMetalBlockPtr block(allocateSDMTrellisMetalBlockData());
	ASSERT_TRUE(block != nullptr);
	ASSERT_TRUE(initSDMTrellisBlockMetal(64, 9, false, block.get()));
	block->trellis.gain = gain;
	block->prefBlockSamples = prefBlockSamples;
	const int noBlocks = sdmTrellisMetalCalcBlockSize(block.get(), static_cast<int>(pcm.size()));
	ASSERT_GT(noBlocks, 1);
	SDMMetalInputPtr input = sdmMetalTestInput(pcm);
	ASSERT_TRUE(input != nullptr);
	ASSERT_TRUE(testSDMTrellisMetalPartialSums(block.get(), input.get(), noBlocks));

	for(int blk = 0; blk < noBlocks - 1; blk++)
	{
		double expect = 0.0;
		for(int i = block->block[blk].start; i < block->block[blk + 1].start; i++)
		{
			expect = fmod(expect + fmod(static_cast<double>(pcm[i]) * static_cast<double>(gain), 2.0), 2.0);
		}
		const double actual = ldexp(static_cast<double>(block->partialSum[blk]), -62);
		ASSERT_LT(sdmMetalTestDistanceMod2(expect, actual), 1.0e-9) << "block " << blk;
	}
	EXPECT_EQ(block->partialSum[noBlocks - 1], 0);
}

//-------------------------------------------------------------------------------------------

TEST_F(SDMTrellisMetalTest, partialSums)
{
	const int c_noSamples = 1 << 20;
	std::mt19937 rng(1);
	std::uniform_real_distribution<float> uniform(-1.0f, 1.0f);
	std::uniform_int_distribution<int> exponent(-140, 1);

	std::vector<float> pcm(c_noSamples);
	for(float& x : pcm)
	{
		x = uniform(rng);
	}
	sdmMetalTestPartialSums(pcm, 0.5f, 1 << 16);
	sdmMetalTestPartialSums(pcm, 0.45f, 50000);

	// Every size of sample down to the smallest, zeros among them, both signs.
	for(int i = 0; i < c_noSamples; i++)
	{
		pcm[i] = ((i % 7) == 0) ? 0.0f : ldexpf(uniform(rng), exponent(rng));
	}
	sdmMetalTestPartialSums(pcm, 0.45f, 50000);

	// Full scale, always the same sign: the sum wraps many times.
	std::fill(pcm.begin(), pcm.end(), -1.0f);
	sdmMetalTestPartialSums(pcm, 0.45f, 1 << 16);
	std::fill(pcm.begin(), pcm.end(), 0.0f);
	sdmMetalTestPartialSums(pcm, 0.5f, 1 << 16);
}

//-------------------------------------------------------------------------------------------

static void sdmMetalTestCalcFirstIntegrator(int dsdRate)
{
	const double c_tolerance = 0.002;
	const int c_noSamples = dsdRate * 44100;

	SDMTrellisMetalCPU cpu;
	ASSERT_TRUE(cpu.init(dsdRate, 9, 31));
	SDMMetalBlockPtr block(allocateSDMTrellisMetalBlockData());
	ASSERT_TRUE(block != nullptr);
	ASSERT_TRUE(initSDMTrellisBlockMetal(dsdRate, 9, false, block.get()));
	sdmMetalTestSineStates(cpu.currentState(), &block->trellis);
	block->prefBlockSamples = dsdRate * 2048;
	const int noBlocks = sdmTrellisMetalCalcBlockSize(block.get(), c_noSamples);
	ASSERT_GT(noBlocks, 1);

	std::vector<SDMTrellisBlock<float>::BlockJob> jobs(noBlocks);
	for(int idx = 0; idx < noBlocks; idx++)
	{
		jobs[idx].index = idx;
		jobs[idx].start = block->block[idx].start;
		jobs[idx].end = block->block[idx].to;
		jobs[idx].bits = nullptr;
		jobs[idx].firstIntegrator = 0.0;
	}
	const std::vector<float> pcm = sdmMetalTestSine(c_noSamples, 200.0);
	cpu.callCalcFirstIntegrator(pcm.data(), jobs, noBlocks);

	SDMMetalInputPtr input = sdmMetalTestInput(pcm);
	ASSERT_TRUE(input != nullptr);
	std::vector<float> integrator(noBlocks);
	ASSERT_TRUE(testSDMTrellisMetalFirstIntegrator(block.get(), input.get(), noBlocks, integrator.data()));
	for(int idx = 1; idx < noBlocks; idx++)
	{
		EXPECT_GE(integrator[idx], -1.0f);
		EXPECT_LE(integrator[idx], 1.0f);
		EXPECT_LT(sdmMetalTestDistanceMod2(integrator[idx], jobs[idx].firstIntegrator), c_tolerance) << "block " << idx;
	}
}

TEST_F(SDMTrellisMetalTest, calcFirstIntegratorDSD64)
{
	sdmMetalTestCalcFirstIntegrator(64);
}

TEST_F(SDMTrellisMetalTest, calcFirstIntegratorDSD128)
{
	sdmMetalTestCalcFirstIntegrator(128);
}

TEST_F(SDMTrellisMetalTest, calcFirstIntegratorDSD256)
{
	sdmMetalTestCalcFirstIntegrator(256);
}

TEST_F(SDMTrellisMetalTest, calcFirstIntegratorDSD512)
{
	sdmMetalTestCalcFirstIntegrator(512);
}

TEST_F(SDMTrellisMetalTest, calcFirstIntegratorDSD1024)
{
	sdmMetalTestCalcFirstIntegrator(1024);
}

//-------------------------------------------------------------------------------------------
