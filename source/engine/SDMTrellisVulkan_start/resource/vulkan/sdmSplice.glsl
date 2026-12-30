//-------------------------------------------------------------------------------------------
// One sample through the splice filter, 4 biquads in series, as stepSDMTrellisSpliceFilter.
//-------------------------------------------------------------------------------------------

void sdmSpliceFilterStep(SDMSpliceFilter f, inout float z[8], float x)
{
	for(int k = 0; k < 4; k++)
	{
		const float y = (f.b0[k] * x) + z[2 * k];
		z[2 * k] = (f.b1[k] * x) - (f.a1[k] * y) + z[(2 * k) + 1];
		z[(2 * k) + 1] = (f.b2[k] * x) - (f.a2[k] * y);
		x = y;
	}
}

//-------------------------------------------------------------------------------------------
// The energy of what is left in the audio band when the filter is in state z, as
// spliceSDMTrellisEnergy: z' G z. G is symmetrical.
//-------------------------------------------------------------------------------------------

float sdmSpliceEnergy(SDMSpliceFilter f, float z[8])
{
	float e = 0.0;
	for(int i = 0; i < 8; i++)
	{
		float t = 0.5 * f.gramian[i][i] * z[i];
		for(int j = i + 1; j < 8; j++)
		{
			t += f.gramian[i][j] * z[j];
		}
		e += z[i] * t;
	}
	return 2.0 * e;
}
