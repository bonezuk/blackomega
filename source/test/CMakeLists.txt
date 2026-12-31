include(FetchContent)

FetchContent_Declare(
    googletest
    URL https://github.com/google/googletest/archive/refs/tags/v1.15.2.zip
    # Or use a specific commit if you prefer
)

if (OMEGA_WIN32)
	# Critical for Windows + MSVC to avoid runtime conflicts
	set(gtest_force_shared_crt ON CACHE BOOL "" FORCE)
endif ()

FetchContent_MakeAvailable(googletest)

enable_testing()

add_subdirectory(integration)

set ( TEST_HEADERS
	../audioio/test/AudioHardwareBufferTester.h
	../audioio/test/AudioItemMock.h
	../audioio/test/AOBaseTest.h
	../audioio/test/AOQueryDeviceMock.h
	../common/test/AsynchronousFileReaderMock.h
	../common/test/AsynchronousFileReaderTest.h
	../common/test/BIOStreamMock.h
	../common/test/BIOTimeCachedStreamTest.h
	../common/test/CachedFileStreamTest.h
	../common/test/CachedFileStreamMock.h
	../common/test/ServiceEventTest.h
	../common/test/DiskMockIF.h
	../common/test/XMLLibMockIF.h
	../common/test/UPnPProviderTestEnviroment.h
	../engine/test/ADataMock.h
	../engine/test/CodecMock.h
	../engine/test/CodecTest.h
	../engine/test/RDataMock.h
	../engine/test/SDMTestUtils.h
	../remote/test/KeyAssignmentMock.h
	../remote/test/RemoteIFMock.h
	../remote/test/WinLIRCSettingsMock.h
	../track/db/test/SQLiteMock.h
	../track/info/test/AIFFInfoTest.h
	../track/info/test/WavInfoTest.h
	../track/model/test/AbstractTrackModelTest.h
	../track/model/test/ImageRepositaryMock.h
	../track/model/test/TrackDBTestEnviroment.h
	QUnitTestTimer.h
	UnitTestEnviroment.h
)

set ( TEST_SOURCE
	../audioio/test/AOBaseTest.cxx
	../audioio/test/AOChannelMapTest.cxx
	../audioio/test/AOQuerySharedDeviceTest.cxx
	../audioio/test/AudioHardwareBufferTester.cxx
	../audioio/test/AudioItemMock.cxx
	../audioio/test/AudioSettingsTest.cxx
	../audioio/test/FormatDescriptionTest.cxx
	../audioio/test/FormatDescriptionUtilsTest.cxx
	../audioio/test/FormatsSupportedTest.cxx
	../audioio/test/IOTimeStampTest.cxx
	../audioio/test/SampleConverterTest.cxx

	../common/test/AsynchronousFileReaderMock.cxx
	../common/test/AsynchronousFileReaderTest.cxx
	../common/test/BIOStreamTest.cxx
	../common/test/BIOStreamFunctionalTest.cxx
	../common/test/BIOBufferedStreamTest.cxx
	../common/test/BIOMemoryTest.cxx
	../common/test/BIOMemoryStreamTest.cxx
	../common/test/BIOStreamMock.cxx
	../common/test/BIOTimeCachedStreamTest.cxx
	../common/test/BinaryDoubleArrayFileTest.cxx
	../common/test/CachedFileStreamTest.cxx
	../common/test/CachedFileStreamMock.cxx
	../common/test/CommonTypesTest.cxx
	../common/test/CommonDirectoriesForFilesTest.cxx
	../common/test/DictionaryXMLMapTest.cxx
	../common/test/ProductVersionInfoTest.cxx
	../common/test/JaroWinklerDistanceTest.cxx
	../common/test/RandomTest.cxx
	../common/test/ServiceEventTest.cxx
	../common/test/DiskLayerTestIF.cxx
	../common/test/DiskOpsTest.cxx
	../common/test/DiskMockIF.cxx
	../common/test/UPnPProviderTestEnviroment.cxx
	../common/test/XMLLibMockIF.cxx
	../common/test/XMLNodeParserTest.cxx
	../common/test/XMLReadOpsTest.cxx

	../engine/test/ADataMock.cxx
	../engine/test/BiQuadFilterTest.cxx
	../engine/test/CodecMock.cxx
	../engine/test/CodecTest.cxx
	../engine/test/DeltaSigmaModulatorTest.cxx
	../engine/test/FFTRadix2Test.cxx
	../engine/test/FFTRadix2R2CC2RTest.cxx
	../engine/test/FFTWBuildTest.cxx
	../engine/test/FFTWBuildFloatTest.cxx
	../engine/test/FIRFilterTest.cxx
	../engine/test/FIRFilterDBTest.cxx
	../engine/test/FIRConvolutionAddOverlapTest.cxx
	../engine/test/FIRConvolutionAddOverlapDoubleModeTest.cxx
	../engine/test/FIRConvolutionAddOverlapFFTWTest.cxx
	../engine/test/FIRConvolutionAddOverlapFFTWFloatTest.cxx
	../engine/test/FIRConvolutionAddOverlapSIMDTest.cxx
	../engine/test/FIRConvolutionAddOverlapSIMDFloatTest.cxx
	../engine/test/FixedDataQueueTest.cxx
	../engine/test/FormatTypeTest.cxx
	../engine/test/FormatType8BitTest.cxx
	../engine/test/FormatTypeFromFloatTest.cxx
	../engine/test/InterleavedCodecTest.cxx
	../engine/test/OmegaDCT64Test.cxx
	../engine/test/PCMToDSDTest.cxx
	../engine/test/PCMToDSDTrellisTest.cxx
	../engine/test/PCMToDSDProcessorTest.cxx
	../engine/test/PCMUpscaleTest.cxx
	../engine/test/RDataMock.cxx
	../engine/test/RDataTest.cxx
	../engine/test/RemezFIRTest.cxx
	../engine/test/SDMSortTest.cxx
	../engine/test/SDMTestUtils.cxx
	../engine/test/SDMTrellisTest.cxx
	../engine/test/SDMTrellisBlockTest.cxx
	../engine/test/SDMTrellisBlockSIMDTest.cxx
	../engine/test/SDMTrellisRateTest.cxx

	../engine/violetomega/test/IFFChunkTest.cxx
	../engine/violetomega/test/IFFCommonChunkTest.cxx
	../engine/violetomega/test/IFFFileTest.cxx
	../engine/violetomega/test/IFFFormChunkTest.cxx
	../engine/violetomega/test/IFFSoundChunkTest.cxx
	../engine/violetomega/test/IFFTextChunkTest.cxx
	
	../engine/wavpackomega/test/WavPackCodecTest.cxx
	../engine/wavpackomega/test/WavPackBIOReaderTest.cxx
	
	../engine/dsdomega/test/DSFFileReaderTest.cxx
	../engine/dsdomega/test/DSDIFFFileReaderTest.cxx
	../engine/dsdomega/test/DSDCodecTest.cxx
	../engine/dsdomega/test/DSD2PCMConverterTest.cxx

	../remote/test/KeyAssignmentMock.cxx
	../remote/test/KeyAssignmentTest.cxx
	../remote/test/KeyCodeExclusionTest.cxx
	../remote/test/KeyCodesContainerTest.cxx
	../remote/test/KeyCodeStateEngineTest.cxx
	../remote/test/KeyControlServiceTest.cxx
	../remote/test/KeyStateParserTest.cxx
	../remote/test/WinLIRCClientTest.cxx
	../remote/test/WinLIRCRemoteTest.cxx
	../remote/test/WinLIRCSettingsMock.cxx

	../network/test/ResourceTest.cxx

	../track/db/test/ITunesLocationTest.cxx
	../track/db/test/SQLiteMock.cxx
	../track/db/test/TrackFileDependenciesTest.cxx
	
	../track/info/test/AIFFInfoTest.cxx
	../track/info/test/APEInfoTest.cxx
	../track/info/test/APETagTest.cxx
	../track/info/test/MPCChapterTagTest.cxx
	../track/info/test/CueInfoTest.cxx
	../track/info/test/InfoTest.cxx
	../track/info/test/WavInfoTest.cxx
	../track/info/test/XMCDInfoTest.cxx
	
	../track/model/test/TrackDBTestEnviroment.cxx
	../track/model/test/FileNameParserTest.cxx
	
	QUnitTestTimer.cxx
	UnitTestEnviroment.cxx
	TestMain.cxx
)

if (OMEGA_WIN32)
	set ( TEST_WIN_HEADERS
		../audioio/test/ASIODataMock.h
		../audioio/test/ASIODriverMock.h
		../audioio/test/WasAPICOMInterfacesMock.h
		../audioio/test/WasAPIIFMock.h
	)

	set ( TEST_WIN_SOURCE
		../audioio/test/ASIODataMock.cxx
		../audioio/test/AOWin32Test.cxx
		../audioio/test/ASIODriverMock.cxx
		../audioio/test/ASIODataTest.cxx
		../audioio/test/AOQueryASIOTest.cxx
		../audioio/test/AOQueryWasAPITest.cxx
		../audioio/test/AudioHardwareBufferWasAPITest.cxx
		../audioio/test/WasAPICOMInterfacesMock.cxx		
		../audioio/test/WasAPIIFMock.cxx
		../audioio/test/WasAPILayerIFTest.cxx
	)
endif (OMEGA_WIN32)

if (OMEGA_MACOSX)
	set ( TEST_MAC_HEADERS
		../audioio/test/CoreAudioMockIF.h
	)
	set ( TEST_OBJECTIVE_SOURCE
		../audioio/test/AOCoreAudioTest.cxx
		../audioio/test/AOQueryCoreAudioTest.cxx
		../audioio/test/CoreAudioMockIF.cxx
		../engine/test/FFTvDSPTest.cxx
		../engine/test/FIRConvolutionAddOverlapVDSPTest.cxx
		../engine/test/FIRConvolutionAddOverlapMetalTest.cxx
		../engine/test/SDMTrellisMetalTest.cxx
	)
endif (OMEGA_MACOSX)

if (OMEGA_LINUX)
	set ( TEST_LINUX_HEADERS
		../audioio/test/AOQueryALSAMock.h
		../audioio/test/LinuxALSAMockIF.h
	)
	set ( TEST_LINUX_SOURCE
		../audioio/test/AOLinuxALSATest.cxx
		../audioio/test/AOQueryALSATest.cxx
		../audioio/test/AudioHardwareBufferALSATest.cxx
		../audioio/test/LinuxALSAMockIF.cxx
	)
endif (OMEGA_LINUX)

qt_add_resources(TEST_UI_RESOURCES test.qrc)

if (OMEGA_WIN32)
	add_executable(OmegaUnitTests ${TEST_HEADERS} ${TEST_SOURCE} ${TEST_UI_RESOURCES} ${TEST_WIN_HEADERS} ${TEST_WIN_SOURCE})
	target_compile_options(OmegaUnitTests PRIVATE $<$<COMPILE_LANGUAGE:C,CXX>:/bigobj>)
elseif (OMEGA_MACOSX)
	add_executable(OmegaUnitTests ${TEST_HEADERS} ${TEST_SOURCE} ${TEST_MAC_HEADERS} ${TEST_OBJECTIVE_SOURCE} ${TEST_UI_RESOURCES})
elseif(OMEGA_LINUX)
	add_executable(OmegaUnitTests ${TEST_HEADERS} ${TEST_SOURCE} ${TEST_UI_RESOURCES} ${TEST_LINUX_HEADERS} ${TEST_LINUX_SOURCE})
endif (OMEGA_WIN32)

if (OMEGA_USE_CUDA)
	set ( TEST_CUDA_SOURCE
		../engine/test/FFTRadix2CudaTest.cxx
		../engine/test/FIRConvolutionAddOverlapCUDATest.cxx
		../engine/test/OmegaCUDACommonTest.cxx
		../engine/test/SDMTrellisCUDATest.cxx
	)
	target_sources(OmegaUnitTests PRIVATE ${TEST_CUDA_SOURCE})
endif (OMEGA_USE_CUDA)

if (OMEGA_USE_VULKAN)
	target_sources(OmegaUnitTests PRIVATE
		../engine/test/FIRConvolutionAddOverlapVulkanTest.cxx
		../engine/test/FIRVulkanShaderSpeedTest.cxx
		../engine/test/OmegaVulkanTest.cxx
		../engine/test/SDMTrellisVulkanTest.cxx
	)
endif (OMEGA_USE_VULKAN)

if(OMEGA_MSVC16)
	target_compile_options(OmegaUnitTests PRIVATE "/MP")
endif (OMEGA_MSVC16)

if (OMEGA_WIN32)
	target_link_libraries(OmegaUnitTests audioio blackomega blueomega common cyanomega engine greenomega http mime toneomega wavpackomega dsdomega network_omega redomega remote rtp rtp_silveromega silveromega trackdb trackinfo trackmodel violetomega whiteomega widget xml2 ${QTVER}::Core ${QTVER}::Gui ${QTVER}::Xml ${QTVER}::Widgets ${QTVER}::Concurrent ${QTVER}::Test winmm ws2_32 wavpack gmock hwy)
elseif (OMEGA_MACOSX)
	target_link_libraries(OmegaUnitTests audioio blackomega blueomega common cyanomega engine greenomega http mime toneomega wavpackomega dsdomega network_omega redomega remote rtp rtp_silveromega silveromega trackdb trackinfo trackmodel violetomega whiteomega widget playercommon xml2 ${QTVER}::Core ${QTVER}::Gui ${QTVER}::Xml ${QTVER}::Widgets ${QTVER}::Concurrent ${QTVER}::Test wavpack gmock ${COCOA_FRAMEWORK_UNIT} ${APPKIT_FRAMEWORK_UNIT} ${IOKIT_FRAMEWORK_UNIT} ${CORESERVICES_FRAMEWORK_UNIT} ${COREAUDIO_FRAMEWORK_UNIT} ${AUDIOUNIT_FRAMEWORK_UNIT} ${AUDIOTOOLBOX_FRAMEWORK_UNIT} hwy)
elseif (OMEGA_LINUX)
	target_link_libraries(OmegaUnitTests audioio blackomega blueomega common cyanomega engine greenomega http mime toneomega wavpackomega dsdomega network_omega redomega remote rtp rtp_silveromega silveromega trackdb trackinfo trackmodel violetomega whiteomega widget playercommon xml2 ${QTVER}::Core ${QTVER}::Gui ${QTVER}::Xml ${QTVER}::Widgets ${QTVER}::Concurrent ${QTVER}::Test wavpack gmock ${LIBUPNP_LIBRARIES} Threads::Threads hwy)
endif (OMEGA_WIN32)

if (${TIGER_LINUX_DISTRO})
	install(TARGETS OmegaUnitTests DESTINATION bin)
endif (${TIGER_LINUX_DISTRO})

add_test(NAME OmegaTests COMMAND OmegaUnitTests)
