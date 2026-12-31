#include <cuda_runtime.h>
#include "gtest/gtest.h"

#include "common/inc/Random.h"
#include "common/inc/TimeStamp.h"
#include "engine/inc/SDMTrellisCUDA.h"
#include "engine/inc/SDMTrellisBlock.h"
#include "engine/test/SDMTestUtils.h"

using namespace omega;
using namespace omega::engine;

//-------------------------------------------------------------------------------------------

class SDMTrellisCUDATest : public ::testing::Test 
{
protected:
    static void SetUpTestSuite() {
        cuda_init_result_ = initCUDAOmega();

        if (cuda_init_result_ >= 0) {
            std::cout << "[INFO] CUDA device initialized successfully (result = "
                      << cuda_init_result_ << ")." << std::endl;
        } else {
            std::cout << "[WARN] No CUDA device available (initCUDAOmega() returned "
                      << cuda_init_result_ << "). CUDA tests will be skipped." << std::endl;
        }
    }

    void SetUp() override {
        if (cuda_init_result_ < 0) {
            GTEST_SKIP() << "CUDA device not available or initialization failed "
                         << "(initCUDAOmega() returned " << cuda_init_result_ << ")";
        }
    }

    static void TearDownTestSuite() {}

private:
    static int cuda_init_result_;
};

int SDMTrellisCUDATest::cuda_init_result_ = -1;


//-------------------------------------------------------------------------------------------

void testerSineWaveThroughStatesCUDA(SDMTrellisStates<float> *states, SDMTrellisDataCUDA *pCTrellis)
{
    const double c_period = (2.0 * c_PI_D) / (8.0 * c_maxNoSDMTrellisPaths);

    for(int j = 0; j < 8; j++)
    {
        for(int i = 0; i < c_maxNoSDMTrellisPaths; i++)
        {
            int idx = (j * 8) + i + 1;
            float x = static_cast<float>(sin(c_period * static_cast<double>(idx)));
            states->states[j][i] = x;
            pCTrellis->states[0][i][j] = x;
        }
    }
    for(int i = 0; i < c_maxNoSDMTrellisPaths; i++)
    {
        states->cost[i] = 0.0f;
        pCTrellis->cost[i] = 0.0f;
    }
}

//-------------------------------------------------------------------------------------------

void testCalculateStateAndCostUsingTensorCoreFP32(bool is32Lane)
{
    constexpr int c_dsdRate = 64;
    constexpr float c_inSample = 0.5f;
    constexpr float c_tolerance = 0.00001f;
    const int noStates = (is32Lane) ? 16 : 32;

    SDMTrellisBlockFilter<float> *filterTest = getSDMTrellisBlockFilter<float>(c_dsdRate, false);
    SDMTrellisStates<float> *statesA = allocateSDMTrellisStates<float>();
    SDMTrellisStates<float> *statesB = allocateSDMTrellisStates<float>();

    SDMTrellisDataCUDA trellisCPU;
    memset(&trellisCPU, 0, sizeof(SDMTrellisDataCUDA));
    SDMTrellisDataCUDA *pTrellisGPU = sdmTrellisAllocateCUDA();
    ASSERT_TRUE(pTrellisGPU != nullptr);

    ASSERT_TRUE(initSDMTrellisCUDA(c_dsdRate, 9, false, &trellisCPU));
    testerSineWaveThroughStatesCUDA(statesA, &trellisCPU);
    trellisCPU.noCandidates = noStates;
    ASSERT_TRUE(sdmTrellisCopyDataCUDA(&trellisCPU, pTrellisGPU));

    for(int i = 0; i < noStates; i += 8)
    {
        ASSERT_TRUE(sdmCalcTrellisBlockFilter4Lanes(statesA, statesB, filterTest, c_inSample, i));
        ASSERT_TRUE(sdmCalcTrellisBlockFilter4Lanes(statesA, statesB, filterTest, c_inSample, i + 4));
    }

    testSDMTrellisCalcStateAndCostCUDAFP32(pTrellisGPU, c_inSample, is32Lane);
    ASSERT_TRUE(sdmTrellisCopyDataCUDA(pTrellisGPU, &trellisCPU));

    for(int i = 0; i < noStates; i++)
    {
        int d = i >> 3;
        int r = i & 0x7;
        int nIdxA = (d << 4) + r;
        int nIdxB = nIdxA + 8;
        EXPECT_NEAR(trellisCPU.cost[(i << 1) + 0], statesB->cost[nIdxA], c_tolerance);
        EXPECT_NEAR(trellisCPU.cost[(i << 1) + 1], statesB->cost[nIdxB], c_tolerance);
        for(int j = 0; j < 8; j++)
        {
            int cIdx = i << 1;
            EXPECT_NEAR(trellisCPU.states[1][cIdx + 0][j], statesB->states[j][nIdxA], c_tolerance);
            EXPECT_NEAR(trellisCPU.states[1][cIdx + 1][j], statesB->states[j][nIdxB], c_tolerance);
        }
    }

    sdmTrellisFreeStatesCUDA(pTrellisGPU);
    freeSDMFreeTrellisBlockFilter<float>(filterTest);
    freeSDMTrellisStates<float>(statesA);
    freeSDMTrellisStates<float>(statesB);
}

//-------------------------------------------------------------------------------------------

TEST_F(SDMTrellisCUDATest, calculateStateAndCostUsingTensorCoreFP32_32Lane)
{
    testCalculateStateAndCostUsingTensorCoreFP32(true);
}

//-------------------------------------------------------------------------------------------

TEST_F(SDMTrellisCUDATest, calculateStateAndCostUsingTensorCoreFP32_64Lane)
{
    testCalculateStateAndCostUsingTensorCoreFP32(false);
}

//-------------------------------------------------------------------------------------------

void testSDMTrellisSortRankCostIndicesNoBlanks(bool is32Lane)
{
    constexpr int noIters = 100;
    const int max = (is32Lane) ? 32 : 64;
    common::Random *rand = common::Random::instance();
    rand->seed(1);

    SDMTrellisDataCUDA trellisCPU;
    memset(&trellisCPU, 0, sizeof(SDMTrellisDataCUDA));
    SDMTrellisDataCUDA *pTrellisGPU = sdmTrellisAllocateCUDA();
    ASSERT_TRUE(pTrellisGPU != nullptr);

    for(int iter = 0; iter < noIters; iter++)
    {
        for(int idx = 0; idx < max; idx++)
        {
            trellisCPU.cost[idx] = static_cast<float>(rand->randomReal2());
        }
        for(int N = 2; N < max; N++)
        {
            trellisCPU.noCandidates = N;
            ASSERT_TRUE(sdmTrellisCopyDataCUDA(&trellisCPU, pTrellisGPU));
            testSDMTrellisRankSortCosts(pTrellisGPU, is32Lane);
            ASSERT_TRUE(sdmTrellisCopyDataCUDA(pTrellisGPU, &trellisCPU));

            for(int idx = 0; idx < N - 1; idx++)
            {
                int iA = trellisCPU.path[idx];
                int iB = trellisCPU.path[idx + 1];
                EXPECT_LE(trellisCPU.cost[iA], trellisCPU.cost[iB]);
            }
        }
    }

    sdmTrellisFreeStatesCUDA(pTrellisGPU);
}

//-------------------------------------------------------------------------------------------

TEST_F(SDMTrellisCUDATest, sortRankCostIndicesNoBlanks_32Lane)
{
    testSDMTrellisSortRankCostIndicesNoBlanks(true);
}

//-------------------------------------------------------------------------------------------

TEST_F(SDMTrellisCUDATest, sortRankCostIndicesNoBlanks_64Lane)
{
    testSDMTrellisSortRankCostIndicesNoBlanks(false);
}

//-------------------------------------------------------------------------------------------
/* Uniform random integer in [0, n), avoiding the bias of plain rand() % n.
   Requires 0 < n <= RAND_MAX. */
//-------------------------------------------------------------------------------------------

int sdmTrellisTestRandBelow(int n)
{
    int limit = RAND_MAX - (RAND_MAX % n);
    int r;
    do {
        r = rand();
    } while (r >= limit);
    return r % n;
}

//-------------------------------------------------------------------------------------------
/* Sets a random number (0 .. n-1) of distinct elements to -1. */
//-------------------------------------------------------------------------------------------

void sdmTrellisTestBlankRandom(uint32_t *a, int n)
{
    if (n <= 0) return;

    int k = sdmTrellisTestRandBelow(n);          /* how many to blank: 0 .. n-1 */
    int remaining = n;

    for (int i = 0; i < n && k > 0; i++, remaining--) {
        if (sdmTrellisTestRandBelow(remaining) < k) {   /* chance k/remaining */
            a[i] = 0xffffffff;
            k--;
        }
    }
}

//-------------------------------------------------------------------------------------------

void sdmTrellisSortRankCostIndicesWithBlanks(bool is32Lane)
{
    constexpr int noIters = 100;
    const int max = (is32Lane) ? 32 : 64;
    common::Random *rand = common::Random::instance();
    rand->seed(1);
    srand(0);

    SDMTrellisDataCUDA trellisCPU;
    memset(&trellisCPU, 0, sizeof(SDMTrellisDataCUDA));
    SDMTrellisDataCUDA *pTrellisGPU = sdmTrellisAllocateCUDA();
    ASSERT_TRUE(pTrellisGPU != nullptr);

    for(int iter = 0; iter < noIters; iter++)
    {
        for(int idx = 0; idx < max; idx++)
        {
            trellisCPU.cost[idx] = static_cast<float>(rand->randomReal2());
        }
        for(int N = 2; N < max; N++)
        {
        	for(int idx = 0; idx < N; idx++)
        	{
        		trellisCPU.path[idx] = idx;
        	}
        	sdmTrellisTestBlankRandom(trellisCPU.path, N);
        	int count = 0;
        	for(int idx = 0; idx < N; idx++)
        	{
        		if(trellisCPU.path[idx] != 0xffffffff)
        		{
        			count++;
        		}
        	}
            trellisCPU.noCandidates = N;
            ASSERT_TRUE(sdmTrellisCopyDataCUDA(&trellisCPU, pTrellisGPU));
            testSDMTrellisRankSortCostsWithBlanks(pTrellisGPU, is32Lane);
            ASSERT_TRUE(sdmTrellisCopyDataCUDA(pTrellisGPU, &trellisCPU));
            
            int i;
            for(i = 0; i < count - 1; i++)
            {
                int iA = trellisCPU.path[i];
                int iB = trellisCPU.path[i + 1];
                EXPECT_LE(trellisCPU.cost[iA], trellisCPU.cost[iB]);
            }
            i++;
            while(i < N)
            {
            	EXPECT_EQ(trellisCPU.path[i], 0xffffffff);
            	i++;
            }
        }
    }

    sdmTrellisFreeStatesCUDA(pTrellisGPU);
}

//-------------------------------------------------------------------------------------------

TEST_F(SDMTrellisCUDATest, sortRankCostIndicesWithBlanks_32Lane)
{
    sdmTrellisSortRankCostIndicesWithBlanks(true);
}

//-------------------------------------------------------------------------------------------

TEST_F(SDMTrellisCUDATest, sortRankCostIndicesWithBlanks_64Lane)
{
    sdmTrellisSortRankCostIndicesWithBlanks(false);
}

//-------------------------------------------------------------------------------------------

void sdmTrellisminCostIndex(bool is32Lane)
{
    constexpr int noIters = 100;
    const int max = (is32Lane) ? 32 : 64;
    constexpr float c_tolerance = 0.0000001f;
    common::Random *rand = common::Random::instance();
    rand->seed(1);

    SDMTrellisDataCUDA trellisCPU;
    memset(&trellisCPU, 0, sizeof(SDMTrellisDataCUDA));
    SDMTrellisDataCUDA *pTrellisGPU = sdmTrellisAllocateCUDA();
    ASSERT_TRUE(pTrellisGPU != nullptr);

    for(int iter = 0; iter < noIters; iter++)
    {
        for(int idx = 0; idx < max; idx++)
        {
            trellisCPU.cost[idx] = static_cast<float>(rand->randomReal2());
        }

        for(int N = 2; N < max; N++)
        {
            int minIndex = N;
            float minExpect = 100000.0f;
            for(int idx = 0; idx < N; idx++)
            {
                if(trellisCPU.cost[idx] < minExpect)
                {
                    minExpect = trellisCPU.cost[idx];
                    minIndex = idx;
                }
            }

            trellisCPU.noCandidates = N;
            ASSERT_TRUE(sdmTrellisCopyDataCUDA(&trellisCPU, pTrellisGPU));
            testSDMTrellisMinIndex(pTrellisGPU, is32Lane);
            ASSERT_TRUE(sdmTrellisCopyDataCUDA(pTrellisGPU, &trellisCPU));

            for(int nIdx = 0; nIdx < N; nIdx++)
            {
                EXPECT_EQ(trellisCPU.path[nIdx], minIndex);
            }
        }
    }

    sdmTrellisFreeStatesCUDA(pTrellisGPU);
}

//-------------------------------------------------------------------------------------------

TEST_F(SDMTrellisCUDATest, minCostIndex_32Lane)
{
    sdmTrellisminCostIndex(true);
}

//-------------------------------------------------------------------------------------------

TEST_F(SDMTrellisCUDATest, minCostIndex_64Lane)
{
    sdmTrellisminCostIndex(false);
}

//-------------------------------------------------------------------------------------------

int sdmTrellisQCompareUInt32(const void *a, const void *b)
{
    uint32_t vA = *(const uint32_t *)a;
    uint32_t vB = *(const uint32_t *)b;
    if(vA < vB)
    {
        return -1;
    }
    if(vA > vB)
    {
        return 1;
    }
    return 0;
}

//-------------------------------------------------------------------------------------------

TEST_F(SDMTrellisCUDATest, rankSortPath_32Lane)
{
    constexpr int noIters = 25;

    common::Random *rand = common::Random::instance();
    rand->seed(1);

    SDMTrellisDataCUDA trellisCPU;
    memset(&trellisCPU, 0, sizeof(SDMTrellisDataCUDA));
    SDMTrellisDataCUDA *pTrellisGPU = sdmTrellisAllocateCUDA();

    for(int iter = 0; iter < noIters; iter++)
    {
        uint32_t state[16];

        for(int order = 4; order < 30; order++)
        {
            int maxNoOrder = 1 << order;
            uint32_t mask = (1 << order) - 1;

            for(int N = 1; N < 16 && N < maxNoOrder; N++)
            {
                QSet<uint32_t> existing;

                for(int i = 0; i < N;)
                {
                    uint32_t nState = (rand->randomUInt32()) & mask;
                    if(!existing.contains(nState))
                    {
                        state[i++] = nState;
                        existing.insert(nState);
                    }
                }

                uint32_t nextS[32];
                for(int i = 0; i < N; i++)
                {
                    nextS[i << 1] = state[i] << 1;
                    nextS[(i << 1) + 1] = nextS[i << 1] | 0x1;
                }

                int nCand = N << 1;
                for(int i = 0; i < nCand; i++)
                {
                    trellisCPU.path[i] = nextS[i];
                }
                trellisCPU.noCandidates = nCand;
                
                ASSERT_TRUE(sdmTrellisCopyDataCUDA(&trellisCPU, pTrellisGPU));
                testSDMTrellisRankSortPath(pTrellisGPU, true);
                ASSERT_TRUE(sdmTrellisCopyDataCUDA(pTrellisGPU, &trellisCPU));

                qsort(nextS, nCand, sizeof(uint32_t), sdmTrellisQCompareUInt32);

                for(int i = 0; i < nCand; i++)
                {
                    EXPECT_EQ(trellisCPU.path[i], nextS[i]);
                }
            }
        }
    }
}

//-------------------------------------------------------------------------------------------

TEST_F(SDMTrellisCUDATest, rankSortPath_64Lane)
{
    constexpr int noIters = 25;

    common::Random *rand = common::Random::instance();
    rand->seed(1);

    SDMTrellisDataCUDA trellisCPU;
    memset(&trellisCPU, 0, sizeof(SDMTrellisDataCUDA));
    SDMTrellisDataCUDA *pTrellisGPU = sdmTrellisAllocateCUDA();

    for(int iter = 0; iter < noIters; iter++)
    {
        uint32_t state[32];

        for(int order = 4; order < 30; order++)
        {
            int maxNoOrder = 1 << order;
            uint32_t mask = (1 << order) - 1;

            for(int N = 1; N < 32 && N < maxNoOrder; N++)
            {
                QSet<uint32_t> existing;

                for(int i = 0; i < N;)
                {
                    uint32_t nState = (rand->randomUInt32()) & mask;
                    if(!existing.contains(nState))
                    {
                        state[i++] = nState;
                        existing.insert(nState);
                    }
                }

                uint32_t nextS[64];
                for(int i = 0; i < N; i++)
                {
                    nextS[i << 1] = state[i] << 1;
                    nextS[(i << 1) + 1] = nextS[i << 1] | 0x1;
                }

                int nCand = N << 1;
                for(int i = 0; i < nCand; i++)
                {
                    trellisCPU.path[i] = nextS[i];
                }
                trellisCPU.noCandidates = nCand;
                
                ASSERT_TRUE(sdmTrellisCopyDataCUDA(&trellisCPU, pTrellisGPU));
                testSDMTrellisRankSortPath(pTrellisGPU, false);
                ASSERT_TRUE(sdmTrellisCopyDataCUDA(pTrellisGPU, &trellisCPU));

                qsort(nextS, nCand, sizeof(uint32_t), sdmTrellisQCompareUInt32);

                for(int i = 0; i < nCand; i++)
                {
                    EXPECT_EQ(trellisCPU.path[i], nextS[i]);
                }
            }
        }
    }
}

//-------------------------------------------------------------------------------------------

void testSDMTrellisPruneDuplicateStatesWithHigherCost(bool is32Lane)
{
    constexpr int noIters = 25;

    common::Random *rand = common::Random::instance();
    rand->seed(1);

    SDMTrellisDataCUDA trellisCPU;
    memset(&trellisCPU, 0, sizeof(SDMTrellisDataCUDA));
    SDMTrellisDataCUDA *pTrellisGPU = sdmTrellisAllocateCUDA();

    const int cMax = (is32Lane) ? 16 : 32;
    const int nMax = (is32Lane) ? 32 : 64;

    for(int iter = 0; iter < noIters; iter++)
    {
    	float cost[64];
    	
    	for(int i = 0; i < nMax; i++)
    	{
	    	cost[i] = static_cast<float>(rand->randomReal2());
    	}
    	
    	for(int order = 4; order < 31; order++)
    	{
            int maxNoOrder = 1 << order;
            uint32_t mask = (1 << order) - 1;

            for(int N = 1; N < cMax && N < maxNoOrder; N++)
            {
                QSet<uint32_t> existing;
                
                uint32_t state[32];
                for(int i = 0; i < N;)
                {
                    uint32_t nS = (rand->randomUInt32()) & mask;
                    if(!existing.contains(nS))
                    {
                        state[i++] = nS;
                        existing.insert(nS);
                    }
                }

                uint32_t nextS[64];
                for(int i = 0; i < N; i++)
                {
                    nextS[i << 1] = (state[i] << 1) & mask;
                    nextS[(i << 1) + 1] = nextS[i << 1] | 0x1;
                }
                int noCandidates = N << 1;
                
                // (state, indices)
                QMap<uint32_t, uint32_t> nMap;
                uint32_t eIndices[64];
                for(int i = 0; i < noCandidates; i++)
                {
                	eIndices[i] = i;
                	auto ppI = nMap.find(nextS[i]);
                	if(ppI != nMap.end())
                	{
                		int iA = ppI.value();
                		int iB = i;
                		int pos = (cost[iA] > cost[iB]) ? iA : iB;
                		eIndices[pos] = 0xffffffff;
                        nMap.insert(nextS[i], (cost[iA] > cost[iB]) ? iB : iA);
                	}
                    else
                    {
                	    nMap.insert(nextS[i], i);
                    }
                }
                
                for(int i = 0; i < noCandidates; i++)
                {
	                trellisCPU.cost[i] = cost[i];
	                trellisCPU.path[i] = nextS[i];
                }
                
				trellisCPU.noCandidates = noCandidates;
				ASSERT_TRUE(sdmTrellisCopyDataCUDA(&trellisCPU, pTrellisGPU));
				testSDMTrellisPruneStatePairs(pTrellisGPU, is32Lane);
				ASSERT_TRUE(sdmTrellisCopyDataCUDA(pTrellisGPU, &trellisCPU));
				
				for(int i = 0; i < noCandidates; i++)
				{
					EXPECT_EQ(trellisCPU.path[i], eIndices[i]);
				}
            }
    	}    
    }
}

//-------------------------------------------------------------------------------------------

TEST_F(SDMTrellisCUDATest, pruneDuplicateStatesWithHigherCost_32Lane)
{
    testSDMTrellisPruneDuplicateStatesWithHigherCost(true);
}

//-------------------------------------------------------------------------------------------

TEST_F(SDMTrellisCUDATest, pruneDuplicateStatesWithHigherCost_64Lane)
{
    testSDMTrellisPruneDuplicateStatesWithHigherCost(false);
}

//-------------------------------------------------------------------------------------------

TEST_F(SDMTrellisCUDATest, pruneDuplicateStatesWithHigherCost_V2_32Lane)
{
    constexpr int noIters = 25;

    common::Random *rand = common::Random::instance();
    rand->seed(1);

    SDMTrellisDataCUDA trellisCPU;
    memset(&trellisCPU, 0, sizeof(SDMTrellisDataCUDA));
    SDMTrellisDataCUDA *pTrellisGPU = sdmTrellisAllocateCUDA();

    const int cMax = 16;
    const int nMax = 32;

    for(int iter = 0; iter < noIters; iter++)
    {
    	float cost[64];
    	
    	for(int i = 0; i < nMax; i++)
    	{
	    	cost[i] = static_cast<float>(rand->randomReal2());
    	}
    	
    	for(int order = 4; order < c_maxSDMTrellisCUDAOrder; order++)
    	{
            int maxNoOrder = 1 << order;
            uint32_t mask = (1 << order) - 1;

            for(int N = 1; N < cMax && N < maxNoOrder; N++)
            {
                QSet<uint32_t> existing;
                
                uint32_t state[32];
                for(int i = 0; i < N;)
                {
                    uint32_t nS = (rand->randomUInt32()) & mask;
                    if(!existing.contains(nS))
                    {
                        state[i++] = nS;
                        existing.insert(nS);
                    }
                }

                uint32_t nextS[64];
                for(int i = 0; i < N; i++)
                {
                    nextS[i << 1] = (state[i] << 1) & mask;
                    nextS[(i << 1) + 1] = nextS[i << 1] | 0x1;
                }
                int noCandidates = N << 1;
                
                // (state, indices)
                QMap<uint32_t, uint32_t> nMap;
                uint32_t eIndices[64];
                for(int i = 0; i < noCandidates; i++)
                {
                	eIndices[i] = i;
                	auto ppI = nMap.find(nextS[i]);
                	if(ppI != nMap.end())
                	{
                		int iA = ppI.value();
                		int iB = i;
                		int pos = (cost[iA] > cost[iB]) ? iA : iB;
                		eIndices[pos] = 0xffffffff;
                        nMap.insert(nextS[i], (cost[iA] > cost[iB]) ? iB : iA);
                	}
                    else
                    {
                	    nMap.insert(nextS[i], i);
                    }
                }
                
                for(int i = 0; i < noCandidates; i++)
                {
	                trellisCPU.cost[i] = cost[i];
	                trellisCPU.path[i] = nextS[i];
                }
                
				trellisCPU.noCandidates = noCandidates;
				ASSERT_TRUE(sdmTrellisCopyDataCUDA(&trellisCPU, pTrellisGPU));
				ASSERT_TRUE(testSDMTrellisPruneStatePairs_V2(pTrellisGPU, order));
				ASSERT_TRUE(sdmTrellisCopyDataCUDA(pTrellisGPU, &trellisCPU));
				
				for(int i = 0; i < noCandidates; i++)
				{
					EXPECT_EQ(trellisCPU.path[i], eIndices[i]);
				}
            }
    	}    
    }
}

//-------------------------------------------------------------------------------------------

TEST_F(SDMTrellisCUDATest, rankSortV2_32Lane)
{
    constexpr int noIters = 25;

    common::Random *rand = common::Random::instance();
    rand->seed(1);

    SDMTrellisDataCUDA trellisCPU;
    memset(&trellisCPU, 0, sizeof(SDMTrellisDataCUDA));
    SDMTrellisDataCUDA *pTrellisGPU = sdmTrellisAllocateCUDA();
    ASSERT_TRUE(pTrellisGPU != nullptr);


    for(int iter = 0; iter < noIters; iter++)
    {
        for(int order = 4; order < c_maxSDMTrellisCUDAOrder; order++)
        {
            for(int i = 0; i < 32; i++)
            {
                trellisCPU.cost[i] = static_cast<float>(rand->randomReal2());
            }

            int maxNoOrder = 1 << order;
            uint32_t mask = (1 << order) - 1;

            for(int N = 1; N < 16 && N < maxNoOrder; N++)
            {
                QSet<uint32_t> existing;
                QMap<uint32_t, int> nSet;
                uint32_t trellisMask = (1 << order) - 1;

                uint32_t cPath[16];
                uint32_t nState[32];

                int noCandidates = N << 1;
                
                uint32_t indices[32];
                for(int i = 0; i < 32; i++)
                {
                    indices[i] = (i < noCandidates) ? i : 0xffffffff;
                }

                for(int i = 0; i < N;)
                {
                    uint32_t nS = (rand->randomUInt32()) & mask;
                    if(!existing.contains(nS))
                    {
                        cPath[i] = nS;
                        if(rand->randomUInt32() & 0x1)
                        {
                            cPath[i] |= 0x80000000;
                        }

                        for(int j = 0; j < 2; j++)
                        {
                            int nA = (nS << 1) & trellisMask;
                            if(j > 0)
                                nA |= 1;
                            nState[(i << 1) + j] = nA;
                            if(nSet.contains(nA))
                            {
                                int dupIdx = nSet.value(nA);
                                indices[(trellisCPU.cost[i] < trellisCPU.cost[dupIdx]) ? dupIdx : i] = 0xffffffff;
                            }
                            else
                            {
                                nSet.insert(nA, i);
                            }
                        }
                        existing.insert(nS);
                        i++;
                    }
                }

                int minIdx = -1;
                float minCost = FLT_MAX;
                for(int i = 0; i < noCandidates; i++)
                {
                    if(indices[i] != 0xffffffff && minCost > trellisCPU.cost[i])
                    {
                        minCost = trellisCPU.cost[i];
                        minIdx = i;
                    }
                }
                ASSERT_GE(minIdx, 0);
                int outputBit = cPath[minIdx >> 1] >> 31;

                uint32_t expIndices[32];
                for(int i = 0; i < noCandidates; i++)
                {
                    int bit = cPath[i >> 1] >> 31;
                    expIndices[i] = (bit == outputBit) ? indices[i] : 0xffffffff;
                }
                for(int i = noCandidates; i < 32; i++)
                    expIndices[i] = 0xffffffff;
                auto costOf = [&trellisCPU](uint32_t idx) -> float {
                    return (idx == 0xffffffff) ? FLT_MAX : trellisCPU.cost[idx];
                };
                std::stable_sort(expIndices, expIndices + 32, [&costOf](uint32_t a, uint32_t b) {
                    return costOf(a) < costOf(b);
                });
                int expectSize = noCandidates;
                for(int i = 0; i < noCandidates; i++)
                {
                    if(expIndices[i] == 0xffffffff)
                    {
                        expectSize = i;
                        break;
                    }
                }
                if(expectSize > 16)
                    expectSize = 16;

                for(int i = 0; i < 16; i++)
                {
                    trellisCPU.path[i] = (i < N) ? cPath[i] : 0;
                }
                trellisCPU.noCandidates = noCandidates;

                ASSERT_TRUE(sdmTrellisCopyDataCUDA(&trellisCPU, pTrellisGPU));
                ASSERT_TRUE(testSMDTrellisRankSortCosts_V2_32Lane(pTrellisGPU, indices));
                ASSERT_TRUE(sdmTrellisCopyDataCUDA(pTrellisGPU, &trellisCPU));
                
                ASSERT_EQ(trellisCPU.noCandidates, expectSize);
                for(int i = 0; i < expectSize; i++)
                    EXPECT_EQ(indices[i], expIndices[i]);
            }
        }
    }

    sdmTrellisFreeStatesCUDA(pTrellisGPU);
}

//-------------------------------------------------------------------------------------------
// Full V3 Viterbi step (prune + output bit + rank) against a candidate-level CPU reference.
//-------------------------------------------------------------------------------------------

TEST_F(SDMTrellisCUDATest, viterbiStepRandom_V3_32Lane)
{
    constexpr int noIters = 25;

    common::Random *rand = common::Random::instance();
    rand->seed(1);

    SDMTrellisDataCUDA trellisCPU;
    memset(&trellisCPU, 0, sizeof(SDMTrellisDataCUDA));
    SDMTrellisDataCUDA *pTrellisGPU = sdmTrellisAllocateCUDA();
    ASSERT_TRUE(pTrellisGPU != nullptr);

    for(int iter = 0; iter < noIters; iter++)
    {
        for(int order = 4; order < c_maxSDMTrellisCUDAOrder; order++)
        {
            const uint32_t mask = (1u << order) - 1;
            const int maxNoOrder = 1 << order;

            for(int N = 1; N < 16 && N < maxNoOrder; N++)
            {
                float cost[32];
                for(int i = 0; i < 32; i++)
                {
                    cost[i] = static_cast<float>(rand->randomReal2());
                }

                // N unique parent states, each tagged with a random output bit in the MSB.
                QSet<uint32_t> existing;
                uint32_t cPath[16];
                for(int i = 0; i < N;)
                {
                    uint32_t nS = rand->randomUInt32() & mask;
                    if(!existing.contains(nS))
                    {
                        existing.insert(nS);
                        cPath[i] = nS | ((rand->randomUInt32() & 0x1) ? 0x80000000u : 0u);
                        i++;
                    }
                }

                const int noCandidates = N << 1;
                uint32_t state[32];
                int bit[32];
                bool valid[32];
                for(int c = 0; c < noCandidates; c++)
                {
                    state[c] = ((cPath[c >> 1] << 1) | (c & 1)) & mask;
                    bit[c] = cPath[c >> 1] >> 31;
                    valid[c] = true;
                }

                // Prune: of the candidates sharing a next state keep the cheapest (lowest index on a tie).
                QMap<uint32_t, int> best;
                for(int c = 0; c < noCandidates; c++)
                {
                    auto it = best.find(state[c]);
                    if(it == best.end())
                    {
                        best.insert(state[c], c);
                    }
                    else if(cost[c] < cost[it.value()])
                    {
                        valid[it.value()] = false;
                        it.value() = c;
                    }
                    else
                    {
                        valid[c] = false;
                    }
                }

                // The output bit is that of the cheapest surviving candidate.
                int minIdx = -1;
                for(int c = 0; c < noCandidates; c++)
                {
                    if(valid[c] && (minIdx < 0 || cost[c] < cost[minIdx]))
                    {
                        minIdx = c;
                    }
                }
                ASSERT_GE(minIdx, 0);
                const int outputBit = bit[minIdx];

                std::vector<int> expIndices;
                for(int c = 0; c < noCandidates; c++)
                {
                    if(valid[c] && bit[c] == outputBit)
                    {
                        expIndices.push_back(c);
                    }
                }
                std::stable_sort(expIndices.begin(), expIndices.end(), [&cost](int a, int b) { return cost[a] < cost[b]; });
                const int noSurvivors = static_cast<int>(expIndices.size());
                const int expectSize = (noSurvivors > 16) ? 16 : noSurvivors;

                for(int i = 0; i < 32; i++)
                {
                    trellisCPU.cost[i] = cost[i];
                }
                for(int i = 0; i < 16; i++)
                {
                    trellisCPU.path[i] = (i < N) ? cPath[i] : 0;
                }
                trellisCPU.order = order;
                trellisCPU.noCandidates = N;

                uint32_t indices[32];
                ASSERT_TRUE(sdmTrellisCopyDataCUDA(&trellisCPU, pTrellisGPU));
                ASSERT_TRUE(testSDMTrellisViterbiStep_V3(pTrellisGPU, indices));
                ASSERT_TRUE(sdmTrellisCopyDataCUDA(pTrellisGPU, &trellisCPU));

                ASSERT_EQ(trellisCPU.noCandidates, expectSize);
                for(int i = 0; i < expectSize; i++)
                {
                    const int e = expIndices[i];
                    EXPECT_EQ(indices[i], static_cast<uint32_t>(e));
                    EXPECT_EQ(trellisCPU.path[i], state[e]);
                    EXPECT_EQ(trellisCPU.cost[i], cost[e]);
                }
                for(int i = noSurvivors; i < 32; i++)
                {
                    EXPECT_EQ(indices[i], 0xffffffffu);
                }
            }
        }
    }

    sdmTrellisFreeStatesCUDA(pTrellisGPU);
}

//-------------------------------------------------------------------------------------------


// Full V3 Viterbi step for the 64-thread block (two warps) against the same candidate-level
// CPU reference as viterbiStepRandom_V3_32Lane: up to 32 parents, 64 candidates and 32
// survivors. From order 5 up the candidates fill both warps, so the duplicate pruning, the
// winning output bit and the compaction of indices[] all have to work across the warp boundary.
//-------------------------------------------------------------------------------------------

TEST_F(SDMTrellisCUDATest, viterbiStepRandom_V3_64Lane)
{
    constexpr int noIters = 25;
    constexpr int maxParents = 32;
    constexpr int maxCandidates = 64;

    common::Random *rand = common::Random::instance();
    rand->seed(1);

    SDMTrellisDataCUDA trellisCPU;
    memset(&trellisCPU, 0, sizeof(SDMTrellisDataCUDA));
    SDMTrellisDataCUDA *pTrellisGPU = sdmTrellisAllocateCUDA();
    ASSERT_TRUE(pTrellisGPU != nullptr);

    for(int iter = 0; iter < noIters; iter++)
    {
        for(int order = 4; order < c_maxSDMTrellisCUDAOrder; order++)
        {
            const uint32_t mask = (1u << order) - 1;
            const int maxNoOrder = 1 << order;

            for(int N = 1; N <= maxParents && N <= maxNoOrder; N++)
            {
                float cost[maxCandidates];
                for(int i = 0; i < maxCandidates; i++)
                {
                    cost[i] = static_cast<float>(rand->randomReal2());
                }

                // N unique parent states, each tagged with a random output bit in the MSB.
                QSet<uint32_t> existing;
                uint32_t cPath[maxParents];
                for(int i = 0; i < N;)
                {
                    uint32_t nS = rand->randomUInt32() & mask;
                    if(!existing.contains(nS))
                    {
                        existing.insert(nS);
                        cPath[i] = nS | ((rand->randomUInt32() & 0x1) ? 0x80000000u : 0u);
                        i++;
                    }
                }

                const int noCandidates = N << 1;
                uint32_t state[maxCandidates];
                int bit[maxCandidates];
                bool valid[maxCandidates];
                for(int c = 0; c < noCandidates; c++)
                {
                    state[c] = ((cPath[c >> 1] << 1) | (c & 1)) & mask;
                    bit[c] = cPath[c >> 1] >> 31;
                    valid[c] = true;
                }

                // Prune: of the candidates sharing a next state keep the cheapest (lowest index on a tie).
                QMap<uint32_t, int> best;
                for(int c = 0; c < noCandidates; c++)
                {
                    auto it = best.find(state[c]);
                    if(it == best.end())
                    {
                        best.insert(state[c], c);
                    }
                    else if(cost[c] < cost[it.value()])
                    {
                        valid[it.value()] = false;
                        it.value() = c;
                    }
                    else
                    {
                        valid[c] = false;
                    }
                }

                // The output bit is that of the cheapest surviving candidate.
                int minIdx = -1;
                for(int c = 0; c < noCandidates; c++)
                {
                    if(valid[c] && (minIdx < 0 || cost[c] < cost[minIdx]))
                    {
                        minIdx = c;
                    }
                }
                ASSERT_GE(minIdx, 0);
                const int outputBit = bit[minIdx];

                std::vector<int> expIndices;
                for(int c = 0; c < noCandidates; c++)
                {
                    if(valid[c] && bit[c] == outputBit)
                    {
                        expIndices.push_back(c);
                    }
                }
                std::stable_sort(expIndices.begin(), expIndices.end(), [&cost](int a, int b) { return cost[a] < cost[b]; });
                const int noSurvivors = static_cast<int>(expIndices.size());
                const int expectSize = (noSurvivors > maxParents) ? maxParents : noSurvivors;

                for(int i = 0; i < maxCandidates; i++)
                {
                    trellisCPU.cost[i] = cost[i];
                }
                for(int i = 0; i < maxParents; i++)
                {
                    trellisCPU.path[i] = (i < N) ? cPath[i] : 0;
                }
                trellisCPU.order = order;
                trellisCPU.noCandidates = N;

                uint32_t indices[maxCandidates];
                ASSERT_TRUE(sdmTrellisCopyDataCUDA(&trellisCPU, pTrellisGPU));
                ASSERT_TRUE(testSDMTrellisViterbiStep_V3_64Lane(pTrellisGPU, indices));
                ASSERT_TRUE(sdmTrellisCopyDataCUDA(pTrellisGPU, &trellisCPU));

                ASSERT_EQ(trellisCPU.noCandidates, expectSize);
                for(int i = 0; i < expectSize; i++)
                {
                    const int e = expIndices[i];
                    EXPECT_EQ(indices[i], static_cast<uint32_t>(e));
                    EXPECT_EQ(trellisCPU.path[i], state[e]);
                    EXPECT_EQ(trellisCPU.cost[i], cost[e]);
                }
                for(int i = noSurvivors; i < maxCandidates; i++)
                {
                    EXPECT_EQ(indices[i], 0xffffffffu);
                }
            }
        }
    }

    sdmTrellisFreeStatesCUDA(pTrellisGPU);
}

//-------------------------------------------------------------------------------------------
// kSDMTrellisBitonicSort32 / kSDMTrellisBitonicSort64: each set of keys must come back as the
// ascending, unsigned, full 64-bit sort of what went in, with thread r holding rank r.
// Every set is sorted by its own CUDA block in a single launch.
//-------------------------------------------------------------------------------------------

void testSDMTrellisBitonicSortKeys(bool is32Lane)
{
    const int lanes = (is32Lane) ? 32 : 64;

    common::Random *rand = common::Random::instance();
    rand->seed(1);

    std::vector<uint64_t> keys;
    std::vector<const char *> names;

    // Appends one set of keys, gen(i) being the key that thread i starts with.
    auto addSet = [&keys, &names, lanes](const char *name, auto gen) {
        names.push_back(name);
        for(int i = 0; i < lanes; i++)
        {
            keys.push_back(static_cast<uint64_t>(gen(i)));
        }
    };

    // Distinct keys in every cyclic order, so each rank starts out in each thread.
    addSet("ascending", [](int i) { return 100ull + i; });
    addSet("descending", [lanes](int i) { return 100ull + (lanes - 1 - i); });
    for(int r = 1; r < lanes; r++)
    {
        addSet("rotated", [lanes, r](int i) { return 100ull + ((i + r) % lanes); });
    }

    // Equal keys.
    addSet("all zero", [](int) { return 0ull; });
    addSet("all ones", [](int) { return ~0ull; });
    addSet("all equal", [](int) { return 0x0123456789abcdefull; });

    // A lone minimum / maximum starting in each thread.
    for(int p = 0; p < lanes; p++)
    {
        addSet("single minimum", [p](int i) { return (i == p) ? 0ull : 1ull; });
        addSet("single maximum", [p](int i) { return (i == p) ? 1ull : 0ull; });
    }

    // The compare has to cover all 64 bits and be unsigned.
    addSet("high word ascending, low word descending", [lanes](int i) {
        return (static_cast<uint64_t>(i) << 32) | static_cast<uint64_t>(lanes - i);
    });
    addSet("high word descending, low word ascending", [lanes](int i) {
        return (static_cast<uint64_t>(lanes - i) << 32) | static_cast<uint64_t>(i);
    });
    addSet("either side of bit 63", [](int i) {
        return (i & 1) ? (0x8000000000000000ull + i) : (0x7fffffffffffffffull - i);
    });
    addSet("either side of bit 31", [](int i) {
        return 0x0000000500000000ull | ((i & 1) ? (0x80000000ull + i) : (0x7fffffffull - i));
    });
    for(int n = 0; n < 50; n++)
    {
        addSet("low word only", [rand](int) {
            return 0x1234567800000000ull | static_cast<uint64_t>(rand->randomUInt32());
        });
        addSet("high word only", [rand](int) {
            return (static_cast<uint64_t>(rand->randomUInt32()) << 32) | 0x9abcdef0ull;
        });
        addSet("high word ties", [rand](int) {
            return (static_cast<uint64_t>(rand->randomUInt32() & 0x3) << 32) | static_cast<uint64_t>(rand->randomUInt32());
        });
        addSet("few distinct keys", [rand](int) {
            return static_cast<uint64_t>(rand->randomUInt32() % 5) * 0x4000000040000001ull;
        });
    }

    // Zero-one sequences: a compare-exchange network sorts everything iff it sorts these.
    for(int n = 0; n < 500; n++)
    {
        const uint64_t bits = rand->randomUInt64();
        addSet("zero-one", [bits](int i) { return (bits >> i) & 1ull; });
    }

    // Keys shaped as the V3 Viterbi steps build them: N candidates with the cost in the high
    // word and the candidate index at the top of the low word, the remaining threads padded
    // with a cost of 0xffffffff. The second form ties costs, leaving the index to order them.
    const int idxShift = (is32Lane) ? 27 : 26;
    const uint32_t stateMask = (1u << (idxShift - 1)) - 1u;
    for(int N = 1; N <= lanes; N++)
    {
        addSet("viterbi keys", [rand, N, idxShift, stateMask](int i) {
            const uint32_t hi = (i < N) ? (rand->randomUInt32() >> 1) : 0xffffffffu;
            const uint32_t lo = (static_cast<uint32_t>(i) << idxShift) | (rand->randomUInt32() & stateMask);
            return (static_cast<uint64_t>(hi) << 32) | lo;
        });
        addSet("viterbi keys with tied costs", [rand, N, idxShift, stateMask](int i) {
            const uint32_t hi = (i < N) ? (rand->randomUInt32() & 0x3) : 0xffffffffu;
            const uint32_t lo = (static_cast<uint32_t>(i) << idxShift) | (rand->randomUInt32() & stateMask);
            return (static_cast<uint64_t>(hi) << 32) | lo;
        });
    }

    // Unconstrained random keys.
    for(int n = 0; n < 2000; n++)
    {
        addSet("random", [rand](int) { return rand->randomUInt64(); });
    }

    const int noSets = static_cast<int>(names.size());
    ASSERT_EQ(keys.size(), static_cast<size_t>(noSets) * lanes);

    std::vector<uint64_t> sorted(keys);
    ASSERT_TRUE(testSDMTrellisBitonicSort(sorted.data(), noSets, is32Lane));

    int noFailedSets = 0;
    for(int s = 0; s < noSets && noFailedSets < 10; s++)
    {
        const size_t base = static_cast<size_t>(s) * lanes;
        std::vector<uint64_t> expected(keys.begin() + base, keys.begin() + base + lanes);
        std::sort(expected.begin(), expected.end());

        for(int r = 0; r < lanes; r++)
        {
            if(sorted[base + r] != expected[r])
            {
                ADD_FAILURE() << "set " << s << " (" << names[s] << "): thread " << r << " holds 0x"
                              << std::hex << sorted[base + r] << ", expected 0x" << expected[r];
                noFailedSets++;
                break;
            }
        }
    }
}

//-------------------------------------------------------------------------------------------

TEST_F(SDMTrellisCUDATest, bitonicSort32)
{
    testSDMTrellisBitonicSortKeys(true);
}

//-------------------------------------------------------------------------------------------

TEST_F(SDMTrellisCUDATest, bitonicSort64)
{
    testSDMTrellisBitonicSortKeys(false);
}

//-------------------------------------------------------------------------------------------

void testSDMTrellisFindNoCandidates(bool is32Lane)
{
    SDMTrellisDataCUDA trellisCPU;
    memset(&trellisCPU, 0, sizeof(SDMTrellisDataCUDA));
    SDMTrellisDataCUDA *pTrellisGPU = sdmTrellisAllocateCUDA();
    ASSERT_TRUE(pTrellisGPU != nullptr);

    const int max = (is32Lane) ? 32 : 64;
	for(int N = 1; N <= max; N++)
	{
		for(int idx = 0; idx < N; idx++)
		{
			trellisCPU.path[idx] = idx;
		}
		for(int idx = N; idx < max; idx++)
		{
			trellisCPU.path[idx] = 0xffffffff;
		}
		trellisCPU.noCandidates = N;
		
		ASSERT_TRUE(sdmTrellisCopyDataCUDA(&trellisCPU, pTrellisGPU));
		testSDMTrellisFindNoCandidates(pTrellisGPU, is32Lane);
		ASSERT_TRUE(sdmTrellisCopyDataCUDA(pTrellisGPU, &trellisCPU));
		
        int noCand;
        if(is32Lane)
        {
            noCand = (N > 16) ? 16 : N;
        }
        else
        {
            noCand = (N > 32) ? 32 : N;
        }
        
		for(int idx = 0; idx < max; idx++)
		{
			EXPECT_EQ(trellisCPU.path[idx], noCand);
		}
	}
}

//-------------------------------------------------------------------------------------------

TEST_F(SDMTrellisCUDATest, findNoCandidates_32Lane)
{
    testSDMTrellisFindNoCandidates(true);
}

//-------------------------------------------------------------------------------------------

TEST_F(SDMTrellisCUDATest, findNoCandidates_64Lane)
{
    testSDMTrellisFindNoCandidates(false);
}

//-------------------------------------------------------------------------------------------
/*
Manually calculate Viterbi step

 0->( 0, 0, 0.4379) 16->( 0,32, 0.5193) = ( 0, 0, 0.4379) 
 0->( 1, 1, 0.9190) 16->( 1,33, 0.7845) = ( 1,33, 0.7845)
 1->( 2, 2, 0.5954) 17->( 2,34, 0.7977) = ( 2, 2, 0.5954)
 1->( 3, 3, 0.4869) 17->( 3,35, 0.1034) = ( 3,35, 0.1034)
 2->( 4, 4, 0.8977) 18->( 4,36, 0.6151) = ( 4,36, 0.6151)
 2->( 5, 5, 0.9330) 18->( 5,37, 0.4602) = ( 5,37, 0.4602)
 3->( 6, 6, 0.3050) 19->( 6,38, 0.4140) = ( 6, 6, 0.3050)
 3->( 7, 7, 0.6166) 19->( 7,39, 0.2215) = ( 7,39, 0.2215)
 4->( 8, 8, 0.1028) 20->( 8,40, 0.2124) = ( 8, 8, 0.1028)
 4->( 9, 9, 0.2820) 20->( 9,41, 0.2706) = ( 9,41, 0.2706)
 5->(10,10, 0.1131) 21->(10,42, 0.7872) = (10,10, 0.1131)
 5->(11,11, 0.9250) 21->(11,43, 0.3019) = (11,43, 0.3019)
 6->(12,12, 0.3957) 22->(12,44, 0.0565) = (12,44, 0.0565)
 6->(13,13, 0.2016) 22->(13,45, 0.1837) = (13,45, 0.1837)
 7->(14,14, 0.4069) 23->(14,46, 0.9169) = (14,14, 0.4069)
 7->(15,15, 0.4672) 23->(15,47, 0.7459) = (15,15, 0.4672)


( 0, 0, 0.4379) 
( 1,33, 0.7845)
( 2, 2, 0.5954)
( 3,35, 0.1034)
( 4,36, 0.6151)
( 5,37, 0.4602)
( 6, 6, 0.3050)
( 7,39, 0.2215)
( 8, 8, 0.1028)
( 9,41, 0.2706)
(10,10, 0.1131)
(11,43, 0.3019)
(12,44, 0.0565)
(13,45, 0.1837)
(14,14, 0.4069)
(15,15, 0.4672)

*/
//-------------------------------------------------------------------------------------------

TEST_F(SDMTrellisCUDATest, viterbiStepExample_32Lane)
{
	struct VTestData {
		int cPath;
		int nPath;
		int nIndex;
		double cost;
	};
	
	const VTestData c_testData[32] = {
		{ 0, 0, 0, 0.4379}, { 16, 0,16, 0.5193},
		{ 0, 1, 1, 0.9190}, { 16, 1,17, 0.7845},
		{ 1, 2, 2, 0.5954}, { 17, 2,18, 0.7977},
		{ 1, 3, 3, 0.4869}, { 17, 3,19, 0.1034},
		{ 2, 4, 4, 0.8977}, { 18, 4,20, 0.6151},
		{ 2, 5, 5, 0.9330}, { 18, 5,21, 0.4602},
		{ 3, 6, 6, 0.3050}, { 19, 6,22, 0.4140},
		{ 3, 7, 7, 0.6166}, { 19, 7,23, 0.2215},
		{ 4, 8, 8, 0.1028}, { 20, 8,24, 0.2124},
		{ 4, 9, 9, 0.2820}, { 20, 9,25, 0.2706},
		{ 5,10,10, 0.1131}, { 21,10,26, 0.7872},
		{ 5,11,11, 0.9250}, { 21,11,27, 0.3019},
		{ 6,12,12, 0.3957}, { 22,12,28, 0.0565},
		{ 6,13,13, 0.2016}, { 22,13,29, 0.1837},
		{ 7,14,14, 0.4069}, { 23,14,30, 0.9169},
		{ 7,15,15, 0.4672}, { 23,15,31, 0.7459}
	};

	struct VTestResult {
		int nPath;
		int nIndex;
		double cost;
	};
	const VTestResult c_testResults[16] = {
        {12,44, 0.0565}, { 8, 8, 0.1028},
        { 3,35, 0.1034}, {10,10, 0.1131},
        {13,45, 0.1837}, { 7,39, 0.2215},
        { 9,41, 0.2706}, {11,43, 0.3019},
        { 6, 6, 0.3050}, {14,14, 0.4069},
        { 0, 0, 0.4379}, { 5,37, 0.4602},
        {15,15, 0.4672}, { 2, 2, 0.5954},
        { 4,36, 0.6151}, { 1,33, 0.7845}
	};

    SDMTrellisDataCUDA trellisCPU;
    memset(&trellisCPU, 0, sizeof(SDMTrellisDataCUDA));
    SDMTrellisDataCUDA *pTrellisGPU = sdmTrellisAllocateCUDA();

    const int cNum = 16;
    const int nNum = 32;

    for(int i = 0; i < cNum; i++)
    {
        trellisCPU.path[i] = (i < 8) ? i : (i + 8);
    }
    for(int i = 0; i < nNum; i++)
    {
        trellisCPU.cost[c_testData[i].nIndex] = static_cast<float>(c_testData[i].cost);
    }
    trellisCPU.order = 5;
    trellisCPU.noCandidates = cNum;
    sdmTrellisCopyDataCUDA(&trellisCPU, pTrellisGPU);

    testSDMTrellisViterbiStep(pTrellisGPU, true);

    sdmTrellisCopyDataCUDA(pTrellisGPU, &trellisCPU);
    for(int i = 0; i < cNum; i++)
    {
        EXPECT_EQ(trellisCPU.path[i], c_testResults[i].nPath);
        EXPECT_NEAR(trellisCPU.cost[i], c_testResults[i].cost, 0.00001);
    }
}

//-------------------------------------------------------------------------------------------

void testViterbiStepExample_32Lane(bool isV3)
{
	struct VTestData {
		int cPath;
		int nPath;
		int nIndex;
		double cost;
	};
	
	const VTestData c_testData[32] = {
		{ 0, 0, 0, 0.4379}, { 16, 0,16, 0.5193},
		{ 0, 1, 1, 0.9190}, { 16, 1,17, 0.7845},
		{ 1, 2, 2, 0.5954}, { 17, 2,18, 0.7977},
		{ 1, 3, 3, 0.4869}, { 17, 3,19, 0.1034},
		{ 2, 4, 4, 0.8977}, { 18, 4,20, 0.6151},
		{ 2, 5, 5, 0.9330}, { 18, 5,21, 0.4602},
		{ 3, 6, 6, 0.3050}, { 19, 6,22, 0.4140},
		{ 3, 7, 7, 0.6166}, { 19, 7,23, 0.2215},
		{ 4, 8, 8, 0.1028}, { 20, 8,24, 0.2124},
		{ 4, 9, 9, 0.2820}, { 20, 9,25, 0.2706},
		{ 5,10,10, 0.1131}, { 21,10,26, 0.7872},
		{ 5,11,11, 0.9250}, { 21,11,27, 0.3019},
		{ 6,12,12, 0.3957}, { 22,12,28, 0.0565},
		{ 6,13,13, 0.2016}, { 22,13,29, 0.1837},
		{ 7,14,14, 0.4069}, { 23,14,30, 0.9169},
		{ 7,15,15, 0.4672}, { 23,15,31, 0.7459}
	};

	struct VTestResult {
		int nPath;
		int nIndex;
		double cost;
	};
	const VTestResult c_testResults[16] = {
        {12,44, 0.0565}, { 8, 8, 0.1028},
        { 3,35, 0.1034}, {10,10, 0.1131},
        {13,45, 0.1837}, { 7,39, 0.2215},
        { 9,41, 0.2706}, {11,43, 0.3019},
        { 6, 6, 0.3050}, {14,14, 0.4069},
        { 0, 0, 0.4379}, { 5,37, 0.4602},
        {15,15, 0.4672}, { 2, 2, 0.5954},
        { 4,36, 0.6151}, { 1,33, 0.7845}
	};

    SDMTrellisDataCUDA trellisCPU;
    memset(&trellisCPU, 0, sizeof(SDMTrellisDataCUDA));
    SDMTrellisDataCUDA *pTrellisGPU = sdmTrellisAllocateCUDA();

    const int cNum = 16;
    const int nNum = 32;

    for(int i = 0; i < cNum; i++)
    {
        trellisCPU.path[i] = (i < 8) ? i : (i + 8);
    }
    for(int i = 0; i < nNum; i++)
    {
        trellisCPU.cost[c_testData[i].nIndex] = static_cast<float>(c_testData[i].cost);
    }
    trellisCPU.order = 5;
    trellisCPU.noCandidates = cNum;
    sdmTrellisCopyDataCUDA(&trellisCPU, pTrellisGPU);

    if(isV3)
    {
        ASSERT_TRUE(testSDMTrellisViterbiStep_V3(pTrellisGPU, nullptr));
    }
    else
    {
        ASSERT_TRUE(testSDMTrellisViterbiStep_V2(pTrellisGPU, trellisCPU.order));
    }

    sdmTrellisCopyDataCUDA(pTrellisGPU, &trellisCPU);
    for(int i = 0; i < cNum; i++)
    {
        EXPECT_EQ(trellisCPU.path[i], c_testResults[i].nPath);
        EXPECT_NEAR(trellisCPU.cost[i], c_testResults[i].cost, 0.00001);
    }
}

//-------------------------------------------------------------------------------------------

TEST_F(SDMTrellisCUDATest, viterbiStepExample_V2_32Lane)
{
    testViterbiStepExample_32Lane(false);
}

//-------------------------------------------------------------------------------------------

TEST_F(SDMTrellisCUDATest, viterbiStepExample_V3_32Lane)
{
    testViterbiStepExample_32Lane(true);
}

//-------------------------------------------------------------------------------------------
/*
Manually calculate Viterbi step

 0->( 0, 0, 0.4379) 16->( 0,32, 0.5193) = ( 0, 0, 0.4379) 
 0->( 1, 1, 0.9190) 16->( 1,33, 0.7845) = ( 1,33, 0.7845)
 1->( 2, 2, 0.5954) 17->( 2,34, 0.7977) = ( 2, 2, 0.5954)
 1->( 3, 3, 0.4869) 17->( 3,35, 0.1034) = ( 3,35, 0.1034)
 2->( 4, 4, 0.8977) 18->( 4,36, 0.6151) = ( 4,36, 0.6151)
 2->( 5, 5, 0.9330) 18->( 5,37, 0.4602) = ( 5,37, 0.4602)
 3->( 6, 6, 0.3050) 19->( 6,38, 0.4140) = ( 6, 6, 0.3050)
 3->( 7, 7, 0.6166) 19->( 7,39, 0.2215) = ( 7,39, 0.2215)
 4->( 8, 8, 0.1028) 20->( 8,40, 0.2124) = ( 8, 8, 0.1028)
 4->( 9, 9, 0.2820) 20->( 9,41, 0.2706) = ( 9,41, 0.2706)
 5->(10,10, 0.1131) 21->(10,42, 0.7872) = (10,10, 0.1131)
 5->(11,11, 0.9250) 21->(11,43, 0.3019) = (11,43, 0.3019)
 6->(12,12, 0.3957) 22->(12,44, 0.0565) = (12,44, 0.0565)
 6->(13,13, 0.2016) 22->(13,45, 0.1837) = (13,45, 0.1837)
 7->(14,14, 0.4069) 23->(14,46, 0.9169) = (14,14, 0.4069)
 7->(15,15, 0.4672) 23->(15,47, 0.7459) = (15,15, 0.4672)
 8->(16,16, 0.1552) 24->(16,48, 0.5927) = (16,16, 0.1552)
 8->(17,17, 0.4564) 24->(17,49, 0.9989) = (17,17, 0.4564)
 9->(18,18, 0.6291) 25->(18,50, 0.0829) = (18,50, 0.0829)
 9->(19,19, 0.7481) 25->(19,51, 0.4175) = (19,51, 0.4175)
10->(20,20, 0.8228) 26->(20,52, 0.2327) = (20,52, 0.2327)
10->(21,21, 0.8971) 26->(21,53, 0.7475) = (21,53, 0.7475)
11->(22,22, 0.0308) 27->(22,54, 0.1803) = (22,22, 0.0308)
11->(23,23, 0.5543) 27->(23,55, 0.5129) = (23,55, 0.5129)
12->(24,24, 0.8847) 28->(24,56, 0.2746) = (24,56, 0.2746)
12->(25,25, 0.6405) 28->(25,57, 0.1582) = (25,57, 0.1582)
13->(26,26, 0.9950) 29->(26,58, 0.5409) = (26,58, 0.5409)
13->(27,27, 0.3443) 29->(27,59, 0.4451) = (27,27, 0.3443)
14->(28,28, 0.9320) 30->(28,60, 0.7314) = (28,60, 0.7314)
14->(29,29, 0.1638) 30->(29,61, 0.1882) = (29,29, 0.1638)
15->(30,30, 0.2971) 31->(30,62, 0.6082) = (30,30, 0.2971)
15->(31,31, 0.6150) 31->(31,63, 0.9511) = (31,31, 0.6150)
*/
//-------------------------------------------------------------------------------------------

void testViterbiStepExample_64Lane(bool isV3)
{
	struct VTestData {
		int cPath;
		int nPath;
		int nIndex;
		double cost;
	};
	
	const VTestData c_testData[64] = {
		{ 0, 0, 0, 0.4379}, { 16, 0,32, 0.5193},
		{ 0, 1, 1, 0.9190}, { 16, 1,33, 0.7845},
		{ 1, 2, 2, 0.5954}, { 17, 2,34, 0.7977},
		{ 1, 3, 3, 0.4869}, { 17, 3,35, 0.1034},
		{ 2, 4, 4, 0.8977}, { 18, 4,36, 0.6151},
		{ 2, 5, 5, 0.9330}, { 18, 5,37, 0.4602},
		{ 3, 6, 6, 0.3050}, { 19, 6,38, 0.4140},
		{ 3, 7, 7, 0.6166}, { 19, 7,39, 0.2215},
		{ 4, 8, 8, 0.1028}, { 20, 8,40, 0.2124},
		{ 4, 9, 9, 0.2820}, { 20, 9,41, 0.2706},
		{ 5,10,10, 0.1131}, { 21,10,42, 0.7872},
		{ 5,11,11, 0.9250}, { 21,11,43, 0.3019},
		{ 6,12,12, 0.3957}, { 22,12,44, 0.0565},
		{ 6,13,13, 0.2016}, { 22,13,45, 0.1837},
		{ 7,14,14, 0.4069}, { 23,14,46, 0.9169},
		{ 7,15,15, 0.4672}, { 23,15,47, 0.7459},
		{ 8,16,16, 0.1552}, { 24,16,48, 0.5927},
		{ 8,17,17, 0.4564}, { 24,17,49, 0.9989},
		{ 9,18,18, 0.6291}, { 25,18,50, 0.0829},
		{ 9,19,19, 0.7481}, { 25,19,51, 0.4175},
		{10,20,20, 0.8228}, { 26,20,52, 0.2327},
		{10,21,21, 0.8971}, { 26,21,53, 0.7475},
		{11,22,22, 0.0308}, { 27,22,54, 0.1803},
		{11,23,23, 0.5543}, { 27,23,55, 0.5129},
		{12,24,24, 0.8847}, { 28,24,56, 0.2746},
		{12,25,25, 0.6405}, { 28,25,57, 0.1582},
		{13,26,26, 0.9950}, { 29,26,58, 0.5409},
		{13,27,27, 0.3443}, { 29,27,59, 0.4451},
		{14,28,28, 0.9320}, { 30,28,60, 0.7314},
		{14,29,29, 0.1638}, { 30,29,61, 0.1882},
		{15,30,30, 0.2971}, { 31,30,62, 0.6082},
		{15,31,31, 0.6150}, { 31,31,63, 0.9511}
	};

	struct VTestResult {
		int nPath;
		int nIndex;
		double cost;
	};
	const VTestResult c_testResults[32] = {
		{22,19, 0.0308}, {12,38, 0.0565}, 
		{18,49, 0.0829}, { 8, 4, 0.1028}, 
		{ 3,41, 0.1034}, {10, 5, 0.1131}, 
		{16,16, 0.1552}, {25,60, 0.1582}, 
		{29,30, 0.1638}, {13,46, 0.1837}, 
		{ 7,43, 0.2215}, {20,50, 0.2327}, 
		{ 9,44, 0.2706}, {24,52, 0.2746}, 
		{30,23, 0.2971}, {11,45, 0.3019}, 
		{ 6, 3, 0.3050}, {27,29, 0.3443}, 
		{14, 7, 0.4069}, {19,57, 0.4175},
		{ 0, 0, 0.4379}, {17,24, 0.4564},
		{ 5,42, 0.4602}, {15,15, 0.4672},
		{23,59, 0.5129}, {26,53, 0.5409},
		{ 2, 1, 0.5954}, {31,31, 0.6150},
		{ 4,34, 0.6151}, {28,54, 0.7314},
		{21,58, 0.7475}, { 1,40, 0.7845}
	};

    SDMTrellisDataCUDA trellisCPU;
    memset(&trellisCPU, 0, sizeof(SDMTrellisDataCUDA));
    SDMTrellisDataCUDA *pTrellisGPU = sdmTrellisAllocateCUDA();

    const int cNum = 32;
    const int nNum = 64;

    for(int i = 0; i < cNum; i++)
    {
        trellisCPU.path[i] = i;
    }
    for(int i = 0; i < nNum; i++)
    {
        trellisCPU.cost[c_testData[i].nIndex] = static_cast<float>(c_testData[i].cost);
    }
    trellisCPU.order = 5;
    trellisCPU.noCandidates = cNum;
    sdmTrellisCopyDataCUDA(&trellisCPU, pTrellisGPU);

    if(isV3)
    {
        ASSERT_TRUE(testSDMTrellisViterbiStep_V3_64Lane(pTrellisGPU, nullptr));
    }
    else
    {
        testSDMTrellisViterbiStep(pTrellisGPU, false);
    }

    sdmTrellisCopyDataCUDA(pTrellisGPU, &trellisCPU);
    for(int i = 0; i < cNum; i++)
    {
        EXPECT_EQ(trellisCPU.path[i], c_testResults[i].nPath);
        EXPECT_NEAR(trellisCPU.cost[i], c_testResults[i].cost, 0.00001);
    }
}

//-------------------------------------------------------------------------------------------

TEST_F(SDMTrellisCUDATest, viterbiStepExample_64Lane)
{
    testViterbiStepExample_64Lane(false);
}

//-------------------------------------------------------------------------------------------

TEST_F(SDMTrellisCUDATest, viterbiStepExample_V3_64Lane)
{
    testViterbiStepExample_64Lane(true);
}

//-------------------------------------------------------------------------------------------
// In-band (20kHz) error of a DSD bit stream against its input, as RMS in dB. 8th order
// Butterworth low pass from 4 bilinear biquads; the input is delayed by the trellis latency.

double testerInBandErrorDB(const float *x, const uint8_t *dsd, int N, int rate, int latency)
{
    double b0[4], b1[4], b2[4], a1[4], a2[4];
    for(int k = 0; k < 4; k++)
    {
        double Q = 1.0 / (2.0 * cos(static_cast<double>(2 * k + 1) * c_PI_D / 16.0));
        double w0 = 2.0 * c_PI_D * 20000.0 / (44100.0 * rate);
        double alpha = sin(w0) / (2.0 * Q);
        double cw = cos(w0);
        double a0 = 1.0 + alpha;
        b0[k] = ((1.0 - cw) / 2.0) / a0;
        b1[k] = (1.0 - cw) / a0;
        b2[k] = b0[k];
        a1[k] = (-2.0 * cw) / a0;
        a2[k] = (1.0 - alpha) / a0;
    }
    auto lowPass = [&](std::vector<double>& y)
    {
        for(int k = 0; k < 4; k++)
        {
            double x1 = 0.0, x2 = 0.0, y1 = 0.0, y2 = 0.0;
            for(int i = 0; i < N; i++)
            {
                double in = y[i];
                double out = b0[k] * in + b1[k] * x1 + b2[k] * x2 - a1[k] * y1 - a2[k] * y2;
                x2 = x1; x1 = in; y2 = y1; y1 = out;
                y[i] = out;
            }
        }
    };
    std::vector<double> yd(N), yx(N, 0.0);
    for(int i = 0; i < N; i++)
    {
        yd[i] = (dsd[i >> 3] & (0x01 << (i & 7))) ? 1.0 : -1.0;
        if(i >= latency)
        {
            yx[i] = static_cast<double>(x[i - latency]);
        }
    }
    lowPass(yd);
    lowPass(yx);
    double num = 0.0, den = 0.0, err = 0.0;
    const int from = N / 4;
    for(int i = from; i < N; i++)
    {
        num += yd[i] * yx[i];
        den += yx[i] * yx[i];
    }
    double g = num / den;
    for(int i = from; i < N; i++)
    {
        double e = yd[i] - g * yx[i];
        err += e * e;
    }
    return 20.0 * log10(sqrt(err / static_cast<double>(N - from)));
}

//-------------------------------------------------------------------------------------------
// The CUDA trellis evaluates the loop filter with TF32 tensor core arithmetic, so its path
// costs are not bit identical to the FMA arithmetic of the CPU and the Viterbi search
// diverges from the CPU bit stream after a few hundred samples. Both are valid trellis
// outputs, so they are compared on in-band quality: both must be at the sequential noise
// floor and within a dB of each other.

TEST_F(SDMTrellisCUDATest, compareProcessRun)
{
    constexpr int dsdRate = 64;
    constexpr int c_numberOfSamples = 1 << 17;
    constexpr int c_runForSamples = c_numberOfSamples;
    constexpr int numOutputSamples = c_numberOfSamples / 8;
    constexpr int c_trellisOrder = 9;
    constexpr int c_trellisLatency = 32;

    float *inSamples = new float [c_numberOfSamples];
    for(int i = 0; i < c_numberOfSamples; i++)
    {
        double ang = (static_cast<double>(i) * 2.0 * c_PI_D * 1000.0) / (44100.0 * dsdRate);
        inSamples[i] = static_cast<float>(0.5 * sin(ang));
    }

    SDMTrellisDataCUDA trellisCPU;
    memset(&trellisCPU, 0, sizeof(SDMTrellisDataCUDA));
    ASSERT_TRUE(initSDMTrellisCUDA(dsdRate, c_trellisOrder, false, &trellisCPU));
    ASSERT_EQ(trellisCPU.order, c_trellisOrder);
    ASSERT_EQ(trellisCPU.noCandidates, 1);
	ASSERT_EQ(trellisCPU.rate, dsdRate);
    SDMTrellisDataCUDA *pTrellisGPU = sdmTrellisAllocateCUDA();
    sdmTrellisCopyDataCUDA(&trellisCPU, pTrellisGPU);
    uint8_t *outC = new uint8_t [numOutputSamples];
    ASSERT_TRUE(sdmCUDATrellisRunSingle(pTrellisGPU, inSamples, outC, c_runForSamples, true, true));

    SDMTrellis<float> modT;
    ASSERT_TRUE(modT.init(dsdRate, c_trellisOrder, c_trellisLatency));
    uint8_t *outT = new uint8_t [numOutputSamples];
    ASSERT_EQ(modT.process(inSamples, c_runForSamples, outT, numOutputSamples, true), c_runForSamples / 8);

    double errC = testerInBandErrorDB(inSamples, outC, c_runForSamples, dsdRate, c_trellisLatency);
    double errT = testerInBandErrorDB(inSamples, outT, c_runForSamples, dsdRate, c_trellisLatency);
    printf("20kHz band error: CUDA %.1f dB, CPU %.1f dB\n", errC, errT);
    EXPECT_LT(errC, -95.0);
    EXPECT_LT(errT, -95.0);
    EXPECT_NEAR(errC, errT, 1.0);

    delete [] inSamples;
    delete [] outC;
    delete [] outT;
}

//-------------------------------------------------------------------------------------------

TEST_F(SDMTrellisCUDATest, calcBlockSizeFor6000BytesPref2048)
{
    SDMTrellisBlockDataCUDA blkTrellis;
    blkTrellis.prefBlockSamples = 2048;
    blkTrellis.overlay = 256;
    blkTrellis.warmup = 64;
    sdmTrellisCUDACalcBlockSize(&blkTrellis, 6000);
    ASSERT_EQ(blkTrellis.noBlocks, 3);
    EXPECT_EQ(blkTrellis.block[0].start, 0);
    EXPECT_EQ(blkTrellis.block[0].from, 0);
    EXPECT_EQ(blkTrellis.block[0].to, 2128);
    EXPECT_EQ(sdmTrellisCUDABlockOutputSize(&blkTrellis, 0), 2128);
    EXPECT_EQ(blkTrellis.block[1].start, 1808);
    EXPECT_EQ(blkTrellis.block[1].from, 1872);
    EXPECT_EQ(blkTrellis.block[1].to, 4128);
    EXPECT_EQ(sdmTrellisCUDABlockOutputSize(&blkTrellis, 1), 2256);
    EXPECT_EQ(blkTrellis.block[2].start, 3808);
    EXPECT_EQ(blkTrellis.block[2].from, 3872);
    EXPECT_EQ(blkTrellis.block[2].to, 6000);
    EXPECT_EQ(sdmTrellisCUDABlockOutputSize(&blkTrellis, 0), 2128);
}

//-------------------------------------------------------------------------------------------

class SDMTrellisCUDATesterIntegratorInvarient : public engine::SDMTrellisBlock<float>
{
    public:
        SDMTrellisCUDATesterIntegratorInvarient() {}
        SDMTrellisStates<float> *currentState()
        {
            return this->m_states[0];
        }
        double getIntegratorInvariant() const
        {
            return this->integratorInvariant();
        }
};

//-------------------------------------------------------------------------------------------

TEST_F(SDMTrellisCUDATest, integratorInvariant)
{
    constexpr int c_dsdRate = 64;
    constexpr float c_tolerance = 0.000001f;

    SDMTrellisCUDATesterIntegratorInvarient tester;
    ASSERT_TRUE(tester.init(c_dsdRate, 9, 31));
    SDMTrellisStates<float> *statesA = tester.currentState();

    SDMTrellisDataCUDA trellisCPU;
    memset(&trellisCPU, 0, sizeof(SDMTrellisDataCUDA));
    SDMTrellisDataCUDA *pTrellisGPU = sdmTrellisAllocateCUDA();
    ASSERT_TRUE(pTrellisGPU != nullptr);

    ASSERT_TRUE(initSDMTrellisCUDA(c_dsdRate, 9, false, &trellisCPU));
    testerSineWaveThroughStatesCUDA(statesA, &trellisCPU);

    sdmTrellisCopyDataCUDA(&trellisCPU, pTrellisGPU);
    testSDMTrellisIntegratorInvariant(pTrellisGPU);
    sdmTrellisCopyDataCUDA(pTrellisGPU, &trellisCPU);

    float expectI = static_cast<float>(tester.getIntegratorInvariant());

    for(int i = 0; i < 64; i++)
    {
        EXPECT_NEAR(trellisCPU.cost[i], expectI, c_tolerance);
    }
}

//-------------------------------------------------------------------------------------------

class SDMTrellisCUDATesterCalcFirstIntegrator : public SDMTrellisCUDATesterIntegratorInvarient
{
    public:
        SDMTrellisCUDATesterCalcFirstIntegrator() {}
        void callCalcFirstIntegrator(const float *pcm, std::vector<SDMTrellisBlock<float>::BlockJob>& jobs, int noBlocks)
        {
            this->calcFirstIntegrator<float>(pcm, jobs, noBlocks);
        }
};

//-------------------------------------------------------------------------------------------

float *sdmTrellisCUDATestSinePCMWave(int noSamples, double frequency, float gain = 1.0f)
{
    float *pcm = new float [noSamples];
    double ang = (2.0 * c_PI_D * frequency) / noSamples;
    for(int i = 0; i < noSamples; i++)
    {
        pcm[i] = sin(ang * static_cast<double>(i + 1)) * gain;
    }
    return pcm;
}

//-------------------------------------------------------------------------------------------

void sdmTrellisCUDATestCalcFirstIntegrator(const int c_dsdRate, bool is32Lane)
{
    const double c_toneFrequency = 200.0;
    const double c_tolerance = 0.002;
    const int c_Rate = 44100;
    const int c_noSamples = c_dsdRate * c_Rate;
    const int c_prefBlockSamples = c_dsdRate * 2048;
    const int c_warmup = c_SDMTrellisBlockWarmUpPerRate * c_dsdRate;
    const int c_overlay = c_SDMTrellisBlockOverlapPerRate * c_dsdRate;

    SDMTrellisCUDATesterCalcFirstIntegrator tester;
    ASSERT_TRUE(tester.init(c_dsdRate, 9, 31));
    SDMTrellisStates<float> *statesA = tester.currentState();

    SDMTrellisBlockDataCUDA trellisBlockCPU;
    memset(&trellisBlockCPU, 0, sizeof(SDMTrellisBlockDataCUDA));
    SDMTrellisBlockDataCUDA *pTrellisBlockGPU = allocateSDMTrellisCUDABlockData();
    ASSERT_TRUE(pTrellisBlockGPU != nullptr);

    ASSERT_TRUE(initSDMTrellisBlockCUDA(c_dsdRate, 9, false, &trellisBlockCPU));
    testerSineWaveThroughStatesCUDA(statesA, &trellisBlockCPU.trellis);

    trellisBlockCPU.prefBlockSamples = c_prefBlockSamples;
	trellisBlockCPU.warmup = c_warmup;
	trellisBlockCPU.overlay = c_overlay;
    sdmTrellisCUDACalcBlockSize(&trellisBlockCPU, c_noSamples);
    std::vector<SDMTrellisBlock<float>::BlockJob> jobs;
    for(int idx = 0; idx < trellisBlockCPU.noBlocks; idx++)
    {
        SDMTrellisBlock<float>::BlockJob job;
        job.index = idx;
        job.start = trellisBlockCPU.block[idx].start;
        job.end = trellisBlockCPU.block[idx].to;
		job.bits = nullptr;
		job.firstIntegrator = 0.0;
        jobs.push_back(job);
    }

    float *pcm = sdmTrellisCUDATestSinePCMWave(c_noSamples, c_toneFrequency);

    tester.callCalcFirstIntegrator(pcm, jobs, trellisBlockCPU.noBlocks);

    copySDMTrellisCUDABlockData(&trellisBlockCPU, pTrellisBlockGPU);
    double *integrator = testSDMTrellisFirstIntegrator(pTrellisBlockGPU, pcm, c_noSamples, trellisBlockCPU.noBlocks, is32Lane);
    ASSERT_TRUE(integrator != NULL);

    for(int idx = 0; idx < trellisBlockCPU.noBlocks; idx++)
    {
        EXPECT_NEAR(integrator[idx], jobs[idx].firstIntegrator, c_tolerance);
    }

    delete [] integrator;
    delete [] pcm;
    freeSDMTrellisCUDABlockData(pTrellisBlockGPU);
}

//-------------------------------------------------------------------------------------------

TEST_F(SDMTrellisCUDATest, calcFirstIntegratorDSD64)
{
    sdmTrellisCUDATestCalcFirstIntegrator(64, true);
    sdmTrellisCUDATestCalcFirstIntegrator(64, false);
}

//-------------------------------------------------------------------------------------------

TEST_F(SDMTrellisCUDATest, calcFirstIntegratorDSD128)
{
    sdmTrellisCUDATestCalcFirstIntegrator(128, true);
    sdmTrellisCUDATestCalcFirstIntegrator(128, false);
}

//-------------------------------------------------------------------------------------------

TEST_F(SDMTrellisCUDATest, calcFirstIntegratorDSD256)
{
    sdmTrellisCUDATestCalcFirstIntegrator(256, true);
    sdmTrellisCUDATestCalcFirstIntegrator(256, false);
}

//-------------------------------------------------------------------------------------------

TEST_F(SDMTrellisCUDATest, calcFirstIntegratorDSD512)
{
    sdmTrellisCUDATestCalcFirstIntegrator(512, true);
    sdmTrellisCUDATestCalcFirstIntegrator(512, false);
}

//-------------------------------------------------------------------------------------------

TEST_F(SDMTrellisCUDATest, calcFirstIntegratorDSD1024)
{
    sdmTrellisCUDATestCalcFirstIntegrator(1024, true);
    sdmTrellisCUDATestCalcFirstIntegrator(1024, false);
}

//-------------------------------------------------------------------------------------------

class SDMTrellisCUDATesterRunBlockTrellis : public SDMTrellisCUDATesterCalcFirstIntegrator
{
    public:
        SDMTrellisCUDATesterRunBlockTrellis() {}
        void callRunViterbiTrellis(const float *pcm, std::vector<SDMTrellisBlock<float>::BlockJob>& jobs, int noBlocks)
        {
            this->runViterbiTrellis<float>(pcm, jobs, noBlocks);
        }
};

//-------------------------------------------------------------------------------------------
// algoType: 0 = v1_32, 1=v1_64, 2=v2_32, 3=v2_64

void sdmTrellisCUDATestRunBlockTrellis(const int c_dsdRate, int algoType)
{
    const bool is32Lane = (algoType == 0 || algoType == 2) ? true : false;
    const double c_toneFrequency = 200.0;
    const int c_Rate = 44100;
    const int c_noSamples = c_dsdRate * c_Rate;
    const int c_prefBlockSamples = c_dsdRate * 2048;
	const int c_warmup = c_SDMTrellisBlockWarmUpPerRate * c_dsdRate;
	const int c_overlay = c_SDMTrellisBlockOverlapPerRate * c_dsdRate;
    const int c_maxPaths = (is32Lane) ? 16 : 32;

    // The GPU kernel takes its output from bit 31 of the path, a decision latency of 32. The CPU
    // trellis must run with the same latency for the two to be making the same decisions.
    // 32 threads of its own: the jobs come from the GPU block layout (22 blocks at every rate) and
    // must fit the tester's workers on any machine, not only on ones with 23 or more CPU threads.
    SDMTrellisCUDATesterRunBlockTrellis tester;
    ASSERT_TRUE(tester.init(c_dsdRate, 9, 32, 32));
    tester.setMaxNoOfPaths(c_maxPaths);
    SDMTrellisStates<float> *statesA = tester.currentState();

    SDMTrellisBlockDataCUDA trellisBlockCPU;
    memset(&trellisBlockCPU, 0, sizeof(SDMTrellisBlockDataCUDA));
    SDMTrellisBlockDataCUDA *pTrellisBlockGPU = allocateSDMTrellisCUDABlockData();
    ASSERT_TRUE(pTrellisBlockGPU != nullptr);

    ASSERT_TRUE(initSDMTrellisBlockCUDA(c_dsdRate, 9, false, &trellisBlockCPU));
    testerSineWaveThroughStatesCUDA(statesA, &trellisBlockCPU.trellis);

    trellisBlockCPU.prefBlockSamples = c_prefBlockSamples;
	trellisBlockCPU.warmup = c_warmup;
	trellisBlockCPU.overlay = c_overlay;
    sdmTrellisCUDACalcBlockSize(&trellisBlockCPU, c_noSamples);
    std::vector<SDMTrellisBlock<float>::BlockJob> jobs;
    std::vector<std::vector<uint8_t> > bits;
    for(int idx = 0; idx < trellisBlockCPU.noBlocks; idx++)
    {
        SDMTrellisBlock<float>::BlockJob job;
        job.index = idx;
        job.start = trellisBlockCPU.block[idx].start;
        job.end = trellisBlockCPU.block[idx].to;
        std::vector<uint8_t> bitArray;
        bits.push_back(bitArray);
        bits[idx].resize(job.end - job.start);
        job.bits = bits[idx].data();
        job.firstIntegrator = 0.0;
        jobs.push_back(job);
    }

    float *pcmCPU = sdmTrellisCUDATestSinePCMWave(c_noSamples, c_toneFrequency);
    ASSERT_TRUE(pcmCPU != NULL);
    float *pcmGPU = allocateCUDAAndCopy<float>(pcmCPU, c_noSamples);
    ASSERT_TRUE(pcmGPU != NULL);
    SDMTrellisBlockOutputCUDA *outputCPU = allocateSDMTrellisCUDABlockOuput(&trellisBlockCPU, false);
    ASSERT_TRUE(outputCPU != NULL);
    SDMTrellisBlockOutputCUDA *outputGPU = allocateSDMTrellisCUDABlockOuput(&trellisBlockCPU, true);
    ASSERT_TRUE(outputGPU != NULL);

    copySDMTrellisCUDABlockData(&trellisBlockCPU, pTrellisBlockGPU);
    if(algoType < 2)
    {
        ASSERT_TRUE(runSDMTrellis(pTrellisBlockGPU, pcmGPU, outputGPU, trellisBlockCPU.noBlocks, is32Lane));
    }
    else
    {
        ASSERT_TRUE(runSDMTrellis_V2(pTrellisBlockGPU, pcmGPU, outputGPU, trellisBlockCPU.noBlocks, is32Lane));
    }
    ASSERT_TRUE(copySDMTrellisCUDABlockOutput(outputGPU, outputCPU, trellisBlockCPU.noBlocks));

    tester.callRunViterbiTrellis(pcmCPU, jobs, trellisBlockCPU.noBlocks);

    // The CPU and GPU round differently, so the two trellises of a block start out bit identical
    // and then part on to different noise trajectories. The blocks are therefore compared by
    // what is left of their difference in the audio band rather than bit for bit.
    int noIdentical = 0;
    int firstDifference = (std::numeric_limits<int>::max)();
    double worstDifferenceDB = c_SDMTestSilenceDB;
    double minSNR = (std::numeric_limits<double>::max)();
    for(int blockIdx = 0; blockIdx < trellisBlockCPU.noBlocks; blockIdx++)
    {
        SDMTrellisBlock<float>::BlockJob& job = jobs[blockIdx];
        uint8_t *expect = bits[blockIdx].data();
        uint8_t *actual = outputCPU->data[blockIdx];
        SDMStreamComparison cmp;
        EXPECT_TRUE(sdmTestDSDStreamsEquivalent(expect, actual, job.end - job.start, c_dsdRate, c_SDMTestMaxDifferenceDB, &cmp))
            << "DSD" << c_dsdRate << " block " << blockIdx << " [" << job.start << ", " << job.end << ")";
        if(cmp.isIdentical())
        {
            noIdentical++;
        }
        else
        {
            firstDifference = (std::min)(firstDifference, cmp.firstDifference);
            worstDifferenceDB = (std::max)(worstDifferenceDB, cmp.worstDifferenceDB);
            minSNR = (std::min)(minSNR, cmp.snrDB);
        }
    }
    printf("DSD%d CPU vs GPU trellis: %d of %d blocks bit identical", c_dsdRate, noIdentical, trellisBlockCPU.noBlocks);
    if(noIdentical < trellisBlockCPU.noBlocks)
    {
        printf(". The others part from bit %d of a block at the earliest and differ in the 20kHz band by at most %.1fdB (lowest SNR %.1fdB)",
            firstDifference, worstDifferenceDB, minSNR);
    }
    printf("\n");

    delete [] pcmCPU;
    freeCUDAMemory(pcmGPU);
    freeSDMTrellisCUDABlockData(pTrellisBlockGPU);
    freeSDMTrellisCUDABlockOutput(outputCPU);
    freeSDMTrellisCUDABlockOutput(outputGPU);
}

//-------------------------------------------------------------------------------------------

TEST_F(SDMTrellisCUDATest, runBlockTrellisDSD64_32Lane)
{
    sdmTrellisCUDATestRunBlockTrellis(64, 0);
}

//-------------------------------------------------------------------------------------------

TEST_F(SDMTrellisCUDATest, runBlockTrellisDSD128_32Lane)
{
    sdmTrellisCUDATestRunBlockTrellis(128, 0);
}

//-------------------------------------------------------------------------------------------

TEST_F(SDMTrellisCUDATest, runBlockTrellisDSD256_32Lane)
{
    sdmTrellisCUDATestRunBlockTrellis(256, 0);
}

//-------------------------------------------------------------------------------------------

TEST_F(SDMTrellisCUDATest, runBlockTrellisDSD512_32Lane)
{
    sdmTrellisCUDATestRunBlockTrellis(512, 0);
}

//-------------------------------------------------------------------------------------------

TEST_F(SDMTrellisCUDATest, runBlockTrellisDSD1024_32Lane)
{
    sdmTrellisCUDATestRunBlockTrellis(1024, 0);
}

//-------------------------------------------------------------------------------------------

TEST_F(SDMTrellisCUDATest, runBlockTrellisDSD64_64Lane)
{
    sdmTrellisCUDATestRunBlockTrellis(64, 1);
}

//-------------------------------------------------------------------------------------------

TEST_F(SDMTrellisCUDATest, runBlockTrellisDSD128_64Lane)
{
    sdmTrellisCUDATestRunBlockTrellis(128, 1);
}

//-------------------------------------------------------------------------------------------

TEST_F(SDMTrellisCUDATest, runBlockTrellisDSD256_64Lane)
{
    sdmTrellisCUDATestRunBlockTrellis(256, 1);
}

//-------------------------------------------------------------------------------------------

TEST_F(SDMTrellisCUDATest, runBlockTrellisDSD512_64Lane)
{
    sdmTrellisCUDATestRunBlockTrellis(512, 1);
}

//-------------------------------------------------------------------------------------------

TEST_F(SDMTrellisCUDATest, runBlockTrellisDSD1024_64Lane)
{
    sdmTrellisCUDATestRunBlockTrellis(1024, 1);
}

//-------------------------------------------------------------------------------------------

TEST_F(SDMTrellisCUDATest, runBlockTrellisDSD64_V2_32Lane)
{
    sdmTrellisCUDATestRunBlockTrellis(64, 2);
}

//-------------------------------------------------------------------------------------------

TEST_F(SDMTrellisCUDATest, runBlockTrellisDSD128_V2_32Lane)
{
    sdmTrellisCUDATestRunBlockTrellis(128, 2);
}

//-------------------------------------------------------------------------------------------

TEST_F(SDMTrellisCUDATest, runBlockTrellisDSD256_V2_32Lane)
{
    sdmTrellisCUDATestRunBlockTrellis(256, 2);
}

//-------------------------------------------------------------------------------------------

TEST_F(SDMTrellisCUDATest, runBlockTrellisDSD512_V2_32Lane)
{
    sdmTrellisCUDATestRunBlockTrellis(512, 2);
}

//-------------------------------------------------------------------------------------------

TEST_F(SDMTrellisCUDATest, runBlockTrellisDSD1024_V2_32Lane)
{
    sdmTrellisCUDATestRunBlockTrellis(1024, 2);
}

//-------------------------------------------------------------------------------------------

TEST_F(SDMTrellisCUDATest, runBlockTrellisDSD64_V2_64Lane)
{
    sdmTrellisCUDATestRunBlockTrellis(64, 3);
}

//-------------------------------------------------------------------------------------------

TEST_F(SDMTrellisCUDATest, runBlockTrellisDSD128_V2_64Lane)
{
    sdmTrellisCUDATestRunBlockTrellis(128, 3);
}

//-------------------------------------------------------------------------------------------

TEST_F(SDMTrellisCUDATest, runBlockTrellisDSD256_V2_64Lane)
{
    sdmTrellisCUDATestRunBlockTrellis(256, 3);
}

//-------------------------------------------------------------------------------------------

TEST_F(SDMTrellisCUDATest, runBlockTrellisDSD512_V2_64Lane)
{
    sdmTrellisCUDATestRunBlockTrellis(512, 3);
}

//-------------------------------------------------------------------------------------------

TEST_F(SDMTrellisCUDATest, runBlockTrellisDSD1024_V2_64Lane)
{
    sdmTrellisCUDATestRunBlockTrellis(1024, 3);
}

//-------------------------------------------------------------------------------------------

// Block data set up in device memory must get the splice filter of its base frequency, the
// same one as block data set up in host memory.

TEST_F(SDMTrellisCUDATest, initBlockOnDeviceKeepsBaseFrequency)
{
    constexpr int c_dsdRate = 64;
    constexpr int c_noFrequencies = 2;
    const int c_baseFrequency[c_noFrequencies] = { 44100, 48000 };

    SDMTrellisSpliceFilterCUDA expect[c_noFrequencies];
    SDMTrellisBlockDataCUDA *pTrellisBlockGPU = allocateSDMTrellisCUDABlockData();
    ASSERT_TRUE(pTrellisBlockGPU != nullptr);

    for(int idx = 0; idx < c_noFrequencies; idx++)
    {
        SDMTrellisBlockDataCUDA trellisBlockCPU;
        ASSERT_TRUE(initSDMTrellisBlockCUDA(c_dsdRate, 9, false, &trellisBlockCPU, c_baseFrequency[idx]));
        memcpy(&expect[idx], &trellisBlockCPU.spliceFilter, sizeof(SDMTrellisSpliceFilterCUDA));

        ASSERT_TRUE(initSDMTrellisBlockCUDA(c_dsdRate, 9, false, pTrellisBlockGPU, c_baseFrequency[idx]));
        memset(&trellisBlockCPU, 0, sizeof(SDMTrellisBlockDataCUDA));
        copySDMTrellisCUDABlockData(pTrellisBlockGPU, &trellisBlockCPU);
        EXPECT_EQ(memcmp(&expect[idx], &trellisBlockCPU.spliceFilter, sizeof(SDMTrellisSpliceFilterCUDA)), 0)
            << "base frequency " << c_baseFrequency[idx];
    }
    // The two filters are different, otherwise the test above could not fail.
    EXPECT_NE(memcmp(&expect[0], &expect[1], sizeof(SDMTrellisSpliceFilterCUDA)), 0);

    freeSDMTrellisCUDABlockData(pTrellisBlockGPU);
}

//-------------------------------------------------------------------------------------------

TEST_F(SDMTrellisCUDATest, stepSliceFilter)
{
    constexpr int c_dsdRate = 64;
    constexpr int c_baseFrequency = 44100;
    constexpr int c_noSamples = 128;
    constexpr float c_tolerance = 0.00001f;

    float *pcm[4];
    double zExpect[4][c_SDMTrellisBlockSpliceOrder], zNextExpect[4][c_SDMTrellisBlockSpliceOrder];
    memset(zExpect, 0, 4 * c_SDMTrellisBlockSpliceOrder * sizeof(double));
    struct SDMTrellisSpliceFilter tFilter;
    initSDMTrellisSpliceFilter(c_dsdRate, c_baseFrequency, &tFilter);
    for(int idx = 0; idx < 4; idx++)
    {
        pcm[idx] = sdmTrellisCUDATestSinePCMWave(c_noSamples, 1.0 * (idx + 1.0), 0.5f);
        ASSERT_TRUE(pcm[idx] != NULL);
        for(int i = 0; i < c_noSamples; i++)
        {
            stepSDMTrellisSpliceFilter(&tFilter, zExpect[idx], zNextExpect[idx], static_cast<double>(pcm[idx][i]));
            memcpy(&zExpect[idx][0], &zNextExpect[idx][0], c_SDMTrellisBlockSpliceOrder * sizeof(double));
        }
    }

    float z[32];
    SDMTrellisSpliceFilterCUDA filterCPU;
    ASSERT_TRUE(initSDMTrellisSpliceFilterCUDA(c_dsdRate, c_baseFrequency, &filterCPU));
    ASSERT_TRUE(testSDMTrellisSpliceFilterCUDA(&filterCPU, (const float **)pcm, c_noSamples, z));

    for(int idx = 0; idx < 32; idx++)
    {
        EXPECT_NEAR(z[idx], zExpect[idx/8][idx%8], c_tolerance);
    }
    for(int idx = 0; idx < 4; idx++)
    {
        delete [] pcm[idx];
    }
}

//-------------------------------------------------------------------------------------------

TEST_F(SDMTrellisCUDATest, spliceEnergy)
{
    constexpr int c_dsdRate = 64;
    constexpr int c_baseFrequency = 44100;
    constexpr int c_noSamples = 128;
    constexpr float c_tolerance = 0.0005f;

    float *pcm[4];
    double zExpect[4][c_SDMTrellisBlockSpliceOrder], zNextExpect[4][c_SDMTrellisBlockSpliceOrder];
    double eExpect[4][c_noSamples];
    memset(zExpect, 0, 4 * c_SDMTrellisBlockSpliceOrder * sizeof(double));
    struct SDMTrellisSpliceFilter tFilter;
    initSDMTrellisSpliceFilter(c_dsdRate, c_baseFrequency, &tFilter);
    for(int idx = 0; idx < 4; idx++)
    {
        pcm[idx] = sdmTrellisCUDATestSinePCMWave(c_noSamples, 1.0 * (idx + 1.0), 0.5f);
        ASSERT_TRUE(pcm[idx] != NULL);
        for(int i = 0; i < c_noSamples; i++)
        {
            stepSDMTrellisSpliceFilter(&tFilter, zExpect[idx], zNextExpect[idx], static_cast<double>(pcm[idx][i]));
            memcpy(&zExpect[idx][0], &zNextExpect[idx][0], c_SDMTrellisBlockSpliceOrder * sizeof(double));
            eExpect[idx][i] = spliceSDMTrellisEnergy(&tFilter, zExpect[idx]);
        }
    }

    float energy[4 * c_noSamples];
    SDMTrellisSpliceFilterCUDA filterCPU;
    ASSERT_TRUE(initSDMTrellisSpliceFilterCUDA(c_dsdRate, c_baseFrequency, &filterCPU));
    ASSERT_TRUE(testSDMTrellisSpliceEnergyCUDA(&filterCPU, (const float **)pcm, c_noSamples, energy));

    for(int idx = 0; idx < 4; idx++)
    {
        for(int i = 0; i < c_noSamples; i++)
        {
            int j = (i << 2) + idx;
            EXPECT_NEAR(energy[j], eExpect[idx][i], c_tolerance);
        }
    }
    for(int idx = 0; idx < 4; idx++)
    {
        delete [] pcm[idx];
    }
}

//-------------------------------------------------------------------------------------------

class SDMTrellisCUDATesterFindSplice : public engine::SDMTrellisBlock<float>
{
    public:
        SDMTrellisCUDATesterFindSplice() {}
        bool initTester(int dsdRate, int trellisOrder, int latency, int warmUp, int overlap)
        {
            if(!this->init(dsdRate, trellisOrder, latency, 0, warmUp, overlap, 0))
                return false;
            return true;
        }
        void setJobsAndSplices(std::vector<SDMTrellisBlock<float>::BlockJob>& jobs, 
            std::vector<SDMTrellisBlock<float>::SpliceJob>& splices)
        {
            this->m_jobs = jobs;
            this->m_spliceJobs = splices;
        }
        void getJobsAndSplices(std::vector<SDMTrellisBlock<float>::BlockJob>& jobs, 
            std::vector<SDMTrellisBlock<float>::SpliceJob>& splices)
        {
            jobs = this->m_jobs;
            splices = this->m_spliceJobs;
        }
        void testRunFindSplice()
        {
            this->runFindSplice();
        }
};

//-------------------------------------------------------------------------------------------

TEST_F(SDMTrellisCUDATest, findSplice)
{
    constexpr int c_dsdRate = 64;
    constexpr int c_baseFrequency = 44100;
    constexpr double c_toneFrequency = 200.0;
    constexpr int c_Rate = 44100;
    constexpr int c_noSamples = c_dsdRate * c_Rate;
    constexpr int c_prefBlockSamples = c_dsdRate * 2048;
	constexpr int c_warmup = c_SDMTrellisBlockWarmUpPerRate * c_dsdRate;
	constexpr int c_overlap = c_SDMTrellisBlockOverlapPerRate * c_dsdRate;
    constexpr double c_tolerance = 0.000001;

    SDMTrellisCUDATesterFindSplice tester;
    ASSERT_TRUE(tester.init(c_dsdRate, 9, 31, 0, c_warmup, c_overlap));

    SDMTrellisBlockDataCUDA trellisBlockCPU;
    memset(&trellisBlockCPU, 0, sizeof(SDMTrellisBlockDataCUDA));
    SDMTrellisBlockDataCUDA *pTrellisBlockGPU = allocateSDMTrellisCUDABlockData();
    ASSERT_TRUE(pTrellisBlockGPU != nullptr);
    ASSERT_TRUE(initSDMTrellisBlockCUDA(c_dsdRate, 9, false, &trellisBlockCPU));
    ASSERT_EQ(trellisBlockCPU.preroll, c_SDMTrellisBlockPreRollPerRate * c_dsdRate);
	ASSERT_EQ(trellisBlockCPU.warmup, c_warmup);
	ASSERT_EQ(trellisBlockCPU.overlay, c_overlap);
    trellisBlockCPU.prefBlockSamples = c_prefBlockSamples;
    sdmTrellisCUDACalcBlockSize(&trellisBlockCPU, c_noSamples);
    
    copySDMTrellisCUDABlockData(&trellisBlockCPU, pTrellisBlockGPU);

    std::vector<SDMTrellisBlock<float>::BlockJob> jobs;
    std::vector<SDMTrellisBlock<float>::SpliceJob> splices;
    std::vector<std::vector<uint8_t> > bits;
    for(int idx = 0; idx < trellisBlockCPU.noBlocks; idx++)
    {
        SDMTrellisBlock<float>::BlockJob job;
        job.index = idx;
        job.start = trellisBlockCPU.block[idx].start;
        job.end = trellisBlockCPU.block[idx].to;
        std::vector<uint8_t> bitArray;
        bits.push_back(bitArray);
        bits[idx].resize(job.end - job.start);
        job.bits = bits[idx].data();
        job.firstIntegrator = 0.0;
        jobs.push_back(job);
    }
    int halfOverlap = trellisBlockCPU.overlay / 2;
    splices.resize(trellisBlockCPU.noBlocks - 1);
    for(int k = 1; k < trellisBlockCPU.noBlocks; k++)
	{
        SDMTrellisBlock<float>::SpliceJob& sJob = splices[k - 1];
		sJob.index = k;
		sJob.from = trellisBlockCPU.block[k - 1].to - trellisBlockCPU.overlay;
		sJob.to = trellisBlockCPU.block[k - 1].to;
		sJob.splice = sJob.to - halfOverlap;
	}

    float *pcmCPU = sdmTrellisCUDATestSinePCMWave(c_noSamples, c_toneFrequency);
    ASSERT_TRUE(pcmCPU != NULL);
    float *pcmGPU = allocateCUDAAndCopy<float>(pcmCPU, c_noSamples);
    ASSERT_TRUE(pcmGPU != NULL);
    SDMTrellisBlockOutputCUDA *outputCPU = allocateSDMTrellisCUDABlockOuput(&trellisBlockCPU, false);
    ASSERT_TRUE(outputCPU != NULL);
    SDMTrellisBlockOutputCUDA *outputGPU = allocateSDMTrellisCUDABlockOuput(&trellisBlockCPU, true);
    ASSERT_TRUE(outputGPU != NULL);

    copySDMTrellisCUDABlockData(&trellisBlockCPU, pTrellisBlockGPU);
    ASSERT_TRUE(runSDMTrellis(pTrellisBlockGPU, pcmGPU, outputGPU, trellisBlockCPU.noBlocks, false));
    ASSERT_TRUE(copySDMTrellisCUDABlockOutput(outputGPU, outputCPU, trellisBlockCPU.noBlocks));

    for(int idx = 0; idx < trellisBlockCPU.noBlocks; idx++)
    {
        SDMTrellisBlock<float>::BlockJob& job = jobs[idx];
        ASSERT_EQ(job.start, trellisBlockCPU.block[idx].start);
        ASSERT_EQ(job.end, trellisBlockCPU.block[idx].to);
        memcpy(job.bits, outputCPU->data[idx], job.end - job.start);
    }

    tester.setJobsAndSplices(jobs, splices);
    tester.testRunFindSplice();
    tester.getJobsAndSplices(jobs, splices);

    ASSERT_TRUE(sdmTrellisCUDAFindSplices(pTrellisBlockGPU, outputGPU, trellisBlockCPU.noBlocks));
    copySDMTrellisCUDABlockData(pTrellisBlockGPU, &trellisBlockCPU);

    for(int idx = 0; idx < trellisBlockCPU.noBlocks - 1; idx++)
    {
        /*
        fprintf(stdout, "(%d): CPU idx=%d, min=%.8f; GPU idx=%d, min=%.8f, Diff idx=%d, min=%.8f\n", idx,
                splices[idx].splice, splices[idx].minEnergy,
                trellisBlockCPU.block[idx].splice, trellisBlockCPU.block[idx].minEnergy,
                abs(splices[idx].splice - trellisBlockCPU.block[idx].splice), 
                abs(splices[idx].minEnergy - trellisBlockCPU.block[idx].minEnergy));
        */
        EXPECT_NEAR(trellisBlockCPU.block[idx].minEnergy, splices[idx].minEnergy, c_tolerance);
        EXPECT_LT(abs(splices[idx].splice - trellisBlockCPU.block[idx].splice), 16);
    }

    delete [] pcmCPU;
    freeCUDAMemory(pcmGPU);
    freeSDMTrellisCUDABlockData(pTrellisBlockGPU);
    freeSDMTrellisCUDABlockOutput(outputCPU);
    freeSDMTrellisCUDABlockOutput(outputGPU);
}

//-------------------------------------------------------------------------------------------

void testSDMTrellisPackBytesToExpect(const SDMTrellisBlockDataCUDA *pBlock, const SDMTrellisBlockOutputCUDA *pBOut, 
    uint8_t *out, int noOutSamples, bool isLSB)
{
    const uint8_t maskMSB[8] = { 0x80, 0x40, 0x20, 0x10, 0x08, 0x04, 0x02, 0x01 };
    const uint8_t maskLSB[8] = { 0x01, 0x02, 0x04, 0x08, 0x10, 0x20, 0x40, 0x80 };
    const uint8_t *mask = (isLSB) ? maskLSB : maskMSB;
    uint8_t y = 0;
    int oIdx = 0;
    int noBlocks = pBlock->noBlocks;
    for(int blk = 0; blk < noBlocks; blk++)
    {
        int from = (blk > 0) ? pBlock->block[blk-1].splice : pBlock->block[blk].from;
        int to = (blk < (noBlocks - 1)) ? pBlock->block[blk].splice : pBlock->block[blk].to;
        const uint8_t *src = pBOut->data[blk] - pBlock->block[blk].start;
        for(int sIdx = from; sIdx < to; sIdx++)
        {
            uint8_t x = src[sIdx];
            if(x)
            {
                y |= mask[oIdx & 0x7];
            }
            oIdx++;
            if((oIdx & 0x07) == 0 && (oIdx >> 3) <= noOutSamples)
            {
                out[(oIdx >> 3) - 1] = y;
                y = 0;
            }
        }
    }
    if((oIdx & 0x07) != 0 && (oIdx >> 3) <= noOutSamples)
    {
        out[(oIdx >> 3) - 1] = y;
    }
}

//-------------------------------------------------------------------------------------------

void testSDMTrellisGenerateOutputPackBytes(const SDMTrellisBlockDataCUDA *pBlock, const SDMTrellisBlockOutputCUDA *pBOut)
{
    common::Random *rand = common::Random::instance();
    int noBlocks = pBlock->noBlocks;
    for(int blk = 0; blk < noBlocks; blk++)
    {
        int from = pBlock->block[blk].start;
        int to = pBlock->block[blk].to;
        uint8_t *out = pBOut->data[blk] - pBlock->block[blk].start;
        for(int sIdx = from; sIdx < to; sIdx++)
        {
            out[sIdx] = (rand->randomUInt32() & 1) ? 1 : 0;
        }
    }
}

//-------------------------------------------------------------------------------------------

void testSDMTrellisPackBytes(bool isLSB)
{
    constexpr int c_dsdRate = 64;
    constexpr int c_baseFrequency = 44100;
    constexpr double c_toneFrequency = 200.0;
    constexpr int c_Rate = 44100;
    constexpr int c_noSamples = c_dsdRate * c_Rate;
    constexpr int c_prefBlockSamples = c_dsdRate * 2048;
	constexpr int c_warmup = c_SDMTrellisBlockWarmUpPerRate * c_dsdRate;
	constexpr int c_overlap = c_SDMTrellisBlockOverlapPerRate * c_dsdRate;

    common::Random::instance()->seed(1);

    SDMTrellisBlockDataCUDA trellisBlockCPU;
    memset(&trellisBlockCPU, 0, sizeof(SDMTrellisBlockDataCUDA));
    SDMTrellisBlockDataCUDA *pTrellisBlockGPU = allocateSDMTrellisCUDABlockData();
    ASSERT_TRUE(pTrellisBlockGPU != nullptr);
    ASSERT_TRUE(initSDMTrellisBlockCUDA(c_dsdRate, 9, false, &trellisBlockCPU));
	ASSERT_EQ(trellisBlockCPU.preroll, c_SDMTrellisBlockPreRollPerRate * c_dsdRate);
	ASSERT_EQ(trellisBlockCPU.warmup, c_warmup);
	ASSERT_EQ(trellisBlockCPU.overlay, c_overlap);
    trellisBlockCPU.prefBlockSamples = c_prefBlockSamples;
    sdmTrellisCUDACalcBlockSize(&trellisBlockCPU, c_noSamples);
    
    SDMTrellisBlockOutputCUDA *outputCPU = allocateSDMTrellisCUDABlockOuput(&trellisBlockCPU, false);
    ASSERT_TRUE(outputCPU != NULL);
    testSDMTrellisGenerateOutputPackBytes(&trellisBlockCPU, outputCPU);
    SDMTrellisBlockOutputCUDA *outputGPU = allocateSDMTrellisCUDABlockOuput(&trellisBlockCPU, true);
    ASSERT_TRUE(outputGPU != NULL);
    ASSERT_TRUE(copySDMTrellisCUDABlockOutput(outputCPU, outputGPU, trellisBlockCPU.noBlocks));

    int noOutSamples = c_noSamples >> 3;
    uint8_t *expect = new uint8_t [noOutSamples];
    uint8_t *output = new uint8_t [noOutSamples];

    const int c_noTests = 100;
    for(int testIdx = 0; testIdx < c_noTests; testIdx++)
    {
        for(int bIdx = 0; bIdx < trellisBlockCPU.noBlocks - 1; bIdx++)
        {
            int len = trellisBlockCPU.overlay;
            int pos = common::Random::instance()->randomUInt32() % len;
            trellisBlockCPU.block[bIdx].splice = trellisBlockCPU.block[bIdx].to - len + pos;
        }
        copySDMTrellisCUDABlockData(&trellisBlockCPU, pTrellisBlockGPU);
        ASSERT_TRUE(sdmTrellisCUDAPack(pTrellisBlockGPU, outputGPU, output, noOutSamples, isLSB));

        testSDMTrellisPackBytesToExpect(&trellisBlockCPU, outputCPU, expect, noOutSamples, isLSB);
        for(int idx = 0; idx < noOutSamples; idx++)
        {
            EXPECT_EQ(output[idx], expect[idx]);
        }
    }

    freeSDMTrellisCUDABlockData(pTrellisBlockGPU);
    freeSDMTrellisCUDABlockOutput(outputCPU);
    freeSDMTrellisCUDABlockOutput(outputGPU);
    delete [] expect;
    delete [] output;
}

//-------------------------------------------------------------------------------------------

TEST_F(SDMTrellisCUDATest, packBytesLSB)
{
    testSDMTrellisPackBytes(true);
}

//-------------------------------------------------------------------------------------------

TEST_F(SDMTrellisCUDATest, packBytesMSB)
{
    testSDMTrellisPackBytes(false);
}

//-------------------------------------------------------------------------------------------

void testSDMrellisVirbertiComputeSpeed(int dsdRate, int noBlocks, int algoType)
{
#ifdef _DEBUG
    constexpr int c_numRuns = 5;
#else
    constexpr int c_numRuns = 10;
#endif
    constexpr int c_baseFrequency = 44100;
    constexpr double c_toneFrequency = 200.0;
    constexpr int c_Rate = 44100;
    const bool is32Lane = (algoType==0 || algoType==2) ? true : false;
    const int c_prefBlockSamples = 64 * 2048;
    const int c_noSamples = noBlocks * c_prefBlockSamples;

    SDMTrellisBlockDataCUDA trellisBlockCPU;
    memset(&trellisBlockCPU, 0, sizeof(SDMTrellisBlockDataCUDA));
    SDMTrellisBlockDataCUDA *pTrellisBlockGPU = allocateSDMTrellisCUDABlockData();
    ASSERT_TRUE(pTrellisBlockGPU != nullptr);
    ASSERT_TRUE(initSDMTrellisBlockCUDA(dsdRate, 9, false, &trellisBlockCPU));
    trellisBlockCPU.prefBlockSamples = c_prefBlockSamples;
    sdmTrellisCUDACalcBlockSize(&trellisBlockCPU, c_noSamples);

    float *pcmCPU = sdmTrellisCUDATestSinePCMWave(c_noSamples, c_toneFrequency);
    ASSERT_TRUE(pcmCPU != NULL);
    float *pcmGPU = allocateCUDAAndCopy<float>(pcmCPU, c_noSamples);
    ASSERT_TRUE(pcmGPU != NULL);
    SDMTrellisBlockOutputCUDA *outputCPU = allocateSDMTrellisCUDABlockOuput(&trellisBlockCPU, false);
    ASSERT_TRUE(outputCPU != NULL);
    SDMTrellisBlockOutputCUDA *outputGPU = allocateSDMTrellisCUDABlockOuput(&trellisBlockCPU, true);
    ASSERT_TRUE(outputGPU != NULL);
    copySDMTrellisCUDABlockData(&trellisBlockCPU, pTrellisBlockGPU);

    common::TimeStamp tS = common::TimeStamp::now();
    for(int idx = 0; idx < c_numRuns; idx++)
    {
        printf("Running (%d of %d)\r", idx, c_numRuns);
        if(algoType < 2)
        {
            ASSERT_TRUE(runSDMTrellis(pTrellisBlockGPU, pcmGPU, outputGPU, trellisBlockCPU.noBlocks, is32Lane));
        }
        else
        {
            ASSERT_TRUE(runSDMTrellis_V2(pTrellisBlockGPU, pcmGPU, outputGPU, trellisBlockCPU.noBlocks, is32Lane));
        }
    }
    common::TimeStamp diff = common::TimeStamp::now() - tS;
    double samplesPerSecondDSD = (static_cast<double>(c_numRuns) * static_cast<double>(c_noSamples)) / static_cast<double>(diff);
    double samplesPerSecondPCM = (static_cast<double>(c_numRuns) * static_cast<double>(c_noSamples)) / (static_cast<double>(diff) * static_cast<double>(dsdRate));
    fprintf(stdout,"Complete. Rate=%d NumBlks=%d (kernel grid %d), DSD/sec=%.8f, PCM/sec=%.8f\n", dsdRate, noBlocks,
        trellisBlockCPU.noBlocks, samplesPerSecondDSD, samplesPerSecondPCM);
    fprintf(stdout, "RunTime=%.8f, NumSamples=%d, NumPCM=%d\n", static_cast<double>(diff), c_noSamples, c_noSamples / dsdRate);

    delete [] pcmCPU;
    freeCUDAMemory(pcmGPU);
    freeSDMTrellisCUDABlockData(pTrellisBlockGPU);
    freeSDMTrellisCUDABlockOutput(outputCPU);
    freeSDMTrellisCUDABlockOutput(outputGPU);
}

//-------------------------------------------------------------------------------------------

void testSDMrellisVirbertiComputeSpeed(int dsdRate, int algoType)
{
    int blks;
    /*
    for(blks = 4; blks < 512; blks <<= 1)
    {
        testSDMrellisVirbertiComputeSpeed(dsdRate, blks, algoType);
    }
    */
    if(algoType < 2)
    {
        blks = sdmTrellisCUDAQueryBlockDimensions(1, (algoType == 0) ? true : false);
    }
    else
    {
        blks = sdmTrellisCUDAQueryBlockDimensions_V2(1, (algoType == 2) ? true : false);
    }
    fprintf(stdout, "Full throttle, 1 channel: noBlocks=%d\n", blks);
    testSDMrellisVirbertiComputeSpeed(dsdRate, blks, algoType);
}

//-------------------------------------------------------------------------------------------

TEST_F(SDMTrellisCUDATest, virbertiComputeSpeedDSD64_32Lane)
{
    testSDMrellisVirbertiComputeSpeed(64, 0);
}

//-------------------------------------------------------------------------------------------

TEST_F(SDMTrellisCUDATest, virbertiComputeSpeedDSD128_32Lane)
{
    testSDMrellisVirbertiComputeSpeed(128, 0);
}

//-------------------------------------------------------------------------------------------

TEST_F(SDMTrellisCUDATest, virbertiComputeSpeedDSD256_32Lane)
{
    testSDMrellisVirbertiComputeSpeed(256, 0);
}

//-------------------------------------------------------------------------------------------

TEST_F(SDMTrellisCUDATest, virbertiComputeSpeedDSD512_32Lane)
{
    testSDMrellisVirbertiComputeSpeed(512, 0);
}

//-------------------------------------------------------------------------------------------

TEST_F(SDMTrellisCUDATest, virbertiComputeSpeedDSD1024_32Lane)
{
    testSDMrellisVirbertiComputeSpeed(1024, 0);
}

//-------------------------------------------------------------------------------------------

TEST_F(SDMTrellisCUDATest, virbertiComputeSpeedDSD64_V2_64Lane)
{
    testSDMrellisVirbertiComputeSpeed(64, 3);
}

//-------------------------------------------------------------------------------------------

TEST_F(SDMTrellisCUDATest, virbertiComputeSpeedDSD128_V2_64Lane)
{
    testSDMrellisVirbertiComputeSpeed(128, 3);
}

//-------------------------------------------------------------------------------------------

TEST_F(SDMTrellisCUDATest, virbertiComputeSpeedDSD256_V2_64Lane)
{
    testSDMrellisVirbertiComputeSpeed(256, 3);
}

//-------------------------------------------------------------------------------------------

TEST_F(SDMTrellisCUDATest, virbertiComputeSpeedDSD512_V2_64Lane)
{
    testSDMrellisVirbertiComputeSpeed(512, 3);
}

//-------------------------------------------------------------------------------------------

TEST_F(SDMTrellisCUDATest, virbertiComputeSpeedDSD1024_V2_64Lane)
{
    testSDMrellisVirbertiComputeSpeed(1024, 3);
}

//-------------------------------------------------------------------------------------------

TEST_F(SDMTrellisCUDATest, virbertiComputeSpeedDSD64_V2_32Lane)
{
    testSDMrellisVirbertiComputeSpeed(64, 2);
}

//-------------------------------------------------------------------------------------------

TEST_F(SDMTrellisCUDATest, virbertiComputeSpeedDSD128_V2_32Lane)
{
    testSDMrellisVirbertiComputeSpeed(128, 2);
}

//-------------------------------------------------------------------------------------------

TEST_F(SDMTrellisCUDATest, virbertiComputeSpeedDSD256_V2_32Lane)
{
    testSDMrellisVirbertiComputeSpeed(256, 2);
}

//-------------------------------------------------------------------------------------------

TEST_F(SDMTrellisCUDATest, virbertiComputeSpeedDSD512_V2_32Lane)
{
    testSDMrellisVirbertiComputeSpeed(512, 2);
}

//-------------------------------------------------------------------------------------------

TEST_F(SDMTrellisCUDATest, virbertiComputeSpeedDSD1024_V2_32Lane)
{
    testSDMrellisVirbertiComputeSpeed(1024, 2);
}

//-------------------------------------------------------------------------------------------
// Occupancy scaling: same kernel at 1/8 .. 5/4 of the full-throttle grid. If the time per
// run is flat at low block counts the kernel is latency bound there; the point where it
// starts to grow is where a per-SM resource saturates.
//-------------------------------------------------------------------------------------------

TEST_F(SDMTrellisCUDATest, virbertiComputeSpeedScalingDSD64_V2_32Lane)
{
    const int fullBlocks = sdmTrellisCUDAQueryBlockDimensions(1, true);
    ASSERT_GT(fullBlocks, 0);
    fprintf(stdout, "Full throttle grid: noBlocks=%d\n", fullBlocks);

    const int fractions[6][2] = { {1, 8}, {1, 4}, {1, 2}, {3, 4}, {1, 1}, {5, 4} };
    for(const auto& f : fractions)
    {
        const int blks = (fullBlocks * f[0]) / f[1];
        testSDMrellisVirbertiComputeSpeed(64, blks, 2);
    }
}

//-------------------------------------------------------------------------------------------

/* The state and cost step on its own, on many random states and with the filter of every DSD rate,
   against the matrix products worked out in double precision. */

void testStateAndCostRandom(bool is32Lane)
{
    constexpr int c_noTrials = 50;
    constexpr double c_tolerance = 0.00001;
    const int noRows = (is32Lane) ? 16 : 32;
    double worst = 0.0;

    SDMTrellisDataCUDA *pTrellisGPU = sdmTrellisAllocateCUDA();
    ASSERT_TRUE(pTrellisGPU != nullptr);
    common::Random *random = common::Random::instance();
    random->seed(1234u);

    for(int rate = 64; rate <= 1024; rate <<= 1)
    {
        for(int trial = 0; trial < c_noTrials; trial++)
        {
            SDMTrellisDataCUDA in, out;
            memset(&out, 0, sizeof(SDMTrellisDataCUDA));
            ASSERT_TRUE(initSDMTrellisCUDA(rate, 9, false, &in));
            for(int r = 0; r < noRows; r++)
            {
                in.cost[r] = static_cast<float>(random->randomReal1());
                for(int c = 0; c < 8; c++)
                {
                    in.states[0][r][c] = static_cast<float>((random->randomReal1() * 2.0) - 1.0);
                }
            }
            in.noCandidates = noRows;
            const float x = static_cast<float>(random->randomReal1() - 0.5);

            ASSERT_TRUE(sdmTrellisCopyDataCUDA(&in, pTrellisGPU));
            testSDMTrellisCalcStateAndCostCUDAFP32(pTrellisGPU, x, is32Lane);
            ASSERT_TRUE(sdmTrellisCopyDataCUDA(pTrellisGPU, &out));

            for(int r = 0; r < noRows; r++)
            {
                double d[8];
                double v = static_cast<double>(x);
                for(int c = 0; c < 8; c++)
                {
                    d[c] = (c == 0) ? static_cast<double>(x) : 0.0;
                    for(int k = 0; k < 8; k++)
                    {
                        d[c] += static_cast<double>(in.states[0][r][k]) * static_cast<double>(in.filterG[k][c]);
                    }
                    v += d[c] * static_cast<double>(in.filterA[c][0]);
                }
                for(int j = 0; j < 2; j++)
                {
                    const int candidate = (r << 1) + j;
                    const double y = (j == 0) ? 1.0 : -1.0;
                    const double cost = static_cast<double>(in.cost[r]) + ((v + y) * (v + y));
                    double diff = fabs(static_cast<double>(out.cost[candidate]) - cost);
                    for(int c = 0; c < 8; c++)
                    {
                        const double state = d[c] + ((c == 0) ? y : 0.0);
                        diff = fmax(diff, fabs(static_cast<double>(out.states[1][candidate][c]) - state));
                    }
                    ASSERT_LT(diff, c_tolerance) << "rate " << rate << " trial " << trial << " candidate " << candidate;
                    worst = fmax(worst, diff);
                }
            }
        }
    }
    fprintf(stdout, "State and cost, %d lanes: worst difference %.3e\n", (is32Lane) ? 32 : 64, worst);
    sdmTrellisFreeStatesCUDA(pTrellisGPU);
}

//-------------------------------------------------------------------------------------------

TEST_F(SDMTrellisCUDATest, stateAndCostRandom_32Lane)
{
    testStateAndCostRandom(true);
}

//-------------------------------------------------------------------------------------------

TEST_F(SDMTrellisCUDATest, stateAndCostRandom_64Lane)
{
    testStateAndCostRandom(false);
}
