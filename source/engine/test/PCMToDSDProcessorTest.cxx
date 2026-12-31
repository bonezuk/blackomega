#include "gtest/gtest.h"

#include "common/inc/Random.h"
#include "engine/inc/Codec.h"
#include "engine/inc/PCMToDSDProcessor.h"
#include "engine/inc/PCMToDSDTrellis.h"
#include "track/model/test/TrackDBTestEnviroment.h"

using namespace omega;

//-------------------------------------------------------------------------------------------

TEST(PCM2DSDProcessor, runProcessorDSD64)
{
    const double c_tolerance = 0.0000001;
	track::model::TrackDBTestEnviroment *testEnv = track::model::TrackDBTestEnviroment::instance();
	QString sourceFileName = common::DiskOps::mergeName(testEnv->getDBDirectory(), "kiss2sec_org.wav");

    ASSERT_TRUE(common::DiskOps::exist(sourceFileName));
	
	engine::Codec *codec = engine::Codec::get(sourceFileName);
    ASSERT_TRUE(codec != NULL);
	ASSERT_TRUE(codec->init());
    ASSERT_EQ(codec->frequency(), 44100);

    // DSD1 -> 2048, 4096 (DSD2), 8192 (DSD4), 16384 (DSD8), 32768 (DSD16), 65536 (DSD32), 131072 (DSD64)
    // 131072 / 8 = 16384 DSD bytes
    // 16384 / 8 = 2048 PCM output samples.
    const int c_inputBlockSize = 2048;
    const int c_outputBlockSize = 2048;
    engine::PCMToDSDProcessor processor;
    ASSERT_TRUE(processor.init(engine::e_SampleDSD8LSB, codec->frequency(), 64, codec->noChannels()));

    engine::RData inputData(c_inputBlockSize, codec->noChannels(), codec->noChannels());
    engine::RData outputData(c_outputBlockSize, codec->noChannels(), codec->noChannels());

    common::TimeStamp endTs;
    const double c_outputPCMFrequency = 44100.0;
    int noOutputPCMSamples = 0;
    bool loop = true, isMore = true;
    while(loop)
    {
        while(outputData.rLength() > 0 && isMore)
        {
            if(processor.available() < outputData.rLength())
            {
                isMore = codec->next(inputData);
                processor.push(inputData);
                inputData.reset();
                if(!isMore)
                {
                    ASSERT_FALSE(processor.isFinalised());
                    processor.finalise();
                    ASSERT_TRUE(processor.isFinalised());
                    endTs = inputData.part(0).end();
                }
            }
            else
            {
                processor.pull(outputData);
                EXPECT_EQ(outputData.noParts(), 1);
                engine::RData::Part& p = outputData.part(0);
                EXPECT_EQ(p.length(), c_outputBlockSize);
                double tS = static_cast<double>(noOutputPCMSamples) / c_outputPCMFrequency;
                double tE = static_cast<double>(noOutputPCMSamples + c_outputBlockSize) / c_outputPCMFrequency;
                EXPECT_NEAR(static_cast<double>(p.start()), tS, c_tolerance);
                EXPECT_NEAR(static_cast<double>(p.end()), tE, c_tolerance);
                EXPECT_NEAR(static_cast<double>(outputData.start()), tS, c_tolerance);
                EXPECT_NEAR(static_cast<double>(outputData.end()), tE, c_tolerance);
                noOutputPCMSamples += c_outputBlockSize;
            }
        }
        if(outputData.rLength() > 0)
        {
            if(processor.available() > 0)
            {
                processor.pull(outputData);
                EXPECT_EQ(outputData.noParts(), 1);
                engine::RData::Part& p = outputData.part(0);
                double tS = static_cast<double>(noOutputPCMSamples) / c_outputPCMFrequency;
                double tE = static_cast<double>(noOutputPCMSamples + p.length()) / c_outputPCMFrequency;
                EXPECT_NEAR(static_cast<double>(p.start()), tS, c_tolerance);
                EXPECT_NEAR(static_cast<double>(p.end()), tE, c_tolerance);
                EXPECT_NEAR(static_cast<double>(outputData.start()), tS, c_tolerance);
                EXPECT_NEAR(static_cast<double>(outputData.end()), tE, c_tolerance);
                noOutputPCMSamples += p.length();
            }
            else
            {
                loop = false;
            }
        }
        outputData.reset();
    }

    delete codec;
}

//-------------------------------------------------------------------------------------------

void testPopulateInputPCM2DSDProcessorPartStream(bool isGaps, engine::RData& inA, engine::RData& inB, engine::RData& inC, engine::RData& inD)
{
    const double c_infrequency = 44100.0;
	common::Random *rand = common::Random::instance();
	rand->seed(0);

    sample_t *xA = inA.data();
    sample_t *xB = inB.data();
    sample_t *xC = inC.data();
    sample_t *xD = inD.data();
    for(int idx = 0; idx < 3072 * 2; idx++)
    {
        xA[idx] = rand->randomReal1();
        xB[idx] = rand->randomReal1();
        xC[idx] = rand->randomReal1();
        xD[idx] = rand->randomReal1();
    }

    double tS;
    int amount = 0;
    {
        tS = static_cast<double>(amount) / c_infrequency;
        inA.start() = tS;
        engine::RData::Part& inA1 = inA.nextPart();
        inA1.length() = 1536;
        inA1.start() = tS;
        amount += 1536;
        tS = static_cast<double>(amount) / c_infrequency;
        inA1.end() = tS;
        inA1.done() = true;
        if(isGaps)
        {
            amount += 10;
            tS = static_cast<double>(amount) / c_infrequency;
        }
        engine::RData::Part& inA2 = inA.nextPart();
        inA2.length() = 1536;
        inA2.start() = tS;
        amount += 1536;
        tS = static_cast<double>(amount) / c_infrequency;
        inA2.end() = tS;
        inA2.done() = true;
        inA.end() = tS;
        ASSERT_EQ(inA.rLength(), 0);
    }
    {
        inB.start() = tS;
        engine::RData::Part& inB1 = inB.nextPart();
        inB1.length() = 512;
        inB1.start() = tS;
        amount += 512;
        tS = static_cast<double>(amount) / c_infrequency;
        inB1.end() = tS;
        inB1.done() = true;
        if(isGaps)
        {
            amount += 10;
            tS = static_cast<double>(amount) / c_infrequency;
        }
        engine::RData::Part& inB2 = inB.nextPart();
        inB2.length() = 1024;
        inB2.start() = tS;
        amount += 1024;
        tS = static_cast<double>(amount) / c_infrequency;
        inB2.end() = tS;
        inB2.done() = true;
        if(isGaps)
        {
            amount += 10;
            tS = static_cast<double>(amount) / c_infrequency;
        }
        engine::RData::Part& inB3 = inB.nextPart();
        inB3.length() = 1024;
        inB3.start() = tS;
        amount += 1024;
        tS = static_cast<double>(amount) / c_infrequency;
        inB3.end() = tS;
        inB3.done() = true;
        if(isGaps)
        {
            amount += 10;
            tS = static_cast<double>(amount) / c_infrequency;
        }
        engine::RData::Part& inB4 = inB.nextPart();
        inB4.length() = 512;
        inB4.start() = tS;
        amount += 512;
        tS = static_cast<double>(amount) / c_infrequency;
        inB4.end() = tS;
        inB4.done() = true;
        inB.end() = tS;
        ASSERT_EQ(inB.rLength(), 0);
    }
    {
        inC.start() = tS;
        engine::RData::Part& inC1 = inC.nextPart();
        inC1.length() = 2048;
        inC1.start() = tS;
        amount += 2048;
        tS = static_cast<double>(amount) / c_infrequency;
        inC1.end() = tS;
        inC1.done() = true;
        if(isGaps)
        {
            amount += 10;
            tS = static_cast<double>(amount) / c_infrequency;
        }
        engine::RData::Part& inC2 = inC.nextPart();
        inC2.length() = 512;
        inC2.start() = tS;
        amount += 512;
        tS = static_cast<double>(amount) / c_infrequency;
        inC2.end() = tS;
        inC2.done() = true;
        if(isGaps)
        {
            amount += 10;
            tS = static_cast<double>(amount) / c_infrequency;
        }
        engine::RData::Part& inC3 = inC.nextPart();
        inC3.length() = 512;
        inC3.start() = tS;
        amount += 512;
        tS = static_cast<double>(amount) / c_infrequency;
        inC3.end() = tS;
        inC3.done() = true;
        inC.end() = tS;
        ASSERT_EQ(inC.rLength(), 0);
    }
    {
        inD.start() = tS;
        engine::RData::Part& inD1 = inD.nextPart();
        inD1.length() = 1024;
        inD1.start() = tS;
        amount += 1024;
        tS = static_cast<double>(amount) / c_infrequency;
        inD1.end() = tS;
        inD1.done() = true;
        if(isGaps)
        {
            amount += 10;
            tS = static_cast<double>(amount) / c_infrequency;
        }
        engine::RData::Part& inD2 = inD.nextPart();
        inD2.length() = 1024;
        inD2.start() = tS;
        amount += 1024;
        tS = static_cast<double>(amount) / c_infrequency;
        inD2.end() = tS;
        inD2.done() = true;
        if(isGaps)
        {
            amount += 10;
            tS = static_cast<double>(amount) / c_infrequency;
        }
        engine::RData::Part& inD3 = inD.nextPart();
        inD3.length() = 1024;
        inD3.start() = tS;
        amount += 1024;
        tS = static_cast<double>(amount) / c_infrequency;
        inD3.end() = tS;
        inD3.done() = true;
        inD.end() = tS;
        ASSERT_EQ(inD.rLength(), 0);
    }
}

//-------------------------------------------------------------------------------------------

TEST(PCM2DSDProcessor, partHandlingNoGapsDSD256)
{
    const tfloat64 c_TOLERANCE = 0.00000001;
    const double c_infrequency = 44100.0;

    engine::RData inA(3072, 2, 2);
    engine::RData inB(3072, 2, 2);
    engine::RData inC(3072, 2, 2);
    engine::RData inD(3072, 2, 2);
    testPopulateInputPCM2DSDProcessorPartStream(false, inA, inB, inC, inD);

    engine::PCMToDSDProcessor processor;
    ASSERT_TRUE(processor.init(engine::e_SampleDSD8LSB, 44100, 256, 2));
    processor.push(inA);
    processor.push(inB);
    processor.push(inC);
    processor.push(inD);
    processor.finalise();
    ASSERT_EQ(processor.available(), 49152);

    double tS;

    engine::RData outA(8192, 2, 2);
    processor.pull(outA);
    ASSERT_EQ(outA.rLength(), 0);
    ASSERT_EQ(outA.noParts(), 1);
    engine::RData::Part& outA1 = outA.part(0);
    ASSERT_EQ(outA1.length(), 8192);
    ASSERT_TRUE(outA1.done());
    tS = 0.0 / (c_infrequency * 4);
    ASSERT_NEAR(static_cast<double>(outA.start()), tS, c_TOLERANCE);
    ASSERT_NEAR(static_cast<double>(outA1.start()), tS, c_TOLERANCE);
    tS = 8192.0 / (c_infrequency * 4);
    ASSERT_NEAR(static_cast<double>(outA.end()), tS, c_TOLERANCE);
    ASSERT_NEAR(static_cast<double>(outA1.end()), tS, c_TOLERANCE);

    engine::RData outB(8192, 2, 2);
    processor.pull(outB);
    ASSERT_EQ(outB.rLength(), 0);
    ASSERT_EQ(outB.noParts(), 1);
    engine::RData::Part& outB1 = outB.part(0);
    ASSERT_EQ(outB1.length(), 8192);
    ASSERT_TRUE(outB1.done());
    tS = 8192.0 / (c_infrequency * 4);
    ASSERT_NEAR(static_cast<double>(outB.start()), tS, c_TOLERANCE);
    ASSERT_NEAR(static_cast<double>(outB1.start()), tS, c_TOLERANCE);
    tS = 16384.0 / (c_infrequency * 4);
    ASSERT_NEAR(static_cast<double>(outB.end()), tS, c_TOLERANCE);
    ASSERT_NEAR(static_cast<double>(outB1.end()), tS, c_TOLERANCE);
    
    engine::RData outC(8192, 2, 2);
    processor.pull(outC);
    ASSERT_EQ(outC.rLength(), 0);
    ASSERT_EQ(outC.noParts(), 1);
    engine::RData::Part& outC1 = outC.part(0);
    ASSERT_EQ(outC1.length(), 8192);
    ASSERT_TRUE(outC1.done());
    tS = 16384.0 / (c_infrequency * 4);
    ASSERT_NEAR(static_cast<double>(outC.start()), tS, c_TOLERANCE);
    ASSERT_NEAR(static_cast<double>(outC1.start()), tS, c_TOLERANCE);
    tS = 24576.0 / (c_infrequency * 4);
    ASSERT_NEAR(static_cast<double>(outC.end()), tS, c_TOLERANCE);
    ASSERT_NEAR(static_cast<double>(outC1.end()), tS, c_TOLERANCE);

    engine::RData outD(8192, 2, 2);
    processor.pull(outD);
    ASSERT_EQ(outD.rLength(), 0);
    ASSERT_EQ(outD.noParts(), 1);
    engine::RData::Part& outD1 = outD.part(0);
    ASSERT_EQ(outD1.length(), 8192);
    ASSERT_TRUE(outD1.done());
    tS = 24576.0 / (c_infrequency * 4);
    ASSERT_NEAR(static_cast<double>(outD.start()), tS, c_TOLERANCE);
    ASSERT_NEAR(static_cast<double>(outD1.start()), tS, c_TOLERANCE);
    tS = 32768.0 / (c_infrequency * 4);
    ASSERT_NEAR(static_cast<double>(outD.end()), tS, c_TOLERANCE);
    ASSERT_NEAR(static_cast<double>(outD1.end()), tS, c_TOLERANCE);

    engine::RData outE(8192, 2, 2);
    processor.pull(outE);
    ASSERT_EQ(outE.rLength(), 0);
    ASSERT_EQ(outE.noParts(), 1);
    engine::RData::Part& outE1 = outE.part(0);
    ASSERT_EQ(outE1.length(), 8192);
    ASSERT_TRUE(outE1.done());
    tS = 32768.0 / (c_infrequency * 4);
    ASSERT_NEAR(static_cast<double>(outE.start()), tS, c_TOLERANCE);
    ASSERT_NEAR(static_cast<double>(outE1.start()), tS, c_TOLERANCE);
    tS = 40960.0 / (c_infrequency * 4);
    ASSERT_NEAR(static_cast<double>(outE.end()), tS, c_TOLERANCE);
    ASSERT_NEAR(static_cast<double>(outE1.end()), tS, c_TOLERANCE);

    engine::RData outF(8192, 2, 2);
    processor.pull(outF);
    ASSERT_EQ(outF.rLength(), 0);
    ASSERT_EQ(outF.noParts(), 1);
    engine::RData::Part& outF1 = outF.part(0);
    ASSERT_EQ(outF1.length(), 8192);
    ASSERT_TRUE(outF1.done());
    tS = 40960.0 / (c_infrequency * 4);
    ASSERT_NEAR(static_cast<double>(outF.start()), tS, c_TOLERANCE);
    ASSERT_NEAR(static_cast<double>(outF1.start()), tS, c_TOLERANCE);
    tS = 49152.0 / (c_infrequency * 4);
    ASSERT_NEAR(static_cast<double>(outF.end()), tS, c_TOLERANCE);
    ASSERT_NEAR(static_cast<double>(outF1.end()), tS, c_TOLERANCE);
}

//-------------------------------------------------------------------------------------------

TEST(PCM2DSDProcessor, partHandlingGapsDSD256)
{
	const tfloat64 c_TOLERANCE = 0.00000001;
    const double c_infrequency = 44100.0;

    engine::RData inA(3072, 2, 2);
    engine::RData inB(3072, 2, 2);
    engine::RData inC(3072, 2, 2);
    engine::RData inD(3072, 2, 2);
    testPopulateInputPCM2DSDProcessorPartStream(true, inA, inB, inC, inD);
    
    engine::PCMToDSDProcessor processor;
    ASSERT_TRUE(processor.init(engine::e_SampleDSD8LSB, 44100, 256, 2));
    processor.push(inA);
    processor.push(inB);
    processor.push(inC);
    processor.push(inD);
    processor.finalise();
    ASSERT_EQ(processor.available(), 49152);

    const int c_gapLength = 10 * 4;
    int amount = 0;
    double tS;

    engine::RData outA(8192, 2, 2);
    processor.pull(outA);
    ASSERT_EQ(outA.rLength(), 0);
    ASSERT_EQ(outA.noParts(), 2);
    engine::RData::Part& outA1 = outA.part(0);
    ASSERT_EQ(outA1.length(), 6144);
    ASSERT_TRUE(outA1.done());
    tS = static_cast<double>(amount) / (c_infrequency * 4);
    ASSERT_NEAR(static_cast<double>(outA.start()), tS, c_TOLERANCE);
    ASSERT_NEAR(static_cast<double>(outA1.start()), tS, c_TOLERANCE);
    amount += 6144;
    tS = static_cast<double>(amount) / (c_infrequency * 4);
    ASSERT_NEAR(static_cast<double>(outA1.end()), tS, c_TOLERANCE);
    engine::RData::Part& outA2 = outA.part(1);
    ASSERT_EQ(outA2.length(), 2048);
    ASSERT_TRUE(outA2.done());
    amount += c_gapLength;
    tS = static_cast<double>(amount) / (c_infrequency * 4);
    ASSERT_NEAR(static_cast<double>(outA2.start()), tS, c_TOLERANCE);
    amount += 2048;
    tS = static_cast<double>(amount) / (c_infrequency * 4);
    ASSERT_NEAR(static_cast<double>(outA2.end()), tS, c_TOLERANCE);
    ASSERT_NEAR(static_cast<double>(outA.end()), tS, c_TOLERANCE);
    
    engine::RData outB(8192, 2, 2);
    processor.pull(outB);
    ASSERT_EQ(outB.rLength(), 0);
    ASSERT_EQ(outB.noParts(), 2);
    engine::RData::Part& outB1 = outB.part(0);
    ASSERT_EQ(outB1.length(), 6144);
    ASSERT_TRUE(outB1.done());
    tS = static_cast<double>(amount) / (c_infrequency * 4);
    ASSERT_NEAR(static_cast<double>(outB.start()), tS, c_TOLERANCE);
    ASSERT_NEAR(static_cast<double>(outB1.start()), tS, c_TOLERANCE);
    amount += 6144;
    tS = static_cast<double>(amount) / (c_infrequency * 4);
    ASSERT_NEAR(static_cast<double>(outB1.end()), tS, c_TOLERANCE);
    engine::RData::Part& outB2 = outB.part(1);
    ASSERT_EQ(outB2.length(), 2048);
    ASSERT_TRUE(outB2.done());
    amount += c_gapLength;
    tS = static_cast<double>(amount) / (c_infrequency * 4);
    ASSERT_NEAR(static_cast<double>(outB2.start()), tS, c_TOLERANCE);
    amount += 2048;
    tS = static_cast<double>(amount) / (c_infrequency * 4);
    ASSERT_NEAR(static_cast<double>(outB2.end()), tS, c_TOLERANCE);
    ASSERT_NEAR(static_cast<double>(outB.end()), tS, c_TOLERANCE);

    engine::RData outC(8192, 2, 2);
    processor.pull(outC);
    ASSERT_EQ(outC.rLength(), 0);
    ASSERT_EQ(outC.noParts(), 3);
    engine::RData::Part& outC1 = outC.part(0);
    ASSERT_EQ(outC1.length(), 2048);
    ASSERT_TRUE(outC1.done());
    tS = static_cast<double>(amount) / (c_infrequency * 4);
    ASSERT_NEAR(static_cast<double>(outC.start()), tS, c_TOLERANCE);
    ASSERT_NEAR(static_cast<double>(outC1.start()), tS, c_TOLERANCE);
    amount += 2048;
    tS = static_cast<double>(amount) / (c_infrequency * 4);
    ASSERT_NEAR(static_cast<double>(outC1.end()), tS, c_TOLERANCE);
    engine::RData::Part& outC2 = outC.part(1);
    ASSERT_EQ(outC2.length(), 4096);
    ASSERT_TRUE(outC2.done());
    amount += c_gapLength;
    tS = static_cast<double>(amount) / (c_infrequency * 4);
    ASSERT_NEAR(static_cast<double>(outC2.start()), tS, c_TOLERANCE);
    amount += 4096;
    tS = static_cast<double>(amount) / (c_infrequency * 4);
    ASSERT_NEAR(static_cast<double>(outC2.end()), tS, c_TOLERANCE);
    engine::RData::Part& outC3 = outC.part(2);
    ASSERT_EQ(outC3.length(), 2048);
    ASSERT_TRUE(outC3.done());
    amount += c_gapLength;
    tS = static_cast<double>(amount) / (c_infrequency * 4);
    ASSERT_NEAR(static_cast<double>(outC3.start()), tS, c_TOLERANCE);
    amount += 2048;
    tS = static_cast<double>(amount) / (c_infrequency * 4);
    ASSERT_NEAR(static_cast<double>(outC3.end()), tS, c_TOLERANCE);
    ASSERT_NEAR(static_cast<double>(outC.end()), tS, c_TOLERANCE);

    engine::RData outD(8192, 2, 2);
    processor.pull(outD);
    ASSERT_EQ(outD.rLength(), 0);
    ASSERT_EQ(outD.noParts(), 1);
    engine::RData::Part& outD1 = outD.part(0);
    ASSERT_EQ(outD1.length(), 8192);
    ASSERT_TRUE(outD1.done());
    tS = static_cast<double>(amount) / (c_infrequency * 4);
    ASSERT_NEAR(static_cast<double>(outD.start()), tS, c_TOLERANCE);
    ASSERT_NEAR(static_cast<double>(outD1.start()), tS, c_TOLERANCE);
    amount += 8192;
    tS = static_cast<double>(amount) / (c_infrequency * 4);
    ASSERT_NEAR(static_cast<double>(outD1.end()), tS, c_TOLERANCE);
    ASSERT_NEAR(static_cast<double>(outD.end()), tS, c_TOLERANCE);

    engine::RData outE(8192, 2, 2);
    processor.pull(outE);
    ASSERT_EQ(outE.rLength(), 0);
    ASSERT_EQ(outE.noParts(), 2);
    engine::RData::Part& outE1 = outE.part(0);
    ASSERT_EQ(outE1.length(), 2048);
    ASSERT_TRUE(outE1.done());
	amount += c_gapLength;
    tS = static_cast<double>(amount) / (c_infrequency * 4);
    ASSERT_NEAR(static_cast<double>(outE.start()), tS, c_TOLERANCE);
    ASSERT_NEAR(static_cast<double>(outE1.start()), tS, c_TOLERANCE);
    amount += 2048;
    tS = static_cast<double>(amount) / (c_infrequency * 4);
    ASSERT_NEAR(static_cast<double>(outE1.end()), tS, c_TOLERANCE);
    engine::RData::Part& outE2 = outE.part(1);
    ASSERT_EQ(outE2.length(), 6144);
    ASSERT_TRUE(outE2.done());
    amount += c_gapLength;
    tS = static_cast<double>(amount) / (c_infrequency * 4);
    ASSERT_NEAR(static_cast<double>(outE2.start()), tS, c_TOLERANCE);
    amount += 6144;
    tS = static_cast<double>(amount) / (c_infrequency * 4);
    ASSERT_NEAR(static_cast<double>(outE2.end()), tS, c_TOLERANCE);
    ASSERT_NEAR(static_cast<double>(outE.end()), tS, c_TOLERANCE);

    engine::RData outF(8192, 2, 2);
    processor.pull(outF);
    ASSERT_EQ(outF.rLength(), 0);
    ASSERT_EQ(outF.noParts(), 2);
    engine::RData::Part& outF1 = outF.part(0);
    ASSERT_EQ(outF1.length(), 4096);
    ASSERT_TRUE(outF1.done());
    amount += c_gapLength;
    tS = static_cast<double>(amount) / (c_infrequency * 4);
    ASSERT_NEAR(static_cast<double>(outF.start()), tS, c_TOLERANCE);
    ASSERT_NEAR(static_cast<double>(outF1.start()), tS, c_TOLERANCE);
    amount += 4096;
    tS = static_cast<double>(amount) / (c_infrequency * 4);
    ASSERT_NEAR(static_cast<double>(outF1.end()), tS, c_TOLERANCE);
    engine::RData::Part& outF2 = outF.part(1);
    ASSERT_EQ(outF2.length(), 4096);
    ASSERT_TRUE(outF2.done());
    amount += c_gapLength;
    tS = static_cast<double>(amount) / (c_infrequency * 4);
    ASSERT_NEAR(static_cast<double>(outF2.start()), tS, c_TOLERANCE);
    amount += 4096;
    tS = static_cast<double>(amount) / (c_infrequency * 4);
    ASSERT_NEAR(static_cast<double>(outF2.end()), tS, c_TOLERANCE);
    ASSERT_NEAR(static_cast<double>(outF.end()), tS, c_TOLERANCE);
}

//-------------------------------------------------------------------------------------------

//-------------------------------------------------------------------------------------------
// A 192kHz source at DSD64: the processor is driven as the audio output drives it, with
// 2048 frame items in and out. Every output part must follow on from the last in time, and
// the bytes pulled must be the trellis stream of the file with nothing dropped, repeated or
// shifted. The output frame rate is the DSD rate over 64 (one frame carries 64 bits), so
// 48000 frames per second at 3.072MHz: each 192kHz input sample gives a quarter of a frame.
//-------------------------------------------------------------------------------------------

TEST(PCM2DSDProcessor, runProcessorDSD64_192kHz_ContinuousParts)
{
    // The user decided 2026-12-31 to skip it; the source file is missing on this machine and
    // the user will fix the test after this task.
    GTEST_SKIP() << "Music file missing on this machine; the user will fix this test";
    // Under half an output frame at 48000 frames a second.
    const double c_tolerance = 0.00001;
    QString sourceFileName = "D:\\Development\\Temp\\dsd\\chopin1.wav";
    ASSERT_TRUE(common::DiskOps::exist(sourceFileName));

    engine::Codec *codec = engine::Codec::get(sourceFileName);
    ASSERT_TRUE(codec != NULL);
    ASSERT_TRUE(codec->init());
    ASSERT_EQ(codec->frequency(), 192000);
    ASSERT_EQ(codec->noChannels(), 2);

    const int c_itemSize = 2048;
    const int c_dsdTimes = 64;
    const int c_noChannels = 2;
    engine::PCMToDSDProcessor processor;
    ASSERT_TRUE(processor.init(engine::e_SampleDSD8LSB, codec->frequency(), c_dsdTimes, c_noChannels));
    ASSERT_EQ(processor.outputFrequency(), 48000 * c_dsdTimes);
    const double c_outputFrameRate = static_cast<double>(processor.outputFrequency()) / 64.0;

    engine::RData inputData(c_itemSize, c_noChannels, c_noChannels);
    engine::RData outputData(c_itemSize, c_noChannels, c_noChannels);

    // Channel 0 bytes of everything pulled, in order, and the time each part claims.
    struct PartTime { int frame; int length; double start; double end; };
    std::vector<uint8_t> procStream;
    std::vector<PartTime> partTimes;
    int noOutputFrames = 0;
    int noParts = 0, noNextParts = 0, noShortItems = 0;
    bool loop = true, isMore = true;
    while(loop)
    {
        while(outputData.rLength() > 0 && isMore)
        {
            if(processor.available() < outputData.rLength())
            {
                isMore = codec->next(inputData);
                processor.push(inputData);
                inputData.reset();
                if(!isMore)
                {
                    processor.finalise();
                }
            }
            else
            {
                processor.pull(outputData);
            }
        }
        if(outputData.rLength() > 0 && processor.available() > 0)
        {
            processor.pull(outputData);
        }
        if(outputData.noParts() <= 0)
        {
            loop = false;
        }
        for(int idx = 0; idx < outputData.noParts(); idx++)
        {
            const engine::RData::Part& p = outputData.partConst(idx);
            PartTime pt;
            pt.frame = noOutputFrames;
            pt.length = p.lengthConst();
            pt.start = static_cast<double>(p.startConst());
            pt.end = static_cast<double>(p.endConst());
            partTimes.push_back(pt);
            if(p.isNext())
            {
                noNextParts++;
            }
            const uint8_t *x = reinterpret_cast<const uint8_t *>(outputData.partDataConst(idx));
            for(int i = 0; i < p.lengthConst(); i++)
            {
                for(int j = 0; j < sizeof(sample_t); j++)
                {
                    procStream.push_back(x[(i * c_noChannels) * sizeof(sample_t) + j]);
                }
            }
            noOutputFrames += p.lengthConst();
            noParts++;
        }
        if(outputData.noParts() > 0 && outputData.rLength() > 0)
        {
            noShortItems++;
        }
        outputData.reset();
    }
    fprintf(stdout, "processor: %d frames in %d parts (%d flagged next, %d short items)\n", noOutputFrames, noParts, noNextParts, noShortItems);
    EXPECT_EQ(noNextParts, 0);

    // Each part must span the frames it holds, at the output frame rate, on from the last.
    // The last part is the flush of the trellis after finalise, padding whose time is not
    // the stream's, so it is left out.
    double maxTimeError = 0.0;
    for(size_t i = 0; i + 1 < partTimes.size(); i++)
    {
        const PartTime& pt = partTimes[i];
        double tS = static_cast<double>(pt.frame) / c_outputFrameRate;
        double tE = static_cast<double>(pt.frame + pt.length) / c_outputFrameRate;
        double eS = fabs(pt.start - tS);
        double eE = fabs(pt.end - tE);
        maxTimeError = (eS > maxTimeError) ? eS : maxTimeError;
        maxTimeError = (eE > maxTimeError) ? eE : maxTimeError;
        if(eS > c_tolerance || eE > c_tolerance)
        {
            ADD_FAILURE() << "part " << i << " at frame " << pt.frame << " starts " << pt.start << " (expected " << tS
                << ") ends " << pt.end << " (expected " << tE << ")";
        }
    }
    fprintf(stdout, "processor: max part time error %.3g s\n", maxTimeError);

    // The same file straight through a trellis, channel 0.
    common::TimeStamp startTs(0.0);
    ASSERT_TRUE(codec->seek(startTs));
    engine::PCMToDSDTrellis trellis;
    ASSERT_TRUE(trellis.initInterleaved(codec->frequency(), c_dsdTimes, engine::e_SampleDSD8LSB, 0, c_noChannels));
    std::vector<uint8_t> directStream;
    std::vector<uint8_t> pullBuffer;
    auto pullAll = [&]()
    {
        int avail = trellis.available() / sizeof(sample_t);
        if(avail > 0)
        {
            pullBuffer.resize(static_cast<size_t>(avail) * c_noChannels * sizeof(sample_t));
            int got = trellis.pullInterleaved(reinterpret_cast<sample_t *>(pullBuffer.data()), avail);
            for(int i = 0; i < got; i++)
            {
                for(int j = 0; j < sizeof(sample_t); j++)
                {
                    directStream.push_back(pullBuffer[(i * c_noChannels) * sizeof(sample_t) + j]);
                }
            }
        }
    };
    engine::RData data(trellis.noInputSamples(), c_noChannels, c_noChannels);
    loop = true;
    while(loop)
    {
        loop = codec->next(data);
        for(int idx = 0; idx < data.noParts(); idx++)
        {
            trellis.push(data.partData(idx), data.part(idx).length());
        }
        data.reset();
        pullAll();
    }
    trellis.finalise();
    pullAll();
    fprintf(stdout, "direct: %d frames\n", static_cast<int>(directStream.size() / sizeof(sample_t)));

    // The processor drops its first delay frames (its private delayNoSamples: 1024 * 64 bits
    // as 8 byte frames), then the two streams must be the same bytes up to the flush: the
    // processor pads the end with a block of zero input, the trellis pads its last block, so
    // the last few frames are not the same conversion.
    const int delayFrames = ((1024 * c_dsdTimes) >> 3) / 8;
    const size_t delayBytes = static_cast<size_t>(delayFrames) * sizeof(sample_t);
    const size_t flushBytes = 64 * sizeof(sample_t);
    ASSERT_GT(directStream.size(), delayBytes + flushBytes);
    size_t compareLen = directStream.size() - delayBytes - flushBytes;
    if(procStream.size() < compareLen)
    {
        compareLen = procStream.size();
    }
    size_t firstDiff = compareLen;
    for(size_t i = 0; i < compareLen; i++)
    {
        if(procStream[i] != directStream[i + delayBytes])
        {
            firstDiff = i;
            break;
        }
    }
    fprintf(stdout, "compare: processor %d bytes, direct %d bytes less delay %d, first difference at %s\n",
        static_cast<int>(procStream.size()), static_cast<int>(directStream.size()), static_cast<int>(delayBytes),
        (firstDiff < compareLen) ? QString::number(static_cast<qulonglong>(firstDiff)).toUtf8().constData() : "none");
    EXPECT_EQ(firstDiff, compareLen);
    EXPECT_EQ(procStream.size() + delayBytes, directStream.size());

    delete codec;
}

//-------------------------------------------------------------------------------------------
// The same with audio made here, so that it runs everywhere: both channels, at the rates that the
// player uses, against a converter each. The passes that are full in both must be the same bytes.
//-------------------------------------------------------------------------------------------

static void testProcessorStream(int frequency, int dsdTimes, double seconds)
{
	const int c_itemSize = 2048;
	const int c_noChannels = 2;
	const int noSamples = static_cast<int>(seconds * frequency);
	std::vector<sample_t> x(static_cast<size_t>(noSamples) * c_noChannels);
	for(int i = 0; i < noSamples; i++)
	{
		for(int ch = 0; ch < c_noChannels; ch++)
		{
			x[(static_cast<size_t>(i) * c_noChannels) + ch] = 0.5 * sin(6.283185307179586 * (1000.0 + (500.0 * ch)) * i / frequency);
		}
	}

	std::vector<uint8_t> streams[2];
	// The processor's scope ends before the direct trellises below: its destructor
	// frees the converters, and this 8 GB card cannot hold the processor's two
	// DSD512 CUDA converters plus one.
	{
		engine::PCMToDSDProcessor processor;
		ASSERT_TRUE(processor.init(engine::e_SampleDSD8MSB, frequency, dsdTimes, c_noChannels));
		const double frameRate = static_cast<double>(processor.outputFrequency()) / 64.0;
		engine::RData outputData(c_itemSize, c_noChannels, c_noChannels);
		int64_t noFrames = 0, lastPartFrames = 0;
		double maxTimeError = 0.0, lastPartError = 0.0;
		int pos = 0;
		while(true)
		{
			while(!processor.isFinalised() && processor.available() < c_itemSize)
			{
				if(pos < noSamples)
				{
					const int n = (std::min)(c_itemSize, noSamples - pos);
					engine::RData inputData(c_itemSize, c_noChannels, c_noChannels);
					inputData.start() = static_cast<double>(pos) / frequency;
					engine::RData::Part& part = inputData.nextPart();
					memcpy(inputData.partData(0), &x[static_cast<size_t>(pos) * c_noChannels], static_cast<size_t>(n) * c_noChannels * sizeof(sample_t));
					part.length() = n;
					part.start() = static_cast<double>(pos) / frequency;
					pos += n;
					part.end() = static_cast<double>(pos) / frequency;
					part.done() = true;
					inputData.end() = static_cast<double>(pos) / frequency;
					processor.push(inputData);
				}
				else
				{
					processor.finalise();
				}
			}
			if(processor.available() <= 0)
			{
				break;
			}
			outputData.reset();
			processor.pull(outputData);
			ASSERT_GT(outputData.noParts(), 0);
			for(int idx = 0; idx < outputData.noParts(); idx++)
			{
				const engine::RData::Part& p = outputData.partConst(idx);
				// As in the test above, the time of the last part is left out: from 96 kHz up the
				// processor adds a part of padding after the end.
				maxTimeError = (std::max)(maxTimeError, lastPartError);
				lastPartError = fabs(static_cast<double>(p.startConst()) - (static_cast<double>(noFrames) / frameRate));
				lastPartFrames = p.lengthConst();
				const uint8_t *b = reinterpret_cast<const uint8_t *>(outputData.partDataConst(idx));
				for(int i = 0; i < p.lengthConst(); i++)
				{
					for(int ch = 0; ch < c_noChannels; ch++)
					{
						const uint8_t *f = &b[((static_cast<size_t>(i) * c_noChannels) + ch) * sizeof(sample_t)];
						streams[ch].insert(streams[ch].end(), f, f + sizeof(sample_t));
					}
				}
				noFrames += p.lengthConst();
			}
		}
		printf("processor %d Hz to DSD%d: %.2f s out for %.2f s in, times within %.3g s\n", frequency, dsdTimes,
			static_cast<double>(noFrames) / frameRate, seconds, maxTimeError);
		const int64_t expectedFrames = static_cast<int64_t>(floor((seconds * frameRate) + 0.5));
		EXPECT_GE(noFrames, expectedFrames);
		EXPECT_LE(noFrames - expectedFrames, lastPartFrames);
		EXPECT_LE(noFrames - expectedFrames, c_itemSize);
		EXPECT_LT(maxTimeError, 0.5 / frameRate);

	}

	for(int ch = 0; ch < c_noChannels; ch++)
	{
		engine::PCMToDSDTrellis direct;
		ASSERT_TRUE(direct.initInterleaved(frequency, dsdTimes, engine::e_SampleDSD8MSB, ch, c_noChannels));
		direct.push(x.data(), noSamples);
		direct.finalise();
		const int avail = direct.available() / static_cast<int>(sizeof(sample_t));
		std::vector<sample_t> out(static_cast<size_t>(avail) * c_noChannels);
		ASSERT_EQ(direct.pullInterleaved(out.data(), avail), avail);

		const size_t passBytes = static_cast<size_t>(direct.numberOfBlocks()) * (direct.outputSamplersPerBlock() / 8);
		const size_t fullBytes = ((static_cast<size_t>(noSamples) / direct.inputRequired())) * passBytes;
		// The processor leaves out the delay of the filters: 1024 * dsdTimes bits.
		const size_t delay = (static_cast<size_t>(1024) * dsdTimes) / 8;
		ASSERT_GE(fullBytes, 2 * passBytes);
		ASSERT_GE(streams[ch].size(), fullBytes - delay);
		size_t noWrong = 0;
		const uint8_t *b = reinterpret_cast<const uint8_t *>(out.data());
		for(size_t i = delay; i < fullBytes; i++)
		{
			const uint8_t want = b[((((i / 8) * c_noChannels) + ch) * 8) + (i % 8)];
			noWrong += (streams[ch][i - delay] == want) ? 0 : 1;
		}
		EXPECT_EQ(noWrong, 0u) << "channel " << ch;
	}
}

TEST(PCM2DSDProcessor, runProcessorDSD512)
{
	// Two full passes of 5.9 s, which CUDA and Vulkan have here.
	testProcessorStream(44100, 512, 12.5);
}

TEST(PCM2DSDProcessor, runProcessorDSD64_192kHz)
{
	testProcessorStream(192000, 64, 4.0);
}

//-------------------------------------------------------------------------------------------
