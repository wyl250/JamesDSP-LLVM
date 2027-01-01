#include "jdsp_impl.h"

typedef struct
{
	int32_t status;
	uint32_t psize;
	uint32_t vsize;
	int32_t cmd;
	int32_t data;
} reply1x4_1x4_t;

void EffectDSPMainConstructor(EffectDSPMain *dspmain)
{
	dspmain->initializeForFirst = 0;
	dspmain->tempImpulseIncoming = 0;
	dspmain->stringEq = 0;
	dspmain->boostingCon = 3;
	dspmain->bbMaxGain = 0;
	dspmain->numTime2Send = 0;
	dspmain->samplesInc = 0;
	dspmain->stringIndex = 0;
	JamesDSPInit(&dspmain->jdsp, 128, 48000.0f);
}

void EffectDSPMainDestructor(EffectDSPMain *dspmain)
{
	JamesDSPFree(&dspmain->jdsp);
	if (dspmain->tempImpulseIncoming)
		free(dspmain->tempImpulseIncoming);
	if (dspmain->stringEq)
		free(dspmain->stringEq);
}

static int32_t configure(EffectDSPMain *dspmain, void* pCmdData, effect_buffer_access_e* mAccessMode)
{
    effect_config_t *cfg = (effect_config_t*)pCmdData;
    buffer_config_t in = cfg->inputCfg;
    buffer_config_t out = cfg->outputCfg;
    /* Check that we aren't asked to do resampling. Note that audioflinger
     * always provides full setup info at initial configure time. */
    if ((in.mask & EFFECT_CONFIG_SMP_RATE) && (out.mask & EFFECT_CONFIG_SMP_RATE))
    {
        if (out.samplingRate != in.samplingRate)
        {
            return -EINVAL;
        }
        dspmain->mSamplingRate = (float)in.samplingRate;
    }
    if (in.mask & EFFECT_CONFIG_CHANNELS && out.mask & EFFECT_CONFIG_CHANNELS)
    {
        if (in.channels != AUDIO_CHANNEL_OUT_STEREO)
        {
            return -EINVAL;
        }
        if (out.channels != AUDIO_CHANNEL_OUT_STEREO)
        {
            return -EINVAL;
        }
    }
    if (in.mask & EFFECT_CONFIG_FORMAT)
    {
        if (in.format == AUDIO_FORMAT_PCM_FLOAT)
        	dspmain->formatFloatModeInt32Mode = 1;
        else if (in.format == AUDIO_FORMAT_PCM_32_BIT)
        	dspmain->formatFloatModeInt32Mode = 2;
        else if (in.format == AUDIO_FORMAT_PCM_24_BIT_PACKED)
        	dspmain->formatFloatModeInt32Mode = 3;
        else if (in.format == AUDIO_FORMAT_PCM_8_24_BIT)
        	dspmain->formatFloatModeInt32Mode = 4;
        else if (in.format == AUDIO_FORMAT_PCM_16_BIT)
        	dspmain->formatFloatModeInt32Mode = 0;
    }
    if (out.mask & EFFECT_CONFIG_FORMAT)
    {
        if (out.format == AUDIO_FORMAT_PCM_FLOAT)
        	dspmain->formatFloatModeInt32Mode = 1;
        else if (out.format == AUDIO_FORMAT_PCM_32_BIT)
        	dspmain->formatFloatModeInt32Mode = 2;
        else if (out.format == AUDIO_FORMAT_PCM_24_BIT_PACKED)
        	dspmain->formatFloatModeInt32Mode = 3;
        else if (out.format == AUDIO_FORMAT_PCM_8_24_BIT)
        	dspmain->formatFloatModeInt32Mode = 4;
        else if (out.format == AUDIO_FORMAT_PCM_16_BIT)
        	dspmain->formatFloatModeInt32Mode = 0;
    }
    if (out.mask & EFFECT_CONFIG_ACC_MODE)
        *mAccessMode = (effect_buffer_access_e) out.accessMode;
    return 0;
}

int32_t EffectDSPMainCommand(EffectDSPMain *dspmain, uint32_t cmdCode, uint32_t cmdSize, void* pCmdData, uint32_t* replySize, void* pReplyData)
{
	if (cmdCode == EFFECT_CMD_SET_CONFIG)
	{
		effect_buffer_access_e mAccessMode;
		int32_t *replyData = (int32_t *)pReplyData;
		int32_t ret = configure(dspmain, pCmdData, &mAccessMode);
		if (ret != 0)
		{
			*replyData = ret;
			return 0;
		}
		// Set sample rate
		JamesDSPSetSampleRate(&dspmain->jdsp, dspmain->mSamplingRate, 0);
		*replyData = 0;
		return 0;
	}
	if (cmdCode == EFFECT_CMD_GET_PARAM)
	{
		effect_param_t *cep = (effect_param_t *)pCmdData;
		if (cep->psize == 4 && cep->vsize == 4)
		{
			int32_t cmd = ((int32_t *)cep)[3];
			if (cmd == 19998)
			{
				reply1x4_1x4_t *replyData = (reply1x4_1x4_t *)pReplyData;
				replyData->status = 0;
				replyData->psize = 4;
				replyData->vsize = 4;
				replyData->cmd = 19998;
				replyData->data = (int32_t)dspmain->initializeForFirst++;
				*replySize = sizeof(reply1x4_1x4_t);
				return 0;
			}
			if (cmd == 19999)
			{
				reply1x4_1x4_t *replyData = (reply1x4_1x4_t *)pReplyData;
				replyData->status = 0;
				replyData->psize = 4;
				replyData->vsize = 4;
				replyData->cmd = 19999;
				replyData->data = (int32_t)dspmain->jdsp.blockSize;
				*replySize = sizeof(reply1x4_1x4_t);
				return 0;
			}
			else if (cmd == 20000)
			{
				reply1x4_1x4_t *replyData = (reply1x4_1x4_t *)pReplyData;
				replyData->status = 0;
				replyData->psize = 4;
				replyData->vsize = 4;
				replyData->cmd = 20000;
				replyData->data = (int32_t)dspmain->jdsp.blockSizeMax;
				*replySize = sizeof(reply1x4_1x4_t);
				return 0;
			}
			else if (cmd == 20001)
			{
				reply1x4_1x4_t *replyData = (reply1x4_1x4_t *)pReplyData;
				replyData->status = 0;
				replyData->psize = 4;
				replyData->vsize = 4;
				replyData->cmd = 20001;
				replyData->data = (int32_t)dspmain->jdsp.fs;
				*replySize = sizeof(reply1x4_1x4_t);
				return 0;
			}
			else if (cmd == 20002)
			{
				reply1x4_1x4_t *replyData = (reply1x4_1x4_t *)pReplyData;
				replyData->status = 0;
				replyData->psize = 4;
				replyData->vsize = 4;
				replyData->cmd = 20002;
				replyData->data = (int32_t)getpid();
				*replySize = sizeof(reply1x4_1x4_t);
				return 0;
			}
			else if (cmd == 30000)
			{
				reply1x4_1x4_t *replyData = (reply1x4_1x4_t *)pReplyData;
				replyData->status = 0;
				replyData->psize = 4;
				replyData->vsize = 4;
				replyData->cmd = 30000;
				replyData->data = dspmain->hashSlot[0];
				*replySize = sizeof(reply1x4_1x4_t);
				return 0;
			}
			else if (cmd == 30001)
			{
				reply1x4_1x4_t *replyData = (reply1x4_1x4_t *)pReplyData;
				replyData->status = 0;
				replyData->psize = 4;
				replyData->vsize = 4;
				replyData->cmd = 30001;
				replyData->data = dspmain->hashSlot[1];
				*replySize = sizeof(reply1x4_1x4_t);
				return 0;
			}
			else if (cmd == 30002)
			{
				reply1x4_1x4_t *replyData = (reply1x4_1x4_t *)pReplyData;
				replyData->status = 0;
				replyData->psize = 4;
				replyData->vsize = 4;
				replyData->cmd = 30002;
				replyData->data = dspmain->hashSlot[2];
				*replySize = sizeof(reply1x4_1x4_t);
				return 0;
			}
			else if (cmd == 30003)
			{
				reply1x4_1x4_t *replyData = (reply1x4_1x4_t *)pReplyData;
				replyData->status = 0;
				replyData->psize = 4;
				replyData->vsize = 4;
				replyData->cmd = 30003;
				replyData->data = dspmain->hashSlot[3];
				*replySize = sizeof(reply1x4_1x4_t);
				return 0;
			}
		}
	}
	if (cmdCode == EFFECT_CMD_SET_PARAM)
	{
		effect_param_t *cep = (effect_param_t *)pCmdData;
		int32_t *replyData = (int32_t *)pReplyData;
		if (cep->psize == 4 && cep->vsize == 2)
		{
			int32_t cmd = ((int32_t *)cep)[3];
			if (cmd == 128)
			{
				int reverbMode = (int)((int16_t *)cep)[8];
				Reverb_SetParam(&dspmain->jdsp, reverbMode);
				*replyData = 0;
				return 0;
			}
			else if (cmd == 137)
			{
				float agress = ((int16_t *)cep)[8] / 100.0f;
				StereoEnhancementSetParam(&dspmain->jdsp, agress);
				*replyData = 0;
				return 0;
			}
			else if (cmd == 188)
			{
				int16_t nMode = ((int16_t *)cep)[8];
				if (nMode < 0)
					nMode = 0;
				if (nMode > 5)
					nMode = 5;
				CrossfeedChangeMode(&dspmain->jdsp, nMode);
				*replyData = 0;
				return 0;
			}
			else if (cmd == 150)
			{
				float tubedrive = ((int16_t *)cep)[8] / 1000.0f;
				VacuumTubeSetGain(&dspmain->jdsp, tubedrive);
				*replyData = 0;
				return 0;
			}
			else if (cmd == 1200)
			{
				int16_t compressorEnabled = ((int16_t *)cep)[8];
				if (!compressorEnabled)
					CompressorDisable(&dspmain->jdsp);
				else
					CompressorEnable(&dspmain->jdsp, 1);
				*replyData = 0;
				return 0;
			}
			else if (cmd == 1201)
			{
				int16_t bassBoostEnabled = ((int16_t *)cep)[8];
				if (!bassBoostEnabled)
					BassBoostDisable(&dspmain->jdsp);
				else
					BassBoostEnable(&dspmain->jdsp);
				*replyData = 0;
				return 0;
			}
			else if (cmd == 112)
			{
				float maxg = ((int16_t *)cep)[8];
				BassBoostSetParam(&dspmain->jdsp, maxg);
				*replyData = 0;
				return 0;
			}
			else if (cmd == 1202)
			{
				int16_t equalizerEnabled = ((int16_t *)cep)[8];
				if (!equalizerEnabled)
					MultimodalEqualizerDisable(&dspmain->jdsp);
				else
					MultimodalEqualizerEnable(&dspmain->jdsp, 1);
				// Enable EQ
				*replyData = 0;
				return 0;
			}
			else if (cmd == 1203)
			{
				int16_t reverbEnabled = ((int16_t *)cep)[8];
				if (!reverbEnabled)
					ReverbDisable(&dspmain->jdsp);
				else
					ReverbEnable(&dspmain->jdsp);
				*replyData = 0;
				return 0;
			}
			else if (cmd == 1204)
			{
				int16_t stereoWidenEnabled = ((int16_t *)cep)[8];
				if (!stereoWidenEnabled)
					StereoEnhancementDisable(&dspmain->jdsp);
				else
					StereoEnhancementEnable(&dspmain->jdsp);
				*replyData = 0;
				return 0;
			}
			else if (cmd == 1205)
			{
				int16_t convolverEnabled = ((int16_t *)cep)[8];
				if (!convolverEnabled)
					Convolver1DDisable(&dspmain->jdsp);
				else
					Convolver1DEnable(&dspmain->jdsp);
				*replyData = 0;
				return 0;
			}
			else if (cmd == 1206)
			{
				int16_t analogueModelEnable = ((int16_t *)cep)[8];
				if (!analogueModelEnable)
					VacuumTubeDisable(&dspmain->jdsp);
				else
					VacuumTubeEnable(&dspmain->jdsp);
				*replyData = 0;
				return 0;
			}
			else if (cmd == 1208)
			{
				int16_t bs2bEnabled = ((int16_t *)cep)[8];
				if (!bs2bEnabled)
					CrossfeedDisable(&dspmain->jdsp);
				else
					CrossfeedEnable(&dspmain->jdsp, 1);
				*replyData = 0;
				return 0;
			}
			else if (cmd == 1210)
			{
				int16_t arbitraryResponseEnabled = ((int16_t *)cep)[8];
				if (!arbitraryResponseEnabled)
					ArbitraryResponseEqualizerDisable(&dspmain->jdsp);
				else
					ArbitraryResponseEqualizerEnable(&dspmain->jdsp, 1);
				*replyData = 0;
				return 0;
			}
			else if (cmd == 1212)
			{
				int16_t viperddcEnabled = ((int16_t *)cep)[8];
				if (!viperddcEnabled)
					DDCDisable(&dspmain->jdsp);
				else
					DDCEnable(&dspmain->jdsp, 1);
				*replyData = 0;
				return 0;
			}
			else if (cmd == 1213)
			{
				int16_t EELEnabled = ((int16_t *)cep)[8];
				if (!EELEnabled)
					LiveProgDisable(&dspmain->jdsp);
				else
					LiveProgEnable(&dspmain->jdsp);
				*replyData = 0;
				return 0;
			}
			else if (cmd == 10004)
			{
				// Load impulse
				dspmain->samplesInc = 0;
				Convolver1DLoadImpulseResponse(&dspmain->jdsp, dspmain->tempImpulseIncoming, dspmain->impChannels, dspmain->impulseLengthActual, 1);
				union
				{
					int32_t raw;
					float f;
				} fltInt;
				int32_t crc = 0xFFFFFFFF;
				for (unsigned int i = 0; i < dspmain->impulseLengthActual * dspmain->impChannels; i++)
				{
					fltInt.f = dspmain->tempImpulseIncoming[i];
					crc = crc ^ fltInt.raw;
					for (int j = 7; j >= 0; j--)
					{
						int32_t mask = -(crc & 1);
						crc = (crc >> 1) ^ (0xEDB88320 & mask);
					}
				}
				dspmain->engineImpulseResponseHash = ~crc;
				free(dspmain->tempImpulseIncoming);
				dspmain->tempImpulseIncoming = 0;
				*replyData = 0;
				return 0;
			}
			else if (cmd == 10006)
			{
				dspmain->stringIndex = 0;
				if (dspmain->stringEq)
				{
					ArbitraryResponseEqualizerStringParser(&dspmain->jdsp, dspmain->stringEq);
					free(dspmain->stringEq);
					dspmain->stringEq = 0;
				}
				*replyData = 0;
				return 0;
			}
			else if (cmd == 10009)
			{
				dspmain->stringIndex = 0;
				if (dspmain->stringEq)
				{
					// Initialize DDC
					DDCStringParser(&dspmain->jdsp, dspmain->stringEq);
					free(dspmain->stringEq);
					dspmain->stringEq = 0;
				}
				*replyData = 0;
				return 0;
			}
			else if (cmd == 10010)
			{
				dspmain->stringIndex = 0;
				if (dspmain->stringEq)
				{
					// Initialize EEL
					LiveProgStringParser(&dspmain->jdsp, dspmain->stringEq);
					free(dspmain->stringEq);
					dspmain->stringEq = 0;
				}
				*replyData = 0;
				return 0;
			}
		}
		if (cep->psize == 4 && cep->vsize == 4)
		{
			int32_t cmd = ((int32_t *)cep)[3];
			if (cmd == 25000)
			{
				dspmain->hashSlot[0] = ((int32_t*)cep)[4];
				*replyData = 0;
				return 0;
			}
			if (cmd == 25001)
			{
				dspmain->hashSlot[0 + 1] = ((int32_t*)cep)[4];
				*replyData = 0;
				return 0;
			}
			if (cmd == 25002)
			{
				dspmain->hashSlot[0 + 2] = ((int32_t*)cep)[4];
				*replyData = 0;
				return 0;
			}
			if (cmd == 25003)
			{
				dspmain->hashSlot[0 + 3] = ((int32_t*)cep)[4];
				*replyData = 0;
				return 0;
			}
		}
		if (cep->psize == 4 && cep->vsize == 12)
		{
			int32_t cmd = ((int32_t *)cep)[3];
			if (cmd == 1500)
			{
				double limThreshold = (double)((float*)cep)[4];
				double limRelease = (double)((float*)cep)[5];
				double postgain = (double)((float*)cep)[6];
				if (limThreshold > -0.09)
					limThreshold = -0.09;
				if (limRelease < 0.15)
					limRelease = 0.15;
				if (postgain > 15.0)
					postgain = 15.0;
				if (postgain < -15.0)
					postgain = -15.0;
				JLimiterSetCoefficients(&dspmain->jdsp, limThreshold, limRelease);
				JamesDSPSetPostGain(&dspmain->jdsp, postgain);
				*replyData = 0;
				return 0;
			}
		}
		if (cep->psize == 4 && cep->vsize == 68)
		{
			int32_t cmd = ((int32_t *)cep)[3];
			if (cmd == 115)
			{
				float timeconstant = ((float*)cep)[4 + 0];
				int granularity = (int)roundf(((float*)cep)[4 + 1]);
				int tfresolution = (int)roundf(((float*)cep)[4 + 2]);
				float *ptrFreqAxis = &((float*)cep)[4 + 3];
				float *ptrGainAxis = ptrFreqAxis + 7;
				double param[14];
				for (int i = 0; i < 7; i++)
				{
					param[i] = (double)ptrFreqAxis[i];
					param[i + 7] = (double)ptrGainAxis[i];
				}
				CompressorSetParam(&dspmain->jdsp, timeconstant, granularity, tfresolution, 0);
				CompressorSetGain(&dspmain->jdsp, param, param + 7, 1);
				*replyData = 0;
				return 0;
			}
		}
		if (cep->psize == 4 && cep->vsize == 128)
		{
			int32_t cmd = ((int32_t *)cep)[3];
			if (cmd == 116)
			{
				int filtertype = roundf(((float*)cep)[4 + 0]);
				int interpolationMode = (((float*)cep)[4 + 1]) < 0.0f ? 0 : 1;
				float *ptrFreqAxis = &((float*)cep)[4 + 2];
				float *ptrGainAxis = ptrFreqAxis + 15;
				double param[30];
				for (int i = 0; i < 15; i++)
				{
					param[i] = (double)ptrFreqAxis[i];
					param[i + 15] = (double)ptrGainAxis[i];
				}
				MultimodalEqualizerAxisInterpolation(&dspmain->jdsp, interpolationMode, filtertype, param, param + 15);
				*replyData = 0;
				return 0;
			}
		}
		if (cep->psize == 4 && cep->vsize == 8)
		{
			int32_t cmd = ((int32_t *)cep)[3];
			if (cmd == 8888) // Implemented
			{
				int32_t times = ((int32_t *)cep)[4];
				int32_t sizePerBuffer = ((int32_t *)cep)[5];
				int stringLength = times * sizePerBuffer;
				dspmain->stringEq = (char*)calloc(stringLength, sizeof(char));
				*replyData = 0;
				return 0;
			}
		}
		if (cep->psize == 4 && cep->vsize == 16)
		{
			int32_t cmd = ((int32_t *)cep)[3];
			if (cmd == 9999) // Implemented
			{
				dspmain->impChannels = ((int32_t *)cep)[5];
				dspmain->impulseLengthActual = ((int32_t *)cep)[4] / dspmain->impChannels;
				float convGaindB = (float)((int32_t *)cep)[6] / 262144.0f;
				if (convGaindB > 50.0f)
					convGaindB = 50.0f;
				dspmain->numTime2Send = ((int32_t *)cep)[7];
				dspmain->tempImpulseIncoming = (float*)calloc(4096 * dspmain->impChannels * dspmain->numTime2Send, sizeof(float));
				*replyData = 0;
				return 0;
			}
		}
		if (cep->psize == 4 && cep->vsize == 16384)
		{
			int32_t cmd = ((int32_t *)cep)[3];
			if (cmd == 12000) // Implemented
			{
				memcpy(dspmain->tempImpulseIncoming + (dspmain->samplesInc++ * 4096), ((float*)cep) + 4, 4096 * sizeof(float));
				*replyData = 0;
				return 0;
			}
		}
		if (cep->psize == 4 && cep->vsize == 256)
		{
			int32_t cmd = ((int32_t *)cep)[3];
			if (cmd == 12001) // Implemented
			{
				memcpy(dspmain->stringEq + (dspmain->stringIndex++ * 256), ((char*)cep) + 16, 256 * sizeof(char));
				*replyData = 0;
				return 0;
			}
		}
		return -1;
	}
    switch (cmdCode)
    {
    case EFFECT_CMD_ENABLE:
    case EFFECT_CMD_DISABLE:
    {
        dspmain->mEnable = cmdCode == EFFECT_CMD_ENABLE;
        int32_t *replyData = (int32_t *) pReplyData;
        *replyData = 0;
        break;
    }
    case EFFECT_CMD_INIT:
    case EFFECT_CMD_SET_CONFIG:
    case EFFECT_CMD_SET_PARAM:
    case EFFECT_CMD_SET_PARAM_COMMIT:
    {
        int32_t *replyData = (int32_t *) pReplyData;
        *replyData = 0;
        break;
    }
    case EFFECT_CMD_RESET:
    case EFFECT_CMD_SET_PARAM_DEFERRED:
    case EFFECT_CMD_SET_DEVICE:
    case EFFECT_CMD_SET_AUDIO_MODE:
        break;
    case EFFECT_CMD_GET_PARAM:
    {
        effect_param_t *rep = (effect_param_t *) pReplyData;
        rep->status = -EINVAL;
        rep->psize = 0;
        rep->vsize = 0;
        *replySize = 12;
        break;
    }
    }
    return 0;
}

int32_t EffectDSPMainProcess(EffectDSPMain *dspmain, audio_buffer_t *in, audio_buffer_t *out)
{
	size_t actualFrameCount = in->frameCount;
	switch (dspmain->formatFloatModeInt32Mode)
	{
	case 0:
		dspmain->jdsp.processInt16Multiplexd(&dspmain->jdsp, in->s16, out->s16, actualFrameCount);
		break;
	case 1:
		dspmain->jdsp.processFloatMultiplexd(&dspmain->jdsp, in->f32, out->f32, actualFrameCount);
		break;
	case 2:
		dspmain->jdsp.processInt32Multiplexd(&dspmain->jdsp, in->s32, out->s32, actualFrameCount);
		break;
	case 3:
		dspmain->jdsp.processInt24PackedMultiplexd(&dspmain->jdsp, (uint8_t*)in->raw, (uint8_t*)out->raw, actualFrameCount);
		break;
	case 4:
		dspmain->jdsp.processInt8_24Multiplexd(&dspmain->jdsp, in->s32, out->s32, actualFrameCount);
		break;
	}
	return dspmain->mEnable ? 0 : -ENODATA;
}

__attribute__((constructor)) static void initialize(void)
{
	JamesDSPGlobalMemoryAllocation();
}
__attribute__((destructor)) static void destruction(void)
{
	JamesDSPGlobalMemoryDeallocation();
}
