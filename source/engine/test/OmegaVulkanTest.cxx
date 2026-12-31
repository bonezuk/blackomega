//-------------------------------------------------------------------------------------------
// OmegaVulkanTest.cxx: the files that keep the compiled Vulkan shaders, and their preparation
// at startup. The tests of the files need no GPU.
//-------------------------------------------------------------------------------------------
#if defined(OMEGA_VULKAN)

#include "gtest/gtest.h"

#include "common/inc/SBService.h"
#include "engine/inc/FIRConvolutionAddOverlapVulkan.h"
#include "engine/inc/OmegaVulkanShaders.h"
#include "engine/inc/OmegaVulkanStore.h"

#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QTemporaryDir>

#include <cstdio>
#include <vector>

using namespace omega::engine;

//-------------------------------------------------------------------------------------------

static const QByteArray c_testFFT = "fft 8192 4 forward";
static const QByteArray c_testOtherFFT = "fft 8192 4 inverse";
static const QByteArray c_testShader = "glsl firPackInput.comp 1234";

// Two FFTs, one shader of ours and the code of the driver, as the computer "gpu", "driver" has them.
static void fillStore(const QString& dir)
{
	OmegaVulkanStore store(dir, "test", "gpu", "driver");
	EXPECT_TRUE(store.find(c_testFFT).isEmpty());
	EXPECT_TRUE(store.driverCode().isEmpty());
	store.keep(c_testFFT, "spirv A");
	store.keep(c_testOtherFFT, "spirv B");
	store.keep(c_testShader, "spirv C");
	EXPECT_TRUE(store.save("machine code"));
}

//-------------------------------------------------------------------------------------------

TEST(OmegaVulkanStore, keepsShaders)
{
	QTemporaryDir dir;
	fillStore(dir.path());
	OmegaVulkanStore store(dir.path(), "test", "gpu", "driver");
	EXPECT_EQ(store.find(c_testFFT), QByteArray("spirv A"));
	EXPECT_EQ(store.find(c_testOtherFFT), QByteArray("spirv B"));
	EXPECT_EQ(store.find(c_testShader), QByteArray("spirv C"));
	EXPECT_EQ(store.driverCode(), QByteArray("machine code"));
	EXPECT_TRUE(store.takeRemake().isEmpty());
}

//-------------------------------------------------------------------------------------------
// A new graphics driver: the SPIR-V is still right, the driver has to compile all of it again.

TEST(OmegaVulkanStore, otherDriver)
{
	QTemporaryDir dir;
	fillStore(dir.path());
	{
		OmegaVulkanStore store(dir.path(), "test", "gpu", "new driver");
		EXPECT_TRUE(store.driverCode().isEmpty());
		EXPECT_EQ(store.find(c_testFFT), QByteArray("spirv A"));
		EXPECT_EQ(store.takeRemake(), QList<QByteArray>({ c_testFFT, c_testOtherFFT }));
		EXPECT_TRUE(store.takeRemake().isEmpty());
		// Stopped before all were made: the next start has to do it.
		EXPECT_TRUE(store.save(QByteArray()));
	}
	{
		OmegaVulkanStore store(dir.path(), "test", "gpu", "new driver");
		EXPECT_EQ(store.takeRemake().size(), 2);
		EXPECT_TRUE(store.save("machine code"));	// the same size as before
	}
	OmegaVulkanStore store(dir.path(), "test", "gpu", "new driver");
	EXPECT_EQ(store.driverCode(), QByteArray("machine code"));
	EXPECT_TRUE(store.takeRemake().isEmpty());
}

//-------------------------------------------------------------------------------------------
// Another GPU, VkFFT or version of the player: only the list of the FFTs is still good.

TEST(OmegaVulkanStore, otherIdentity)
{
	QTemporaryDir dir;
	fillStore(dir.path());
	{
		OmegaVulkanStore store(dir.path(), "test", "other gpu", "driver");
		EXPECT_TRUE(store.find(c_testFFT).isEmpty());
		EXPECT_TRUE(store.find(c_testShader).isEmpty());
		EXPECT_TRUE(store.driverCode().isEmpty());
		EXPECT_EQ(store.takeRemake().size(), 2);
		// Stopped after the first of the two.
		store.keep(c_testFFT, "spirv D");
		EXPECT_TRUE(store.save(QByteArray()));
	}
	OmegaVulkanStore store(dir.path(), "test", "other gpu", "driver");
	EXPECT_EQ(store.find(c_testFFT), QByteArray("spirv D"));
	EXPECT_TRUE(store.find(c_testOtherFFT).isEmpty());
	EXPECT_EQ(store.takeRemake().size(), 2);
}

//-------------------------------------------------------------------------------------------

TEST(OmegaVulkanStore, damagedFiles)
{
	for(const QString name : { "shaders-test.bin", "driver-test.bin" })
	{
		for(int mode = 0; mode < 3; mode++)
		{
			QTemporaryDir dir;
			fillStore(dir.path());
			QFile file(QDir(dir.path()).filePath(name));
			ASSERT_TRUE(file.open(QIODevice::ReadWrite));
			QByteArray data = file.readAll();
			if(mode == 0)
			{
				data[data.size() / 2] = static_cast<char>(data.at(data.size() / 2) ^ 1);
			}
			else
			{
				data.truncate((mode == 1) ? (data.size() - 5) : 0);
			}
			file.resize(0);
			file.seek(0);
			file.write(data);
			file.close();

			OmegaVulkanStore store(dir.path(), "test", "gpu", "driver");
			const bool isShaders = name.startsWith("shaders");
			EXPECT_EQ(store.find(c_testFFT).isEmpty(), isShaders);
			EXPECT_EQ(store.driverCode().isEmpty(), !isShaders);
		}
	}
}

//-------------------------------------------------------------------------------------------
// The source of one of our shaders has changed: the old code goes.

TEST(OmegaVulkanStore, newSource)
{
	QTemporaryDir dir;
	fillStore(dir.path());
	const QByteArray key = "glsl firPackInput.comp 5678";
	{
		OmegaVulkanStore store(dir.path(), "test", "gpu", "driver");
		EXPECT_TRUE(store.find(key).isEmpty());
		store.keep(key, "spirv E");
		EXPECT_TRUE(store.save("machine code 2"));
	}
	OmegaVulkanStore store(dir.path(), "test", "gpu", "driver");
	EXPECT_EQ(store.find(key), QByteArray("spirv E"));
	EXPECT_TRUE(store.find(c_testShader).isEmpty());
	EXPECT_EQ(store.find(c_testFFT), QByteArray("spirv A"));
	EXPECT_EQ(store.driverCode(), QByteArray("machine code 2"));
}

//-------------------------------------------------------------------------------------------
// The folder cannot be made, as a file has its name: no crash, and shaders are kept in memory.

TEST(OmegaVulkanStore, notWritable)
{
	QTemporaryDir dir;
	const QString name = QDir(dir.path()).filePath("file");
	QFile file(name);
	ASSERT_TRUE(file.open(QIODevice::WriteOnly));
	file.close();
	OmegaVulkanStore store(name, "test", "gpu", "driver");
	store.keep(c_testFFT, "spirv A");
	EXPECT_FALSE(store.save("machine code"));
	EXPECT_FALSE(store.save("machine code"));
	EXPECT_EQ(store.find(c_testFFT), QByteArray("spirv A"));
}

//-------------------------------------------------------------------------------------------
// The startup function, with a filter made while it is at work. Afterwards the files are there.

TEST(OmegaVulkanShaders, prepare)
{
	omegaVulkanPrepareShaders(true);
	omegaVulkanPrepareShaders(true);	// twice does no harm
	if(FIRConvAddOverlapVulkan_IsAvailable())
	{
		std::vector<double> coeff(4097, 0.0);
		coeff[0] = 1.0;
		FIRConvAddOverlapVulkan_Data *filter = FIRConvAddOverlapVulkan_InitBatch(coeff.data(), 4097, 4096, 2);
		EXPECT_TRUE(filter != NULL);
		FIRConvAddOverlapVulkan_Free(filter);
		omegaVulkanFinishShaders();
		const QDir dir(omega::common::SBService::applicationDataDirectory() + "vulkan");
		EXPECT_FALSE(dir.entryList(QStringList("shaders-*.bin")).isEmpty());
		EXPECT_FALSE(dir.entryList(QStringList("driver-*.bin")).isEmpty());
	}
	omegaVulkanFinishShaders();
	omegaVulkanFinishShaders();
}

//-------------------------------------------------------------------------------------------
// How long the player waits for the filters of a 10 stage chain, the first ones of this process.
// Before a run, delete shaders-*.bin and driver-*.bin in the folder printed below for "nothing
// saved", or driver-*.bin alone for "the driver has changed".

TEST(OmegaVulkanShaders, speed_start)
{
	const QDir dir(omega::common::SBService::applicationDataDirectory() + "vulkan");
	fprintf(stdout, "TARGET files in %s: %d\n", dir.absolutePath().toUtf8().constData(), static_cast<int>(dir.entryList(QStringList("*.bin")).size()));
	QElapsedTimer timer;
	timer.start();
	if(!FIRConvAddOverlapVulkan_IsAvailable())
	{
		GTEST_SKIP() << "no GPU that can run the shaders";
	}
	const double msDevice = timer.nsecsElapsed() / 1.0e6;
	std::vector<FIRConvAddOverlapVulkan_Data *> filters;
	for(int L = 4096; L <= 2097152; L *= 2)
	{
		std::vector<double> coeff(static_cast<size_t>(L) + 1, 0.0);
		coeff[0] = 1.0;
		filters.push_back(FIRConvAddOverlapVulkan_InitBatch(coeff.data(), L + 1, L, 1));
		EXPECT_TRUE(filters.back() != NULL);
	}
	fprintf(stdout, "BENCH start device_ms=%.0f filters_ms=%.0f\n", msDevice, (timer.nsecsElapsed() / 1.0e6) - msDevice);
	for(FIRConvAddOverlapVulkan_Data *filter : filters)
	{
		FIRConvAddOverlapVulkan_Free(filter);
	}
}

//-------------------------------------------------------------------------------------------
#endif
//-------------------------------------------------------------------------------------------
