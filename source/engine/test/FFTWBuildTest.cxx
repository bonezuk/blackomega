#include "gtest/gtest.h"

#include <fftw3.h>

#include <cstring>
#include <iostream>
#include <string>

//-------------------------------------------------------------------------------------------
// The FFTW this build links is the one source/engine/CMakeLists.txt builds with
// FetchContent: the 3.3.11 release tarball, shared, with x86 SIMD codelets.
// These tests pin that down: the version string, and SIMD codelets in the plan
// text on x86 hosts (codelet names carry the SIMD suffix, e.g. ..._avx).

TEST(FFTWBuild, version)
{
	ASSERT_TRUE(fftw_version != NULL);
	const std::string version(fftw_version);
	std::cout << "TARGET fftw version: " << version << std::endl;
	EXPECT_TRUE(version.find("3.3.11") != std::string::npos);
}

TEST(FFTWBuild, simdCodelets)
{
	const int c_N = 1024;

	// Real buffers: with FFTW_MEASURE the planner may execute trial transforms.
	double *in = (double *)fftw_alloc_real(c_N);
	fftw_complex *out = (fftw_complex *)fftw_alloc_complex(c_N / 2 + 1);
	ASSERT_TRUE(in != NULL);
	ASSERT_TRUE(out != NULL);

	fftw_plan plan = fftw_plan_dft_r2c_1d(c_N, in, out, FFTW_MEASURE);
	ASSERT_TRUE(plan != NULL);

	char *planText = fftw_sprint_plan(plan);
	ASSERT_TRUE(planText != NULL);
	const std::string text(planText);
	free(planText);

	fftw_destroy_plan(plan);
	fftw_free(in);
	fftw_free(out);

	std::cout << "TARGET fftw plan: " << text.substr(0, 200) << std::endl;

#if defined(__x86_64__) || defined(__i386__) || defined(_M_X64) || defined(_M_IX86)
	EXPECT_TRUE(text.find("sse2") != std::string::npos
			 || text.find("avx") != std::string::npos)
		<< "plan text has no sse2/avx codelet: " << text.substr(0, 200);
#endif
}

//-------------------------------------------------------------------------------------------
