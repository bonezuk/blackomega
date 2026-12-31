//-------------------------------------------------------------------------------------------
// Tests of the Vulkan block trellis. Each shader, and each function a shader is made of, has a
// test here, like those of SDMTrellisCUDATest.cxx, against the CPU trellis. All of them skip on
// a machine without a suitable GPU.
//-------------------------------------------------------------------------------------------

#include "gtest/gtest.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstring>
#include <limits>
#include <memory>
#include <random>
#include <thread>
#include <vector>

#include "engine/inc/SDMTrellisBlock.h"
#include "engine/inc/OmegaVulkanShaders.h"
#include "engine/inc/SDMTrellisVulkan.h"
#include "engine/src/SDMTrellisVulkanCommon.h"
#include "engine/test/SDMTestUtils.h"

using namespace omega;
using namespace omega::engine;

//-------------------------------------------------------------------------------------------

class SDMTrellisVulkanTest : public ::testing::Test
{
	protected:
		void SetUp() override
		{
			if(!isSDMTrellisVulkanAvailable())
			{
				GTEST_SKIP() << "No GPU for the Vulkan trellis";
			}
		}
};

//-------------------------------------------------------------------------------------------
// The handles, freed at the end of a test also when an ASSERT leaves it early.
//-------------------------------------------------------------------------------------------

struct SDMVulkanFree
{
	void operator()(SDMTrellisBlockDataVulkan *p) const { freeSDMTrellisVulkanBlockData(p); }
	void operator()(SDMTrellisInputVulkan *p) const { freeSDMTrellisVulkanInput(p); }
	void operator()(SDMTrellisBlockOutputVulkan *p) const { freeSDMTrellisVulkanBlockOutput(p); }
};

typedef std::unique_ptr<SDMTrellisBlockDataVulkan, SDMVulkanFree> SDMVulkanBlockPtr;
typedef std::unique_ptr<SDMTrellisInputVulkan, SDMVulkanFree> SDMVulkanInputPtr;
typedef std::unique_ptr<SDMTrellisBlockOutputVulkan, SDMVulkanFree> SDMVulkanOutputPtr;

//-------------------------------------------------------------------------------------------

static SDMVulkanInputPtr sdmVulkanTestInput(const std::vector<float>& pcm)
{
	SDMVulkanInputPtr input(allocateSDMTrellisVulkanInput(pcm.size()));
	if(input && !sdmTrellisVulkanCopyToInput(input.get(), pcm.data(), 0, pcm.size()))
	{
		input.reset();
	}
	return input;
}

//-------------------------------------------------------------------------------------------

static std::vector<float> sdmVulkanTestSine(int noSamples, double frequency, float gain = 1.0f)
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

class SDMTrellisVulkanCPU : public SDMTrellisBlock<float>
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
		void callRunViterbiTrellis(const float *pcm, std::vector<BlockJob>& jobs, int noBlocks)
		{
			this->runViterbiTrellis<float>(pcm, jobs, noBlocks);
		}
		void findSplices(const std::vector<BlockJob>& jobs, std::vector<SpliceJob>& splices)
		{
			this->m_jobs = jobs;
			this->m_spliceJobs = splices;
			this->runFindSplice();
			splices = this->m_spliceJobs;
		}
		void setMaxPathsOfAll(int max)
		{
			this->setMaxNoOfPaths(max);
			for(std::unique_ptr<Worker>& worker : this->m_workers)
			{
				worker->setMaxNoOfPaths(max);
			}
		}
};

//-------------------------------------------------------------------------------------------
// The same start for both trellises, as testerSineWaveThroughStatesCUDA.

static void sdmVulkanTestSineStates(SDMTrellisStates<float> *states, SDMTrellisDataVulkan *pTrellis)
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

TEST_F(SDMTrellisVulkanTest, initTrellis)
{
	const int c_rates[5] = { 64, 128, 256, 512, 1024 };
	for(int rate : c_rates)
	{
		const SDMTrellisFilterBase *filter = getTrellisBaseFilter(rate, false);
		ASSERT_TRUE(filter != nullptr);
		SDMTrellisDataVulkan trellis;
		ASSERT_TRUE(initSDMTrellisVulkan(rate, 9, false, &trellis));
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

TEST_F(SDMTrellisVulkanTest, initBlockUsesBaseFrequency)
{
	SDMVulkanBlockPtr block(allocateSDMTrellisVulkanBlockData());
	ASSERT_TRUE(block != nullptr);
	SDMTrellisSpliceFilterVulkan filter[2];
	const int c_baseFrequency[2] = { 44100, 48000 };
	for(int idx = 0; idx < 2; idx++)
	{
		ASSERT_TRUE(initSDMTrellisBlockVulkan(64, 9, false, block.get(), c_baseFrequency[idx]));
		ASSERT_TRUE(initSDMTrellisSpliceFilterVulkan(64, c_baseFrequency[idx], &filter[idx]));
		EXPECT_EQ(memcmp(&block->spliceFilter, &filter[idx], sizeof(SDMTrellisSpliceFilterVulkan)), 0);
		EXPECT_EQ(block->warmup, 128 * 64);
		EXPECT_EQ(block->overlay, 64 * 64);
		EXPECT_EQ(block->preroll, 16 * 64);
	}
	EXPECT_NE(memcmp(&filter[0], &filter[1], sizeof(SDMTrellisSpliceFilterVulkan)), 0);
}

//-------------------------------------------------------------------------------------------

TEST_F(SDMTrellisVulkanTest, calcBlockSizeFor6000BytesPref2048)
{
	SDMVulkanBlockPtr block(allocateSDMTrellisVulkanBlockData());
	ASSERT_TRUE(block != nullptr);
	block->prefBlockSamples = 2048;
	block->overlay = 256;
	block->warmup = 64;
	ASSERT_EQ(sdmTrellisVulkanCalcBlockSize(block.get(), 6000), 3);
	ASSERT_EQ(block->noBlocks, 3);
	EXPECT_EQ(block->block[0].start, 0);
	EXPECT_EQ(block->block[0].from, 0);
	EXPECT_EQ(block->block[0].to, 2128);
	EXPECT_EQ(sdmTrellisVulkanBlockOutputSize(block.get(), 0), 2128);
	EXPECT_EQ(block->block[1].start, 1808);
	EXPECT_EQ(block->block[1].from, 1872);
	EXPECT_EQ(block->block[1].to, 4128);
	EXPECT_EQ(sdmTrellisVulkanBlockOutputSize(block.get(), 1), 2256);
	EXPECT_EQ(block->block[2].start, 3808);
	EXPECT_EQ(block->block[2].from, 3872);
	EXPECT_EQ(block->block[2].to, 6000);
	EXPECT_EQ(sdmTrellisVulkanBlockOutputSize(block.get(), 2), 2128);
}

//-------------------------------------------------------------------------------------------
// The first integrator
//-------------------------------------------------------------------------------------------

TEST_F(SDMTrellisVulkanTest, integratorInvariant)
{
	SDMTrellisVulkanCPU cpu;
	ASSERT_TRUE(cpu.init(64, 9, 31));
	SDMTrellisDataVulkan trellis;
	ASSERT_TRUE(initSDMTrellisVulkan(64, 9, false, &trellis));
	sdmVulkanTestSineStates(cpu.currentState(), &trellis);
	EXPECT_NE(cpu.getIntegratorInvariant(), 0.0);
	EXPECT_NEAR(sdmTrellisVulkanIntegratorInvariant(&trellis), cpu.getIntegratorInvariant(), 0.000001);
}

//-------------------------------------------------------------------------------------------
// The distance of two values modulo 2.

static double sdmVulkanTestDistanceMod2(double a, double b)
{
	const double d = fabs(fmod(a - b, 2.0));
	return (std::min)(d, 2.0 - d);
}

//-------------------------------------------------------------------------------------------
// The sums must be exact but for the rounding below 2^-62 of each sample. The product of two
// floats is exact in double, and so is its remainder modulo 2; the sum of the remainders is
// kept near zero, so that the reference is good to about 1e-12.

static void sdmVulkanTestPartialSums(const std::vector<float>& pcm, float gain, int prefBlockSamples)
{
	SDMVulkanBlockPtr block(allocateSDMTrellisVulkanBlockData());
	ASSERT_TRUE(block != nullptr);
	ASSERT_TRUE(initSDMTrellisBlockVulkan(64, 9, false, block.get()));
	block->trellis.gain = gain;
	block->prefBlockSamples = prefBlockSamples;
	const int noBlocks = sdmTrellisVulkanCalcBlockSize(block.get(), static_cast<int>(pcm.size()));
	ASSERT_GT(noBlocks, 1);
	SDMVulkanInputPtr input = sdmVulkanTestInput(pcm);
	ASSERT_TRUE(input != nullptr);
	ASSERT_TRUE(testSDMTrellisVulkanPartialSums(block.get(), input.get(), noBlocks));

	for(int blk = 0; blk < noBlocks - 1; blk++)
	{
		double expect = 0.0;
		for(int i = block->block[blk].start; i < block->block[blk + 1].start; i++)
		{
			expect = fmod(expect + fmod(static_cast<double>(pcm[i]) * static_cast<double>(gain), 2.0), 2.0);
		}
		const double actual = ldexp(static_cast<double>(block->partialSum[blk]), -62);
		ASSERT_LT(sdmVulkanTestDistanceMod2(expect, actual), 1.0e-9) << "block " << blk;
	}
	EXPECT_EQ(block->partialSum[noBlocks - 1], 0);
}

//-------------------------------------------------------------------------------------------

TEST_F(SDMTrellisVulkanTest, partialSums)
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
	sdmVulkanTestPartialSums(pcm, 0.5f, 1 << 16);
	sdmVulkanTestPartialSums(pcm, 0.45f, 50000);

	// Every size of sample down to the smallest, zeros among them, both signs.
	for(int i = 0; i < c_noSamples; i++)
	{
		pcm[i] = ((i % 7) == 0) ? 0.0f : ldexpf(uniform(rng), exponent(rng));
	}
	sdmVulkanTestPartialSums(pcm, 0.45f, 50000);

	// Full scale, always the same sign: the sum wraps many times.
	std::fill(pcm.begin(), pcm.end(), -1.0f);
	sdmVulkanTestPartialSums(pcm, 0.45f, 1 << 16);
	std::fill(pcm.begin(), pcm.end(), 0.0f);
	sdmVulkanTestPartialSums(pcm, 0.5f, 1 << 16);
}

//-------------------------------------------------------------------------------------------

static void sdmVulkanTestCalcFirstIntegrator(int dsdRate)
{
	const double c_tolerance = 0.002;
	const int c_noSamples = dsdRate * 44100;

	SDMTrellisVulkanCPU cpu;
	ASSERT_TRUE(cpu.init(dsdRate, 9, 31));
	SDMVulkanBlockPtr block(allocateSDMTrellisVulkanBlockData());
	ASSERT_TRUE(block != nullptr);
	ASSERT_TRUE(initSDMTrellisBlockVulkan(dsdRate, 9, false, block.get()));
	sdmVulkanTestSineStates(cpu.currentState(), &block->trellis);
	block->prefBlockSamples = dsdRate * 2048;
	const int noBlocks = sdmTrellisVulkanCalcBlockSize(block.get(), c_noSamples);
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
	const std::vector<float> pcm = sdmVulkanTestSine(c_noSamples, 200.0);
	cpu.callCalcFirstIntegrator(pcm.data(), jobs, noBlocks);

	SDMVulkanInputPtr input = sdmVulkanTestInput(pcm);
	ASSERT_TRUE(input != nullptr);
	std::vector<float> integrator(noBlocks);
	ASSERT_TRUE(testSDMTrellisVulkanFirstIntegrator(block.get(), input.get(), noBlocks, integrator.data()));
	for(int idx = 1; idx < noBlocks; idx++)
	{
		EXPECT_GE(integrator[idx], -1.0f);
		EXPECT_LE(integrator[idx], 1.0f);
		EXPECT_LT(sdmVulkanTestDistanceMod2(integrator[idx], jobs[idx].firstIntegrator), c_tolerance) << "block " << idx;
	}
}

TEST_F(SDMTrellisVulkanTest, calcFirstIntegratorDSD64)
{
	sdmVulkanTestCalcFirstIntegrator(64);
}

TEST_F(SDMTrellisVulkanTest, calcFirstIntegratorDSD128)
{
	sdmVulkanTestCalcFirstIntegrator(128);
}

TEST_F(SDMTrellisVulkanTest, calcFirstIntegratorDSD256)
{
	sdmVulkanTestCalcFirstIntegrator(256);
}

TEST_F(SDMTrellisVulkanTest, calcFirstIntegratorDSD512)
{
	sdmVulkanTestCalcFirstIntegrator(512);
}

TEST_F(SDMTrellisVulkanTest, calcFirstIntegratorDSD1024)
{
	sdmVulkanTestCalcFirstIntegrator(1024);
}

//-------------------------------------------------------------------------------------------
// The trellis step, one function at a time
//-------------------------------------------------------------------------------------------

typedef std::vector<SDMTrellisVulkanTestCase> SDMVulkanCases;
typedef std::vector<SDMTrellisVulkanTestResult> SDMVulkanResults;

static bool sdmVulkanTestRunCases(SDMTrellisVulkanTestFunction function, SDMTrellisVulkanPaths paths, int order,
	const SDMVulkanCases& cases, SDMVulkanResults& results)
{
	SDMTrellisDataVulkan trellis;
	results.resize(cases.size());
	return initSDMTrellisVulkan(64, order, false, &trellis) &&
		testSDMTrellisVulkanStep(function, paths, &trellis, cases.data(), results.data(), static_cast<int>(cases.size()));
}

//-------------------------------------------------------------------------------------------
// The same states and sample as the CUDA test, and other samples.

static void sdmVulkanTestStateAndCost(SDMTrellisVulkanPaths paths)
{
	const float c_tolerance = 0.00001f;
	const float c_x[4] = { 0.5f, 0.0f, -0.25f, -0.5f };

	std::unique_ptr<SDMTrellisBlockFilter<float>, void (*)(SDMTrellisBlockFilter<float> *)> filter(
		getSDMTrellisBlockFilter<float>(64, false), freeSDMFreeTrellisBlockFilter<float>);
	std::unique_ptr<SDMTrellisStates<float>, void (*)(SDMTrellisStates<float> *)> statesA(
		allocateSDMTrellisStates<float>(), freeSDMTrellisStates<float>);
	std::unique_ptr<SDMTrellisStates<float>, void (*)(SDMTrellisStates<float> *)> statesB(
		allocateSDMTrellisStates<float>(), freeSDMTrellisStates<float>);
	SDMTrellisDataVulkan trellis;
	ASSERT_TRUE(initSDMTrellisVulkan(64, 9, false, &trellis));
	sdmVulkanTestSineStates(statesA.get(), &trellis);

	SDMVulkanCases cases(4);
	for(int k = 0; k < 4; k++)
	{
		memset(&cases[k], 0, sizeof(SDMTrellisVulkanTestCase));
		cases[k].noCandidates = paths;
		cases[k].x = c_x[k];
		memcpy(cases[k].states, trellis.states, sizeof(trellis.states));
	}
	SDMVulkanResults results;
	ASSERT_TRUE(sdmVulkanTestRunCases(e_sdmVulkanTestStateAndCost, paths, 9, cases, results));

	for(int k = 0; k < 4; k++)
	{
		for(int i = 0; i < paths; i += 4)
		{
			ASSERT_TRUE(sdmCalcTrellisBlockFilter4Lanes(statesA.get(), statesB.get(), filter.get(), c_x[k], i));
		}
		for(int i = 0; i < paths; i++)
		{
			const int cand[2] = { ((i >> 3) << 4) + (i & 7), ((i >> 3) << 4) + (i & 7) + 8 };
			for(int b = 0; b < 2; b++)
			{
				EXPECT_NEAR(results[k].cost[(2 * i) + b], statesB->cost[cand[b]], c_tolerance);
				for(int j = 0; j < 8; j++)
				{
					// The step adds the +1 or -1 of the bit to d[0] when it stores the state.
					const float d = results[k].states[i][j] + ((j == 0) ? (b ? -1.0f : 1.0f) : 0.0f);
					EXPECT_NEAR(d, statesB->states[j][cand[b]], c_tolerance);
				}
			}
		}
	}
}

TEST_F(SDMTrellisVulkanTest, calculateStateAndCost_Low)
{
	sdmVulkanTestStateAndCost(e_sdmVulkanPathsLow);
}

TEST_F(SDMTrellisVulkanTest, calculateStateAndCost_High)
{
	sdmVulkanTestStateAndCost(e_sdmVulkanPathsHigh);
}

//-------------------------------------------------------------------------------------------
// A trellis with random costs and N paths with different trellis states. For half of the cases
// the paths come in pairs that lead to the same next states, as far as N allows. In every
// fourth case many costs are the same.

static void sdmVulkanTestRandomCase(std::mt19937& rng, int order, int N, SDMTrellisVulkanTestCase& test)
{
	std::uniform_real_distribution<float> uniform(0.0f, 1.0f);
	memset(&test, 0, sizeof(SDMTrellisVulkanTestCase));
	test.noCandidates = N;

	const uint32_t mask = (1u << order) - 1;
	const bool isPaired = (rng() & 1) != 0;
	std::vector<bool> isUsed(static_cast<size_t>(mask) + 1, false);
	for(int i = 0; i < N;)
	{
		uint32_t state = rng() & mask;
		if(isPaired && i > 0 && (rng() & 1) != 0)
		{
			state = (test.path[rng() % i] & mask) ^ (1u << (order - 1));
		}
		if(!isUsed[state])
		{
			isUsed[state] = true;
			test.path[i++] = (static_cast<uint32_t>(rng()) & ~mask) | state;
		}
	}
	const bool isCoarse = (rng() & 3) == 0;
	for(int c = 0; c < 64; c++)
	{
		const float x = uniform(rng);
		test.cost[c] = (isCoarse) ? (floorf(x * 8.0f) / 8.0f) : x;
		test.isLive[c] = (rng() & 3) != 0 ? 1 : 0;
	}
	for(int i = 0; i < 32; i++)
	{
		for(int j = 0; j < 8; j++)
		{
			test.states[i][j] = uniform(rng) - 0.5f;
		}
	}
}

//-------------------------------------------------------------------------------------------
// The CPU reference: what each function must return, by its definition.

struct SDMVulkanExpect
{
	float lowest;
	uint32_t outputBit;
	bool isDuplicate[64];
	bool isLive[64];
	uint32_t rank[64];
};

static uint32_t sdmVulkanTestKey(float cost, int c)
{
	// The key as the kernel defines it: the cost without its low 6 bits, then the candidate, bit
	// 0 of all paths before bit 1.
	uint32_t bits;
	memcpy(&bits, &cost, sizeof(bits));
	return (bits & ~63u) | static_cast<uint32_t>((c >> 1) + ((c & 1) * 32));
}

static void sdmVulkanTestRanks(const SDMTrellisVulkanTestCase& test, const bool *isLive, uint32_t *rank)
{
	const int noCandidates = 2 * test.noCandidates;
	for(int c = 0; c < noCandidates; c++)
	{
		rank[c] = 0xffffffff;
		if(isLive[c])
		{
			rank[c] = 0;
			for(int o = 0; o < noCandidates; o++)
			{
				if(isLive[o] && sdmVulkanTestKey(test.cost[o], o) < sdmVulkanTestKey(test.cost[c], c))
				{
					rank[c]++;
				}
			}
		}
	}
}

static void sdmVulkanTestExpect(const SDMTrellisVulkanTestCase& test, int order, SDMVulkanExpect& expect)
{
	const int noCandidates = 2 * test.noCandidates;
	const uint32_t mask = (1u << order) - 1;
	uint32_t next[64];
	int cheapest = 0;
	for(int c = 0; c < noCandidates; c++)
	{
		next[c] = ((test.path[c >> 1] << 1) | (c & 1)) & mask;
		if(test.cost[c] < test.cost[cheapest])
		{
			cheapest = c;
		}
	}
	expect.lowest = test.cost[cheapest];
	expect.outputBit = test.path[cheapest >> 1] >> 31;
	for(int c = 0; c < noCandidates; c++)
	{
		expect.isDuplicate[c] = false;
		for(int o = 0; o < noCandidates; o++)
		{
			if(o != c && next[o] == next[c] && (test.cost[o] < test.cost[c] || (test.cost[o] == test.cost[c] && o < c)))
			{
				expect.isDuplicate[c] = true;
			}
		}
		expect.isLive[c] = !expect.isDuplicate[c] && (test.path[c >> 1] >> 31) == expect.outputBit;
	}
	sdmVulkanTestRanks(test, expect.isLive, expect.rank);
}

//-------------------------------------------------------------------------------------------
// Runs the function for random cases of every order and number of paths, and calls check.

template <typename Check> static void sdmVulkanTestRandomCases(SDMTrellisVulkanTestFunction function, SDMTrellisVulkanPaths paths, Check check)
{
	const int c_noIterations = 40;
	std::mt19937 rng(1);
	for(int order = c_minSDMTrellisVulkanOrder; order <= c_maxSDMTrellisVulkanOrder; order++)
	{
		SDMVulkanCases cases;
		for(int iter = 0; iter < c_noIterations; iter++)
		{
			for(int N = 1; N <= paths && N <= (1 << order); N++)
			{
				SDMTrellisVulkanTestCase test;
				sdmVulkanTestRandomCase(rng, order, N, test);
				cases.push_back(test);
			}
		}
		// So that cases with different numbers of paths meet in a SIMD-group and in the table.
		std::shuffle(cases.begin(), cases.end(), rng);

		SDMVulkanResults results;
		ASSERT_TRUE(sdmVulkanTestRunCases(function, paths, order, cases, results));
		for(size_t idx = 0; idx < cases.size(); idx++)
		{
			SDMVulkanExpect expect;
			sdmVulkanTestExpect(cases[idx], order, expect);
			check(cases[idx], results[idx], expect, order);
			if(::testing::Test::HasFailure())
			{
				FAIL() << "order " << order << " paths " << cases[idx].noCandidates << " case " << idx;
			}
		}
	}
}

//-------------------------------------------------------------------------------------------

static void sdmVulkanTestLowestCost(SDMTrellisVulkanPaths paths)
{
	sdmVulkanTestRandomCases(e_sdmVulkanTestLowestCost, paths,
		[](const SDMTrellisVulkanTestCase&, const SDMTrellisVulkanTestResult& result, const SDMVulkanExpect& expect, int)
		{
			EXPECT_EQ(result.lowest, expect.lowest);
			EXPECT_EQ(result.outputBit, expect.outputBit);
		});
}

TEST_F(SDMTrellisVulkanTest, lowestCostAndOutputBit_Low)
{
	sdmVulkanTestLowestCost(e_sdmVulkanPathsLow);
}

TEST_F(SDMTrellisVulkanTest, lowestCostAndOutputBit_High)
{
	sdmVulkanTestLowestCost(e_sdmVulkanPathsHigh);
}

//-------------------------------------------------------------------------------------------

static void sdmVulkanTestDuplicates(SDMTrellisVulkanPaths paths)
{
	int noDuplicates = 0;
	sdmVulkanTestRandomCases(e_sdmVulkanTestDuplicates, paths,
		[&noDuplicates](const SDMTrellisVulkanTestCase& test, const SDMTrellisVulkanTestResult& result, const SDMVulkanExpect& expect, int)
		{
			for(int c = 0; c < 2 * test.noCandidates; c++)
			{
				EXPECT_EQ(result.value[c], expect.isDuplicate[c] ? 1u : 0u) << "candidate " << c;
				noDuplicates += (expect.isDuplicate[c]) ? 1 : 0;
			}
		});
	EXPECT_GT(noDuplicates, 1000);
}

TEST_F(SDMTrellisVulkanTest, findDuplicates_Low)
{
	sdmVulkanTestDuplicates(e_sdmVulkanPathsLow);
}

TEST_F(SDMTrellisVulkanTest, findDuplicates_High)
{
	sdmVulkanTestDuplicates(e_sdmVulkanPathsHigh);
}

//-------------------------------------------------------------------------------------------

static void sdmVulkanTestRankCandidates(SDMTrellisVulkanPaths paths)
{
	sdmVulkanTestRandomCases(e_sdmVulkanTestRank, paths,
		[](const SDMTrellisVulkanTestCase& test, const SDMTrellisVulkanTestResult& result, const SDMVulkanExpect&, int)
		{
			bool isLive[64];
			uint32_t rank[64];
			for(int c = 0; c < 64; c++)
			{
				isLive[c] = (test.isLive[c] != 0);
			}
			sdmVulkanTestRanks(test, isLive, rank);
			for(int c = 0; c < 2 * test.noCandidates; c++)
			{
				EXPECT_EQ(result.value[c], rank[c]) << "candidate " << c;
			}
		});
}

TEST_F(SDMTrellisVulkanTest, rankCandidates_Low)
{
	sdmVulkanTestRankCandidates(e_sdmVulkanPathsLow);
}

TEST_F(SDMTrellisVulkanTest, rankCandidates_High)
{
	sdmVulkanTestRankCandidates(e_sdmVulkanPathsHigh);
}

//-------------------------------------------------------------------------------------------

static void sdmVulkanTestViterbiStep(SDMTrellisVulkanPaths paths)
{
	sdmVulkanTestRandomCases(e_sdmVulkanTestViterbiStep, paths,
		[paths](const SDMTrellisVulkanTestCase& test, const SDMTrellisVulkanTestResult& result, const SDMVulkanExpect& expect, int)
		{
			int noSurvivors = 0;
			for(int c = 0; c < 2 * test.noCandidates; c++)
			{
				const uint32_t rank = expect.rank[c];
				if(rank < static_cast<uint32_t>(paths))
				{
					noSurvivors++;
					EXPECT_EQ(result.path[rank], (test.path[c >> 1] << 1) | (c & 1));
					EXPECT_EQ(result.cost[rank], test.cost[c] - expect.lowest);
					EXPECT_EQ(result.states[rank][0], test.states[c >> 1][0] + ((c & 1) ? -1.0f : 1.0f));
					for(int j = 1; j < 8; j++)
					{
						EXPECT_EQ(result.states[rank][j], test.states[c >> 1][j]);
					}
				}
			}
			EXPECT_EQ(result.noCandidates, noSurvivors);
			EXPECT_EQ(result.outputBit, expect.outputBit);
		});
}

TEST_F(SDMTrellisVulkanTest, viterbiStepRandom_Low)
{
	sdmVulkanTestViterbiStep(e_sdmVulkanPathsLow);
}

TEST_F(SDMTrellisVulkanTest, viterbiStepRandom_High)
{
	sdmVulkanTestViterbiStep(e_sdmVulkanPathsHigh);
}

//-------------------------------------------------------------------------------------------
// The worked examples of SDMTrellisCUDATest.cxx: the costs of candidates 2 * i + b of paths i, or
// of i and then 16 + i for the example with 16 paths, and the survivors in order.

struct SDMVulkanSurvivor
{
	uint32_t path;
	double cost;
};

static void sdmVulkanTestExample(SDMTrellisVulkanPaths paths, const uint32_t *path, const double *cost, const SDMVulkanSurvivor *expect)
{
	SDMVulkanCases cases(2);
	for(SDMTrellisVulkanTestCase& test : cases)
	{
		memset(&test, 0, sizeof(SDMTrellisVulkanTestCase));
		test.noCandidates = paths;
		for(int i = 0; i < paths; i++)
		{
			test.path[i] = path[i];
			test.cost[2 * i] = static_cast<float>(cost[2 * i]);
			test.cost[(2 * i) + 1] = static_cast<float>(cost[(2 * i) + 1]);
		}
	}
	SDMVulkanResults results;
	ASSERT_TRUE(sdmVulkanTestRunCases(e_sdmVulkanTestViterbiStep, paths, 5, cases, results));
	for(const SDMTrellisVulkanTestResult& result : results)
	{
		EXPECT_EQ(result.noCandidates, static_cast<int>(paths));
		for(int i = 0; i < paths; i++)
		{
			EXPECT_EQ(result.path[i] & 31, expect[i].path);
			// The step takes the lowest cost off, which the CUDA kernel leaves to the next one.
			EXPECT_NEAR(result.cost[i] + expect[0].cost, expect[i].cost, 0.00001);
		}
	}
}

TEST_F(SDMTrellisVulkanTest, viterbiStepExample_Low)
{
	const uint32_t c_path[16] = { 0, 1, 2, 3, 4, 5, 6, 7, 16, 17, 18, 19, 20, 21, 22, 23 };
	const double c_cost[32] = {
		0.4379, 0.9190, 0.5954, 0.4869, 0.8977, 0.9330, 0.3050, 0.6166,
		0.1028, 0.2820, 0.1131, 0.9250, 0.3957, 0.2016, 0.4069, 0.4672,
		0.5193, 0.7845, 0.7977, 0.1034, 0.6151, 0.4602, 0.4140, 0.2215,
		0.2124, 0.2706, 0.7872, 0.3019, 0.0565, 0.1837, 0.9169, 0.7459
	};
	const SDMVulkanSurvivor c_expect[16] = {
		{ 12, 0.0565 }, { 8, 0.1028 }, { 3, 0.1034 }, { 10, 0.1131 },
		{ 13, 0.1837 }, { 7, 0.2215 }, { 9, 0.2706 }, { 11, 0.3019 },
		{ 6, 0.3050 }, { 14, 0.4069 }, { 0, 0.4379 }, { 5, 0.4602 },
		{ 15, 0.4672 }, { 2, 0.5954 }, { 4, 0.6151 }, { 1, 0.7845 }
	};
	sdmVulkanTestExample(e_sdmVulkanPathsLow, c_path, c_cost, c_expect);
}

TEST_F(SDMTrellisVulkanTest, viterbiStepExample_High)
{
	uint32_t path[32];
	for(int i = 0; i < 32; i++)
	{
		path[i] = i;
	}
	const double c_cost[64] = {
		0.4379, 0.9190, 0.5954, 0.4869, 0.8977, 0.9330, 0.3050, 0.6166,
		0.1028, 0.2820, 0.1131, 0.9250, 0.3957, 0.2016, 0.4069, 0.4672,
		0.1552, 0.4564, 0.6291, 0.7481, 0.8228, 0.8971, 0.0308, 0.5543,
		0.8847, 0.6405, 0.9950, 0.3443, 0.9320, 0.1638, 0.2971, 0.6150,
		0.5193, 0.7845, 0.7977, 0.1034, 0.6151, 0.4602, 0.4140, 0.2215,
		0.2124, 0.2706, 0.7872, 0.3019, 0.0565, 0.1837, 0.9169, 0.7459,
		0.5927, 0.9989, 0.0829, 0.4175, 0.2327, 0.7475, 0.1803, 0.5129,
		0.2746, 0.1582, 0.5409, 0.4451, 0.7314, 0.1882, 0.6082, 0.9511
	};
	const SDMVulkanSurvivor c_expect[32] = {
		{ 22, 0.0308 }, { 12, 0.0565 }, { 18, 0.0829 }, { 8, 0.1028 },
		{ 3, 0.1034 }, { 10, 0.1131 }, { 16, 0.1552 }, { 25, 0.1582 },
		{ 29, 0.1638 }, { 13, 0.1837 }, { 7, 0.2215 }, { 20, 0.2327 },
		{ 9, 0.2706 }, { 24, 0.2746 }, { 30, 0.2971 }, { 11, 0.3019 },
		{ 6, 0.3050 }, { 27, 0.3443 }, { 14, 0.4069 }, { 19, 0.4175 },
		{ 0, 0.4379 }, { 17, 0.4564 }, { 5, 0.4602 }, { 15, 0.4672 },
		{ 23, 0.5129 }, { 26, 0.5409 }, { 2, 0.5954 }, { 31, 0.6150 },
		{ 4, 0.6151 }, { 28, 0.7314 }, { 21, 0.7475 }, { 1, 0.7845 }
	};
	sdmVulkanTestExample(e_sdmVulkanPathsHigh, path, c_cost, c_expect);
}

//-------------------------------------------------------------------------------------------
// The whole trellis
//-------------------------------------------------------------------------------------------

// The output bits of a block, one per byte.

static std::vector<uint8_t> sdmVulkanTestBits(const uint32_t *words, const SDMTrellisBlockDataVulkan *block, int blk)
{
	std::vector<uint8_t> bits(block->block[blk].to - block->block[blk].start);
	for(size_t k = 0; k < bits.size(); k++)
	{
		bits[k] = static_cast<uint8_t>((words[k >> 5] >> (k & 31)) & 1);
	}
	return bits;
}

//-------------------------------------------------------------------------------------------
// The whole of a test run: block data, input and output for pcm.

struct SDMVulkanRun
{
	SDMVulkanBlockPtr block;
	SDMVulkanInputPtr input;
	SDMVulkanOutputPtr output;
	// The output bits, copied from the GPU by the first call of bits() after a run.
	std::vector<uint32_t> words;
	int wordsPerBlock = 0;

	bool init(int dsdRate, const std::vector<float>& pcm, int prefBlockSamples, int order = 9)
	{
		block.reset(allocateSDMTrellisVulkanBlockData());
		if(!block || !initSDMTrellisBlockVulkan(dsdRate, order, false, block.get()))
		{
			return false;
		}
		block->prefBlockSamples = prefBlockSamples;
		if(sdmTrellisVulkanCalcBlockSize(block.get(), static_cast<int>(pcm.size())) < 1)
		{
			return false;
		}
		input = sdmVulkanTestInput(pcm);
		output.reset(allocateSDMTrellisVulkanBlockOutput(block.get()));
		words.clear();
		return input && output;
	}
	bool run(SDMTrellisVulkanPaths paths)
	{
		words.clear();
		return runSDMTrellisVulkan(block.get(), input.get(), output.get(), block->noBlocks, paths);
	}
	std::vector<uint8_t> bits(int blk)
	{
		if(words.empty())
		{
			words = testSDMTrellisVulkanOutputWords(output.get(), &wordsPerBlock);
		}
		return (words.empty()) ? std::vector<uint8_t>() : sdmVulkanTestBits(&words[static_cast<size_t>(blk) * wordsPerBlock], block.get(), blk);
	}
	// Random bits for all blocks, on the GPU and here.
	bool setRandomBits(std::mt19937& rng)
	{
		words = testSDMTrellisVulkanOutputWords(output.get(), &wordsPerBlock);
		for(uint32_t& word : words)
		{
			word = static_cast<uint32_t>(rng());
		}
		return !words.empty() && testSDMTrellisVulkanSetOutputWords(output.get(), words);
	}
};

//-------------------------------------------------------------------------------------------
// The CPU trellis for the same blocks. It must have the decision latency of the GPU, 32.

static bool sdmVulkanTestRunCPU(SDMTrellisVulkanCPU& cpu, const SDMTrellisBlockDataVulkan *block, const std::vector<float>& pcm,
	std::vector<std::vector<uint8_t> >& bits)
{
	std::vector<SDMTrellisBlock<float>::BlockJob> jobs(block->noBlocks);
	bits.resize(block->noBlocks);
	for(int idx = 0; idx < block->noBlocks; idx++)
	{
		jobs[idx].index = idx;
		jobs[idx].start = block->block[idx].start;
		jobs[idx].end = block->block[idx].to;
		bits[idx].resize(jobs[idx].end - jobs[idx].start);
		jobs[idx].bits = bits[idx].data();
		jobs[idx].firstIntegrator = 0.0;
	}
	cpu.callRunViterbiTrellis(pcm.data(), jobs, block->noBlocks);
	return true;
}

//-------------------------------------------------------------------------------------------

// The CUDA test plays a full scale tone. At that level the modulator itself, on the CPU as on the
// GPU, now and then becomes unstable: at DSD512 with 16 paths about 1 block of 200, with 32 paths
// about 1 of 1500. An unstable block cannot be compared, so the level is 0.8. See also
// stabilityAtHighLevel.

static void sdmVulkanTestRunBlockTrellis(int dsdRate, SDMTrellisVulkanPaths paths)
{
	const std::vector<float> pcm = sdmVulkanTestSine(dsdRate * 44100, 200.0, 0.8f);
	SDMVulkanRun vulkan;
	ASSERT_TRUE(vulkan.init(dsdRate, pcm, dsdRate * 2048));
	const int noBlocks = vulkan.block->noBlocks;

	SDMTrellisVulkanCPU cpu;
	ASSERT_TRUE(cpu.init(dsdRate, 9, 32, noBlocks));
	cpu.setMaxPathsOfAll(paths);
	sdmVulkanTestSineStates(cpu.currentState(), &vulkan.block->trellis);
	std::vector<std::vector<uint8_t> > expect;
	ASSERT_TRUE(sdmVulkanTestRunCPU(cpu, vulkan.block.get(), pcm, expect));
	ASSERT_TRUE(vulkan.run(paths));

	int firstDifference = (std::numeric_limits<int>::max)();
	double worst = c_SDMTestSilenceDB;
	for(int blk = 0; blk < noBlocks; blk++)
	{
		const std::vector<uint8_t> actual = vulkan.bits(blk);
		SDMStreamComparison cmp;
		EXPECT_TRUE(sdmTestDSDStreamsEquivalent(expect[blk].data(), actual.data(), static_cast<int>(actual.size()), dsdRate, c_SDMTestMaxDifferenceDB, &cmp))
			<< "DSD" << dsdRate << " block " << blk;
		if(!cmp.isIdentical())
		{
			firstDifference = (std::min)(firstDifference, cmp.firstDifference);
			worst = (std::max)(worst, cmp.worstDifferenceDB);
		}
	}
	printf("DSD%d %d paths, CPU vs Vulkan: %d blocks, the first difference at bit %d of a block, at most %.1fdB in the audio band\n",
		dsdRate, static_cast<int>(paths), noBlocks, firstDifference, worst);
}

#define SDM_VULKAN_RUN_BLOCK_TEST(rate) \
	TEST_F(SDMTrellisVulkanTest, runBlockTrellisDSD##rate##_Low) \
	{ \
		sdmVulkanTestRunBlockTrellis(rate, e_sdmVulkanPathsLow); \
	} \
	TEST_F(SDMTrellisVulkanTest, runBlockTrellisDSD##rate##_High) \
	{ \
		sdmVulkanTestRunBlockTrellis(rate, e_sdmVulkanPathsHigh); \
	}

SDM_VULKAN_RUN_BLOCK_TEST(64)
SDM_VULKAN_RUN_BLOCK_TEST(128)
SDM_VULKAN_RUN_BLOCK_TEST(256)
SDM_VULKAN_RUN_BLOCK_TEST(512)
SDM_VULKAN_RUN_BLOCK_TEST(1024)

//-------------------------------------------------------------------------------------------
// true if the modulator lost the signal: the mean of the bits over some stretch of 4096 is not
// that of the input.

static bool sdmVulkanTestIsUnstable(const std::vector<uint8_t>& bits, const float *pcm, float gain)
{
	const int c_window = 4096;
	const int c_latency = 32;
	const int noSamples = static_cast<int>(bits.size());
	for(int pos = 0; pos + c_window + c_latency <= noSamples; pos += c_window)
	{
		double difference = 0.0;
		for(int i = pos; i < pos + c_window; i++)
		{
			difference += ((bits[i + c_latency]) ? 1.0 : -1.0) - static_cast<double>(pcm[i] * gain);
		}
		if(fabs(difference) > (0.02 * c_window))
		{
			return true;
		}
	}
	return false;
}

//-------------------------------------------------------------------------------------------
// Above full scale the modulator loses about one block in 8 (16 paths) or 15 (32). The GPU must not
// lose more than the CPU does, but for chance: 3 standard deviations. The GPU runs more tones
// than the CPU, as it is faster.

static void sdmVulkanTestStability(SDMTrellisVulkanPaths paths)
{
	const int c_dsdRate = 512;
	const int c_noTones = 4;
	int noBlocksCPU = 0, noBlocksVulkan = 0, noUnstableCPU = 0, noUnstableVulkan = 0;
	for(int tone = 0; tone < c_noTones; tone++)
	{
		const std::vector<float> pcm = sdmVulkanTestSine(c_dsdRate * 44100, 200.0 + (17.0 * tone), 1.1f);
		SDMVulkanRun vulkan;
		ASSERT_TRUE(vulkan.init(c_dsdRate, pcm, c_dsdRate * 256));
		const int noBlocks = vulkan.block->noBlocks;
		const float gain = vulkan.block->trellis.gain;
		if(tone == 0)
		{
			SDMTrellisVulkanCPU cpu;
			ASSERT_TRUE(cpu.init(c_dsdRate, 9, 32, noBlocks));
			cpu.setMaxPathsOfAll(paths);
			std::vector<std::vector<uint8_t> > bits;
			ASSERT_TRUE(sdmVulkanTestRunCPU(cpu, vulkan.block.get(), pcm, bits));
			for(int blk = 0; blk < noBlocks; blk++)
			{
				noUnstableCPU += sdmVulkanTestIsUnstable(bits[blk], &pcm[vulkan.block->block[blk].start], gain) ? 1 : 0;
			}
			noBlocksCPU += noBlocks;
		}
		ASSERT_TRUE(vulkan.run(paths));
		for(int blk = 0; blk < noBlocks; blk++)
		{
			noUnstableVulkan += sdmVulkanTestIsUnstable(vulkan.bits(blk), &pcm[vulkan.block->block[blk].start], gain) ? 1 : 0;
		}
		noBlocksVulkan += noBlocks;
	}
	printf("%d paths, unstable blocks at level 1.1: CPU %d of %d, Vulkan %d of %d\n", static_cast<int>(paths), noUnstableCPU, noBlocksCPU, noUnstableVulkan, noBlocksVulkan);
	const double rateCPU = static_cast<double>(noUnstableCPU) / noBlocksCPU;
	const double rateVulkan = static_cast<double>(noUnstableVulkan) / noBlocksVulkan;
	const double deviation = sqrt((rateCPU * (1.0 - rateCPU) / noBlocksCPU) + (rateVulkan * (1.0 - rateVulkan) / noBlocksVulkan));
	EXPECT_GT(noUnstableCPU, 0);
	EXPECT_LE(rateVulkan, rateCPU + (3.0 * deviation));
}

TEST_F(SDMTrellisVulkanTest, stabilityAtHighLevel_Low)
{
	sdmVulkanTestStability(e_sdmVulkanPathsLow);
}

TEST_F(SDMTrellisVulkanTest, stabilityAtHighLevel_High)
{
	sdmVulkanTestStability(e_sdmVulkanPathsHigh);
}

//-------------------------------------------------------------------------------------------
// The lowest and the highest order, which decide the size of the table.

static void sdmVulkanTestOrder(int order, SDMTrellisVulkanPaths paths)
{
	const int c_noSamples = 1 << 18;
	const std::vector<float> pcm = sdmVulkanTestSine(c_noSamples, 200.0, 0.5f);
	SDMVulkanRun vulkan;
	ASSERT_TRUE(vulkan.init(256, pcm, c_noSamples / 2, order));
	SDMTrellisVulkanCPU cpu;
	ASSERT_TRUE(cpu.init(256, order, 32, vulkan.block->noBlocks));
	cpu.setMaxPathsOfAll(paths);
	std::vector<std::vector<uint8_t> > expect;
	ASSERT_TRUE(sdmVulkanTestRunCPU(cpu, vulkan.block.get(), pcm, expect));
	ASSERT_TRUE(vulkan.run(paths));
	for(int blk = 0; blk < vulkan.block->noBlocks; blk++)
	{
		const std::vector<uint8_t> actual = vulkan.bits(blk);
		EXPECT_TRUE(sdmTestDSDStreamsEquivalent(expect[blk].data(), actual.data(), static_cast<int>(actual.size()), 256))
			<< "order " << order << " paths " << paths << " block " << blk;
	}
}

TEST_F(SDMTrellisVulkanTest, runLowestAndHighestOrder)
{
	const SDMTrellisVulkanPaths c_paths[2] = { e_sdmVulkanPathsLow, e_sdmVulkanPathsHigh };
	for(SDMTrellisVulkanPaths paths : c_paths)
	{
		sdmVulkanTestOrder(c_minSDMTrellisVulkanOrder, paths);
		sdmVulkanTestOrder(c_maxSDMTrellisVulkanOrder, paths);
	}
}

//-------------------------------------------------------------------------------------------
// Sets the segment length for one test, and puts the default back.

struct SDMVulkanSegmentSteps
{
	SDMVulkanSegmentSteps(int noSteps) { testSDMTrellisVulkanSetSegmentSteps(noSteps); }
	~SDMVulkanSegmentSteps() { testSDMTrellisVulkanSetSegmentSteps(0); }
};

//-------------------------------------------------------------------------------------------
// The output must not depend on how a run is divided into command buffers.

static void sdmVulkanTestSegments(SDMTrellisVulkanPaths paths)
{
	const int c_noSamples = 5 * 20011;
	const std::vector<float> pcm = sdmVulkanTestSine(c_noSamples, 200.0, 0.5f);
	std::vector<std::vector<uint8_t> > expect;
	SDMTrellisDataVulkan last;
	const int c_steps[4] = { 0, 4096, 1000, 7777 };
	for(int idx = 0; idx < 4; idx++)
	{
		SDMVulkanSegmentSteps steps(c_steps[idx]);
		SDMVulkanRun vulkan;
		ASSERT_TRUE(vulkan.init(64, pcm, 20011));
		ASSERT_EQ(vulkan.block->noBlocks, 5);
		ASSERT_TRUE(vulkan.run(paths));
		if(idx == 0)
		{
			memcpy(&last, &vulkan.block->lastTrellis, sizeof(last));
			ASSERT_GT(last.noCandidates, 1);
			ASSERT_LE(last.noCandidates, static_cast<int>(paths));
		}
		EXPECT_EQ(memcmp(&last, &vulkan.block->lastTrellis, sizeof(last)), 0) << c_steps[idx] << " steps";
		EXPECT_EQ(memcmp(&last, &vulkan.block->trellis, sizeof(last)), 0) << c_steps[idx] << " steps";
		for(int blk = 0; blk < vulkan.block->noBlocks; blk++)
		{
			if(idx == 0)
			{
				expect.push_back(vulkan.bits(blk));
			}
			EXPECT_TRUE(vulkan.bits(blk) == expect[blk]) << c_steps[idx] << " steps, block " << blk;
		}
	}
}

TEST_F(SDMTrellisVulkanTest, runInSegments_Low)
{
	sdmVulkanTestSegments(e_sdmVulkanPathsLow);
}

TEST_F(SDMTrellisVulkanTest, runInSegments_High)
{
	sdmVulkanTestSegments(e_sdmVulkanPathsHigh);
}

//-------------------------------------------------------------------------------------------
// Blocks of very different lengths next to each other: each must give the same bits as when all
// the other blocks have a single sample, so that it has its SIMD-group to itself.

static void sdmVulkanTestUnequalBlocks(SDMTrellisVulkanPaths paths)
{
	const int c_noBlocks = 5;
	const int c_start[c_noBlocks] = { 0, 1000, 3001, 10002, 20003 };
	const int c_length[c_noBlocks] = { 30000, 777, 1, 24001, 5003 };
	const std::vector<float> pcm = sdmVulkanTestSine(40000, 200.0, 0.5f);
	const int c_steps[2] = { 0, 1000 };
	for(int noSteps : c_steps)
	{
		SDMVulkanSegmentSteps steps(noSteps);
		std::vector<std::vector<uint8_t> > bits[2];
		SDMTrellisDataVulkan last[2];
		for(int alone = -1; alone < c_noBlocks; alone++)
		{
			SDMVulkanRun vulkan;
			ASSERT_TRUE(vulkan.init(64, pcm, 40000));
			vulkan.block->noBlocks = c_noBlocks;
			for(int blk = 0; blk < c_noBlocks; blk++)
			{
				vulkan.block->block[blk].start = c_start[blk];
				vulkan.block->block[blk].from = c_start[blk];
				vulkan.block->block[blk].to = c_start[blk] + ((alone < 0 || alone == blk) ? c_length[blk] : 1);
			}
			ASSERT_TRUE(reallocIfRequiredSDMTrellisVulkanBlockOutput(vulkan.block.get(), vulkan.output.get()));
			ASSERT_TRUE(vulkan.run(paths));
			if(alone < 0)
			{
				for(int blk = 0; blk < c_noBlocks; blk++)
				{
					bits[0].push_back(vulkan.bits(blk));
				}
				memcpy(&last[0], &vulkan.block->lastTrellis, sizeof(last[0]));
			}
			else
			{
				bits[1].push_back(vulkan.bits(alone));
				memcpy(&last[1], &vulkan.block->lastTrellis, sizeof(last[1]));
			}
		}
		for(int blk = 0; blk < c_noBlocks; blk++)
		{
			ASSERT_EQ(bits[0][blk].size(), static_cast<size_t>(c_length[blk]));
			EXPECT_TRUE(bits[0][blk] == bits[1][blk]) << "block " << blk;
		}
		EXPECT_EQ(memcmp(&last[0], &last[1], sizeof(last[0])), 0);
	}
}

TEST_F(SDMTrellisVulkanTest, runUnequalBlocks_Low)
{
	sdmVulkanTestUnequalBlocks(e_sdmVulkanPathsLow);
}

TEST_F(SDMTrellisVulkanTest, runUnequalBlocks_High)
{
	sdmVulkanTestUnequalBlocks(e_sdmVulkanPathsHigh);
}

//-------------------------------------------------------------------------------------------
// Two runs of one block each, the second continuing from the first, must give the bits of one
// run over all the samples, and be equivalent to the CPU.

static void sdmVulkanTestContinues(SDMTrellisVulkanPaths paths)
{
	const int c_noSamples = 1 << 17;
	const int c_first = 50001;
	const std::vector<float> pcm = sdmVulkanTestSine(c_noSamples, 200.0, 0.5f);
	SDMVulkanRun whole;
	ASSERT_TRUE(whole.init(64, pcm, c_noSamples));
	ASSERT_TRUE(whole.run(paths));
	const std::vector<uint8_t> expect = whole.bits(0);

	SDMVulkanRun vulkan;
	ASSERT_TRUE(vulkan.init(64, pcm, c_noSamples));
	std::vector<uint8_t> actual;
	const int c_part[3] = { 0, c_first, c_noSamples };
	for(int part = 0; part < 2; part++)
	{
		const std::vector<float> samples(pcm.begin() + c_part[part], pcm.begin() + c_part[part + 1]);
		vulkan.block->prefBlockSamples = c_noSamples;
		ASSERT_EQ(sdmTrellisVulkanCalcBlockSize(vulkan.block.get(), static_cast<int>(samples.size())), 1);
		ASSERT_TRUE(sdmTrellisVulkanCopyToInput(vulkan.input.get(), samples.data(), 0, samples.size()));
		ASSERT_TRUE(vulkan.run(paths));
		const std::vector<uint8_t> bits = vulkan.bits(0);
		actual.insert(actual.end(), bits.begin(), bits.end());
	}
	EXPECT_TRUE(actual == expect);

	SDMTrellisVulkanCPU cpu;
	ASSERT_TRUE(cpu.init(64, 9, 32, 1));
	cpu.setMaxPathsOfAll(paths);
	std::vector<std::vector<uint8_t> > bitsCPU;
	ASSERT_TRUE(sdmVulkanTestRunCPU(cpu, whole.block.get(), pcm, bitsCPU));
	EXPECT_TRUE(sdmTestDSDStreamsEquivalent(bitsCPU[0].data(), actual.data(), c_noSamples, 64));
}

TEST_F(SDMTrellisVulkanTest, runContinues_Low)
{
	sdmVulkanTestContinues(e_sdmVulkanPathsLow);
}

TEST_F(SDMTrellisVulkanTest, runContinues_High)
{
	sdmVulkanTestContinues(e_sdmVulkanPathsHigh);
}

//-------------------------------------------------------------------------------------------
// The error of a DSD stream against its input in the audio band, as RMS in dB: 8th order
// Butterworth low pass at 20kHz over both, with the input delayed by the latency, as
// testerInBandErrorDB of the CUDA tests.

static double sdmVulkanTestInBandErrorDB(const std::vector<float>& x, const std::vector<uint8_t>& bits, int rate, int latency)
{
	const int N = static_cast<int>(x.size());
	std::vector<double> yd(N), yx(N, 0.0);
	for(int i = 0; i < N; i++)
	{
		yd[i] = (bits[i]) ? 1.0 : -1.0;
		if(i >= latency)
		{
			yx[i] = static_cast<double>(x[i - latency]);
		}
	}
	for(int k = 0; k < 4; k++)
	{
		const double Q = 1.0 / (2.0 * cos(static_cast<double>((2 * k) + 1) * c_SDMTrellisBlockPi / 16.0));
		const double w0 = 2.0 * c_SDMTrellisBlockPi * 20000.0 / (44100.0 * rate);
		const double alpha = sin(w0) / (2.0 * Q);
		const double a0 = 1.0 + alpha;
		const double b0 = ((1.0 - cos(w0)) / 2.0) / a0;
		const double b1 = 2.0 * b0;
		const double a1 = (-2.0 * cos(w0)) / a0;
		const double a2 = (1.0 - alpha) / a0;
		std::vector<double> *both[2] = { &yd, &yx };
		for(std::vector<double> *y : both)
		{
			double x1 = 0.0, x2 = 0.0, y1 = 0.0, y2 = 0.0;
			for(double& v : *y)
			{
				const double out = (b0 * v) + (b1 * x1) + (b0 * x2) - (a1 * y1) - (a2 * y2);
				x2 = x1;
				x1 = v;
				y2 = y1;
				y1 = out;
				v = out;
			}
		}
	}
	double num = 0.0, den = 0.0, err = 0.0;
	for(int i = N / 4; i < N; i++)
	{
		num += yd[i] * yx[i];
		den += yx[i] * yx[i];
	}
	for(int i = N / 4; i < N; i++)
	{
		const double e = yd[i] - ((num / den) * yx[i]);
		err += e * e;
	}
	return 20.0 * log10(sqrt(err / static_cast<double>(N - (N / 4))));
}

//-------------------------------------------------------------------------------------------

static void sdmVulkanTestCompareProcessRun(SDMTrellisVulkanPaths paths)
{
	const int c_noSamples = 1 << 17;
	std::vector<float> pcm(c_noSamples);
	for(int i = 0; i < c_noSamples; i++)
	{
		pcm[i] = static_cast<float>(0.5 * sin((static_cast<double>(i) * 2.0 * c_SDMTrellisBlockPi * 1000.0) / (44100.0 * 64)));
	}
	SDMVulkanRun vulkan;
	ASSERT_TRUE(vulkan.init(64, pcm, c_noSamples));
	ASSERT_TRUE(vulkan.run(paths));
	SDMTrellisVulkanCPU cpu;
	ASSERT_TRUE(cpu.init(64, 9, 32, 1));
	cpu.setMaxPathsOfAll(paths);
	std::vector<std::vector<uint8_t> > bitsCPU;
	ASSERT_TRUE(sdmVulkanTestRunCPU(cpu, vulkan.block.get(), pcm, bitsCPU));

	const double errVulkan = sdmVulkanTestInBandErrorDB(pcm, vulkan.bits(0), 64, 32);
	const double errCPU = sdmVulkanTestInBandErrorDB(pcm, bitsCPU[0], 64, 32);
	printf("%d paths, 20kHz band error: Vulkan %.1f dB, CPU %.1f dB\n", static_cast<int>(paths), errVulkan, errCPU);
	EXPECT_LT(errVulkan, -95.0);
	EXPECT_LT(errCPU, -95.0);
	EXPECT_NEAR(errVulkan, errCPU, 1.0);
}

TEST_F(SDMTrellisVulkanTest, compareProcessRun_Low)
{
	sdmVulkanTestCompareProcessRun(e_sdmVulkanPathsLow);
}

TEST_F(SDMTrellisVulkanTest, compareProcessRun_High)
{
	sdmVulkanTestCompareProcessRun(e_sdmVulkanPathsHigh);
}

//-------------------------------------------------------------------------------------------
// Splicing
//-------------------------------------------------------------------------------------------

TEST_F(SDMTrellisVulkanTest, stepSpliceFilterAndSpliceEnergy)
{
	const int c_noSignals = 4;
	const int c_noSamples = 128;
	const int c_order = c_SDMTrellisBlockSpliceOrder;

	std::vector<float> x;
	std::vector<double> zExpect, eExpect;
	struct SDMTrellisSpliceFilter design;
	initSDMTrellisSpliceFilter(64, 44100, &design);
	for(int idx = 0; idx < c_noSignals; idx++)
	{
		const std::vector<float> signal = sdmVulkanTestSine(c_noSamples, 1.0 * (idx + 1), 0.5f);
		x.insert(x.end(), signal.begin(), signal.end());
		double z[c_order], zNext[c_order];
		memset(z, 0, sizeof(z));
		for(float v : signal)
		{
			stepSDMTrellisSpliceFilter(&design, z, zNext, static_cast<double>(v));
			memcpy(z, zNext, sizeof(z));
			eExpect.push_back(spliceSDMTrellisEnergy(&design, z));
		}
		zExpect.insert(zExpect.end(), z, z + c_order);
	}

	SDMTrellisSpliceFilterVulkan filter;
	ASSERT_TRUE(initSDMTrellisSpliceFilterVulkan(64, 44100, &filter));
	std::vector<float> z(c_noSignals * c_order), energy(x.size());
	ASSERT_TRUE(testSDMTrellisVulkanSpliceFilter(&filter, x.data(), c_noSignals, c_noSamples, z.data(), energy.data()));
	for(size_t i = 0; i < z.size(); i++)
	{
		EXPECT_NEAR(z[i], zExpect[i], 0.00001) << "state " << i;
	}
	for(size_t i = 0; i < energy.size(); i++)
	{
		EXPECT_NEAR(energy[i], eExpect[i], 0.0005) << "energy " << i;
	}
}

//-------------------------------------------------------------------------------------------

static void sdmVulkanTestFindSplice(int dsdRate, SDMTrellisVulkanPaths paths)
{
	const std::vector<float> pcm = sdmVulkanTestSine(dsdRate * 44100, 200.0, 0.8f);
	SDMVulkanRun vulkan;
	ASSERT_TRUE(vulkan.init(dsdRate, pcm, dsdRate * 2048));
	ASSERT_TRUE(vulkan.run(paths));
	const int noBlocks = vulkan.block->noBlocks;

	SDMTrellisVulkanCPU cpu;
	ASSERT_TRUE(cpu.init(dsdRate, 9, 32));
	std::vector<std::vector<uint8_t> > bits(noBlocks);
	std::vector<SDMTrellisBlock<float>::BlockJob> jobs(noBlocks);
	std::vector<SDMTrellisBlock<float>::SpliceJob> splices(noBlocks - 1);
	for(int idx = 0; idx < noBlocks; idx++)
	{
		bits[idx] = vulkan.bits(idx);
		jobs[idx].index = idx;
		jobs[idx].start = vulkan.block->block[idx].start;
		jobs[idx].end = vulkan.block->block[idx].to;
		jobs[idx].bits = bits[idx].data();
		jobs[idx].firstIntegrator = 0.0;
		if(idx > 0)
		{
			splices[idx - 1].index = idx;
			splices[idx - 1].to = vulkan.block->block[idx - 1].to;
			splices[idx - 1].from = splices[idx - 1].to - vulkan.block->overlay;
			splices[idx - 1].splice = splices[idx - 1].to - (vulkan.block->overlay / 2);
			splices[idx - 1].minEnergy = 0.0;
		}
	}
	cpu.findSplices(jobs, splices);

	ASSERT_TRUE(sdmTrellisVulkanFindSplices(vulkan.block.get(), vulkan.output.get(), noBlocks));
	for(int idx = 0; idx < noBlocks - 1; idx++)
	{
		EXPECT_NEAR(vulkan.block->block[idx].minEnergy, splices[idx].minEnergy, 0.000001) << "splice " << idx;
		EXPECT_LT(abs(splices[idx].splice - vulkan.block->block[idx].splice), 16) << "splice " << idx;
	}
}

TEST_F(SDMTrellisVulkanTest, findSplice_Low)
{
	sdmVulkanTestFindSplice(64, e_sdmVulkanPathsLow);
}

TEST_F(SDMTrellisVulkanTest, findSplice_High)
{
	sdmVulkanTestFindSplice(64, e_sdmVulkanPathsHigh);
}

//-------------------------------------------------------------------------------------------
// Packing
//-------------------------------------------------------------------------------------------

// The packed bytes by their definition, one sample at a time.

static std::vector<uint8_t> sdmVulkanTestExpectPacked(const SDMTrellisBlockDataVulkan *block, const std::vector<std::vector<uint8_t> >& bits,
	int noOutBytes, bool isLSB)
{
	std::vector<uint8_t> out(noOutBytes, 0);
	int pos = 0;
	for(int blk = 0; blk < block->noBlocks; blk++)
	{
		const int end = (blk < (block->noBlocks - 1)) ? block->block[blk].splice : block->block[blk].to;
		for(; pos < end && (pos >> 3) < noOutBytes; pos++)
		{
			if(bits[blk][pos - block->block[blk].start])
			{
				out[pos >> 3] |= static_cast<uint8_t>((isLSB) ? (0x01 << (pos & 7)) : (0x80 >> (pos & 7)));
			}
		}
	}
	return out;
}

//-------------------------------------------------------------------------------------------
// Blocks of noSamples samples in all, filled with random bits.

static void sdmVulkanTestRandomBlocks(std::mt19937& rng, int noSamples, int prefBlockSamples, SDMVulkanRun& vulkan, std::vector<std::vector<uint8_t> >& bits)
{
	const std::vector<float> pcm(noSamples, 0.0f);
	ASSERT_TRUE(vulkan.init(64, pcm, prefBlockSamples));
	ASSERT_TRUE(vulkan.setRandomBits(rng));
	bits.clear();
	for(int blk = 0; blk < vulkan.block->noBlocks; blk++)
	{
		bits.push_back(vulkan.bits(blk));
	}
}

//-------------------------------------------------------------------------------------------

static void sdmVulkanTestPack(bool isLSB)
{
	const int c_noSamples = 64 * 44100;
	const int c_noTests = 100;
	std::mt19937 rng(1);
	SDMVulkanRun vulkan;
	std::vector<std::vector<uint8_t> > bits;
	sdmVulkanTestRandomBlocks(rng, c_noSamples, 64 * 2048, vulkan, bits);
	if(::testing::Test::HasFatalFailure())
	{
		return;
	}
	SDMTrellisBlockDataVulkan *block = vulkan.block.get();
	const int noOutBytes = c_noSamples >> 3;
	std::vector<uint8_t> output(noOutBytes);
	for(int test = 0; test < c_noTests; test++)
	{
		for(int idx = 0; idx < block->noBlocks - 1; idx++)
		{
			// The first 64 tests put the splices at every position within a byte and a word.
			const int pos = (test < 64) ? ((test + idx) & 63) : static_cast<int>(rng() % block->overlay);
			block->block[idx].splice = block->block[idx].to - block->overlay + pos;
		}
		ASSERT_TRUE(sdmTrellisVulkanPack(block, vulkan.output.get(), output.data(), noOutBytes, isLSB));
		ASSERT_TRUE(output == sdmVulkanTestExpectPacked(block, bits, noOutBytes, isLSB)) << "test " << test;
	}
}

TEST_F(SDMTrellisVulkanTest, packBytesLSB)
{
	sdmVulkanTestPack(true);
}

TEST_F(SDMTrellisVulkanTest, packBytesMSB)
{
	sdmVulkanTestPack(false);
}

//-------------------------------------------------------------------------------------------
// Several splices within the same 32 samples, sizes that are not a whole number of words, and
// more bytes than there are samples for.

TEST_F(SDMTrellisVulkanTest, packShortBlocks)
{
	std::mt19937 rng(2);
	const int c_noBlocks = 40;
	SDMVulkanRun vulkan;
	const std::vector<float> pcm(4096, 0.0f);
	ASSERT_TRUE(vulkan.init(64, pcm, 4096));
	SDMTrellisBlockDataVulkan *block = vulkan.block.get();
	block->noBlocks = c_noBlocks;
	int splice = 0;
	for(int blk = 0; blk < c_noBlocks; blk++)
	{
		block->block[blk].start = (std::max)(splice - static_cast<int>(rng() % 40), 0);
		splice += static_cast<int>(rng() % 30);
		block->block[blk].splice = splice;
		block->block[blk].to = splice + 100;
	}
	block->block[0].start = 0;
	ASSERT_TRUE(reallocIfRequiredSDMTrellisVulkanBlockOutput(block, vulkan.output.get()));
	ASSERT_TRUE(vulkan.setRandomBits(rng));
	std::vector<std::vector<uint8_t> > bits;
	for(int blk = 0; blk < c_noBlocks; blk++)
	{
		bits.push_back(vulkan.bits(blk));
	}
	const int c_total = block->block[c_noBlocks - 1].to;
	for(int noOutBytes = 1; noOutBytes < (c_total >> 3) + 20; noOutBytes++)
	{
		for(int lsb = 0; lsb < 2; lsb++)
		{
			std::vector<uint8_t> output(noOutBytes + 1, 0xa5);
			ASSERT_TRUE(sdmTrellisVulkanPack(block, vulkan.output.get(), output.data(), noOutBytes, lsb != 0));
			EXPECT_EQ(output.back(), 0xa5);
			output.pop_back();
			ASSERT_TRUE(output == sdmVulkanTestExpectPacked(block, bits, noOutBytes, lsb != 0)) << noOutBytes << " bytes";
		}
	}
}

//-------------------------------------------------------------------------------------------

TEST_F(SDMTrellisVulkanTest, packByBlock)
{
	std::mt19937 rng(3);
	const int c_noSamples = 8 * 100003;
	const int c_noBytes = c_noSamples >> 3;
	const int c_blkSize = 4096;
	SDMVulkanRun vulkan;
	std::vector<std::vector<uint8_t> > bits;
	sdmVulkanTestRandomBlocks(rng, c_noSamples, 64 * 2048, vulkan, bits);
	ASSERT_FALSE(::testing::Test::HasFatalFailure());
	SDMTrellisBlockDataVulkan *block = vulkan.block.get();
	for(int idx = 0; idx < block->noBlocks - 1; idx++)
	{
		block->block[idx].splice = block->block[idx].to - 1 - static_cast<int>(rng() % block->overlay);
	}
	const int noOut = (c_noBytes + c_blkSize - 1) / c_blkSize;
	for(int lsb = 0; lsb < 2; lsb++)
	{
		std::vector<std::vector<uint8_t> > blocks(noOut, std::vector<uint8_t>(c_blkSize, 0xa5));
		std::vector<uint8_t *> outBlocks;
		for(std::vector<uint8_t>& b : blocks)
		{
			outBlocks.push_back(b.data());
		}
		std::vector<uint8_t> whole(c_noBytes);
		ASSERT_TRUE(sdmTrellisVulkanPackByBlock(block, vulkan.output.get(), c_noBytes, lsb != 0, outBlocks, c_blkSize, whole.data()));
		const std::vector<uint8_t> expect = sdmVulkanTestExpectPacked(block, bits, c_noBytes, lsb != 0);
		EXPECT_TRUE(whole == expect);
		for(int i = 0; i < noOut * c_blkSize; i++)
		{
			// The end of the last block, which is short, is left alone.
			ASSERT_EQ(blocks[i / c_blkSize][i % c_blkSize], (i < c_noBytes) ? expect[i] : 0xa5) << "byte " << i;
		}
	}
}

//-------------------------------------------------------------------------------------------
// The whole pipeline
//-------------------------------------------------------------------------------------------

// The limit for the windows with a join at DSD64, as for the joins of the CPU version in
// SDMTrellisBlockTest. At this rate a join leaves a residue of up to about -84 dB in the audio
// band, on the CPU as on the GPU, and the two versions do not join at the same positions.
constexpr double c_sdmVulkanTestJoinDB = -80.0;

//-------------------------------------------------------------------------------------------
// The levels of (expect - actual) in the audio band, measured over the windows of
// sdmTestCompareDSDStreams: the worst window with a join in it, or with what the low pass makes
// of a join before it, and the worst of the others.

static void sdmVulkanTestJoinLevels(const std::vector<uint8_t>& expect, const std::vector<uint8_t>& actual, int dsdRate,
	const std::vector<int>& joins, double *joinDB, double *otherDB)
{
	const int c_latency = 32;
	const int window = c_SDMTestWindowPerRate * dsdRate;
	const int noSamples = static_cast<int>(expect.size());
	struct SDMTrellisSpliceFilter filter;
	initSDMTrellisSpliceFilter(dsdRate, 44100, &filter);
	double z[c_SDMTrellisBlockSpliceOrder], zNext[c_SDMTrellisBlockSpliceOrder];
	memset(z, 0, sizeof(z));
	double worstJoin = 1.0e-30, worstOther = 1.0e-30;
	for(int start = 0; start + window <= noSamples; start += window)
	{
		double sum = 0.0;
		for(int i = start; i < start + window; i++)
		{
			const double d = stepSDMTrellisSpliceFilter(&filter, z, zNext, 2.0 * (static_cast<double>(expect[i]) - static_cast<double>(actual[i])));
			memcpy(z, zNext, sizeof(z));
			sum += d * d;
		}
		bool hasJoin = false;
		for(int join : joins)
		{
			hasJoin = hasJoin || ((start + window) > join && start < (join + c_latency + window));
		}
		double& worst = (hasJoin) ? worstJoin : worstOther;
		worst = (std::max)(worst, sum / window);
	}
	*joinDB = 10.0 * log10(worstJoin);
	*otherDB = 10.0 * log10(worstOther);
}

//-------------------------------------------------------------------------------------------

static std::vector<uint8_t> sdmVulkanTestUnpackLSB(const std::vector<uint8_t>& packed)
{
	std::vector<uint8_t> bits(packed.size() * 8);
	for(size_t i = 0; i < bits.size(); i++)
	{
		bits[i] = (packed[i >> 3] >> (i & 7)) & 1;
	}
	return bits;
}

//-------------------------------------------------------------------------------------------

static void sdmVulkanTestPipeline(int dsdRate, SDMTrellisVulkanPaths paths)
{
	const int c_noSamples = dsdRate * 16384;
	const std::vector<float> pcm = sdmVulkanTestSine(c_noSamples, 200.0, 0.8f);
	SDMVulkanRun vulkan;
	ASSERT_TRUE(vulkan.init(dsdRate, pcm, dsdRate * 2048));
	ASSERT_EQ(vulkan.block->noBlocks, 8);
	ASSERT_TRUE(vulkan.run(paths));
	ASSERT_TRUE(sdmTrellisVulkanFindSplices(vulkan.block.get(), vulkan.output.get(), vulkan.block->noBlocks));

	SDMTrellisVulkanCPU cpu;
	ASSERT_TRUE(cpu.init(dsdRate, 9, 32, 8, 0, 0, dsdRate * 1024));
	cpu.setMaxPathsOfAll(paths);
	const int noBytes = c_noSamples >> 3;
	std::vector<uint8_t> packedCPU(noBytes), packed(noBytes);
	ASSERT_EQ(cpu.process(pcm.data(), c_noSamples, packedCPU.data(), noBytes, true), noBytes);
	ASSERT_EQ(cpu.lastNoBlocks(), 8);
	std::vector<int> joins = cpu.lastSplicePoints();
	for(int blk = 0; blk < vulkan.block->noBlocks - 1; blk++)
	{
		joins.push_back(vulkan.block->block[blk].splice);
	}
	ASSERT_EQ(joins.size(), 14U);

	for(int lsb = 0; lsb < 2; lsb++)
	{
		ASSERT_TRUE(sdmTrellisVulkanPack(vulkan.block.get(), vulkan.output.get(), packed.data(), noBytes, lsb != 0));
		std::vector<uint8_t> expect(c_noSamples), actual(c_noSamples);
		for(int i = 0; i < c_noSamples; i++)
		{
			expect[i] = (packedCPU[i >> 3] >> (i & 7)) & 1;
			actual[i] = (packed[i >> 3] >> ((lsb) ? (i & 7) : (7 - (i & 7)))) & 1;
		}
		SDMStreamComparison cmp;
		EXPECT_TRUE(sdmTestDSDStreamsEquivalent(expect.data(), actual.data(), c_noSamples, dsdRate,
			(dsdRate == 64) ? c_sdmVulkanTestJoinDB : c_SDMTestMaxDifferenceDB, &cmp));
		double joinDB = 0.0, otherDB = 0.0;
		sdmVulkanTestJoinLevels(expect, actual, dsdRate, joins, &joinDB, &otherDB);
		EXPECT_LE(otherDB, c_SDMTestMaxDifferenceDB);
		// Both ways to measure must agree.
		EXPECT_NEAR((std::max)(joinDB, otherDB), cmp.worstDifferenceDB, 0.1);
		if(lsb == 0)
		{
			printf("DSD%d %d paths, windows with a join at most %.1fdB, the others %.1fdB\n", dsdRate, static_cast<int>(paths), joinDB, otherDB);
			printf("DSD%d %d paths, whole pipeline, CPU vs Vulkan: at most %.1fdB in the audio band\n", dsdRate, static_cast<int>(paths), cmp.worstDifferenceDB);
		}
	}
}

TEST_F(SDMTrellisVulkanTest, pipelineEndToEndDSD64)
{
	sdmVulkanTestPipeline(64, e_sdmVulkanPathsLow);
	sdmVulkanTestPipeline(64, e_sdmVulkanPathsHigh);
}

TEST_F(SDMTrellisVulkanTest, pipelineEndToEndDSD256)
{
	sdmVulkanTestPipeline(256, e_sdmVulkanPathsLow);
	sdmVulkanTestPipeline(256, e_sdmVulkanPathsHigh);
}

//-------------------------------------------------------------------------------------------
// The joins at DSD64 against one unbroken stream of the CPU: over a number of tones the worst
// of the GPU is at most 3 dB above the worst of the CPU's own joins.

static void sdmVulkanTestJoinQuality(SDMTrellisVulkanPaths paths)
{
	const int c_dsdRate = 64;
	const int c_noTones = 12;
	const int c_noSamples = c_dsdRate * 16384;
	const int c_noBytes = c_noSamples >> 3;
	double worstCPU = c_SDMTestSilenceDB, worstVulkan = c_SDMTestSilenceDB;
	for(int tone = 0; tone < c_noTones; tone++)
	{
		std::vector<float> pcm(c_noSamples);
		for(int i = 0; i < c_noSamples; i++)
		{
			pcm[i] = static_cast<float>(0.8 * sin((2.0 * c_SDMTrellisBlockPi * (200.0 + (13.0 * tone)) * (i + 1)) / c_noSamples));
		}
		std::vector<uint8_t> unbroken(c_noBytes), blocks(c_noBytes), packed(c_noBytes);
		SDMTrellisVulkanCPU one, eight;
		ASSERT_TRUE(one.init(c_dsdRate, 9, 32, 1));
		one.setMaxPathsOfAll(paths);
		ASSERT_EQ(one.process(pcm.data(), c_noSamples, unbroken.data(), c_noBytes, true), c_noBytes);
		ASSERT_EQ(one.lastNoBlocks(), 1);
		ASSERT_TRUE(eight.init(c_dsdRate, 9, 32, 8, 0, 0, c_dsdRate * 1024));
		eight.setMaxPathsOfAll(paths);
		ASSERT_EQ(eight.process(pcm.data(), c_noSamples, blocks.data(), c_noBytes, true), c_noBytes);
		ASSERT_EQ(eight.lastNoBlocks(), 8);

		SDMVulkanRun vulkan;
		ASSERT_TRUE(vulkan.init(c_dsdRate, pcm, c_dsdRate * 2048));
		ASSERT_EQ(vulkan.block->noBlocks, 8);
		ASSERT_TRUE(vulkan.run(paths));
		ASSERT_TRUE(sdmTrellisVulkanFindSplices(vulkan.block.get(), vulkan.output.get(), vulkan.block->noBlocks));
		ASSERT_TRUE(sdmTrellisVulkanPack(vulkan.block.get(), vulkan.output.get(), packed.data(), c_noBytes, true));

		const std::vector<uint8_t> expect = sdmVulkanTestUnpackLSB(unbroken);
		worstCPU = (std::max)(worstCPU, sdmTestCompareDSDStreams(expect.data(), sdmVulkanTestUnpackLSB(blocks).data(), c_noSamples, c_dsdRate).worstDifferenceDB);
		worstVulkan = (std::max)(worstVulkan, sdmTestCompareDSDStreams(expect.data(), sdmVulkanTestUnpackLSB(packed).data(), c_noSamples, c_dsdRate).worstDifferenceDB);
	}
	printf("DSD%d %d paths, joins against an unbroken stream, %d tones: CPU at most %.1fdB, Vulkan %.1fdB\n", c_dsdRate, static_cast<int>(paths),
		c_noTones, worstCPU, worstVulkan);
	EXPECT_LE(worstVulkan, worstCPU + 3.0);
	EXPECT_LE(worstVulkan, c_sdmVulkanTestJoinDB);
}

TEST_F(SDMTrellisVulkanTest, joinQualityDSD64_Low)
{
	sdmVulkanTestJoinQuality(e_sdmVulkanPathsLow);
}

TEST_F(SDMTrellisVulkanTest, joinQualityDSD64_High)
{
	sdmVulkanTestJoinQuality(e_sdmVulkanPathsHigh);
}

//-------------------------------------------------------------------------------------------
// The filters write straight into the input, several batches one after the other and without
// waiting. It must give the same bits as the same filters by way of host memory.

struct SDMVulkanTestFilterFree
{
	void operator()(FIRConvAddOverlapVulkan_Data *p) const { FIRConvAddOverlapVulkan_Free(p); }
};
typedef std::unique_ptr<FIRConvAddOverlapVulkan_Data, SDMVulkanTestFilterFree> SDMVulkanTestFilterPtr;

static std::vector<double> sdmVulkanTestHalfBand(int noTaps)
{
	std::vector<double> h(noTaps);
	const int middle = noTaps / 2;
	for(int i = 0; i < noTaps; i++)
	{
		const double t = c_SDMTrellisBlockPi * 0.5 * static_cast<double>(i - middle);
		const double window = 0.5 - (0.5 * cos((2.0 * c_SDMTrellisBlockPi * i) / (noTaps - 1)));
		h[i] = 0.5 * window * ((i == middle) ? 1.0 : (sin(t) / t));
	}
	return h;
}

TEST_F(SDMTrellisVulkanTest, inputFromFIRFilter)
{
	const int c_batch = 4;
	const int c_noCalls = 5;
	const int c_L[2] = { 2048, 4096 };
	const int c_inCall = c_batch * (c_L[0] / 2);
	const int c_outCall = c_batch * c_L[0] * 2;
	std::vector<float> pcm(c_noCalls * c_inCall);
	for(size_t i = 0; i < pcm.size(); i++)
	{
		pcm[i] = static_cast<float>(0.5 * sin(static_cast<double>(i) * 0.01));
	}

	std::vector<uint8_t> bits[2];
	std::vector<float> samples(c_noCalls * c_outCall);
	for(int way = 0; way < 2; way++)
	{
		SDMVulkanTestFilterPtr filter[2];
		for(int s = 0; s < 2; s++)
		{
			const std::vector<double> h = sdmVulkanTestHalfBand(c_L[s] + 1);
			filter[s].reset(FIRConvAddOverlapVulkan_InitBatch(h.data(), c_L[s] + 1, c_L[s], 2 * c_batch));
			ASSERT_TRUE(filter[s] != nullptr);
		}
		SDMTrellisVulkanPaths paths = e_sdmVulkanPathsLow;
		SDMVulkanRun vulkan;
		ASSERT_TRUE(vulkan.init(64, std::vector<float>(c_noCalls * c_outCall, 0.0f), c_noCalls * c_outCall));
		for(int call = 0; call < c_noCalls; call++)
		{
			const FIRConvVulkanBuffer *stage = FIRConvAddOverlapVulkan_OctaveUpscale_ProcessBatch_HostToDevice(&pcm[call * c_inCall], c_batch, filter[0].get());
			ASSERT_TRUE(stage != nullptr);
			stage = FIRConvAddOverlapVulkan_OctaveUpscale_ProcessBatch_Device(stage, c_batch, filter[1].get());
			ASSERT_TRUE(stage != nullptr);
			if(way == 0)
			{
				ASSERT_TRUE(FIRConvAddOverlapVulkan_CopyToHost(stage, &samples[call * c_outCall], c_outCall));
			}
			else
			{
				ASSERT_TRUE(sdmTrellisVulkanCopyFIRToInput(vulkan.input.get(), stage, call * c_outCall, c_outCall));
			}
			// More samples than the filter made, or than there is room for.
			EXPECT_FALSE(sdmTrellisVulkanCopyFIRToInput(vulkan.input.get(), stage, 0, (2 * c_outCall) + 1));
			EXPECT_FALSE(sdmTrellisVulkanCopyFIRToInput(vulkan.input.get(), stage, ((c_noCalls - 1) * c_outCall) + 1, c_outCall));
		}
		if(way == 0)
		{
			ASSERT_TRUE(sdmTrellisVulkanCopyToInput(vulkan.input.get(), samples.data(), 0, samples.size()));
			float peak = 0.0f;
			for(float x : samples)
			{
				peak = (std::max)(peak, fabsf(x));
			}
			EXPECT_GT(peak, 0.4f);
		}
		ASSERT_TRUE(vulkan.run(paths));
		bits[way] = vulkan.bits(0);
	}
	EXPECT_TRUE(bits[0] == bits[1]);
}

//-------------------------------------------------------------------------------------------
// Straight after the copy the filter makes other samples and is freed: the trellis must still get
// the first ones. In several rounds, each with new buffers in the memory of the ones before.

TEST_F(SDMTrellisVulkanTest, inputFromFreedFilter)
{
	const int c_L = 65536;
	const int c_noCalls = 4;
	const int c_noRounds = 6;
	const std::vector<double> h = sdmVulkanTestHalfBand(c_L + 1);
	std::vector<float> pcm((c_noCalls * c_L) / 2);
	for(size_t i = 0; i < pcm.size(); i++)
	{
		pcm[i] = static_cast<float>(0.5 * sin(static_cast<double>(i) * 0.002));
	}
	const std::vector<float> loud(c_L / 2, 1.0f);
	std::vector<uint8_t> expect;
	for(int round = 0; round < c_noRounds; round++)
	{
		SDMVulkanTestFilterPtr filter(FIRConvAddOverlapVulkan_InitBatch(h.data(), c_L + 1, c_L, 1));
		ASSERT_TRUE(filter != nullptr);
		SDMVulkanRun vulkan;
		ASSERT_TRUE(vulkan.init(64, std::vector<float>(c_noCalls * c_L, 0.0f), 65536));
		for(int call = 0; call < c_noCalls; call++)
		{
			const FIRConvVulkanBuffer *samples = FIRConvAddOverlapVulkan_OctaveUpscale_ProcessBatch_HostToDevice(&pcm[(call * c_L) / 2], 1, filter.get());
			ASSERT_TRUE(samples != nullptr);
			ASSERT_TRUE(sdmTrellisVulkanCopyFIRToInput(vulkan.input.get(), samples, call * c_L, c_L));
		}
		if(round > 0)
		{
			ASSERT_TRUE(FIRConvAddOverlapVulkan_OctaveUpscale_ProcessBatch_HostToDevice(loud.data(), 1, filter.get()) != nullptr);
			filter.reset();
		}
		ASSERT_TRUE(vulkan.run(e_sdmVulkanPathsLow));
		std::vector<uint8_t> bits;
		for(int blk = 0; blk < vulkan.block->noBlocks; blk++)
		{
			const std::vector<uint8_t> part = vulkan.bits(blk);
			bits.insert(bits.end(), part.begin(), part.end());
		}
		if(round == 0)
		{
			expect = bits;
		}
		EXPECT_TRUE(bits == expect) << "round " << round;
	}
}

//-------------------------------------------------------------------------------------------
// Two channels on two threads, each with its own data: the bits are those of one after the other.

TEST_F(SDMTrellisVulkanTest, runOnTwoThreads)
{
	const int c_noRuns = 4;
	SDMVulkanRun runs[2];
	std::vector<uint32_t> expect[2];
	SDMTrellisDataVulkan start[2];
	for(int i = 0; i < 2; i++)
	{
		ASSERT_TRUE(runs[i].init(64, sdmVulkanTestSine(64 * 8192, 100.0 * (i + 1), 0.5f), 16384));
		start[i] = runs[i].block->trellis;
		ASSERT_TRUE(runs[i].run(e_sdmVulkanPathsHigh));
		runs[i].bits(0);
		expect[i] = runs[i].words;
	}
	ASSERT_FALSE(expect[0] == expect[1]);
	bool isGood[2] = { true, true };
	std::vector<std::thread> threads;
	for(int i = 0; i < 2; i++)
	{
		threads.emplace_back([&, i]()
		{
			for(int run = 0; run < c_noRuns; run++)
			{
				runs[i].block->trellis = start[i];
				isGood[i] = runs[i].run(e_sdmVulkanPathsHigh) && isGood[i];
				runs[i].bits(0);
				isGood[i] = (runs[i].words == expect[i]) && isGood[i];
			}
		});
	}
	for(std::thread& thread : threads)
	{
		thread.join();
	}
	EXPECT_TRUE(isGood[0]);
	EXPECT_TRUE(isGood[1]);
}

//-------------------------------------------------------------------------------------------
// Everything made, used and freed over and over: the GPU memory of the program must not grow.

TEST_F(SDMTrellisVulkanTest, freesItsMemory)
{
	const std::vector<float> pcm = sdmVulkanTestSine(1 << 22, 1000.0, 0.5f);
	size_t early = 0, during = 0;
	for(int i = 0; i < 40; i++)
	{
		SDMVulkanRun vulkan;
		ASSERT_TRUE(vulkan.init(64, pcm, 65536));
		ASSERT_TRUE(vulkan.run(e_sdmVulkanPathsLow));
		ASSERT_TRUE(sdmTrellisVulkanFindSplices(vulkan.block.get(), vulkan.output.get(), vulkan.block->noBlocks));
		std::vector<uint8_t> packed(pcm.size() >> 3);
		ASSERT_TRUE(sdmTrellisVulkanPack(vulkan.block.get(), vulkan.output.get(), packed.data(), static_cast<int>(packed.size()), true));
		during = omegaVulkanMemoryUsed();
		vulkan = SDMVulkanRun();
		if(i == 4)
		{
			early = omegaVulkanMemoryUsed();
		}
	}
	const size_t late = omegaVulkanMemoryUsed();
	if(!during)
	{
		GTEST_SKIP() << "the driver does not tell how much memory is used";
	}
	printf("TARGET trellis memory early=%.2f MB during=%.2f MB late=%.2f MB\n", early / 1048576.0, during / 1048576.0, late / 1048576.0);
	EXPECT_LT(late, early + (static_cast<size_t>(2) << 20));
}

//-------------------------------------------------------------------------------------------

TEST_F(SDMTrellisVulkanTest, invalidArguments)
{
	const std::vector<float> pcm(1 << 16, 0.0f);
	SDMVulkanRun vulkan;
	ASSERT_TRUE(vulkan.init(64, pcm, 1 << 15));
	SDMTrellisBlockDataVulkan *block = vulkan.block.get();
	ASSERT_EQ(block->noBlocks, 2);
	SDMTrellisDataVulkan trellis;
	EXPECT_FALSE(initSDMTrellisVulkan(64, 3, false, &trellis));
	EXPECT_FALSE(initSDMTrellisVulkan(64, 14, false, &trellis));
	EXPECT_FALSE(initSDMTrellisVulkan(65, 9, false, &trellis));
	EXPECT_FALSE(initSDMTrellisVulkan(64, 9, false, nullptr));

	// It works, and then with one thing wrong at a time it does not.
	const SDMTrellisVulkanPaths c_low = e_sdmVulkanPathsLow;
	ASSERT_TRUE(vulkan.run(c_low));
	ASSERT_TRUE(sdmTrellisVulkanFindSplices(block, vulkan.output.get(), 2));
	std::vector<uint8_t> out(1 << 13);
	ASSERT_TRUE(sdmTrellisVulkanPack(block, vulkan.output.get(), out.data(), 1 << 13, true));

	EXPECT_FALSE(runSDMTrellisVulkan(block, vulkan.input.get(), vulkan.output.get(), 0, c_low));
	EXPECT_FALSE(runSDMTrellisVulkan(block, vulkan.input.get(), vulkan.output.get(), 3, c_low));
	EXPECT_FALSE(runSDMTrellisVulkan(block, vulkan.input.get(), vulkan.output.get(), 4097, c_low));
	EXPECT_FALSE(runSDMTrellisVulkan(block, vulkan.input.get(), vulkan.output.get(), 2, static_cast<SDMTrellisVulkanPaths>(8)));
	EXPECT_FALSE(runSDMTrellisVulkan(block, nullptr, vulkan.output.get(), 2, c_low));
	EXPECT_FALSE(runSDMTrellisVulkan(block, vulkan.input.get(), nullptr, 2, c_low));
	EXPECT_FALSE(runSDMTrellisVulkan(nullptr, vulkan.input.get(), vulkan.output.get(), 2, c_low));

	// Block data that is not from allocateSDMTrellisVulkanBlockData.
	std::unique_ptr<SDMTrellisBlockDataVulkan> host(new SDMTrellisBlockDataVulkan(*block));
	EXPECT_FALSE(runSDMTrellisVulkan(host.get(), vulkan.input.get(), vulkan.output.get(), 2, c_low));

	// An order that the shaders cannot do.
	block->trellis.order = 14;
	EXPECT_FALSE(vulkan.run(c_low));
	block->trellis.order = 9;

	// Input and output that are too small.
	SDMVulkanInputPtr tooSmall(allocateSDMTrellisVulkanInput((1 << 16) - 1));
	ASSERT_TRUE(tooSmall != nullptr);
	EXPECT_FALSE(runSDMTrellisVulkan(block, tooSmall.get(), vulkan.output.get(), 2, c_low));
	EXPECT_FALSE(sdmTrellisVulkanCopyToInput(tooSmall.get(), pcm.data(), 0, pcm.size()));
	EXPECT_FALSE(sdmTrellisVulkanCopyToInput(tooSmall.get(), pcm.data(), 1 << 16, 1));
	EXPECT_FALSE(sdmTrellisVulkanCopyFIRToInput(tooSmall.get(), nullptr, 0, 1));
	EXPECT_TRUE(allocateSDMTrellisVulkanInput(0) == nullptr);
	SDMVulkanRun other;
	ASSERT_TRUE(other.init(64, std::vector<float>(1 << 14, 0.0f), 1 << 13));
	EXPECT_FALSE(runSDMTrellisVulkan(block, vulkan.input.get(), other.output.get(), 2, c_low));
	EXPECT_FALSE(sdmTrellisVulkanFindSplices(block, other.output.get(), 2));
	EXPECT_FALSE(sdmTrellisVulkanPack(block, other.output.get(), out.data(), 1 << 13, true));
	ASSERT_TRUE(reallocIfRequiredSDMTrellisVulkanBlockOutput(block, other.output.get()));
	EXPECT_TRUE(runSDMTrellisVulkan(block, vulkan.input.get(), other.output.get(), 2, c_low));

	// A splice outside of the blocks that it joins.
	const int splice = block->block[0].splice;
	block->block[0].splice = block->block[0].to + 1;
	EXPECT_FALSE(sdmTrellisVulkanPack(block, vulkan.output.get(), out.data(), 1 << 13, true));
	block->block[0].splice = block->block[1].start - 1;
	EXPECT_FALSE(sdmTrellisVulkanPack(block, vulkan.output.get(), out.data(), 1 << 13, true));
	block->block[0].splice = splice;
	EXPECT_FALSE(sdmTrellisVulkanPack(block, vulkan.output.get(), out.data(), 0, true));
	EXPECT_TRUE(sdmTrellisVulkanPack(block, vulkan.output.get(), out.data(), 1 << 13, true));
	block->prefBlockSamples = 0;
	EXPECT_EQ(sdmTrellisVulkanCalcBlockSize(block, 1 << 16), -1);
}

//-------------------------------------------------------------------------------------------

TEST_F(SDMTrellisVulkanTest, queryBlockDimensions)
{
	const int high = sdmTrellisVulkanQueryBlockDimensions(1, e_sdmVulkanPathsHigh);
	const int low = sdmTrellisVulkanQueryBlockDimensions(1, e_sdmVulkanPathsLow);
	printf("Blocks that fill the GPU: %d with 16 paths, %d with 32\n", low, high);
	EXPECT_GE(high, 32);
	EXPECT_EQ(low, 2 * high);
	EXPECT_EQ(sdmTrellisVulkanQueryBlockDimensions(2, e_sdmVulkanPathsHigh), high / 2);
	EXPECT_EQ(sdmTrellisVulkanQueryBlockDimensions(2, e_sdmVulkanPathsLow), high);
	EXPECT_EQ(sdmTrellisVulkanQueryBlockDimensions(1 << 20, e_sdmVulkanPathsLow), 1);
	EXPECT_EQ(sdmTrellisVulkanQueryBlockDimensions(0, e_sdmVulkanPathsHigh), -1);
	EXPECT_EQ(sdmTrellisVulkanQueryBlockDimensions(-1, e_sdmVulkanPathsLow), -1);
}

//-------------------------------------------------------------------------------------------
// Benchmarks. Only on an optimised build, on mains power and with nothing else running.
//-------------------------------------------------------------------------------------------

// 1 kHz at -6 dB plus noise at -40 dB.

static bool sdmVulkanTestBenchInput(SDMTrellisInputVulkan *input, int dsdRate, int64_t noSamples)
{
	const int64_t c_chunk = 1 << 20;
	const double step = (2.0 * c_SDMTrellisBlockPi * 1000.0) / (44100.0 * dsdRate);
	const float c_noise = static_cast<float>(0.01 * sqrt(3.0) / 2147483648.0);
	std::vector<float> pcm(c_chunk);
	uint32_t random = 1;
	for(int64_t pos = 0; pos < noSamples; pos += c_chunk)
	{
		double re = cos(step * static_cast<double>(pos)), im = sin(step * static_cast<double>(pos));
		const double cs = cos(step), sn = sin(step);
		for(int64_t i = 0; i < c_chunk; i++)
		{
			random ^= random << 13;
			random ^= random >> 17;
			random ^= random << 5;
			pcm[i] = static_cast<float>(0.5 * im) + (c_noise * static_cast<float>(static_cast<int32_t>(random)));
			const double next = (re * cs) - (im * sn);
			im = (re * sn) + (im * cs);
			re = next;
		}
		if(!sdmTrellisVulkanCopyToInput(input, pcm.data(), pos, (std::min)(c_chunk, noSamples - pos)))
		{
			return false;
		}
	}
	return true;
}

//-------------------------------------------------------------------------------------------
// Stopping a run: soon, and as if it had not been. The blocks are those of DSD1024, whose run
// takes more than a second.

TEST_F(SDMTrellisVulkanTest, runStops)
{
	const int c_noBlocks = 512, c_blockSize = 524288;
	const int noSamples = c_noBlocks * c_blockSize;
	SDMVulkanBlockPtr block(allocateSDMTrellisVulkanBlockData());
	ASSERT_TRUE(block != nullptr);
	ASSERT_TRUE(initSDMTrellisBlockVulkan(1024, 9, false, block.get()));
	block->prefBlockSamples = c_blockSize;
	ASSERT_EQ(sdmTrellisVulkanCalcBlockSize(block.get(), noSamples), c_noBlocks);
	SDMVulkanInputPtr input(allocateSDMTrellisVulkanInput(noSamples));
	SDMVulkanOutputPtr output(allocateSDMTrellisVulkanBlockOutput(block.get()));
	ASSERT_TRUE(input && output);
	ASSERT_TRUE(sdmVulkanTestBenchInput(input.get(), 1024, noSamples));
	const std::vector<uint8_t> start(reinterpret_cast<const uint8_t *>(&block->trellis), reinterpret_cast<const uint8_t *>(&block->trellis + 1));

	volatile bool isRunning = false;
	EXPECT_FALSE(runSDMTrellisVulkan(block.get(), input.get(), output.get(), c_noBlocks, e_sdmVulkanPathsLow, &isRunning));
	EXPECT_EQ(memcmp(start.data(), &block->trellis, start.size()), 0);

	for(int delay : { 20, 150, 400 })
	{
		isRunning = true;
		std::chrono::steady_clock::time_point stopped;
		std::thread stopper([&]()
		{
			std::this_thread::sleep_for(std::chrono::milliseconds(delay));
			stopped = std::chrono::steady_clock::now();
			isRunning = false;
		});
		const bool res = runSDMTrellisVulkan(block.get(), input.get(), output.get(), c_noBlocks, e_sdmVulkanPathsLow, &isRunning);
		const std::chrono::steady_clock::time_point ended = std::chrono::steady_clock::now();
		stopper.join();
		const double ms = std::chrono::duration<double, std::milli>(ended - stopped).count();
		printf("stopped after %d ms: ended %.0f ms later\n", delay, ms);
		EXPECT_FALSE(res);
		EXPECT_LT(ms, 250.0);
		EXPECT_EQ(memcmp(start.data(), &block->trellis, start.size()), 0);
	}

	// Afterwards, and with segments that wait for each other, the bits are those of a run without.
	int wordsPerBlock = 0;
	isRunning = true;
	const std::chrono::steady_clock::time_point t0 = std::chrono::steady_clock::now();
	ASSERT_TRUE(runSDMTrellisVulkan(block.get(), input.get(), output.get(), c_noBlocks, e_sdmVulkanPathsLow, &isRunning));
	const std::chrono::steady_clock::time_point t1 = std::chrono::steady_clock::now();
	const std::vector<uint32_t> bits = testSDMTrellisVulkanOutputWords(output.get(), &wordsPerBlock);
	ASSERT_FALSE(bits.empty());
	const std::vector<uint8_t> end(reinterpret_cast<const uint8_t *>(&block->trellis), reinterpret_cast<const uint8_t *>(&block->trellis + 1));
	memcpy(&block->trellis, start.data(), start.size());
	const std::chrono::steady_clock::time_point t2 = std::chrono::steady_clock::now();
	ASSERT_TRUE(runSDMTrellisVulkan(block.get(), input.get(), output.get(), c_noBlocks, e_sdmVulkanPathsLow));
	const std::chrono::steady_clock::time_point t3 = std::chrono::steady_clock::now();
	printf("a run that can be stopped takes %.0f ms, one that cannot %.0f ms\n", std::chrono::duration<double, std::milli>(t1 - t0).count(),
		std::chrono::duration<double, std::milli>(t3 - t2).count());
	EXPECT_TRUE(bits == testSDMTrellisVulkanOutputWords(output.get(), &wordsPerBlock));
	EXPECT_EQ(memcmp(end.data(), &block->trellis, end.size()), 0);
}

//-------------------------------------------------------------------------------------------
// How long the first use of the trellis in a program takes. The shaders are kept on disk, so run it
// twice; the first time only counts once per installation and is for the start-up function.

TEST(SDMTrellisVulkanStart, speed_start)
{
	const std::chrono::steady_clock::time_point t0 = std::chrono::steady_clock::now();
	if(!isSDMTrellisVulkanAvailable())
	{
		GTEST_SKIP() << "No GPU for the Vulkan trellis";
	}
	printf("BENCH start trellis_ms=%.0f\n", std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count());
}

//-------------------------------------------------------------------------------------------
// The whole pipeline with the blocks that PCMToDSDTrellis uses for each rate.

TEST_F(SDMTrellisVulkanTest, speed_Rates)
{
	const struct { int dsdRate, noBlocks, blockSize; } c_rates[] = { { 64, 32, 131072 }, { 128, 64, 131072 }, { 256, 128, 262144 },
		{ 512, 512, 262144 }, { 1024, 1024, 524288 } };
	for(const auto& r : c_rates)
	{
		const int noSamples = r.noBlocks * r.blockSize;
		SDMVulkanBlockPtr block(allocateSDMTrellisVulkanBlockData());
		ASSERT_TRUE(block != nullptr);
		ASSERT_TRUE(initSDMTrellisBlockVulkan(r.dsdRate, 9, false, block.get()));
		block->prefBlockSamples = r.blockSize;
		ASSERT_EQ(sdmTrellisVulkanCalcBlockSize(block.get(), noSamples), r.noBlocks);
		SDMVulkanInputPtr input(allocateSDMTrellisVulkanInput(noSamples));
		SDMVulkanOutputPtr output(allocateSDMTrellisVulkanBlockOutput(block.get()));
		ASSERT_TRUE(input && output);
		ASSERT_TRUE(sdmVulkanTestBenchInput(input.get(), r.dsdRate, noSamples));
		std::vector<uint8_t> packed(noSamples >> 3);
		for(SDMTrellisVulkanPaths paths : { e_sdmVulkanPathsLow, e_sdmVulkanPathsHigh })
		{
			// Of the runs after the first the one with the median wall time.
			std::vector<std::pair<double, SDMTrellisVulkanTimes> > times;
			const int noRuns = (r.dsdRate < 1024) ? 4 : 2;
			for(int run = 0; run < noRuns; run++)
			{
				const std::chrono::steady_clock::time_point t0 = std::chrono::steady_clock::now();
				ASSERT_TRUE(runSDMTrellisVulkan(block.get(), input.get(), output.get(), r.noBlocks, paths));
				ASSERT_TRUE(sdmTrellisVulkanFindSplices(block.get(), output.get(), r.noBlocks));
				ASSERT_TRUE(sdmTrellisVulkanPack(block.get(), output.get(), packed.data(), noSamples >> 3, true));
				const std::chrono::steady_clock::time_point t1 = std::chrono::steady_clock::now();
				if(run > 0)
				{
					times.push_back({ std::chrono::duration<double, std::milli>(t1 - t0).count(), testSDMTrellisVulkanTimes(output.get()) });
				}
			}
			std::sort(times.begin(), times.end(), [](const std::pair<double, SDMTrellisVulkanTimes>& a, const std::pair<double, SDMTrellisVulkanTimes>& b) { return a.first < b.first; });
			const std::pair<double, SDMTrellisVulkanTimes> t = times[times.size() / 2];
			const double seconds = static_cast<double>(noSamples) / (44100.0 * r.dsdRate);
			printf("BENCH rate=%d paths=%d blocks=%d sums_ms=%.1f trellis_ms=%.1f splices_ms=%.1f pack_ms=%.1f wall_ms=%.1f realtime_stereo=%.2f\n", r.dsdRate,
				static_cast<int>(paths), r.noBlocks, t.second.sums * 1000.0, t.second.trellis * 1000.0, t.second.splices * 1000.0, t.second.pack * 1000.0,
				t.first, seconds * 1000.0 / (2.0 * t.first));
		}
	}
}

//-------------------------------------------------------------------------------------------
// The speed of the trellis shader alone, for finding the fastest design: resource/vulkan/sdmRun.comp.

TEST_F(SDMTrellisVulkanTest, speed_Trellis)
{
	const int c_blockSize = 65536;
	const int c_noRuns = 4;
	const int c_most = (std::max)((std::min)(sdmTrellisVulkanQueryBlockDimensions(1, e_sdmVulkanPathsLow), c_SDMTrellisVulkanMaxNoBlocks), 1024);
	const int noSamples = c_most * c_blockSize;
	SDMVulkanInputPtr input(allocateSDMTrellisVulkanInput(noSamples));
	ASSERT_TRUE(input != nullptr);
	ASSERT_TRUE(sdmVulkanTestBenchInput(input.get(), 64, noSamples));
	for(SDMTrellisVulkanPaths paths : { e_sdmVulkanPathsLow, e_sdmVulkanPathsHigh })
	{
		// The last one fills the GPU.
		std::vector<int> blocks = { 128, 512, 1024 };
		blocks.push_back((std::min)(sdmTrellisVulkanQueryBlockDimensions(1, paths), c_most));
		if(blocks[3] <= blocks[2])
		{
			blocks.pop_back();
		}
		for(int noBlocks : blocks)
		{
			SDMVulkanBlockPtr block(allocateSDMTrellisVulkanBlockData());
			ASSERT_TRUE(block != nullptr);
			ASSERT_TRUE(initSDMTrellisBlockVulkan(64, 9, false, block.get()));
			block->prefBlockSamples = c_blockSize;
			ASSERT_EQ(sdmTrellisVulkanCalcBlockSize(block.get(), noBlocks * c_blockSize), noBlocks);
			SDMVulkanOutputPtr output(allocateSDMTrellisVulkanBlockOutput(block.get()));
			ASSERT_TRUE(output != nullptr);
			double noSteps = 0.0;
			for(int blk = 0; blk < noBlocks; blk++)
			{
				noSteps += static_cast<double>(block->block[blk].to - block->block[blk].start);
			}
			std::vector<double> times;
			for(int run = 0; run < c_noRuns; run++)
			{
				ASSERT_TRUE(runSDMTrellisVulkan(block.get(), input.get(), output.get(), noBlocks, paths));
				if(run > 0)
				{
					times.push_back(testSDMTrellisVulkanTimes(output.get()).trellis);
				}
			}
			std::sort(times.begin(), times.end());
			ASSERT_GT(times[0], 0.0);
			printf("BENCH trellis paths=%d blocks=%d msteps=%.1f\n", static_cast<int>(paths), noBlocks, 1.0e-6 * noSteps / times[times.size() / 2]);
		}
	}
}

//-------------------------------------------------------------------------------------------
