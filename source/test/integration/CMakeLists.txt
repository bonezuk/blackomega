
set ( INTEGRATION_HEADERS
	../../remote/test/integration/WinLIRCDummyServer.h
	../../remote/test/integration/QKeyLineEditTester.h
	../../engine/violetomega/test/integration/VioletPlayback.h
	../../engine/cyanomega/test/integration/CyanPlayback.h
	../../track/model/test/integration/DiscogsServiceTest.h
	../../engine/test/integration/dsd2pcm.h
	../../engine/test/integration/dsd2pcm.hpp

	../../engine/test/integration/dsdpcm_constants.h
	../../engine/test/integration/dsdpcm_converter.h
	../../engine/test/integration/dsdpcm_converter_direct.h
	../../engine/test/integration/dsdpcm_converter_multistage.h
	../../engine/test/integration/dsdpcm_converter_user.h
	../../engine/test/integration/dsdpcm_decoder.h
	../../engine/test/integration/dsdpcm_engine.h
#	../../engine/test/integration/dsdpcm_engine_stl.h
	../../engine/test/integration/dsdpcm_filter_setup.h
	../../engine/test/integration/dsdpcm_fir.h
	../../engine/test/integration/dsdpcm_fir_ipp.h
	../../engine/test/integration/std_semaphore.h
)

set ( INTEGRATION_SOURCE
	../../engine/test/integration/FFTRadix2Test.cxx
	../../remote/test/integration/WinLIRCDummyServer.cxx
	../../remote/test/integration/QKeyLineEditTester.cxx
	../../engine/violetomega/test/integration/VioletPlayback.cxx
	../../engine/cyanomega/test/integration/CyanPlayback.cxx
	../../engine/test/integration/dsd2pcm.c
	../../engine/test/integration/DSD2PCMTest.cxx
	
	../../engine/test/integration/dsdpcm_decoder.cpp
	../../engine/test/integration/dsdpcm_engine.cpp
#	../../engine/test/integration/dsdpcm_engine_stl.cpp
	
	../../engine/test/integration/WaveDSPTest.cxx
	../../track/model/test/integration/DiscogsServiceTest.cxx
	
	../../engine/test/integration/FFTRadix2RCTest.cxx
	../../engine/test/integration/DSDFIRFilter.cxx
	../../engine/test/integration/PCM2DSDRevA.cxx
	../../engine/test/integration/PCM2DSDRevB.cxx
	
	TestIntegrationMain.cxx
)

if (OMEGA_USE_CUDA)
	list(APPEND INTEGRATION_SOURCE 
		../../engine/test/integration/PCM2DSDClaude.cxx
		../../engine/test/integration/SDMTrellisComparison.cxx
	)
endif ()

if (OMEGA_MACOSX)
	set ( INTEGRATION_MAC_HEADER
		../../audioio/test/integration/AOCoreHALInteger.h
		../../remote/test/integration/AppleRemoteServiceIntegration.h
	)
	set ( INTEGRATION_MAC_SOURCE
		../../audioio/test/integration/AOCoreHALInteger.mm
		../../remote/test/integration/AppleRemoteServiceIntegration.mm
	)
endif (OMEGA_MACOSX)

if (OMEGA_WIN32)
	set ( INTEGRATION_WIN32_SOURCE
		../../audioio/test/integration/WasAPITest.cxx
	)
endif (OMEGA_WIN32)

if (OMEGA_LINUX)
	set ( INTEGRATION_LINUX_HEADER
		../../audioio/test/integration/ALSATest.h
	)

	set ( INTEGRATION_LINUX_SOURCE
		../../audioio/test/integration/ALSATest.cxx
	)
endif (OMEGA_LINUX)

if (OMEGA_WIN32)
	add_executable(OmegaIntegrationTest ${INTEGRATION_HEADERS} ${INTEGRATION_SOURCE} ${INTEGRATION_WIN32_SOURCE} )
elseif (OMEGA_MACOSX)
	add_executable(OmegaIntegrationTest ${INTEGRATION_HEADERS} ${INTEGRATION_SOURCE} ${INTEGRATION_MAC_HEADER} ${INTEGRATION_MAC_SOURCE} )
elseif (OMEGA_LINUX)
	add_executable(OmegaIntegrationTest ${INTEGRATION_HEADERS} ${INTEGRATION_SOURCE} ${INTEGRATION_LINUX_HEADER} ${INTEGRATION_LINUX_SOURCE})
endif (OMEGA_WIN32)

target_include_directories(OmegaIntegrationTest PRIVATE ../../engine/test/integration)

if(OMEGA_MSVC16)
	target_compile_options(OmegaIntegrationTest PRIVATE "/MP")
endif (OMEGA_MSVC16)

set(INTEGRATION_LIBRARIES
	${QTVER}::Core 
	${QTVER}::Gui 
	${QTVER}::Xml 
	${QTVER}::Widgets 
	${QTVER}::Network 
	${QTVER}::Concurrent 
	${QTVER}::Test
)
# CUDA runtime comes in via engine, which links CUDA::cudart PUBLIC (full path).
# A bare "cudart" here becomes -lcudart with no search path and fails to link
# when cross-compiling.

if (OMEGA_WIN32)
	target_link_libraries(OmegaIntegrationTest audioio blackomega blueomega common cyanomega engine greenomega http mime wavpackomega network_omega redomega dsdomega remote rtp rtp_silveromega silveromega trackdb trackinfo trackmodel violetomega whiteomega widget xml2 ${INTEGRATION_LIBRARIES} winmm ws2_32 wavpack gmock FFTW::fftw3 FFTW::fftw3_threads hwy)
elseif (OMEGA_MACOSX)
	target_link_libraries(OmegaIntegrationTest audioio blackomega blueomega common cyanomega engine greenomega http mime wavpackomega network_omega redomega dsdomega remote rtp rtp_silveromega silveromega trackdb trackinfo trackmodel violetomega whiteomega widget xml2 ${INTEGRATION_LIBRARIES} wavpack gmock ${COCOA_FRAMEWORK_UNIT} ${APPKIT_FRAMEWORK_UNIT} ${IOKIT_FRAMEWORK_UNIT} FFTW::fftw3 FFTW::fftw3_threads hwy)
elseif (OMEGA_LINUX)
	target_link_libraries(OmegaIntegrationTest audioio blackomega blueomega common cyanomega engine greenomega http mime wavpackomega network_omega redomega dsdomega remote rtp rtp_silveromega silveromega trackdb trackinfo trackmodel violetomega whiteomega widget xml2 ${INTEGRATION_LIBRARIES} wavpack gmock asound ${LIBUPNP_LIBRARIES} Threads::Threads FFTW::fftw3 FFTW::fftw3_threads hwy)
endif (OMEGA_WIN32)

if (${TIGER_LINUX_DISTRO})
	install(TARGETS OmegaIntegrationTest DESTINATION bin)
endif (${TIGER_LINUX_DISTRO})
