#include "gtest/gtest.h"
#include "gmock/gmock.h"

#include "common/test/UPnPProviderTestEnviroment.h"
#include "track/model/test/TrackDBTestEnviroment.h"

#include "common/inc/CommonFunctions.h"
#include "engine/inc/Codec.h"
#include "engine/inc/FIRConvolutionAddOverlapFFTW.h"
#include "engine/blackomega/inc/MPCodec.h"
#include "engine/silveromega/inc/SilverCodec.h"
#include "engine/whiteomega/inc/WhiteCodec.h"

#if defined(Q_OS_MACOS)
#include "common/inc/Bundle.h"
#endif

#include "common/inc/SBService.h"
#include "test/UnitTestEnviroment.h"

#include <QApplication>
#include <QSettings>

#include <iostream>

//-------------------------------------------------------------------------------------------

class GlobalEnviroment : public ::testing::Environment
{
	public:
		virtual ~GlobalEnviroment();
		
		virtual void SetUp();
		virtual void TearDown();
};

//-------------------------------------------------------------------------------------------

GlobalEnviroment::~GlobalEnviroment()
{}

//-------------------------------------------------------------------------------------------

void GlobalEnviroment::SetUp()
{
	omega::common::test::UPnPProviderTestEnviroment::instance();
	omega::track::model::TrackDBTestEnviroment *pTrackDBTest = omega::track::model::TrackDBTestEnviroment::instance();
    pTrackDBTest->load();
}

//-------------------------------------------------------------------------------------------

void GlobalEnviroment::TearDown()
{
	omega::track::model::TrackDBTestEnviroment *pTrackDBTest = omega::track::model::TrackDBTestEnviroment::instance();
	pTrackDBTest->unload();
	delete pTrackDBTest;
	omega::common::test::UPnPProviderTestEnviroment *pUPnPProviderTest = omega::common::test::UPnPProviderTestEnviroment::instance();
	delete pUPnPProviderTest;
}

//-------------------------------------------------------------------------------------------

/*
TEST(TrackDBTestEnviroment,buildTestDB)
{
    omega::track::model::TrackDBTestEnviroment *pTrackDBTest = omega::track::model::TrackDBTestEnviroment::instance();
    pTrackDBTest->buildTestDB("/Volumes/Iomega_HDD/TestMusicDB/track.db","/Volumes/Iomega_HDD/TestMusicDB");
    delete pTrackDBTest;
}
*/

//-------------------------------------------------------------------------------------------

bool setSpawnICSProcess(int argc, char **argv)
{
	bool spawn = true;
	
	for(int i = 1; i < argc && spawn; i++)
	{
		QString a = QString::fromUtf8(argv[i]);
		if(a.toLower().trimmed() == "--no-spawn")
		{
			spawn = false;
		}
	}
	return spawn;
}

//-------------------------------------------------------------------------------------------

int main(int argc,char **argv)
{
#if defined(Q_OS_MACOS)
	QString pluginDir;
#if defined(OMEGA_MAC_STORE)
    omega::common::Log::g_Log.print("Store Bundle Plugin\n");
    pluginDir = omega::common::Bundle::pluginDirectory();
    omega::common::Log::g_Log.print("%s\n",pluginDir.toLatin1().constData());
#else
    QFileInfo appFile(argv[0]);
	QDir d = appFile.absolutePath();
    omega::common::Log::g_Log.print("%s\n",d.absolutePath().toLatin1().constData());
#if defined(OMEGA_BUNDLE_TEST)
    omega::common::Log::g_Log.print("Bundle Plugin\n");
	d.cdUp();
    omega::common::Log::g_Log.print("%s\n",d.absolutePath().toLatin1().constData());
#endif
	d.cd("Plugins");
    omega::common::Log::g_Log.print("%s\n",d.absolutePath().toLatin1().constData());
    pluginDir = d.absolutePath();
#endif
	QApplication::setLibraryPaths(QStringList(pluginDir));
#elif defined(Q_OS_WIN)
	QFileInfo appFile(argv[0]);
	QDir d = appFile.absolutePath();
	QString pluginDir;
	d.cdUp();
	d.cd("plugins");
	pluginDir = d.absolutePath();
	QApplication::setLibraryPaths(QStringList(pluginDir));
#endif

	QString exePath(argv[0]);
	omega::test::UnitTestEnviroment *unitTestEnv = omega::test::UnitTestEnviroment::instance(exePath);
	if(unitTestEnv == NULL)
	{
		return -1;
	}

#if !defined(Q_OS_MACOS)
	omega::common::loadSharedLibrary("blueomega");
	omega::common::loadSharedLibrary("silveromega");
	omega::common::loadSharedLibrary("blackomega");
	omega::common::loadSharedLibrary("whiteomega");
	omega::common::loadSharedLibrary("redomega");
	omega::common::loadSharedLibrary("greenomega");
	omega::common::loadSharedLibrary("rtp_silveromega");
	omega::common::loadSharedLibrary("widget");
	omega::common::loadSharedLibrary("violetomega");
	omega::common::loadSharedLibrary("wavpackomega");
	omega::common::loadSharedLibrary("toneomega");
#endif

#if defined(OMEGA_MAC_STORE)
	QString settingPath = omega::common::SBService::applicationDataDirectory();
	QSettings::setPath(QSettings::IniFormat,QSettings::UserScope,settingPath);
	QSettings::setPath(QSettings::NativeFormat,QSettings::UserScope,settingPath);
		
	QCoreApplication::setOrganizationName("Stuart MacLean");
	QCoreApplication::setOrganizationDomain("www.blackomega.co.uk");
	QCoreApplication::setApplicationName("Black Omega Test");
#else
	QCoreApplication::setOrganizationName("Tiger-Eye-Test");
	QCoreApplication::setOrganizationDomain("www.blackomega.co.uk");
	QCoreApplication::setApplicationName("BlackOmega2Test");
#endif

	omega::engine::CodecInitialize::start();
	omega::engine::blackomega::MPCodecInitialize::start();
	omega::engine::silveromega::SilverCodecInitialize::start();
	omega::engine::whiteomega::WhiteCodecInitialize::start();

    ::testing::InitGoogleTest(&argc,argv);
	::testing::InitGoogleMock(&argc,argv);

	// --fft=fftw or --fft=vdsp: the default FFT library of the convolution classes.
	// An unknown or unavailable library is an error. The TARGET line reports the
	// default the tests will run with, with or without the option.
	for(int i = 1; i < argc; i++)
	{
		QString a = QString::fromUtf8(argv[i]);
		if(a.toLower().startsWith("--fft="))
		{
			QString name = a.mid(6).toLower();
			if(name == "fftw")
			{
				omega::engine::setDefaultFFTLibrary(omega::engine::e_fftLibraryFFTW);
			}
			else if(name == "vdsp")
			{
				if(!omega::engine::setDefaultFFTLibrary(omega::engine::e_fftLibraryVDSP))
				{
					std::cout << "FFT library vdsp is not available on this platform" << std::endl;
					return -1;
				}
			}
			else
			{
				std::cout << "Unknown FFT library '" << name.toStdString()
						  << "': use --fft=fftw or --fft=vdsp" << std::endl;
				return -1;
			}
		}
	}
	std::cout << "TARGET fft=" << omega::engine::fftLibraryName(omega::engine::defaultFFTLibrary()) << std::endl;

	::testing::AddGlobalTestEnvironment(new GlobalEnviroment);
	
	omega::track::model::TrackDBTestEnviroment *pTrackDBTest = omega::track::model::TrackDBTestEnviroment::instance();
	pTrackDBTest->setExecPath(QString::fromUtf8(argv[0]));
	pTrackDBTest->setSpawnICSProcess(setSpawnICSProcess(argc, argv));
	
	return RUN_ALL_TESTS();
}
