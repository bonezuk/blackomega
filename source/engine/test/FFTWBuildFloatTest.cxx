#include "gtest/gtest.h"

#include <fftw3.h>

#include <cstring>
#include <iostream>
#include <random>
#include <string>

//------------------------------------------------------------------------------
// The fftw3f this build links is the SECOND build of the one fetched FFTW
// 3.3.11 source tree (source/engine/CMakeLists.txt, omega_fetch_fftwf): single
// precision, shared, x86 SIMD codelets, no threads. These tests pin that down:
// the version string, the r2c / c2r round trip, and SIMD codelets in the plan
// text on x86 hosts (codelet names carry the SIMD suffix, e.g. ..._avx).

TEST(FFTWBuildFloat, version)
{
	ASSERT_TRUE(fftwf_version != NULL);
	const std::string version(fftwf_version);
	std::cout << "TARGET fftwf version: " << version << std::endl;
	EXPECT_TRUE(version.find("3.3.11") != std::string::npos);
}

TEST(FFTWBuildFloat, roundTrip)
{
	const int c_N = 1024;
	const float c_TOLERANCE = 0.000001f;

	float *in = (float *)fftwf_alloc_real(c_N);
	float *expect = new float [c_N];
	fftwf_complex *out = (fftwf_complex *)fftwf_alloc_complex(c_N / 2 + 1);
	float *back = (float *)fftwf_alloc_real(c_N);
	ASSERT_TRUE(in != NULL);
	ASSERT_TRUE(expect != NULL);
	ASSERT_TRUE(out != NULL);
	ASSERT_TRUE(back != NULL);

	std::mt19937 gen(4242);
	std::uniform_real_distribution<float> dist(-1.0f, 1.0f);
	for(int i = 0; i < c_N; i++)
	{
		in[i] = dist(gen);
		expect[i] = in[i];
	}

	// c2r destroys its input spectrum (FFTW default), so the plans run in
	// sequence on the same buffers.
	fftwf_plan planR2C = fftwf_plan_dft_r2c_1d(c_N, in, out, FFTW_ESTIMATE);
	ASSERT_TRUE(planR2C != NULL);
	fftwf_plan planC2R = fftwf_plan_dft_c2r_1d(c_N, out, back, FFTW_ESTIMATE);
	ASSERT_TRUE(planC2R != NULL);

	fftwf_execute_dft_r2c(planR2C, in, out);
	fftwf_execute_dft_c2r(planC2R, out, back);

	for(int i = 0; i < c_N; i++)
	{
		EXPECT_NEAR(expect[i], back[i] / c_N, c_TOLERANCE) << "at i = " << i;
	}

	fftwf_destroy_plan(planR2C);
	fftwf_destroy_plan(planC2R);
	fftwf_free(in);
	fftwf_free(out);
	fftwf_free(back);
	delete [] expect;
}

TEST(FFTWBuildFloat, simdCodelets)
{
	const int c_N = 1024;

	// Real buffers: with FFTW_MEASURE the planner may execute trial transforms.
	float *in = (float *)fftwf_alloc_real(c_N);
	fftwf_complex *out = (fftwf_complex *)fftwf_alloc_complex(c_N / 2 + 1);
	ASSERT_TRUE(in != NULL);
	ASSERT_TRUE(out != NULL);

	fftwf_plan plan = fftwf_plan_dft_r2c_1d(c_N, in, out, FFTW_MEASURE);
	ASSERT_TRUE(plan != NULL);

	char *planText = fftwf_sprint_plan(plan);
	ASSERT_TRUE(planText != NULL);
	const std::string text(planText);
	free(planText);

	fftwf_destroy_plan(plan);
	fftwf_free(in);
	fftwf_free(out);

	std::cout << "TARGET fftwf plan: " << text.substr(0, 200) << std::endl;

#if !defined(__APPLE__) && (defined(__x86_64__) || defined(__i386__) || defined(_M_X64) || defined(_M_IX86))
	EXPECT_TRUE(text.find("sse2") != std::string::npos
			 || text.find("avx") != std::string::npos)
		<< "plan text has no sse2/avx codelet: " << text.substr(0, 200);
#endif
}

//------------------------------------------------------------------------------
