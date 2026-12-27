#if defined(OMEGA_MACOSX)

#include "gtest/gtest.h"

#include "engine/inc/FFTvDSP.h"

#include <fftw3.h>

#include <QtConcurrent/QtConcurrentMap>

#include <algorithm>
#include <cmath>
#include <random>
#include <vector>

using namespace omega;

//-------------------------------------------------------------------------------------------
// The FFTvDSP wrapper: supported sizes, agreement with FFTW, the round trip and
// thread safety, each for both precisions. The reference is always a DOUBLE FFTW
// r2c of the same input values.
//-------------------------------------------------------------------------------------------

namespace
{

//-------------------------------------------------------------------------------------------
// The limit against the reference, per precision: double |a - b| <= 1e-12 *
// max(1, P), float |a - b| <= 2e-6 * max(1, P), P the largest |expected|.
//-------------------------------------------------------------------------------------------

template<typename T>
double testLimit();

template<>
double testLimit<tfloat64>()
{
	return 1e-12;
}

template<>
double testLimit<tfloat32>()
{
	return 2e-6;
}

//-------------------------------------------------------------------------------------------
// The sizes vDSP supports: N = f * 2^n with f = 1, 3, 5 or 15. 1536 = 3 * 2^9
// is the size the existing tests need and vDSP_fft_zrip cannot do; 3000 is not
// f * 2^n for any allowed f.
//-------------------------------------------------------------------------------------------

const int c_supportedSizes[] = { 16, 1536, 4096, 65536, 131072, 4194304 };
const int c_unsupportedSizes[] = { 0, 7, 3000 };

const int c_matchesSizes[] = { 16, 1536, 4096, 131072 };

//-------------------------------------------------------------------------------------------

template<typename T>
void supportedSizes()
{
	engine::FFTvDSP<T> fft;

	for(unsigned int i = 0; i < sizeof(c_supportedSizes) / sizeof(c_supportedSizes[0]); i++)
	{
		int N = c_supportedSizes[i];
		EXPECT_TRUE(fft.init(N)) << "N = " << N;
		fft.done();
	}

	for(unsigned int i = 0; i < sizeof(c_unsupportedSizes) / sizeof(c_unsupportedSizes[0]); i++)
	{
		int N = c_unsupportedSizes[i];
		EXPECT_FALSE(fft.init(N)) << "N = " << N;
	}

	// After a false, init with a supported size works.
	EXPECT_TRUE(fft.init(4096));
	fft.done();
}

//-------------------------------------------------------------------------------------------

template<typename T>
void matchesFFTW()
{
	std::mt19937 rng(1234);
	std::uniform_real_distribution<double> dist(-1.0, 1.0);

	for(unsigned int s = 0; s < sizeof(c_matchesSizes) / sizeof(c_matchesSizes[0]); s++)
	{
		int N = c_matchesSizes[s];

		std::vector<T> in(N);
		std::vector<double> inDouble(N);
		for(int i = 0; i < N; i++)
		{
			in[i] = (T)dist(rng);
			inDouble[i] = in[i];
		}

		// The reference: a DOUBLE FFTW r2c of the same values, N + 2 values.
		std::vector<double> ref(N + 2);
		fftw_plan plan = fftw_plan_dft_r2c_1d(N, &inDouble[0], (fftw_complex *)&ref[0], FFTW_ESTIMATE);
		ASSERT_NE((void *)NULL, (void *)plan);
		fftw_execute(plan);
		fftw_destroy_plan(plan);

		engine::FFTvDSP<T> fft;
		ASSERT_TRUE(fft.init(N));

		std::vector<T> X(N + 2);
		fft.forward(&in[0], &X[0]);

		// The fixup zeroes these exactly.
		EXPECT_EQ(X[1], (T)0) << "N = " << N;
		EXPECT_EQ(X[N + 1], (T)0) << "N = " << N;

		// forward / 2 against the reference, all N + 2 values.
		double P = 0.0;
		for(int i = 0; i < N + 2; i++)
		{
			P = std::max(P, std::fabs(ref[i]));
		}
		double limit = testLimit<T>() * std::max(1.0, P);
		for(int i = 0; i < N + 2; i++)
		{
			double a = (double)X[i] / 2.0;
			EXPECT_NEAR(a, ref[i], limit) << "N = " << N << " value " << i;
		}

		fft.done();
	}
}

//-------------------------------------------------------------------------------------------

template<typename T>
void roundTrip()
{
	std::mt19937 rng(5678);
	std::uniform_real_distribution<double> dist(-1.0, 1.0);

	for(unsigned int s = 0; s < sizeof(c_matchesSizes) / sizeof(c_matchesSizes[0]); s++)
	{
		int N = c_matchesSizes[s];

		std::vector<T> in(N);
		double P = 0.0;
		for(int i = 0; i < N; i++)
		{
			in[i] = (T)dist(rng);
			P = std::max(P, std::fabs((double)in[i]));
		}

		engine::FFTvDSP<T> fft;
		ASSERT_TRUE(fft.init(N));

		std::vector<T> X(N + 2);
		fft.forward(&in[0], &X[0]);
		std::vector<T> XCopy = X;

		std::vector<T> out(N);
		fft.inverse(&X[0], &out[0]);

		// inverse left X unchanged.
		for(int i = 0; i < N + 2; i++)
		{
			EXPECT_EQ(X[i], XCopy[i]) << "N = " << N << " value " << i;
		}

		// inverse(forward(x)) / (2 * N) equals x: forward gives 2 * DFT, the
		// inverse is unscaled, so the pair gives 2 * N * x.
		double limit = testLimit<T>() * std::max(1.0, P);
		for(int i = 0; i < N; i++)
		{
			double a = (double)out[i] / (2.0 * N);
			EXPECT_NEAR(a, (double)in[i], limit) << "N = " << N << " sample " << i;
		}

		fft.done();
	}
}

//-------------------------------------------------------------------------------------------

template<typename T>
void threaded()
{
	const int N = 8192;
	const int blocks = 64;

	std::mt19937 rng(9012);
	std::uniform_real_distribution<double> dist(-1.0, 1.0);

	std::vector<std::vector<T>> inputs(blocks, std::vector<T>(N));
	for(int b = 0; b < blocks; b++)
	{
		for(int i = 0; i < N; i++)
		{
			inputs[b][i] = (T)dist(rng);
		}
	}

	engine::FFTvDSP<T> fft;
	ASSERT_TRUE(fft.init(N));

	// The same work in one thread.
	std::vector<std::vector<T>> sequential(blocks, std::vector<T>(N + 2));
	for(int b = 0; b < blocks; b++)
	{
		fft.forward(&inputs[b][0], &sequential[b][0]);
	}

	// The same work through QtConcurrent::blockingMap, on the one object.
	std::vector<std::vector<T>> concurrent(blocks, std::vector<T>(N + 2));
	std::vector<int> indices(blocks);
	for(int b = 0; b < blocks; b++)
	{
		indices[b] = b;
	}

	QtConcurrent::blockingMap(indices, [&fft, &inputs, &concurrent](int &b) {
		fft.forward(&inputs[b][0], &concurrent[b][0]);
	});

	// Identical: the setup is only read during execution, so the result cannot
	// depend on the thread.
	for(int b = 0; b < blocks; b++)
	{
		for(int i = 0; i < N + 2; i++)
		{
			EXPECT_EQ(concurrent[b][i], sequential[b][i]) << "block " << b << " value " << i;
		}
	}

	fft.done();
}

} // namespace

//-------------------------------------------------------------------------------------------

TEST(FFTvDSP, supportedSizes)
{
	supportedSizes<tfloat64>();
	supportedSizes<tfloat32>();
}

//-------------------------------------------------------------------------------------------

TEST(FFTvDSP, matchesFFTW)
{
	matchesFFTW<tfloat64>();
	matchesFFTW<tfloat32>();
}

//-------------------------------------------------------------------------------------------

TEST(FFTvDSP, roundTrip)
{
	roundTrip<tfloat64>();
	roundTrip<tfloat32>();
}

//-------------------------------------------------------------------------------------------

TEST(FFTvDSP, threaded)
{
	threaded<tfloat64>();
	threaded<tfloat32>();
}

//-------------------------------------------------------------------------------------------

#endif // OMEGA_MACOSX
