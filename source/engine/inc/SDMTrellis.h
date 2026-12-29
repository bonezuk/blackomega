//-------------------------------------------------------------------------------------------
#ifndef __OMEGA_ENGINE_SDMTRELLIS_H
#define __OMEGA_ENGINE_SDMTRELLIS_H
//-------------------------------------------------------------------------------------------

#include <cstdint>
#include <cstring>
#include <vector>
#include <type_traits>
#include <assert.h>

#include "engine/inc/SDMSort.h"

//-------------------------------------------------------------------------------------------
#ifndef HWY_ALIGN
#define HWY_ALIGN alignas(16)
#endif
/*
#define __SDMTRELLIS_DEBUG_PRINT_OUT 1
#define __SDMTRELLIS_DEBUG_PRINT_NOSAMPLES 4
*/
//-------------------------------------------------------------------------------------------
namespace omega
{
namespace engine
{
//-------------------------------------------------------------------------------------------

constexpr double c_SDMTrellisGain = 0.5;
constexpr double c_SDMTrellisGainDSD1024 = 0.45;

//-------------------------------------------------------------------------------------------

typedef struct {
    const double a[8];
    const double g[8];
	double gain;
    int rate;
    const char *name;
} SDMTrellisFilterBase;

#define SDM_TRELLIS_NO_OF_FILTERS 10

//-------------------------------------------------------------------------------------------

/* 8th order loop filters for each DSD rate. The 64, 128 and 256 entries are the "clans-8"
 * and "sdm-8" designs from sox. Their resonator coefficients g place the noise transfer
 * function zeros at the same audio frequencies (4.0, 11.6, 17.6 and 21.2 kHz) at every rate,
 * so g scales by exactly 1/4 per doubling of the rate, while the feed forward coefficients a
 * hold the noise transfer function poles fixed in normalised frequency (the sdm-8 poles differ
 * by under 0.3% between the three rates).
 *
 * The 512 and 1024 entries are derived from the 256 designs by that rule: g is scaled by 1/4
 * and 1/16 and a is solved so that the closed loop characteristic polynomial of the trellis
 * loop (I - e0 a^T) L equals that of the 256 design. Applying the same derivation from the
 * 128 design reproduces the 256 sdm-8 table to within 0.3%. The clans family is optimised per
 * rate by sox, so its 512 and 1024 entries are stable derivations rather than CLANS optima.
 */

static constexpr SDMTrellisFilterBase c_sdmTrellisFilters[SDM_TRELLIS_NO_OF_FILTERS] = {
    {
        { 
            1.15188624720851e+00, 5.45054196257555e-01, 1.38703640845632e-01, 2.07076444822072e-02,
            1.85506614417771e-03, 9.63403135615390e-05, 2.69174565706992e-06, 2.22594461751768e-08,
        },
        {
            5.06749566262594e-06, 0.0, 4.15924517416912e-05, 0.0,
            9.55783346944871e-05, 0.0, 1.38868728742641e-04, 0.0,
        },
		c_SDMTrellisGain,
        256,
        "clans-8",
    }, {
        {
            7.42329617949054e-01, 2.72509195471757e-01, 6.41424039739473e-02, 1.05299412132258e-02,
            1.23178223428228e-03, 9.94985029720342e-05, 5.13169547054423e-06, 1.20466411041020e-07,
        },
        {
            5.06749566262594e-06, 0.0, 4.15924517416912e-05, 0.0,
            9.55783346944871e-05, 0.0, 1.38868728742641e-04, 0.0,
        },
		c_SDMTrellisGain,
        256,
        "sdm-8",
    }, {
        {
            1.04472698053970e+00, 4.62088167600438e-01, 1.13484722685479e-01, 1.68939738398161e-02,
            1.55891676875336e-03, 8.23864822188133e-05, 2.39690238375972e-06, -1.75063180618551e-09,
        },
        {
            2.02698799324546e-05, 0.0, 1.66362887238597e-04, 0.0,
            3.82276797905696e-04, 0.0, 5.55397776875272e-04, 0.0,
        },
		c_SDMTrellisGain,
        128,
        "clans-8",
    }, {
        {
            7.42763211426562e-01, 2.71983157679393e-01, 6.36389361390464e-02, 1.03289230528372e-02,
            1.19045645863092e-03, 9.25357160397986e-05, 4.64982367004083e-06, 8.14280266547840e-08,
        },
        {
            2.02698799324546e-05, 0.0, 1.66362887238597e-04, 0.0,
            3.82276797905696e-04, 0.0, 5.55397776875272e-04, 0.0,
        },
		c_SDMTrellisGain,
        128,
        "sdm-8",
    }, {
        {
            1.18730059129261e+00, 5.66733317291325e-01, 1.40117339676942e-01, 1.87599862200771e-02,
            1.27685506908071e-03, 8.76397405988154e-06, -1.90294986721073e-06, -7.39020160622772e-08,
        },
        {
            8.10778762576884e-05, 0.0, 6.65340842513387e-04, 0.0,
            1.52852264942192e-03, 0.0, 2.22035724073886e-03, 0.0,
        },
		c_SDMTrellisGain,
        64,
        "clans-8",
    }, {
        {
            7.44453769826547e-01, 2.69850507860307e-01, 6.16093616071757e-02, 9.52771711245796e-03,
            1.02903114196526e-03, 6.63758229311911e-05, 2.91124056073927e-06, -4.29323230577427e-08,
        },
        {
            8.10778762576884e-05, 0.0, 6.65340842513387e-04, 0.0,
            1.52852264942192e-03, 0.0, 2.22035724073886e-03, 0.0,
        },
		c_SDMTrellisGain,
        64,
        "sdm-8",
    }, {
        {
            1.15191827065242e+00, 5.45022172813643e-01, 1.38942116704327e-01, 2.08204855865031e-02,
            1.87946602626837e-03, 9.99865995807377e-05, 2.88583294753872e-06, 3.24247289677839e-08,
        },
        {
            1.26687391565649e-06, 0.0, 1.03981129354228e-05, 0.0,
            2.38945836736218e-05, 0.0, 3.47171821856602e-05, 0.0,
        },
		c_SDMTrellisGain,
        512,
        "clans-8",
    }, {
        {
            7.42275291153976e-01, 2.72563522266835e-01, 6.42960860540881e-02, 1.05863608436259e-02,
            1.24306774855320e-03, 1.01352613703620e-04, 5.26039412135727e-06, 1.30896092193565e-07,
        },
        {
            1.26687391565649e-06, 0.0, 1.03981129354228e-05, 0.0,
            2.38945836736218e-05, 0.0, 3.47171821856602e-05, 0.0,
        },
		c_SDMTrellisGain,
        512,
        "sdm-8",
    }, {
        {
            1.15192627797119e+00, 5.45014165494872e-01, 1.39001737088763e-01, 2.08486944428234e-02,
            1.88557443878212e-03, 1.00902165562209e-04, 2.93482528686234e-06, 3.50364072733685e-08,
        },
        {
            3.16718478914121e-07, 0.0, 2.59952823385570e-06, 0.0,
            5.97364591840544e-06, 0.0, 8.67929554641506e-06, 0.0,
        },
		c_SDMTrellisGainDSD1024,
        1024,
        "clans-8",
    }, {
        {
            7.42261706982103e-01, 2.72577106438708e-01, 6.43345041655421e-02, 1.06004681598031e-02,
            1.24589456733711e-03, 1.01818138656546e-04, 5.29278643399453e-06, 1.33539289761740e-07,
        },
        {
            3.16718478914121e-07, 0.0, 2.59952823385570e-06, 0.0,
            5.97364591840544e-06, 0.0, 8.67929554641506e-06, 0.0,
        },
		c_SDMTrellisGainDSD1024,
        1024,
        "sdm-8",
    }
};

//-------------------------------------------------------------------------------------------

/* With each step the number of new candidates grows by two.
*/
template <typename T> struct SDMTrellisStates
{
    HWY_ALIGN T states[8][2 * c_maxNoSDMTrellisPaths];
    HWY_ALIGN T cost[2 * c_maxNoSDMTrellisPaths];
    HWY_ALIGN uint32_t path[2 * c_maxNoSDMTrellisPaths];
    HWY_ALIGN uint32_t cand[2 * c_maxNoSDMTrellisPaths];
};

using SDMTrellisStates_Float = SDMTrellisStates<float>;
using SDMTrellisStates_Double = SDMTrellisStates<double>;

//-------------------------------------------------------------------------------------------

template <typename T> struct SDMTrellisBlockFilter
{
    HWY_ALIGN T a[8][8]; // a[0][] = (a0, a0, a0, ...), a[1][] = (a1, a1, a1, ...)
    // As g[odd] == 0.0 then these calculations are ignored.
    HWY_ALIGN T g[4][8]; // g[0][] = (g0, g0, g0, ...), g[1][] = (g2, g2, g2, ...)
	T gain;
	T aCoeff[8];
	T gCoeff[4];
};

using SDMTrellisBlockFilter_Float = SDMTrellisBlockFilter<float>;
using SDMTrellisBlockFilter_Double = SDMTrellisBlockFilter<double>;

//-------------------------------------------------------------------------------------------

template <typename T> ENGINE_EXPORT SDMTrellisBlockFilter<T> *getSDMTrellisBlockFilter(int dsdRate, bool isClans);
template <typename T> ENGINE_EXPORT void freeSDMFreeTrellisBlockFilter(SDMTrellisBlockFilter<T> *filter);
template <typename T> ENGINE_EXPORT SDMTrellisStates<T> *allocateSDMTrellisStates();
template <typename T> ENGINE_EXPORT void freeSDMTrellisStates(SDMTrellisStates<T> *states);

//-------------------------------------------------------------------------------------------

ENGINE_EXPORT bool sdmCalcTrellisBlockFilter4Lanes(const SDMTrellisStates_Float *src, SDMTrellisStates_Float *dest, 
    const SDMTrellisBlockFilter_Float *filter, float x, int fromPathIndex);

ENGINE_EXPORT bool sdmCalcTrellisBlockFilter4Lanes(const SDMTrellisStates_Double *src, SDMTrellisStates_Double *dest, 
    const SDMTrellisBlockFilter_Double *filter, double x, int fromPathIndex);

ENGINE_EXPORT bool sdmCalcTrellisBlockFilter8Lanes(const SDMTrellisStates_Float *src, SDMTrellisStates_Float *dest, 
    const SDMTrellisBlockFilter_Float *filter, float x, int fromPathIndex);

ENGINE_EXPORT bool sdmCalcTrellisBlockFilter8Lanes(const SDMTrellisStates_Double *src, SDMTrellisStates_Double *dest, 
    const SDMTrellisBlockFilter_Double *filter, double x, int fromPathIndex);

//-------------------------------------------------------------------------------------------

ENGINE_EXPORT bool is4LanesFloatSupported();
ENGINE_EXPORT bool is8LanesFloatSupported();
ENGINE_EXPORT bool is4LanesDoubleSupported();
ENGINE_EXPORT bool is8LanesDoubleSupported();

//-------------------------------------------------------------------------------------------
// The sorting network of the 8 lane SDMTrellisBlockSIMD step kernel on its own, exported
// for the unit tests: sorts the 64 uint32 values of keys into ascending order. Returns
// false, leaving keys untouched, when the Highway target in use has no 256 bit vectors.
//-------------------------------------------------------------------------------------------

ENGINE_EXPORT bool sdmTrellisSortKeys64_8Lanes(uint32_t *keys);

//-------------------------------------------------------------------------------------------
// The 32 key sorting network of the Low (16 path) 4 lane SDMTrellisBlockSIMD step kernel on
// its own, exported for the unit tests: sorts the 32 uint32 values of keys into ascending
// order. Returns false, leaving keys untouched, when the Highway target in use has no
// 128 bit vectors.
//-------------------------------------------------------------------------------------------

ENGINE_EXPORT bool sdmTrellisSortKeys32_4Lanes(uint32_t *keys);

//-------------------------------------------------------------------------------------------
// The 32 key sorting network of the Low (16 path) 8 lane SDMTrellisBlockSIMD step kernel on
// its own, exported for the unit tests: sorts the 32 uint32 values of keys into ascending
// order. Returns false, leaving keys untouched, when the Highway target in use has no
// 256 bit vectors.
//-------------------------------------------------------------------------------------------

ENGINE_EXPORT bool sdmTrellisSortKeys32_8Lanes(uint32_t *keys);

//-------------------------------------------------------------------------------------------
// Highway target selection for the SIMD trellis calculations. Highway is linked statically
// into the engine so the chosen target must be set from within the engine and not the caller.
//-------------------------------------------------------------------------------------------

// Targets (HWY_AVX2, HWY_SSE4, ...) that are both compiled in and supported by the CPU.
ENGINE_EXPORT std::vector<int64_t> sdmTrellisSupportedTargets();
ENGINE_EXPORT const char *sdmTrellisTargetName(int64_t target);
// Force dispatch to the given target. Passing 0 restores automatic selection of the best target.
ENGINE_EXPORT void sdmTrellisSetTarget(int64_t target);

//-------------------------------------------------------------------------------------------

ENGINE_EXPORT const SDMTrellisFilterBase *getTrellisBaseFilter(int dsdRate, bool isClans);

//-------------------------------------------------------------------------------------------

/* Viterbi trellis sigma-delta modulator after the sox "sdm" effect.
 *
 * Each step every surviving candidate path is extended with both output bits. For a path the
 * loop filter output v (the quantiser input) is evaluated from its filter states and the new
 * input sample, and the cost of choosing output bit y is the squared quantisation error
 * (v - y)^2 with y = -1 or +1, accumulated along the path. The candidates are then pruned to
 * at most c_maxNoSDMTrellisPaths lowest cost paths with distinct trellis states (the last
 * trellisOrder bits), all of which must agree with the lowest cost path on the bit output at
 * the given latency.
 *
 * The original sox code used (v - a[0] * y)^2, the squared loop filter output after the
 * feedback of y into the first integrator. With the trellis looking ahead that cost no longer
 * controls the loop filter for the DSD128 and DSD256 "sdm-8" filters: as soon as more than one
 * candidate path is kept, the integrators grow without bound and the output is noise, even
 * though the plain single-path modulator is stable with the same filters. The quantisation
 * error cost is stable at all three rates and also measures about 4 dB better at DSD64.
 */

template <typename T> class SDMTrellis
{
	public:
		using CalcLaneFn = void (SDMTrellis::*)(T);
		
	public:
		SDMTrellis();
		virtual ~SDMTrellis();
		bool init(int dsdRate, int trellisOrder, int latency);
		int rate() const;
		int order() const;
		int latency() const;
		
		int process(const float *pcm, int noSamples, uint8_t *dsd, int noDSDBytes, bool isLSB);
		int process(const double *pcm, int noSamples, uint8_t *dsd, int noDSDBytes, bool isLSB);
		
		void setBaseFrequency(int freq);
		int baseFrequency() const;
		void setMaxNoOfPaths(int max);

	protected:
		int m_rate;
		int m_baseFrequency;
		int m_order;
		int m_latency;
		int m_noCandidates;
		int m_latencyOffset;
		int m_maxNoSDMTrellisPaths;
		
		SDMTrellisStates<T> *m_states[2];
		SDMTrellisBlockFilter<T> *m_filter;

		uint32_t m_pathMask;
		uint32_t m_trellisMask;
		uint32_t m_latencyMask;
		
		HWY_ALIGN int *m_stateHashTable;
		
		CalcLaneFn stepCalc;
		
		void release();
		bool isSIMDSupported();
		bool isRateSupported(int rate) const;
		
		int currentIndexFromNext(int nextPathIdx) const;
		
		// The path history from the current state. pathIdx = path index into current states
		uint32_t currentPath(int pathIdx) const;
		// The trellis state from the current state. pathIdx = path index into current states
		uint32_t currentTrellisState(int pathIdx) const;
		// The path history from the next state. pathIdx = path index into next states
		uint32_t nextPath(int pathIdx) const;
		// The trellis state from the next state. pathIdx = path index into next states
		uint32_t nextTrellisState(int pathIdx) const;
		// The output bit for given path, where pathIdx = path index into current states
		int outputFromCurrent(int pathIdx) const;
		// The output bit for given path, where pathIdx = path index into next states
		int outputFromNext(int pathIdx) const;
		
		// Step the path history from the current state to the next state.
		void stepPath();
		
		void stepCalc4Lanes(T sample);
		void stepCalc8Lanes(T sample);
		void stepCalcNoLanes(T sample);
		// calc and viterbiStep are the two halves of one sample step, called in that order by
		// process and processBits. They are virtual so that a derived modulator can replace
		// the step; the helpers they call are per candidate and are deliberately not virtual.
		virtual void calc(T sample);
		
		T stepMinCostAndResetHash(int& minIdx);
		
		T costOfCand(int idx) const;
		int insertIndex(const T *data, const uint32_t *indices, int N, T value) const;
		
		virtual int viterbiStep();

		void copyStates(T minCost);

		// The following four are virtual so that a derived modulator holding trellis state of
		// its own can keep it in step when SDMTrellisBlock restarts, joins and hands over blocks.
		// Reset the trellis back to its initial state as given directly after init.
		virtual void resetTrellis();
		// As resetTrellis but with the first loop filter integrator started at the given value.
		virtual void resetTrellis(T firstIntegrator);
		// Loop filter invariant J whose value mod 2 depends only on the input (see definition).
		virtual double integratorInvariant() const;
		// Copy the complete trellis (survivor paths, costs and filter states) from another
		// instance initialised with the same parameters so that processing continues seamlessly.
		virtual void copyTrellisFrom(const SDMTrellis<T>& other);
		// Run the trellis over the given samples writing one output bit per byte (0 or 1).
		template <typename S> void processBits(const S *pcm, int noSamples, uint8_t *bits);
		
#ifdef __SDMTRELLIS_DEBUG_PRINT_OUT
		void printStatesCurrent(const char *name, const SDMTrellisStates<T> *pState, int N);
		void printStatesNext(const char *name, const SDMTrellisStates<T> *pState, int N);
#endif
};

//-------------------------------------------------------------------------------------------

template <typename T> SDMTrellis<T>::SDMTrellis() : m_rate(0),
	m_baseFrequency(44100),
	m_order(0),
	m_latency(0),
	m_noCandidates(1),
	m_maxNoSDMTrellisPaths(c_maxNoSDMTrellisPaths),
	m_pathMask(0),
	m_trellisMask(0),
	m_latencyMask(0),
	m_stateHashTable(nullptr),
	m_filter(nullptr)
{
	m_states[0] = nullptr;
	m_states[1] = nullptr;
}

//-------------------------------------------------------------------------------------------

template <typename T> SDMTrellis<T>::~SDMTrellis()
{
	SDMTrellis<T>::release();
}

//-------------------------------------------------------------------------------------------

template <typename T> int SDMTrellis<T>::rate() const
{
	return m_rate;
}

//-------------------------------------------------------------------------------------------

template <typename T> int SDMTrellis<T>::order() const
{
	return m_order;
}

//-------------------------------------------------------------------------------------------

template <typename T> int SDMTrellis<T>::latency() const
{
	return m_latency;
}

//-------------------------------------------------------------------------------------------

template <typename T> void SDMTrellis<T>::setMaxNoOfPaths(int max)
{
	if(max > 1 && max <= c_maxNoSDMTrellisPaths)
	{
		m_maxNoSDMTrellisPaths = max;
	}
}

//-------------------------------------------------------------------------------------------

template <typename T> void SDMTrellis<T>::setBaseFrequency(int freq)
{
	if(freq == 44100 || freq == 48000)
	{
		m_baseFrequency = freq;
	}
}

//-------------------------------------------------------------------------------------------

template <typename T> int SDMTrellis<T>::baseFrequency() const
{
	return m_baseFrequency;
}

//-------------------------------------------------------------------------------------------

template <typename T> bool SDMTrellis<T>::init(int dsdRate, int trellisOrder, int latency)
{
	if(!isRateSupported(dsdRate))
	{
		return false;
	}
	if(!(trellisOrder > 0 && trellisOrder < 31))
	{
		return false;
	}
	if(!(latency > trellisOrder && latency <= 32))
	{
		return false;
	}
	
	release();
	
	if(!isSIMDSupported())
	{
		stepCalc = &SDMTrellis::stepCalcNoLanes;
	}
	
	m_rate = dsdRate;
	m_order = trellisOrder;
	m_latency = latency;
	m_noCandidates = 1;
	m_latencyOffset = latency;
	
	m_pathMask = (m_latency < 32) ? (1 << m_latency) - 1 : 0xffffffff;
	m_trellisMask = (1 << m_order) - 1;
	m_latencyMask = 1 << (m_latency - 1);
	
	m_stateHashTable = new int [static_cast<size_t>(1) << m_order];
	if(m_stateHashTable == nullptr)
	{
		return false;
	}
	
	m_filter = getSDMTrellisBlockFilter<T>(m_rate, false);
	if(m_filter == nullptr)
	{
		return false;
	}
	
	bool res = true;
	for(int idx = 0; idx < 2 && res; idx++)
	{
		m_states[idx] = allocateSDMTrellisStates<T>();
		if(m_states[idx] == nullptr)
		{
			res = false;
		}
	}
	return res;
}

//-------------------------------------------------------------------------------------------

template <typename T> void SDMTrellis<T>::release()
{
	for(int idx = 0; idx < 2; idx++)
	{
		if(m_states[idx] != nullptr)
		{
			freeSDMTrellisStates<T>(m_states[idx]);
			m_states[idx] = nullptr;
		}
	}
	if(m_filter != nullptr)
	{
		freeSDMFreeTrellisBlockFilter<T>(m_filter);
		m_filter = nullptr;
	}
	if(m_stateHashTable != nullptr)
	{
		delete [] m_stateHashTable;
		m_stateHashTable = nullptr;
	}
}

//-------------------------------------------------------------------------------------------

template <typename T> bool SDMTrellis<T>::isSIMDSupported()
{
	bool res = false;
	
	if constexpr (std::is_same<T, double>::value)
	{
		if(is8LanesDoubleSupported())
		{
			stepCalc = &SDMTrellis::stepCalc8Lanes;
			res = true;
		}
		else if(is4LanesDoubleSupported())
		{
			stepCalc = &SDMTrellis::stepCalc4Lanes;
			res = true;
		}
	}
	else if constexpr (std::is_same<T, float>::value)
	{
		if(is8LanesFloatSupported())
		{
			stepCalc = &SDMTrellis::stepCalc8Lanes;
			res = true;
		}
		else if(is4LanesFloatSupported())
		{
			stepCalc = &SDMTrellis::stepCalc4Lanes;
			res = true;
		}
	}
	return res;
}

//-------------------------------------------------------------------------------------------

template <typename T> bool SDMTrellis<T>::isRateSupported(int rate) const
{
	constexpr int c_noRates = 5;
	constexpr int rates[c_noRates] = { 64, 128, 256, 512, 1024 };
	bool res = false;
	
	for(int idx = 0; idx < c_noRates && !res; idx++)
	{
		if(rate == rates[idx])
		{
			res = true;
		}
	}
	return res;
}

//-------------------------------------------------------------------------------------------

template <typename T> int SDMTrellis<T>::currentIndexFromNext(int nextPathIdx) const
{
	int d = nextPathIdx >> 4;
	int r = nextPathIdx & 0x7;
	return (d << 3) + r;
}

//-------------------------------------------------------------------------------------------

template <typename T> uint32_t SDMTrellis<T>::currentPath(int pathIdx) const
{
	return (m_states[0]->path[pathIdx] & m_pathMask);
}

//-------------------------------------------------------------------------------------------

template <typename T> uint32_t SDMTrellis<T>::currentTrellisState(int pathIdx) const
{
	return (m_states[0]->path[pathIdx] & m_trellisMask);
}

//-------------------------------------------------------------------------------------------

template <typename T> uint32_t SDMTrellis<T>::nextPath(int pathIdx) const
{
	return (m_states[1]->path[pathIdx] & m_pathMask);
}

//-------------------------------------------------------------------------------------------

template <typename T> uint32_t SDMTrellis<T>::nextTrellisState(int pathIdx) const
{
	return (m_states[1]->path[pathIdx] & m_trellisMask);
}

//-------------------------------------------------------------------------------------------

template <typename T> int SDMTrellis<T>::outputFromCurrent(int pathIdx) const
{
	return (m_states[0]->path[pathIdx] & m_latencyMask) ? 1 : 0;
}

//-------------------------------------------------------------------------------------------

template <typename T> int SDMTrellis<T>::outputFromNext(int pathIdx) const
{
	return outputFromCurrent(currentIndexFromNext(pathIdx));
}

//-------------------------------------------------------------------------------------------

template <typename T> void SDMTrellis<T>::stepCalc4Lanes(T sample)
{
	for(int idx = 0; idx < m_noCandidates; idx += 8)
	{
		sdmCalcTrellisBlockFilter4Lanes(m_states[0], m_states[1], m_filter, sample, idx);
		sdmCalcTrellisBlockFilter4Lanes(m_states[0], m_states[1], m_filter, sample, idx + 4);
	}
}

//-------------------------------------------------------------------------------------------

template <typename T> void SDMTrellis<T>::stepCalc8Lanes(T sample)
{
	for(int idx = 0; idx < m_noCandidates; idx += 8)
	{
		sdmCalcTrellisBlockFilter8Lanes(m_states[0], m_states[1], m_filter, sample, idx);
	}
}

//-------------------------------------------------------------------------------------------

template <typename T> void SDMTrellis<T>::stepCalcNoLanes(T sample)
{
	for(int idx = 0; idx < m_noCandidates; idx++)
	{
		int dI = idx >> 3;
		int rI = idx & 0x7;
		int nIdxA = (dI << 4) + rI;
		int nIdxB = nIdxA + 8;

		T d[8];
		T v = sample;
		d[0] = sample + m_states[0]->states[0][idx] - (m_filter->gCoeff[0] * m_states[0]->states[1][idx]);
		v += m_filter->aCoeff[0] * d[0];
		d[1] = m_states[0]->states[0][idx] + m_states[0]->states[1][idx];
		v += m_filter->aCoeff[1] * d[1];
		d[2] = m_states[0]->states[1][idx] + m_states[0]->states[2][idx] - (m_filter->gCoeff[1] * m_states[0]->states[3][idx]);
		v += m_filter->aCoeff[2] * d[2];
		d[3] = m_states[0]->states[2][idx] + m_states[0]->states[3][idx];
		v += m_filter->aCoeff[3] * d[3];
		d[4] = m_states[0]->states[3][idx] + m_states[0]->states[4][idx] - (m_filter->gCoeff[2] * m_states[0]->states[5][idx]);
		v += m_filter->aCoeff[4] * d[4];
		d[5] = m_states[0]->states[4][idx] + m_states[0]->states[5][idx];
		v += m_filter->aCoeff[5] * d[5];
		d[6] = m_states[0]->states[5][idx] + m_states[0]->states[6][idx] - (m_filter->gCoeff[3] * m_states[0]->states[7][idx]);
		v += m_filter->aCoeff[6] * d[6];
		d[7] = m_states[0]->states[6][idx] + m_states[0]->states[7][idx];
		v += m_filter->aCoeff[7] * d[7];

		m_states[1]->states[0][nIdxA] = d[0] + static_cast<T>(1.0);
		m_states[1]->states[0][nIdxB] = d[0] - static_cast<T>(1.0);
		for(int j = 1; j < 8; j++)
		{
			m_states[1]->states[j][nIdxA] = d[j];
			m_states[1]->states[j][nIdxB] = d[j];
		}

		T cost = m_states[0]->cost[idx];
		T diffA = v + static_cast<T>(1.0);
		m_states[1]->cost[nIdxA] = cost + (diffA * diffA);
		T diffB = v - static_cast<T>(1.0);
		m_states[1]->cost[nIdxB] = cost + (diffB * diffB);
	}
}

//-------------------------------------------------------------------------------------------

template <typename T> void SDMTrellis<T>::stepPath()
{
	for(int idx = 0; idx < m_noCandidates; idx++)
	{
		int d = idx >> 3;
		int r = idx & 0x7;
		int nIdxA = (d << 4) + r;
		int nIdxB = nIdxA + 8;
		int n = m_states[0]->path[idx] << 1;
		m_states[1]->path[nIdxA] = n & m_pathMask;
		m_states[1]->path[nIdxB] = (n & m_pathMask) + 1;
		m_states[1]->cand[idx << 1] = nIdxA;
		m_states[1]->cand[(idx << 1) + 1] = nIdxB;
		m_states[0]->cand[idx] = -1;
	}
}

//-------------------------------------------------------------------------------------------

template <typename T> void SDMTrellis<T>::calc(T sample)
{
	(this->*stepCalc)(sample);
}

//-------------------------------------------------------------------------------------------

template <typename T> T SDMTrellis<T>::stepMinCostAndResetHash(int& minIdx)
{
	T min = static_cast<T>(0.0);
	for(int i = 0; i < m_noCandidates; i++)
	{
		int d = i >> 3;
		int r = i & 0x7;
		int nIdx[2] = { (d << 4) + r, (d << 4) + r + 8 };

		for(int j = 0; j < 2; j++)
		{
			int idx = nIdx[j];
			if(!idx || m_states[1]->cost[idx] < min)
			{
				min = m_states[1]->cost[idx];
				minIdx = idx;
			}
			int nState = nextTrellisState(idx);
			m_stateHashTable[nState] = -1;
		}
	}
	return min;
}

//-------------------------------------------------------------------------------------------

template <typename T> T SDMTrellis<T>::costOfCand(int idx) const
{
	return m_states[1]->cost[idx];
}

//-------------------------------------------------------------------------------------------

template <typename T> int SDMTrellis<T>::insertIndex(const T *data, const uint32_t *indices, int N, T value) const
{
	int lo = 0;
	int hi = N;
	
	while(lo < hi)
	{
		int mid = lo + ((hi - lo) >> 1);
		if(data[indices[mid]] < value)
		{
			lo = mid + 1;
		}
		else
		{
			hi = mid;
		}
	}
	return lo;
}

//-------------------------------------------------------------------------------------------

template <typename T> int SDMTrellis<T>::viterbiStep()
{
	T min;
	int minIdx = 0, oBit, tmp;
	uint32_t *candIn  = m_states[1]->cand;
	uint32_t *candOut = m_states[0]->cand;
	
	stepPath();
	min = stepMinCostAndResetHash(minIdx);
	oBit = outputFromNext(minIdx);
	
	int outIdx = 0;
	for(int i = 0; i < 2 * m_noCandidates; i++)
	{
		int inIdx = candIn[i];
		// Ensure the candidate output bit is equal to the output given in this step.
		if(outputFromNext(inIdx) == oBit)
		{
			// Skip if max number of candidates and its cost is greater than all the
			// potential candidates.
			if(outIdx >= m_maxNoSDMTrellisPaths && costOfCand(inIdx) >= costOfCand(candOut[outIdx - 1]))
			{
				continue;
			}
			
			// Get the next trellis state
			uint32_t stateN = nextTrellisState(inIdx);
			// Query the hash for existing stateN
			int hashN = m_stateHashTable[stateN];
			// If the hash has been previously occupied
			if(hashN >= 0)
			{
				// The trellis state has been occupied so the costs must be compared.
				if(costOfCand(inIdx) >= costOfCand(hashN))
				{
					// The existing trellis state has a lower cost and thus is kept.
					continue;
				}
				// The trellis state is has a lower cost and thus is replaced
				// Find the insertion index position in candidate list.
				int pos = insertIndex(m_states[1]->cost, m_states[0]->cand, outIdx, costOfCand(inIdx));
				// The next value in the insertion list, starting with the new candidate
				int val = inIdx;
				// Perform insertion sort of new candidate within list.
				for(int j = pos; j < outIdx; j++)
				{
					tmp = m_states[0]->cand[j];
					m_states[0]->cand[j] = val;
					val = tmp;
					// The conflicting trellis state with the higher cost is guaranteed
					// to be above starting pos due to ordering of the list by ascending cost.
					if(tmp == hashN)
					{
						// Once the conflicting state is moved out into tmp we can stop
						// the insertion memory move operation.
						break;
					}
				}								
			}
			else
			{
				// The trellis state has NOT been occupied.
				// Find the insertion index position in candidate list.
				int pos = insertIndex(m_states[1]->cost, m_states[0]->cand, outIdx, costOfCand(inIdx));
				// The next value in the insertion list, starting with the new candidate
				int val = inIdx;
				// Increment output index as required
				if(outIdx < m_maxNoSDMTrellisPaths)
				{
					outIdx++;
				}
				// Perform insertion sort of new candidate within list.
				for(int j = pos; j < outIdx; j++)
				{
					tmp = m_states[0]->cand[j];
					m_states[0]->cand[j] = val;
					val = tmp;
				}
			}
			m_stateHashTable[stateN] = inIdx;
		}
	}
	m_noCandidates = outIdx;
	copyStates(min);
	return oBit;
}

//-------------------------------------------------------------------------------------------

template <typename T> void SDMTrellis<T>::copyStates(T minCost)
{
	for(int i = 0; i < m_noCandidates; i++)
	{
		int nIdx = m_states[0]->cand[i];
		for(int j = 0; j < 8; j++)
		{
			m_states[0]->states[j][i] = m_states[1]->states[j][nIdx];
		}
		m_states[0]->cost[i] = m_states[1]->cost[nIdx] - minCost;
		m_states[0]->path[i] = m_states[1]->path[nIdx];
	}
}

//-------------------------------------------------------------------------------------------

template <typename T> void SDMTrellis<T>::resetTrellis()
{
	resetTrellis(static_cast<T>(0.0));
}

//-------------------------------------------------------------------------------------------

template <typename T> void SDMTrellis<T>::resetTrellis(T firstIntegrator)
{
	// Must match the initial state given by allocateSDMTrellisStates, apart from the
	// optional starting value of the first loop filter integrator.
	for(int k = 0; k < 2; k++)
	{
		if(m_states[k] != nullptr)
		{
			for(int idx = 0; idx < 2 * m_maxNoSDMTrellisPaths; idx++)
			{
				for(int j = 0; j < 8; j++)
				{
					m_states[k]->states[j][idx] = static_cast<T>(0.0);
				}
				m_states[k]->states[0][idx] = firstIntegrator;
				m_states[k]->cost[idx] = static_cast<T>(0.0);
				m_states[k]->path[idx] = 0x55555555;
			}
		}
	}
	m_noCandidates = 1;
}

//-------------------------------------------------------------------------------------------

template <typename T> double SDMTrellis<T>::integratorInvariant() const
{
	// The first loop filter integrator steps by (x - y) - g0 * s1 each sample. Folding in the
	// resonator terms gives J = s0 + g0 s2 + g0 g2 s4 + g0 g2 g4 s6 which steps by exactly
	// (x - y) (to within a g0 g2 g4 g6 * s7 term of order 1e-13). As y = +/-1, the bits chosen
	// only ever change J by even integers, so J mod 2 is set by the input alone:
	//     J(n) = J(0) + sum(x[0..n-1]) - n   (mod 2)
	// It is the same for every candidate, so the best candidate is used.
	if(m_states[0] == nullptr || m_filter == nullptr)
	{
		return 0.0;
	}
	const double g0 = static_cast<double>(m_filter->g[0][0]);
	const double g2 = static_cast<double>(m_filter->g[1][0]);
	const double g4 = static_cast<double>(m_filter->g[2][0]);
	const SDMTrellisStates<T> *s = m_states[0];
	return static_cast<double>(s->states[0][0]) + (g0 * static_cast<double>(s->states[2][0])) +
		(g0 * g2 * static_cast<double>(s->states[4][0])) + (g0 * g2 * g4 * static_cast<double>(s->states[6][0]));
}

//-------------------------------------------------------------------------------------------

template <typename T> void SDMTrellis<T>::copyTrellisFrom(const SDMTrellis<T>& other)
{
	// Only the current states (m_states[0]) carry information between steps. The next states
	// and the hash table entries used are fully rewritten / reset in each step.
	if(&other != this && m_states[0] != nullptr && other.m_states[0] != nullptr)
	{
		memcpy(m_states[0], other.m_states[0], sizeof(SDMTrellisStates<T>));
		m_noCandidates = other.m_noCandidates;
	}
}

//-------------------------------------------------------------------------------------------

template <typename T> template <typename S> void SDMTrellis<T>::processBits(const S *pcm, int noSamples, uint8_t *bits)
{
	T gain = m_filter->gain;
	for(int i = 0; i < noSamples; i++)
	{
		T xSample = static_cast<T>(pcm[i]) * gain;
		calc(xSample);
		bits[i] = static_cast<uint8_t>(viterbiStep());
	}
}

//-------------------------------------------------------------------------------------------

template <typename T> int SDMTrellis<T>::process(const float *pcm, int noSamples, uint8_t *dsd, int noDSDBytes, bool isLSB)
{
	const uint8_t maskMSB[8] = { 0x80, 0x40, 0x20, 0x10, 0x08, 0x04, 0x02, 0x01 };
	const uint8_t maskLSB[8] = { 0x01, 0x02, 0x04, 0x08, 0x10, 0x20, 0x40, 0x80 };
	const uint8_t *mask = (isLSB) ? maskLSB : maskMSB;
	int i, noDSDBits = noDSDBytes << 3;
	const T gain = m_filter->gain;

	memset(dsd, 0, noDSDBytes);

#ifdef __SDMTRELLIS_DEBUG_PRINT_OUT
	for(i = 0; i < noSamples && i < __SDMTRELLIS_DEBUG_PRINT_NOSAMPLES; i++)
#else
	for(i = 0; i < noSamples && i < noDSDBits; i++)
#endif
	{
		T xSample = static_cast<T>(pcm[i]) * gain;

#ifdef __SDMTRELLIS_DEBUG_PRINT_OUT
		char name[256];
		snprintf(name, 256, "CPU Current, Stage=%d,Candidates=%d, Sample=%.8f", i, m_noCandidates, xSample);
		printStatesCurrent(name, m_states[0], m_noCandidates);
#endif
		calc(xSample);
		int v = viterbiStep();

#ifdef __SDMTRELLIS_DEBUG_PRINT_OUT
		snprintf(name, 256, "CPU Next, Stage=%d, Candidates=%d, Sample=%.8f", i, m_noCandidates, xSample);
		printStatesNext(name, m_states[1], m_noCandidates);
#endif

		if(v)
		{
			dsd[i >> 3] |= mask[i & 0x7];
		}
	}
	return i / 8;
}


//-------------------------------------------------------------------------------------------

template <typename T> int SDMTrellis<T>::process(const double *pcm, int noSamples, uint8_t *dsd, int noDSDBytes, bool isLSB)
{
    const uint8_t maskMSB[8] = { 0x80, 0x40, 0x20, 0x10, 0x08, 0x04, 0x02, 0x01 };
    const uint8_t maskLSB[8] = { 0x01, 0x02, 0x04, 0x08, 0x10, 0x20, 0x40, 0x80 };
    const uint8_t *mask = (isLSB) ? maskLSB : maskMSB;
    int i, noDSDBits = noDSDBytes << 3;
	const T gain = m_filter->gain;

	memset(dsd, 0, noDSDBytes);

#ifdef __SDMTRELLIS_DEBUG_PRINT_OUT
	for(i = 0; i < noSamples && i < __SDMTRELLIS_DEBUG_PRINT_NOSAMPLES; i++)
#else
	for(i = 0; i < noSamples && i < noDSDBits; i++)
#endif
	{
		T xSample = static_cast<T>(pcm[i]) * gain;
		
#ifdef __SDMTRELLIS_DEBUG_PRINT_OUT
		char name[256];
		snprintf(name, 256, "CPU Current, Stage=%d,Candidates=%d, Sample=%.8f", i, m_noCandidates, xSample);
		printStatesCurrent(name, m_states[0], m_noCandidates);
#endif
		calc(xSample);
		int v = viterbiStep();

#ifdef __SDMTRELLIS_DEBUG_PRINT_OUT
		snprintf(name, 256, "CPU Next, Stage=%d, Candidates=%d, Sample=%.8f", i, m_noCandidates, xSample);
		printStatesNext(name, m_states[1], m_noCandidates);
#endif

		if(v)
		{
			dsd[i >> 3] |= mask[i & 0x7];
		}
	}
	return i / 8;
}

//-------------------------------------------------------------------------------------------
#ifdef __SDMTRELLIS_DEBUG_PRINT_OUT
//-------------------------------------------------------------------------------------------

template <typename T> void SDMTrellis<T>::printStatesCurrent(const char *name, const SDMTrellisStates<T> *pState, int N)
{
	fprintf(stdout, "=======================================,\n");
	if(name != NULL)
	{
		fprintf(stdout, "%s,\n", name);
	}
	fprintf(stdout, "=======================================\n");
	fprintf(stdout, "index, path, cost, d[0], d[1], d[2], d[3], d[4], d[5], d[6], d[7],\n");
	for(int i = 0; i < N; i++)
	{
		fprintf(stdout, "%d, %08x, %.8f, %.8f, %.8f, %.8f, %.8f, %.8f, %.8f, %.8f, %.8f,\n", i, pState->path[i], pState->cost[i],
			pState->states[0][i], pState->states[1][i], pState->states[2][i], pState->states[3][i], 
			pState->states[4][i], pState->states[5][i], pState->states[6][i], pState->states[7][i]);
	}
}

//-------------------------------------------------------------------------------------------

template <typename T> void SDMTrellis<T>::printStatesNext(const char *name, const SDMTrellisStates<T> *pState, int N)
{
	constexpr int nL[16] = {
		0, 8, 1, 9, 2, 10, 3, 11, 4, 12, 5, 13, 6, 14, 7, 15
	};

	fprintf(stdout, "=======================================,\n");
	if(name != NULL)
	{
		fprintf(stdout, "%s,\n", name);
	}
	fprintf(stdout, "=======================================,\n");
	fprintf(stdout, "index, path, cost, d[0], d[1], d[2], d[3], d[4], d[5], d[6], d[7],\n");
	for(int i = 0; i < N; i++)
	{
		int idx = (i & 0xfffffff0) + nL[i & 0xf];
		fprintf(stdout, "%d, %08x, %.8f, %.8f, %.8f, %.8f, %.8f, %.8f, %.8f, %.8f, %.8f,\n", i, pState->path[idx], pState->cost[idx],
			pState->states[0][idx], pState->states[1][idx], pState->states[2][idx], pState->states[3][idx], 
			pState->states[4][idx], pState->states[5][idx], pState->states[6][idx], pState->states[7][idx]);
	}
}

//-------------------------------------------------------------------------------------------
#endif
//-------------------------------------------------------------------------------------------

constexpr int c_SDMTrellisBlockSpliceSections = 4;
constexpr int c_SDMTrellisBlockSpliceOrder = 2 * c_SDMTrellisBlockSpliceSections;
// Defaults, given in samples per unit of DSD rate (e.g. 32 * 64 = 2048 samples at DSD64).
// A wider overlap gives the splice search more candidates: measured worst joins at DSD64
// were about -80dB for 16, -86dB for 64 and -88dB for 128 per unit of rate.
constexpr int c_SDMTrellisBlockWarmUpPerRate = 128;
constexpr int c_SDMTrellisBlockOverlapPerRate = 64;
// Pre-roll of the splice low pass before the overlap so that its state is settled.
constexpr int c_SDMTrellisBlockPreRollPerRate = 16;
// Audio band low pass used to measure the splice transient: 8th order Butterworth.
constexpr double c_SDMTrellisBlockSpliceCutoff = 20000.0;
constexpr double c_SDMTrellisBlockPi = 3.14159265358979323846;

//-------------------------------------------------------------------------------------------

struct SDMTrellisSpliceFilter
{
	// Splice low pass as a cascade of transposed direct form II biquads.
	double lpB0[c_SDMTrellisBlockSpliceSections];
	double lpB1[c_SDMTrellisBlockSpliceSections];
	double lpB2[c_SDMTrellisBlockSpliceSections];
	double lpA1[c_SDMTrellisBlockSpliceSections];
	double lpA2[c_SDMTrellisBlockSpliceSections];
	// Observability Gramian of the splice low pass.
	double gramian[c_SDMTrellisBlockSpliceOrder][c_SDMTrellisBlockSpliceOrder];
};

//-------------------------------------------------------------------------------------------

ENGINE_EXPORT double stepSDMTrellisSpliceFilter(const struct SDMTrellisSpliceFilter *filter, const double *z, double *zNext, double x);
ENGINE_EXPORT double spliceSDMTrellisEnergy(const struct SDMTrellisSpliceFilter *filter, const double *z);
ENGINE_EXPORT void initSDMTrellisSpliceFilter(int rate, int baseFrequency, struct SDMTrellisSpliceFilter *filter);

//-------------------------------------------------------------------------------------------
// MSVC exports SDMTrellis<float> implicitly, as the base of the dllexported SDMTrellisBlock_V*
// classes. Instantiate and export it from the engine DLL explicitly, and have clients import
// it (extern) rather than instantiate their own copy, which would clash at link (LNK2005).
#if defined(OMEGA_WIN32) && !defined(__CUDACC__)
ENGINE_TEMPLATE template class ENGINE_EXPORT SDMTrellis<float>;
#endif

//-------------------------------------------------------------------------------------------
} // namespace engine
} // namespace omega
//-------------------------------------------------------------------------------------------
#endif
//-------------------------------------------------------------------------------------------

