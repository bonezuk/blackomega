//-------------------------------------------------------------------------------------------
// FIRVulkanShaderSpeedTest.cxx: the GPU's time for each part of the Vulkan FIR overlap-add, in the
// filter chain of the player: L = 4096, doubling, 10 octave upscales.
//-------------------------------------------------------------------------------------------
#if defined(OMEGA_VULKAN)

#include "gtest/gtest.h"

#include "engine/inc/FIRConvolutionAddOverlapVulkan.h"

#include <algorithm>
#include <cstdio>
#include <vector>

//-------------------------------------------------------------------------------------------

static void speedStages(int noStages, int batch, int noRuns, bool isEach)
{
	const int c_noParts = 5;
	std::vector<FIRConvAddOverlapVulkan_Data *> chain;
	std::vector<double> ms[c_noParts + 1];
	std::vector<std::vector<double>> each(static_cast<size_t>(noStages * c_noParts));
	for(int s = 0; s < noStages; s++)
	{
		const int L = 4096 << s;
		std::vector<double> coeff(static_cast<size_t>(L) + 1, 1.0 / L);
		chain.push_back(FIRConvAddOverlapVulkan_InitBatch(coeff.data(), L + 1, L, batch));
		ASSERT_TRUE(chain.back() != NULL);
		double unused[c_noParts];
		FIRConvAddOverlapVulkan_GPUTimes(chain.back(), unused);
	}
	std::vector<float> in(static_cast<size_t>(batch) * 2048, 0.25f);
	for(int r = 0; r < noRuns + 3; r++)
	{
		const FIRConvVulkanBuffer *b = FIRConvAddOverlapVulkan_OctaveUpscale_ProcessBatch_HostToDevice(in.data(), batch, chain[0]);
		for(int s = 1; s < noStages && b != NULL; s++)
		{
			b = FIRConvAddOverlapVulkan_OctaveUpscale_ProcessBatch_Device(b, batch, chain[static_cast<size_t>(s)]);
		}
		ASSERT_TRUE(b != NULL);
		double sum[c_noParts + 1] = {};
		for(int s = noStages - 1; s >= 0; s--)
		{
			double part[c_noParts];
			ASSERT_TRUE(FIRConvAddOverlapVulkan_GPUTimes(chain[static_cast<size_t>(s)], part));
			for(int i = 0; i < c_noParts; i++)
			{
				sum[i] += part[i];
				sum[c_noParts] += part[i];
				if(r >= 3)
				{
					each[static_cast<size_t>((s * c_noParts) + i)].push_back(part[i]);
				}
			}
		}
		for(int i = 0; i <= c_noParts && r >= 3; i++)
		{
			ms[i].push_back(sum[i]);
		}
	}
	double m[c_noParts + 1];
	for(int i = 0; i <= c_noParts; i++)
	{
		std::sort(ms[i].begin(), ms[i].end());
		m[i] = ms[i][ms[i].size() / 2] / batch;
	}
	fprintf(stdout, "BENCH gpu stages=%d batch=%d all=%.4f ours=%.4f pack=%.4f forward=%.4f multiply=%.4f inverse=%.4f overlap=%.4f\n",
		noStages, batch, m[5], m[0] + m[2] + m[4], m[0], m[1], m[2], m[3], m[4]);
	for(int s = 0; s < noStages && isEach; s++)
	{
		fprintf(stdout, "BENCH L=%d", 4096 << s);
		for(int i = 0; i < c_noParts; i++)
		{
			std::vector<double>& e = each[static_cast<size_t>((s * c_noParts) + i)];
			std::sort(e.begin(), e.end());
			fprintf(stdout, " %.4f", e[e.size() / 2] / batch);
		}
		fprintf(stdout, "\n");
	}
	for(FIRConvAddOverlapVulkan_Data *f : chain)
	{
		FIRConvAddOverlapVulkan_Free(f);
	}
}

//-------------------------------------------------------------------------------------------

TEST(FIRVulkanShaderSpeed, speed_stages)
{
	if(!FIRConvAddOverlapVulkan_IsAvailable())
	{
		GTEST_SKIP();
	}
	speedStages(6, 8, 200, false);
	speedStages(10, 2, 60, true);
}

//-------------------------------------------------------------------------------------------
#endif
//-------------------------------------------------------------------------------------------
